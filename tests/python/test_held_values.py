"""JS values held from Python (see HeldRef.hh) stay valid through nursery and compacting
collections for as long as the Python object lives, and are released with it."""
import gc
import subprocess
import sys

import pythonmonkey as pm

COUNT = 5000


def churn():
  """Allocate enough short-lived JS objects to run many nursery collections."""
  pm.eval("""(() => {
    let last;
    for (let i = 0; i < 2000000; i++) {
      last = { i, label: 'garbage ' + i };
    }
    return last.i;
  })""")()


def collect_moving():
  """Nursery collections, then a compacting one, then nursery collections again."""
  churn()
  gc.collect()
  pm.collect(True)
  churn()


def collect_twice():
  # A WeakRef target read in this job is kept alive until the end of the next collection
  for _ in range(2):
    gc.collect()
    pm.collect()


def test_objects_survive_moving_collections():
  make = pm.eval("(i) => ({ index: i, label: 'object ' + i, nested: { twice: 2 * i } })")
  held = [make(i) for i in range(COUNT)]
  collect_moving()
  assert all(
    o["index"] == i and o["label"] == f"object {i}" and o["nested"]["twice"] == 2 * i
    for i, o in enumerate(held)
  )
  # handed back to JS, each is still the same object
  index_of = pm.eval("(o) => o.index")
  assert [index_of(o) for o in held[::500]] == list(range(0, COUNT, 500))


def test_arrays_survive_moving_collections():
  make = pm.eval("(i) => [i, 'element ' + i]")
  held = [make(i) for i in range(COUNT)]
  collect_moving()
  assert all(a[0] == i and a[1] == f"element {i}" and len(a) == 2 for i, a in enumerate(held))


def test_functions_and_methods_survive_moving_collections():
  make_function = pm.eval("(i) => () => 3 * i")
  make_object = pm.eval("(i) => ({ value: i, nextValue() { return this.value + 1; } })")
  functions = [make_function(i) for i in range(COUNT)]
  methods = [make_object(i).nextValue for i in range(COUNT)]
  collect_moving()
  assert all(f() == 3 * i for i, f in enumerate(functions))
  assert all(m() == i + 1 for i, m in enumerate(methods))


def test_strings_survive_moving_collections():
  # Latin-1, other UTF-16, and surrogate pairs (one Python character each)
  make = pm.eval("(i) => ['label ' + i, '\\u03b1\\u03b2 ' + i, '\\ud83d\\ude00 ' + i]")
  held = [tuple(make(i)) for i in range(COUNT)]
  collect_moving()
  assert all(t == (f"label {i}", f"αβ {i}", f"\U0001F600 {i}") for i, t in enumerate(held))
  length = pm.eval("(s) => s.length")
  assert [length(s) for s in held[123]] == [len("label 123"), len("αβ 123"), len("\U0001F600 123") + 1]


def test_bytes_kept_by_js_survive_moving_collections():
  keep, read = pm.eval("""(() => {
    const kept = [];
    return [(b) => { kept.push(b); }, (i) => [kept[i].length, kept[i][1]]];
  })()""")
  for i in range(COUNT):
    keep(bytes([i % 256, (i * 7) % 256, 1, 2]))
  collect_moving()
  assert all(read(i) == [4, (i * 7) % 256] for i in range(COUNT))


def test_held_object_released_with_its_proxy():
  make_weak = pm.eval("(o) => new WeakRef(o)")
  alive = pm.eval("(w) => w.deref() !== undefined")
  obj = pm.eval("({ payload: 'only Python holds this' })")
  weak = make_weak(obj)
  collect_twice()
  assert alive(weak)
  del obj
  collect_twice()
  assert not alive(weak)


def test_exit_with_live_values():
  code = """
import pythonmonkey as pm
objects = [pm.eval('({ a: 1 })') for _ in range(5000)]
strings = [pm.eval('(i) => "\\u03b1 " + i')(i) for i in range(5000)]
functions = [pm.eval('() => 1') for _ in range(5000)]
pm.collect(True)
"""
  result = subprocess.run([sys.executable, "-c", code], capture_output=True, text=True, timeout=300)
  assert result.returncode == 0, result.stderr

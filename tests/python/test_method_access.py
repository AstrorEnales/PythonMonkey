"""A function read from a JS object behaves as a method of that object: called with that object as
`this`, from Python or after being passed back to JS, and keeping the object alive."""
import gc
import weakref

import pythonmonkey as pm


def collect():
  gc.collect()
  pm.collect()
  gc.collect()


def test_method_called_with_its_object_as_this():
  obj = pm.eval("({ value: 5, getValue() { return this.value; }, add(a, b) { return this.value + a + b; } })")
  assert obj.getValue() == 5
  assert obj["getValue"]() == 5
  assert obj.add(1, 2) == 8


def test_method_keeps_its_object_alive():
  method = pm.eval("() => ({ value: 7, getValue() { return this.value; } })")().getValue
  collect()
  assert method() == 7


def test_method_passed_to_js_keeps_its_this():
  obj = pm.eval("({ value: 3, getValue() { return this.value; } })")
  call = pm.eval("(f) => f()")
  assert call(obj.getValue) == 3
  assert pm.eval("(f) => [1, 2].map(f)")(obj.getValue) == [3, 3]


def test_class_read_from_an_object_constructs():
  obj = pm.eval("({ Point: class { constructor(x) { this.x = x; } } })")
  assert pm.new(obj.Point)(4).x == 4


def test_method_stored_on_its_object_is_collected():
  function = pm.eval("(function () { return this.value })")

  class Holder:
    value = 1

  holder = Holder()
  holder.method = pm.JSMethodProxy(function, holder)  # a reference cycle through the method
  assert holder.method() == 1
  alive = weakref.ref(holder)
  del holder
  collect()
  assert alive() is None


def test_python_function_stored_on_a_js_object():
  obj = pm.eval("({})")
  obj.double = lambda x: 2 * x
  assert obj.double(21) == 42

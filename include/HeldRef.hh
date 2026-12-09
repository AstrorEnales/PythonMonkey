/**
 * @file HeldRef.hh
 * @brief HeldRef keeps a JS value alive for as long as a Python object holds it, without being a persistent root.
 * @date 2026-12-09
 *
 */

#ifndef PythonMonkey_HeldRef_
#define PythonMonkey_HeldRef_

#include <jsapi.h>
#include <js/RootingAPI.h>
#include <js/TracingAPI.h>

/**
 * @brief A JS value that a Python object keeps alive, such as the object behind a JSObjectProxy.
 *
 * A JS::PersistentRooted would do the same, but SpiderMonkey traces every persistent root in
 * every nursery collection: with many values held from Python, each nursery collection then
 * walks all of them, however few point into the nursery. A HeldRef is a JS::Heap instead. All
 * HeldRefs are traced together by one extra-roots tracer, which SpiderMonkey runs only in major
 * collections; in a nursery collection a HeldRef is seen only if it points into the nursery,
 * through the store buffer entry JS::Heap's write barrier made for it, and the collection
 * updates it in place when it moves the value.
 *
 * Its conversions match the ways PersistentRooted was used: `*held` as a JS::Handle, `**held`
 * or `T t = *held` as the value itself.
 *
 * @tparam T - the GC pointer type held; only JSObject* (HeldObject) is used. Another type needs its
 * own traceAll/detachAll calls in HeldRef.cc.
 */
template<typename T>
class HeldRef {
public:
  /**
   * @param cx - unused; kept so that `new HeldRef<T>(cx)` reads like `new JS::PersistentRooted<T>(cx)`
   */
  explicit HeldRef(JSContext *cx [[maybe_unused]]) {
    link();
  }

  HeldRef(const HeldRef &) = delete;
  HeldRef &operator=(const HeldRef &) = delete;

  ~HeldRef() {
    if (detached) {
      // The runtime is gone (see detachAll): no barriers, no list to leave
      heap.unbarrieredSet(JS::SafelyInitialized<T>::create());
      return;
    }
    unlink();
  }

  /**
   * @brief Hold `value` instead of the previous one
   */
  void set(const T &value) {
    heap = value;
  }

  /**
   * @return the held value, through the read barrier
   */
  T get() const {
    return heap.get();
  }

  /**
   * @return the held value without the read barrier, for use inside GC callbacks
   */
  T unbarrieredGet() const {
    return heap.unbarrieredGet();
  }

  operator T() const {
    return get();
  }

  /**
   * @return a handle to the held value. The location is kept alive by the tracer and updated in
   * place by every collection that moves the value, as a handle requires.
   */
  operator JS::Handle<T>() const {
    heap.get(); // the read barrier, as for any read
    return JS::Handle<T>::fromMarkedLocation(heap.unsafeAddress());
  }

  /**
   * @brief Trace every live HeldRef<T>; called from the extra-roots tracer
   */
  static void traceAll(JSTracer *trc) {
    for (HeldRef *ref = first; ref; ref = ref->next) {
      JS::TraceEdge(trc, &ref->heap, "pythonmonkey HeldRef");
    }
  }

  /**
   * @brief Called before the JS context is destroyed: let go of every held value without
   * barriers, and make the destructors of HeldRefs that outlive the runtime do nothing.
   */
  static void detachAll() {
    for (HeldRef *ref = first; ref; ref = ref->next) {
      ref->heap.unbarrieredSet(JS::SafelyInitialized<T>::create());
    }
    first = nullptr;
    detached = true;
  }

private:
  JS::Heap<T> heap;
  HeldRef *prev = nullptr;
  HeldRef *next = nullptr;

  static inline HeldRef *first = nullptr;
  static inline bool detached = false;

  void link() {
    next = first;
    if (first) {
      first->prev = this;
    }
    first = this;
  }

  void unlink() {
    if (prev) {
      prev->next = next;
    } else {
      first = next;
    }
    if (next) {
      next->prev = prev;
    }
  }
};

typedef HeldRef<JSObject *> HeldObject;

/**
 * @brief Register the tracer of all HeldRefs; call once, after the JS context is created
 */
bool registerHeldRefTracer(JSContext *cx);

/**
 * @brief Unregister the tracer and detach every HeldRef; call before the JS context is destroyed
 */
void detachHeldRefs(JSContext *cx);

#endif

/**
 * @file HeldRef.cc
 * @brief The one extra-roots tracer behind every HeldRef
 * @date 2026-12-09
 *
 */

#include "include/HeldRef.hh"

#include <jsapi.h>

static void traceHeldRefs(JSTracer *trc, void *data [[maybe_unused]]) {
  HeldObject::traceAll(trc);
  HeldValue::traceAll(trc);
}

bool registerHeldRefTracer(JSContext *cx) {
  return JS_AddExtraGCRootsTracer(cx, traceHeldRefs, nullptr);
}

void detachHeldRefs(JSContext *cx) {
  JS_RemoveExtraGCRootsTracer(cx, traceHeldRefs, nullptr);
  HeldObject::detachAll();
  HeldValue::detachAll();
}

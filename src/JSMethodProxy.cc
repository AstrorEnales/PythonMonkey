/**
 * @file JSMethodProxy.cc
 * @author Caleb Aikens (caleb@distributive.network)
 * @brief JSMethodProxy is a custom C-implemented python type. It acts as a proxy for JSFunctions from Spidermonkey, and behaves like a method would, treating `self` as `this`.
 * @date 2023-11-14
 *
 * @copyright Copyright (c) 2023 Distributive Corp.
 *
 */

#include "include/JSMethodProxy.hh"

#include "include/modules/pythonmonkey/pythonmonkey.hh"
#include "include/jsTypeFactory.hh"
#include "include/pyTypeFactory.hh"
#include "include/setSpiderMonkeyException.hh"

#include <jsapi.h>
#include <jsfriendapi.h>

#include <Python.h>

void JSMethodProxyMethodDefinitions::JSMethodProxy_dealloc(JSMethodProxy *self)
{
  PyObject_GC_UnTrack(self);
  Py_CLEAR(self->self);
  delete self->jsFunc;
  Py_TYPE(self)->tp_free((PyObject *)self);
}

int JSMethodProxyMethodDefinitions::JSMethodProxy_traverse(JSMethodProxy *self, visitproc visit, void *arg)
{
  Py_VISIT(self->self);
  return 0;
}

int JSMethodProxyMethodDefinitions::JSMethodProxy_clear(JSMethodProxy *self)
{
  Py_CLEAR(self->self);
  return 0;
}

PyObject *JSMethodProxyMethodDefinitions::fromFunction(JS::HandleObject jsFunc, PyObject *self) {
  JSMethodProxy *method = (JSMethodProxy *)JSMethodProxyType.tp_alloc(&JSMethodProxyType, 0);
  if (!method) {
    return NULL;
  }
  Py_INCREF(self); // like a Python bound method, the method keeps its `self` alive
  method->self = self;
  method->jsFunc = new HeldObject(GLOBAL_CX);
  method->jsFunc->set(jsFunc);
  return (PyObject *)method;
}

PyObject *JSMethodProxyMethodDefinitions::JSMethodProxy_new(PyTypeObject *subtype, PyObject *args, PyObject *kwds) {
  JSFunctionProxy *jsFunctionProxy;
  PyObject *im_self;

  if (!PyArg_ParseTuple(args, "O!O", &JSFunctionProxyType, &jsFunctionProxy, &im_self)) {
    return NULL;
  }

  JSMethodProxy *self = (JSMethodProxy *)subtype->tp_alloc(subtype, 0);
  if (self) {
    Py_INCREF(im_self); // like a Python bound method, the method keeps its `self` alive
    self->self = im_self;
    self->jsFunc = new HeldObject(GLOBAL_CX);
    self->jsFunc->set(*(jsFunctionProxy->jsFunc));
  }

  return (PyObject *)self;
}

PyObject *JSMethodProxyMethodDefinitions::JSMethodProxy_call(PyObject *self, PyObject *args, PyObject *kwargs) {
  JSContext *cx = GLOBAL_CX;
  JS::RootedValue jsFunc(GLOBAL_CX, JS::ObjectValue(**((JSMethodProxy *)self)->jsFunc));
  JS::RootedValue selfValue(cx, jsTypeFactory(cx, ((JSMethodProxy *)self)->self));
  JS::RootedObject selfObject(cx);
  JS_ValueToObject(cx, selfValue, &selfObject);

  JS::RootedVector<JS::Value> jsArgsVector(cx);
  for (size_t i = 0; i < PyTuple_Size(args); i++) {
    JS::Value jsValue = jsTypeFactory(cx, PyTuple_GetItem(args, i));
    if (PyErr_Occurred()) { // Check if an exception has already been set in the flow of control
      return NULL; // Fail-fast
    }
    if (!jsArgsVector.append(jsValue)) {
      // out of memory
      setSpiderMonkeyException(cx);
      return NULL;
    }
  }

  JS::HandleValueArray jsArgs(jsArgsVector);
  JS::RootedValue jsReturnVal(cx);
  if (!JS_CallFunctionValue(cx, selfObject, jsFunc, jsArgs, &jsReturnVal)) {
    setSpiderMonkeyException(cx);
    return NULL;
  }

  // Same checkpoint as JSFunctionProxy_call, for bound methods.
  js::RunJobs(cx);

  if (PyErr_Occurred()) {
    return NULL;
  }

  return pyTypeFactory(cx, jsReturnVal);
}
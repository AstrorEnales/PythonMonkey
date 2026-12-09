/**
 * @file StrType.cc
 * @author Caleb Aikens (caleb@distributive.network), Giovanni Tedesco (giovanni@distributive.network) and Philippe Laporte (philippe@distributive.network)
 * @brief Struct for representing python strings
 * @date 2022-08-08
 *
 * @copyright Copyright (c) 2022,2024 Distributive Corp.
 *
 */

#include "include/StrType.hh"
#include "include/jsTypeFactory.hh"

#include <jsapi.h>
#include <js/String.h>


/**
 * @brief check if UTF-16 encoded `chars` contain a surrogate pair
 */
static bool containsSurrogatePair(const char16_t *chars, size_t length) {
  for (size_t i = 0; i < length; i++) {
    if (Py_UNICODE_IS_SURROGATE(chars[i])) {
      return true;
    }
  }
  return false;
}

/**
 * @brief The UCS4 Python string of UTF-16 `chars` that contain surrogate pairs, each pair joined
 * into one code point
 *
 * @return PyObject* - a new reference, or NULL (no Python error set) if a surrogate is unpaired
 */
static PyObject *asUCS4(const char16_t *chars, size_t length) {
  uint32_t *ucs4String = new uint32_t[length];
  size_t ucs4Length = 0;

  for (size_t i = 0; i < length; i++, ucs4Length++) {
    if (Py_UNICODE_IS_LOW_SURROGATE(chars[i])) { // character is an unpaired low surrogate
      delete[] ucs4String;
      return NULL;
    } else if (Py_UNICODE_IS_HIGH_SURROGATE(chars[i])) { // character is a high surrogate
      if ((i + 1 < length) && Py_UNICODE_IS_LOW_SURROGATE(chars[i+1])) { // next character is a low surrogate
        ucs4String[ucs4Length] = Py_UNICODE_JOIN_SURROGATES(chars[i], chars[i+1]);
        i++; // skip over low surrogate
      }
      else { // next character is not a low surrogate
        delete[] ucs4String;
        return NULL;
      }
    } else { // character is not a surrogate, and is in the BMP
      ucs4String[ucs4Length] = chars[i];
    }
  }

  PyObject *ret = PyUnicode_FromKindAndData(PyUnicode_4BYTE_KIND, ucs4String, ucs4Length);
  delete[] ucs4String;
  return ret;
}

PyObject *StrType::proxifyString(JSContext *cx, JS::HandleValue strVal) {
  // Always a copy, on every Python version. A JSStringProxy sharing the JS string's characters
  // saves that copy, but every live one has to be re-pointed after every garbage collection
  // (updateCharBufferPointers), from a callback whose time the nursery sizing does not see: with
  // many strings held from Python, the nursery shrinks to its minimum and that walk dominates.
  // A copy also keeps Python 3.13+'s compact strings well-formed (`embedded null character`).
  JS::RootedString str(cx, strVal.toString());
  JSLinearString *lstr = JS_EnsureLinearString(cx, str);
  JS::AutoCheckCannotGC nogc;
  size_t length = JS::GetLinearStringLength(lstr);

  if (JS::LinearStringHasLatin1Chars(lstr)) { // latin1 spidermonkey, latin1 python
    return PyUnicode_FromKindAndData(PyUnicode_1BYTE_KIND, JS::GetLatin1LinearStringChars(nogc, lstr), length);
  }

  // utf16 spidermonkey: UCS2 python, or UCS4 where surrogate pairs need joining
  const char16_t *chars = JS::GetTwoByteLinearStringChars(nogc, lstr);
  if (containsSurrogatePair(chars, length)) {
    PyObject *ucs4Obj = asUCS4(chars, length);
    if (ucs4Obj) {
      return ucs4Obj;
    }
    // an unpaired surrogate: keep the UTF-16 code units as they are, as a Python str can
  }
  return PyUnicode_FromKindAndData(PyUnicode_2BYTE_KIND, chars, length);
}

PyObject *StrType::getPyObject(JSContext *cx, JS::HandleValue str) {
  const PythonExternalString *callbacks;
  const char16_t *ucs2Buffer{};
  const JS::Latin1Char *latin1Buffer{};

  if (
    JS::IsExternalUCString(str.toString(), (const JSExternalStringCallbacks **)&callbacks, &ucs2Buffer) ||
    JS::IsExternalStringLatin1(str.toString(), (const JSExternalStringCallbacks **)&callbacks, &latin1Buffer)
  ) {
    if (callbacks == &PythonExternalStringCallbacks) {
      PyObject *pyString = ucs2Buffer ? callbacks->getPyString(ucs2Buffer) : callbacks->getPyString(latin1Buffer);
      Py_INCREF(pyString);
      return pyString;
    }
  }

  return proxifyString(cx, str);
}

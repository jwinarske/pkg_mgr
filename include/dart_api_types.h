/*
 * dart_api_types.h
 *
 * Minimal reproduction of the type definitions from the official Dart SDK
 * <dart_api.h> that are needed by dart_api_dl.h consumers.
 *
 * These types are stable across Dart 3.x.  When building with the real Dart
 * SDK the CMakeLists / Makefile should add $DART_SDK/include to the include
 * path and this file becomes redundant (the real dart_api.h takes over).
 *
 * Authoritative source:
 *   https://github.com/dart-lang/sdk/blob/main/runtime/include/dart_api.h
 */

#pragma once
#ifndef DART_API_TYPES_H
#define DART_API_TYPES_H

#include <stdbool.h>
#include <stdint.h>

/* ── Version ─────────────────────────────────────────────────────────────── */
#define DART_API_MAJOR_VERSION 2
#define DART_API_MINOR_VERSION 0

/* ── Port ────────────────────────────────────────────────────────────────── */
typedef int64_t Dart_Port;
#define ILLEGAL_PORT ((Dart_Port)0)

/* ── Handle (opaque) ─────────────────────────────────────────────────────── */
typedef struct _Dart_Handle* Dart_Handle;
typedef struct _Dart_Handle* Dart_PersistentHandle;
typedef struct _Dart_WeakPersistentHandle* Dart_WeakPersistentHandle;
typedef struct _Dart_FinalizableHandle* Dart_FinalizableHandle;

/* ── Finalizer callbacks ─────────────────────────────────────────────────── */
typedef void (*Dart_HandleFinalizer)(void* isolate_callback_data, void* peer);
typedef void (*Dart_WeakPersistentHandleFinalizer)(
    void* isolate_callback_data,
    Dart_WeakPersistentHandle handle,
    void* peer);

/* ── TypedData types ─────────────────────────────────────────────────────── */
typedef enum {
  Dart_TypedData_kByteData = 0,
  Dart_TypedData_kInt8 = 1,
  Dart_TypedData_kUint8 = 2,
  Dart_TypedData_kUint8Clamped = 3,
  Dart_TypedData_kInt16 = 4,
  Dart_TypedData_kUint16 = 5,
  Dart_TypedData_kInt32 = 6,
  Dart_TypedData_kUint32 = 7,
  Dart_TypedData_kInt64 = 8,
  Dart_TypedData_kUint64 = 9,
  Dart_TypedData_kFloat32 = 10,
  Dart_TypedData_kFloat64 = 11,
  Dart_TypedData_kFloat32x4 = 12,
  Dart_TypedData_kInt32x4 = 13,
  Dart_TypedData_kFloat64x2 = 14,
  Dart_TypedData_kInvalid = 15,
} Dart_TypedData_Type;

/* ── CObject (message payload) ───────────────────────────────────────────── */
typedef enum {
  Dart_CObject_kNull = 0,
  Dart_CObject_kBool = 1,
  Dart_CObject_kInt32 = 2,
  Dart_CObject_kInt64 = 3,
  Dart_CObject_kDouble = 4,
  Dart_CObject_kString = 5,
  Dart_CObject_kArray = 6,
  Dart_CObject_kTypedData = 7,
  Dart_CObject_kExternalTypedData = 8,
  Dart_CObject_kSendPort = 9,
  Dart_CObject_kCapability = 10,
  Dart_CObject_kNativePointer = 11,
  Dart_CObject_kUnsupported = 12,
  Dart_CObject_kUnmodifiableExternalTypedData = 13,
  Dart_CObject_kNumberOfTypes
} Dart_CObject_Type;

typedef struct _Dart_CObject Dart_CObject;
struct _Dart_CObject {
  Dart_CObject_Type type;
  union {
    bool as_bool;
    int32_t as_int32;
    int64_t as_int64;
    double as_double;
    char* as_string; /* UTF-8, NUL-terminated */

    struct {
      Dart_Port id;
      Dart_Port origin_id;
    } as_send_port;

    struct {
      int64_t id;
    } as_capability;

    struct {
      intptr_t length;
      Dart_CObject** values;
    } as_array;

    /* kTypedData — Dart VM owns the bytes; read-only for C++ */
    struct {
      Dart_TypedData_Type type;
      intptr_t length; /* element count, not byte count */
      uint8_t* values;
    } as_typed_data;

    /* kExternalTypedData — C++ owns the bytes; zero-copy to Dart */
    struct {
      Dart_TypedData_Type type;
      intptr_t length;               /* element count */
      uint8_t* data;                 /* pointer into C++ allocation */
      void* peer;                    /* passed to finalizer */
      Dart_HandleFinalizer callback; /* called when Dart GCs the object */
    } as_external_typed_data;

    /* kNativePointer — raw pointer passed as integer */
    struct {
      intptr_t ptr;                  /* the pointer value */
      intptr_t size;                 /* hint for GC pressure (bytes) */
      Dart_HandleFinalizer callback; /* called when Dart GCs the object */
    } as_native_pointer;
  } value;
};

/* ── Native message handler (for Dart_NewNativePort) ────────────────────── */
typedef void (*Dart_NativeMessageHandler)(Dart_Port dest_port_id,
                                          Dart_CObject* message);

/* ── Export macro ────────────────────────────────────────────────────────── */
#if !defined(DART_EXPORT)
#if defined(_WIN32)
#define DART_EXPORT __declspec(dllexport)
#else
#define DART_EXPORT __attribute__((visibility("default")))
#endif
#endif

#endif /* DART_API_TYPES_H */

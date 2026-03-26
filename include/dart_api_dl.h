/*
 * dart_api_dl.h  —  Dart Embedder API (Dynamic Linking version)
 *
 * This header mirrors the official Dart SDK file at:
 *   runtime/include/dart_api_dl.h
 *
 * Usage in a native shared library:
 *
 *   1. Call Dart_InitializeApiDL(NativeApi.initializeApiDLData) once.
 *   2. Use any Dart_*_DL function from any thread thereafter.
 *
 * The _DL suffix distinguishes these from the embedded-API symbols
 * (which require linking the Dart binary directly).  The _DL variants
 * are function *pointers* that are resolved at runtime, so there is no
 * link-time dependency on the Dart VM binary.
 *
 * Version tokens (must match what the Dart VM exports):
 *   DART_API_DL_MAJOR_VERSION  2
 *   DART_API_DL_MINOR_VERSION  2   (Dart 3.x)
 */

#pragma once
#ifndef DART_API_DL_H
#define DART_API_DL_H

#include "dart_api_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ── Version ─────────────────────────────────────────────────────────────── */
#define DART_API_DL_MAJOR_VERSION 2
#define DART_API_DL_MINOR_VERSION 2

/* ────────────────────────────────────────────────────────────────────────────
 * Dart_InitializeApiDL
 *
 * Must be called exactly once, before any _DL function.
 * Pass the value of NativeApi.initializeApiDLData (from Dart).
 *
 * Returns 0 on success, non-zero if the major version doesn't match.
 * ──────────────────────────────────────────────────────────────────────────*/
DART_EXPORT intptr_t Dart_InitializeApiDL(void* data);

/* ────────────────────────────────────────────────────────────────────────────
 * Function-pointer table
 *
 * Each entry below is a global function pointer populated by
 * Dart_InitializeApiDL.  Declared as 'extern' here; defined in
 * dart_api_dl.c.
 * ──────────────────────────────────────────────────────────────────────────*/

/* Post a Dart_CObject to a SendPort.  Thread-safe. */
extern bool (*Dart_PostCObject_DL)(Dart_Port port_id, Dart_CObject* message);

/* Post a plain integer to a SendPort.  Thread-safe. */
extern bool (*Dart_PostInteger_DL)(Dart_Port port_id, int64_t message);

/*
 * Create a native port whose message handler runs on an internal thread pool.
 * The handler is called with each Dart_CObject posted to the port.
 * If handle_concurrently is false, calls are serialized.
 */
extern Dart_Port (*Dart_NewNativePort_DL)(const char* name,
                                          Dart_NativeMessageHandler handler,
                                          bool handle_concurrently);

/* Close a native port created by Dart_NewNativePort_DL. */
extern bool (*Dart_CloseNativePort_DL)(Dart_Port native_port_id);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* DART_API_DL_H */

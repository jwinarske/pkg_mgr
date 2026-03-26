/*
 * dart_api_dl.c  —  Dynamic Linking glue for the Dart Embedder API
 *
 * Mirrors runtime/vm/dart_api_dl.c from the official Dart SDK.
 *
 * This file MUST be compiled as C (not C++) because the Dart SDK specifies
 * a C ABI for the initialization protocol.
 *
 * How it works
 * ────────────
 * NativeApi.initializeApiDLData (Dart side) returns a pointer to a struct:
 *
 *   struct DartApi {
 *     uint32_t         major;      // must equal DART_API_DL_MAJOR_VERSION
 *     uint32_t         minor;      // informational
 *     DartApiEntry*    functions;  // NULL-terminated array
 *   };
 *
 * where each entry is:
 *
 *   struct DartApiEntry {
 *     const char* name;    // e.g. "Dart_PostCObject"   (no _DL suffix)
 *     void*       fn;      // the actual function pointer inside the VM
 *   };
 *
 * Dart_InitializeApiDL walks the table and populates the _DL global
 * function pointers declared in dart_api_dl.h.
 */

#include "dart_api_dl.h"

#include <stdio.h>  /* fprintf */
#include <string.h> /* strcmp */

/* ── Function pointer definitions ────────────────────────────────────────── */
bool (*Dart_PostCObject_DL)(Dart_Port port_id, Dart_CObject* message) = NULL;
bool (*Dart_PostInteger_DL)(Dart_Port port_id, int64_t message) = NULL;
Dart_Port (*Dart_NewNativePort_DL)(const char* name,
                                   Dart_NativeMessageHandler handler,
                                   bool handle_concurrently) = NULL;
bool (*Dart_CloseNativePort_DL)(Dart_Port native_port_id) = NULL;

/* ── Internal layout of NativeApi.initializeApiDLData ───────────────────── */
typedef struct {
  const char* name;
  void* function;
} DartApiEntry;

typedef struct {
  uint32_t major;
  uint32_t minor;
  DartApiEntry* functions;
} DartApi;

/* ── Lookup table: name → address of our function pointer ───────────────── */
typedef struct {
  const char* name;
  void** slot; /* pointer to one of the globals above */
} SlotEntry;

static SlotEntry k_slots[] = {
    {"Dart_PostCObject", (void**)&Dart_PostCObject_DL},
    {"Dart_PostInteger", (void**)&Dart_PostInteger_DL},
    {"Dart_NewNativePort", (void**)&Dart_NewNativePort_DL},
    {"Dart_CloseNativePort", (void**)&Dart_CloseNativePort_DL},
    {NULL, NULL}};

/* ── Dart_InitializeApiDL ────────────────────────────────────────────────── */
intptr_t Dart_InitializeApiDL(void* data) {
  if (data == NULL)
    return -1;

  const DartApi* api = (DartApi*)data;

  /* Major version must match exactly */
  if (api->major != DART_API_DL_MAJOR_VERSION) {
    fprintf(stderr,
            "[dart_api_dl] version mismatch: want major=%d got major=%u\n",
            DART_API_DL_MAJOR_VERSION, api->major);
    return -1;
  }

  /* Walk the VM's export table and populate our function pointers */
  for (const DartApiEntry* e = api->functions; e->name != NULL; ++e) {
    for (const SlotEntry* s = k_slots; s->name != NULL; ++s) {
      if (strcmp(e->name, s->name) == 0) {
        *s->slot = e->function;
        break;
      }
    }
  }

  /* Verify the critical ones were found */
  if (Dart_PostCObject_DL == NULL) {
    fprintf(stderr, "[dart_api_dl] Dart_PostCObject not found in VM table\n");
    return -1;
  }
  if (Dart_PostInteger_DL == NULL) {
    fprintf(stderr, "[dart_api_dl] Dart_PostInteger not found in VM table\n");
    return -1;
  }

  return 0; /* success */
}

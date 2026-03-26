// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 Joel Winarske
/*
 * package_manager.h  —  C ABI for the package_manager shared library.
 *
 * Provides Linux package management via PackageKit D-Bus, bridged to Dart
 * through dart:ffi.  The architecture follows the native_comms pattern:
 *
 * ┌─────────────────────────────────────────────────────────────────────────┐
 * │ Synchronous queries  (Dart → C++ → PackageKit D-Bus → C++ → Dart)     │
 * │   Dart calls via FFI.  C++ creates a PackageKit transaction, collects  │
 * │   results from D-Bus signals, and returns a PkgList* or PkgDetails*.   │
 * │   The caller frees the result with pkg_mgr_free_list/free_details.     │
 * │                                                                        │
 * │ Asynchronous operations  (install/remove/refresh via Dart port)        │
 * │   C++ spawns a background thread, creates a transaction, and posts     │
 * │   progress updates (int64 percentage) to the registered Dart port      │
 * │   via Dart_PostInteger_DL.  Completion is signaled by posting 100      │
 * │   (success) or a negative value (error code).                          │
 * └─────────────────────────────────────────────────────────────────────────┘
 */

#pragma once
#ifndef PACKAGE_MANAGER_H
#define PACKAGE_MANAGER_H

#include "dart_api_dl.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ── §1  Lifecycle ───────────────────────────────────────────────────────── */

/**
 * Must be called once from Dart before any other function.
 *
 * @param initialize_api_dl_data  NativeApi.initializeApiDLData
 * @return 0 on success, negative on failure
 */
DART_EXPORT intptr_t pkg_mgr_init(void* initialize_api_dl_data);

/** Tear down: close D-Bus connection, release global state. */
DART_EXPORT void pkg_mgr_shutdown(void);

/** Return library version string (pointer to static storage). */
DART_EXPORT const char* pkg_mgr_version(void);

/* ── §2  Data types ──────────────────────────────────────────────────────── */

/**
 * PackageKit info enum — describes the package's relationship to the system.
 * Values match org.freedesktop.PackageKit.Transaction PkInfoEnum.
 */
typedef enum {
  PKG_INFO_UNKNOWN = 0,
  PKG_INFO_INSTALLED = 1,
  PKG_INFO_AVAILABLE = 2,
  PKG_INFO_DOWNLOADING = 3,
  PKG_INFO_UPDATING = 4,
  PKG_INFO_INSTALLING = 5,
  PKG_INFO_REMOVING = 6,
  PKG_INFO_CLEANUP = 7,
  PKG_INFO_OBSOLETING = 8,
  PKG_INFO_COLLECTION_INSTALLED = 9,
  PKG_INFO_COLLECTION_AVAILABLE = 10,
} PkgInfoEnum;

/**
 * PackageKit filter bitmask — controls which packages are returned.
 */
typedef enum {
  PKG_FILTER_NONE = 0,
  PKG_FILTER_INSTALLED = (1u << 2),
  PKG_FILTER_NOT_INSTALLED = (1u << 3),
  PKG_FILTER_DEVELOPMENT = (1u << 4),
  PKG_FILTER_NOT_DEVELOPMENT = (1u << 5),
  PKG_FILTER_GUI = (1u << 6),
  PKG_FILTER_NOT_GUI = (1u << 7),
  PKG_FILTER_FREE = (1u << 8),
  PKG_FILTER_NOT_FREE = (1u << 9),
  PKG_FILTER_NEWEST = (1u << 16),
  PKG_FILTER_ARCH = (1u << 18),
  PKG_FILTER_NOT_ARCH = (1u << 19),
  PKG_FILTER_APPLICATION = (1u << 24),
  PKG_FILTER_NOT_APPLICATION = (1u << 25),
} PkgFilterEnum;

/**
 * Information about a single package.
 * All strings are heap-allocated; freed by pkg_mgr_free_list().
 */
typedef struct {
  char* package_id; /* "name;version;arch;repo" (PackageKit format) */
  char* name;       /* human-readable name                          */
  char* version;    /* version string                               */
  char* arch;       /* architecture (e.g. "x86_64")                 */
  char* summary;    /* one-line description                         */
  uint32_t info;    /* PkgInfoEnum value                            */
  uint32_t _pad;    /* padding to 8-byte boundary                   */
} PkgInfo;          /* 48 bytes on LP64                             */

/**
 * List of packages returned by query functions.
 * Freed by pkg_mgr_free_list().
 */
typedef struct {
  PkgInfo* items; /* array of count PkgInfo structs */
  uint32_t count; /* number of items                */
  uint32_t _pad;  /* padding                        */
} PkgList;        /* 16 bytes on LP64               */

/**
 * Detailed information about a single package.
 * All strings are heap-allocated; freed by pkg_mgr_free_details().
 */
typedef struct {
  char* package_id;  /* "name;version;arch;repo"        */
  char* description; /* full multi-line description      */
  char* url;         /* upstream URL                     */
  char* license;     /* license identifier (e.g. "GPL")  */
  uint64_t size;     /* download size in bytes           */
  uint32_t group;    /* PkGroupEnum value                */
  uint32_t _pad;     /* padding                          */
} PkgDetails;        /* 48 bytes on LP64                 */

/* ── §3  Synchronous queries ─────────────────────────────────────────────── */

/**
 * List installed packages.
 *
 * Creates a PackageKit transaction, calls GetPackages with the installed
 * filter, collects Package signals, and returns when Finished arrives.
 *
 * @return heap-allocated PkgList, or NULL on error.  Caller frees.
 */
DART_EXPORT PkgList* pkg_mgr_get_installed(void);

/**
 * Search packages by name.
 *
 * @param query  search string (substring match)
 * @param filter bitwise-OR of PkgFilterEnum values (0 = no filter)
 * @return heap-allocated PkgList, or NULL on error.  Caller frees.
 */
DART_EXPORT PkgList* pkg_mgr_search_names(const char* query, uint64_t filter);

/**
 * Get available updates.
 *
 * @return heap-allocated PkgList, or NULL on error.  Caller frees.
 */
DART_EXPORT PkgList* pkg_mgr_get_updates(void);

/**
 * Get detailed information about a package.
 *
 * @param package_id  PackageKit package ID ("name;version;arch;repo")
 * @return heap-allocated PkgDetails, or NULL on error.  Caller frees.
 */
DART_EXPORT PkgDetails* pkg_mgr_get_details(const char* package_id);

/* ── §4  Asynchronous operations (via Dart port) ─────────────────────────── */

/**
 * Register the Dart ReceivePort for progress updates.
 *
 * Async operations (install, remove, refresh_cache) post int64 values:
 *   0..100  — percentage complete
 *   -1      — error occurred
 *   -2      — operation canceled
 */
DART_EXPORT void pkg_mgr_register_port(Dart_Port port);

/**
 * Install a package.  Progress posted to registered Dart port.
 *
 * @param package_id  PackageKit package ID
 */
DART_EXPORT void pkg_mgr_install(const char* package_id);

/**
 * Remove a package.  Progress posted to registered Dart port.
 *
 * @param package_id  PackageKit package ID
 */
DART_EXPORT void pkg_mgr_remove(const char* package_id);

/**
 * Refresh the package cache.  Progress posted to registered Dart port.
 *
 * @param force  if true, force refresh even if cache is recent
 */
DART_EXPORT void pkg_mgr_refresh_cache(bool force);

/* ── §5  Memory management ───────────────────────────────────────────────── */

/** Free a PkgList and all contained PkgInfo strings. */
DART_EXPORT void pkg_mgr_free_list(PkgList* list);

/** Free a PkgDetails and its strings. */
DART_EXPORT void pkg_mgr_free_details(PkgDetails* details);

/** Free a heap-allocated string returned by the library. */
DART_EXPORT void pkg_mgr_free_string(char* str);

#ifdef __cplusplus
}
#endif

#endif /* PACKAGE_MANAGER_H */

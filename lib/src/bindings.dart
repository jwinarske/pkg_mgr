// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 Joel Winarske
//
// lib/src/bindings.dart
//
// Raw dart:ffi lookupFunction bindings — one per exported C symbol.
// Nothing here does allocation or logic; that lives in package_manager.dart.
//
// Loading strategy
// ────────────────
// The library is opened once (DynamicLibrary.open) at import time.
// We resolve the project root via Platform.packageConfig, which always
// points to .dart_tool/package_config.json and is reliable in both
// contexts:
//
//   dart run bin/main.dart   →  packageConfig = <project>/.dart_tool/...
//   dart test                →  packageConfig = <project>/.dart_tool/...
//
// Fallback: LD_LIBRARY_PATH / PKG_MGR_LIB environment variables.

import 'dart:ffi';
import 'dart:io';

import 'package:ffi/ffi.dart';

import 'ffi_types.dart';

// ── Library path resolution ───────────────────────────────────────────────

String _libPath() {
  // 1. Explicit override via environment variable (CI, custom install paths).
  final envPath = Platform.environment['PKG_MGR_LIB'];
  if (envPath != null && envPath.isNotEmpty) return envPath;

  // 2. Derive project root from Platform.packageConfig.
  //    packageConfig = <projectRoot>/.dart_tool/package_config.json
  //    → parent       = <projectRoot>/.dart_tool/
  //    → parent.parent = <projectRoot>/
  final cfg = Platform.packageConfig;
  if (cfg != null && cfg.isNotEmpty) {
    final cfgPath = cfg.startsWith('file://')
        ? Uri.parse(cfg).toFilePath()
        : cfg;
    final projectRoot = File(cfgPath).parent.parent.path;
    return _libName(projectRoot);
  }

  // 3. Fallback: script-relative (works for dart run bin/main.dart when
  //    packageConfig is not set, e.g. after a manual compile step).
  final scriptDir = File(Platform.script.toFilePath()).parent.path;
  final root = Directory(scriptDir).parent.path;
  return _libName(root);
}

String _libName(String root) {
  if (Platform.isMacOS) return '$root/lib/libpackage_manager.dylib';
  if (Platform.isWindows) return '$root/lib/package_manager.dll';
  return '$root/lib/libpackage_manager.so';
}

final _lib = DynamicLibrary.open(_libPath());

// ══════════════════════════════════════════════════════════════════════════
// §1  Lifecycle
// ══════════════════════════════════════════════════════════════════════════

/// intptr_t pkg_mgr_init(void* initialize_api_dl_data)
final pkgMgrInit = _lib.lookupFunction<
    IntPtr Function(Pointer<Void>),
    int    Function(Pointer<Void>)>('pkg_mgr_init');

/// void pkg_mgr_shutdown(void)
final pkgMgrShutdown = _lib.lookupFunction<
    Void Function(),
    void Function()>('pkg_mgr_shutdown');

/// const char* pkg_mgr_version(void)
final pkgMgrVersion = _lib.lookupFunction<
    Pointer<Utf8> Function(),
    Pointer<Utf8> Function()>('pkg_mgr_version');

// ══════════════════════════════════════════════════════════════════════════
// §3  Synchronous queries
// ══════════════════════════════════════════════════════════════════════════

/// PkgList* pkg_mgr_get_installed(void)
final pkgMgrGetInstalled = _lib.lookupFunction<
    Pointer<PkgList> Function(),
    Pointer<PkgList> Function()>('pkg_mgr_get_installed');

/// PkgList* pkg_mgr_search_names(const char* query, uint64_t filter)
final pkgMgrSearchNames = _lib.lookupFunction<
    Pointer<PkgList> Function(Pointer<Utf8>, Uint64),
    Pointer<PkgList> Function(Pointer<Utf8>, int)>('pkg_mgr_search_names');

/// PkgList* pkg_mgr_get_updates(void)
final pkgMgrGetUpdates = _lib.lookupFunction<
    Pointer<PkgList> Function(),
    Pointer<PkgList> Function()>('pkg_mgr_get_updates');

/// PkgDetails* pkg_mgr_get_details(const char* package_id)
final pkgMgrGetDetails = _lib.lookupFunction<
    Pointer<PkgDetails> Function(Pointer<Utf8>),
    Pointer<PkgDetails> Function(Pointer<Utf8>)>('pkg_mgr_get_details');

// ══════════════════════════════════════════════════════════════════════════
// §4  Asynchronous operations
// ══════════════════════════════════════════════════════════════════════════

/// void pkg_mgr_register_port(Dart_Port port)
final pkgMgrRegisterPort = _lib.lookupFunction<
    Void Function(Int64),
    void Function(int)>('pkg_mgr_register_port');

/// void pkg_mgr_install(const char* package_id)
final pkgMgrInstall = _lib.lookupFunction<
    Void Function(Pointer<Utf8>),
    void Function(Pointer<Utf8>)>('pkg_mgr_install');

/// void pkg_mgr_remove(const char* package_id)
final pkgMgrRemove = _lib.lookupFunction<
    Void Function(Pointer<Utf8>),
    void Function(Pointer<Utf8>)>('pkg_mgr_remove');

/// void pkg_mgr_refresh_cache(bool force)
final pkgMgrRefreshCache = _lib.lookupFunction<
    Void Function(Bool),
    void Function(bool)>('pkg_mgr_refresh_cache');

// ══════════════════════════════════════════════════════════════════════════
// §5  Memory management
// ══════════════════════════════════════════════════════════════════════════

/// void pkg_mgr_free_list(PkgList* list)
final pkgMgrFreeList = _lib.lookupFunction<
    Void Function(Pointer<PkgList>),
    void Function(Pointer<PkgList>)>('pkg_mgr_free_list');

/// void pkg_mgr_free_details(PkgDetails* details)
final pkgMgrFreeDetails = _lib.lookupFunction<
    Void Function(Pointer<PkgDetails>),
    void Function(Pointer<PkgDetails>)>('pkg_mgr_free_details');

/// void pkg_mgr_free_string(char* str)
final pkgMgrFreeString = _lib.lookupFunction<
    Void Function(Pointer<Utf8>),
    void Function(Pointer<Utf8>)>('pkg_mgr_free_string');

// Raw function pointer for NativeFinalizer — frees PkgList allocations.
final pkgMgrFreeListPtr = _lib
    .lookup<NativeFunction<Void Function(Pointer<Void>)>>('pkg_mgr_free_list');

// Raw function pointer for NativeFinalizer — frees PkgDetails allocations.
final pkgMgrFreeDetailsPtr = _lib.lookup<
    NativeFunction<Void Function(Pointer<Void>)>>('pkg_mgr_free_details');

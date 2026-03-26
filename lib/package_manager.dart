// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 Joel Winarske
//
// lib/package_manager.dart
//
// Public API for the package_manager package.
//
// ╔═══════════════════════════════════════════════════════════════════════╗
// ║  Architecture                                                        ║
// ╠═══════════════════════════════════════════════════════════════════════╣
// ║                                                                       ║
// ║  Synchronous queries  (Dart → C++ → PackageKit D-Bus → C++ → Dart)   ║
// ║    Dart calls via FFI.  C++ creates a PackageKit transaction,         ║
// ║    collects results from D-Bus signals, and returns a PkgList* or     ║
// ║    PkgDetails*.  Dart reads the structs via FFI, copies to Dart       ║
// ║    objects, and frees the C allocation.                               ║
// ║                                                                       ║
// ║  Asynchronous operations  (install/remove/refresh via Dart port)      ║
// ║    C++ spawns a background thread, posts int64 progress updates       ║
// ║    (0–100) to a Dart ReceivePort via Dart_PostInteger_DL.             ║
// ║    Completion = 100, error = negative value.                          ║
// ╚═══════════════════════════════════════════════════════════════════════╝

library package_manager;

import 'dart:ffi';
import 'dart:isolate';
import 'package:ffi/ffi.dart';

import 'src/bindings.dart' as _b;
import 'src/ffi_types.dart';

export 'src/ffi_types.dart';

// ══════════════════════════════════════════════════════════════════════════
// PackageInfo — Dart-side representation of a package
// ══════════════════════════════════════════════════════════════════════════

class PackageInfo {
  final String packageId;
  final String name;
  final String version;
  final String arch;
  final String summary;
  final int info;

  const PackageInfo({
    required this.packageId,
    required this.name,
    required this.version,
    required this.arch,
    required this.summary,
    required this.info,
  });

  @override
  String toString() => '$name $version ($arch) — $summary';
}

// ══════════════════════════════════════════════════════════════════════════
// PackageDetails — Dart-side representation of package details
// ══════════════════════════════════════════════════════════════════════════

class PackageDetails {
  final String packageId;
  final String description;
  final String url;
  final String license;
  final int size;
  final int group;

  const PackageDetails({
    required this.packageId,
    required this.description,
    required this.url,
    required this.license,
    required this.size,
    required this.group,
  });

  @override
  String toString() => '$packageId ($license, ${size ~/ 1024} KiB)';
}

// ══════════════════════════════════════════════════════════════════════════
// PackageManager — main public facade
// ══════════════════════════════════════════════════════════════════════════

/// Static facade for Linux package management via PackageKit D-Bus.
///
/// Usage:
/// ```dart
/// PackageManager.initialize();
/// final installed = PackageManager.getInstalled();
/// for (final pkg in installed) {
///   print('${pkg.name} ${pkg.version}');
/// }
/// PackageManager.shutdown();
/// ```
abstract final class PackageManager {
  // ── Lifecycle ───────────────────────────────────────────────────────────

  /// Initialize the Dart API DL and connect to PackageKit.
  /// Must be the very first call.
  static void initialize() {
    final rc = _b.pkgMgrInit(NativeApi.initializeApiDLData);
    if (rc != 0) {
      throw StateError(
        'pkg_mgr_init failed (code $rc). '
        'Ensure DART_API_DL_MAJOR_VERSION matches your Dart SDK.',
      );
    }
  }

  /// Shut down the PackageKit connection and release resources.
  static void shutdown() => _b.pkgMgrShutdown();

  /// Library version string.
  static String get version =>
      _b.pkgMgrVersion().toDartString();

  // ── Synchronous queries ─────────────────────────────────────────────────

  /// List all installed packages.
  static List<PackageInfo> getInstalled() {
    final ptr = _b.pkgMgrGetInstalled();
    if (ptr == nullptr) return [];
    try {
      return _readPkgList(ptr);
    } finally {
      _b.pkgMgrFreeList(ptr);
    }
  }

  /// Search packages by name.
  ///
  /// [filter] is a bitwise-OR of PkgFilterEnum values (0 = no filter).
  static List<PackageInfo> searchNames(String query, {int filter = 0}) {
    final queryUtf8 = query.toNativeUtf8();
    try {
      final ptr = _b.pkgMgrSearchNames(queryUtf8, filter);
      if (ptr == nullptr) return [];
      try {
        return _readPkgList(ptr);
      } finally {
        _b.pkgMgrFreeList(ptr);
      }
    } finally {
      malloc.free(queryUtf8);
    }
  }

  /// Get available package updates.
  static List<PackageInfo> getUpdates() {
    final ptr = _b.pkgMgrGetUpdates();
    if (ptr == nullptr) return [];
    try {
      return _readPkgList(ptr);
    } finally {
      _b.pkgMgrFreeList(ptr);
    }
  }

  /// Get detailed information about a specific package.
  static PackageDetails? getDetails(String packageId) {
    final idUtf8 = packageId.toNativeUtf8();
    try {
      final ptr = _b.pkgMgrGetDetails(idUtf8);
      if (ptr == nullptr) return null;
      try {
        return _readPkgDetails(ptr);
      } finally {
        _b.pkgMgrFreeDetails(ptr);
      }
    } finally {
      malloc.free(idUtf8);
    }
  }

  // ── Asynchronous operations ─────────────────────────────────────────────
  //
  // Install/remove/refresh are long-running.  Open a channel to receive
  // int64 progress updates (0–100) from the C++ background thread.
  // Completion = 100, error = negative value.

  /// Open a [ReceivePort] and tell C++ its port ID.
  ///
  /// Returns (port, stream).  The stream emits int values:
  ///   0–100   progress percentage
  ///   -1      error
  ///   -2      canceled
  ///   100     completed successfully
  ///
  /// Close [port] when done: `port.close()`.
  static (ReceivePort port, Stream<int> stream) openChannel() {
    final port = ReceivePort('pkg_mgr.progress');
    _b.pkgMgrRegisterPort(port.sendPort.nativePort);
    final stream = port.asBroadcastStream().cast<int>();
    return (port, stream);
  }

  /// Install a package.  Progress posted to registered channel.
  static void install(String packageId) {
    final idUtf8 = packageId.toNativeUtf8();
    try {
      _b.pkgMgrInstall(idUtf8);
    } finally {
      malloc.free(idUtf8);
    }
  }

  /// Remove a package.  Progress posted to registered channel.
  static void remove(String packageId) {
    final idUtf8 = packageId.toNativeUtf8();
    try {
      _b.pkgMgrRemove(idUtf8);
    } finally {
      malloc.free(idUtf8);
    }
  }

  /// Refresh the package cache.  Progress posted to registered channel.
  static void refreshCache({bool force = false}) =>
      _b.pkgMgrRefreshCache(force);

  // ── Internal helpers ────────────────────────────────────────────────────

  static String _ptrToString(Pointer<Utf8> ptr) =>
      ptr == nullptr ? '' : ptr.toDartString();

  static List<PackageInfo> _readPkgList(Pointer<PkgList> ptr) {
    final list = ptr.ref;
    if (list.count == 0 || list.items == nullptr) return [];

    return List.generate(list.count, (i) {
      final item = list.items[i];
      return PackageInfo(
        packageId: _ptrToString(item.packageId),
        name: _ptrToString(item.name),
        version: _ptrToString(item.version),
        arch: _ptrToString(item.arch),
        summary: _ptrToString(item.summary),
        info: item.info,
      );
    });
  }

  static PackageDetails _readPkgDetails(Pointer<PkgDetails> ptr) {
    final d = ptr.ref;
    return PackageDetails(
      packageId: _ptrToString(d.packageId),
      description: _ptrToString(d.description),
      url: _ptrToString(d.url),
      license: _ptrToString(d.license),
      size: d.size,
      group: d.group,
    );
  }
}

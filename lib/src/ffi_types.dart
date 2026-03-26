// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 Joel Winarske
//
// lib/src/ffi_types.dart
//
// Mirrors every C type from package_manager.h.
// Layout MUST match exactly — verified by sizeOf<T> checks at startup.

import 'dart:ffi';
import 'package:ffi/ffi.dart';

// ═══════════════════════════════════════════════════════════════════════════
// §1  PkgInfo  (48 bytes on LP64, 8-byte aligned)
//     Information about a single package.
// ═══════════════════════════════════════════════════════════════════════════

/// Mirrors:
/// ```c
/// typedef struct {
///     char*    package_id;  // 8 bytes
///     char*    name;        // 8 bytes
///     char*    version;     // 8 bytes
///     char*    arch;        // 8 bytes
///     char*    summary;     // 8 bytes
///     uint32_t info;        // 4 bytes
///     uint32_t _pad;        // 4 bytes
/// } PkgInfo;                // = 48 bytes
/// ```
final class PkgInfo extends Struct {
  external Pointer<Utf8> packageId;
  external Pointer<Utf8> name;
  external Pointer<Utf8> version;
  external Pointer<Utf8> arch;
  external Pointer<Utf8> summary;

  @Uint32()
  external int info;

  @Uint32()
  external int pad;
}

// ═══════════════════════════════════════════════════════════════════════════
// §2  PkgList  (16 bytes on LP64)
//     Array of PkgInfo returned by query functions.
// ═══════════════════════════════════════════════════════════════════════════

/// Mirrors:
/// ```c
/// typedef struct {
///     PkgInfo* items;   // 8 bytes
///     uint32_t count;   // 4 bytes
///     uint32_t _pad;    // 4 bytes
/// } PkgList;            // = 16 bytes
/// ```
final class PkgList extends Struct {
  external Pointer<PkgInfo> items;

  @Uint32()
  external int count;

  @Uint32()
  external int pad;
}

// ═══════════════════════════════════════════════════════════════════════════
// §3  PkgDetails  (48 bytes on LP64)
//     Detailed information about a single package.
// ═══════════════════════════════════════════════════════════════════════════

/// Mirrors:
/// ```c
/// typedef struct {
///     char*    package_id;   // 8 bytes
///     char*    description;  // 8 bytes
///     char*    url;          // 8 bytes
///     char*    license;      // 8 bytes
///     uint64_t size;         // 8 bytes
///     uint32_t group;        // 4 bytes
///     uint32_t _pad;         // 4 bytes
/// } PkgDetails;              // = 48 bytes
/// ```
final class PkgDetails extends Struct {
  external Pointer<Utf8> packageId;
  external Pointer<Utf8> description;
  external Pointer<Utf8> url;
  external Pointer<Utf8> license;

  @Uint64()
  external int size;

  @Uint32()
  external int group;

  @Uint32()
  external int pad;
}

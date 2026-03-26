// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 Joel Winarske
//
// test/helpers.dart
//
// Shared test utilities for package_manager tests.

import 'dart:ffi';

import 'package:package_manager/package_manager.dart';

/// One-time initialization guard.
///
/// Dart_InitializeApiDL is idempotent, but the PackageKit connection
/// only needs to be established once per test run.
bool _initialized = false;

void setUpPackageManager() {
  if (_initialized) return;
  PackageManager.initialize();
  _initialized = true;
}

void tearDownPackageManager() {
  if (!_initialized) return;
  PackageManager.shutdown();
  _initialized = false;
}

/// Check if PackageKit D-Bus service is reachable.
///
/// Returns true if we can list at least one installed package.
/// Tests that require a live PackageKit should call this inside the test body
/// (after setUpAll has run), not in skip conditions evaluated at
/// registration time.
bool isPackageKitAvailable() {
  if (!_initialized) return false;
  try {
    final installed = PackageManager.getInstalled();
    return installed.isNotEmpty;
  } catch (_) {
    return false;
  }
}

/// Verify struct sizes match the C layout.
void verifyStructLayouts() {
  assert(sizeOf<PkgInfo>() == 48, 'PkgInfo should be 48 bytes');
  assert(sizeOf<PkgList>() == 16, 'PkgList should be 16 bytes');
  assert(sizeOf<PkgDetails>() == 48, 'PkgDetails should be 48 bytes');
}

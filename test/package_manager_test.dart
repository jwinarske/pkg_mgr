// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 Joel Winarske
//
// test/package_manager_test.dart

import 'dart:ffi';

import 'package:package_manager/package_manager.dart';
import 'package:test/test.dart';

import 'helpers.dart';

void main() {
  // ── Struct layout tests (no native library needed) ──────────────────────

  group('Struct layouts', () {
    test('PkgInfo is 48 bytes', () {
      expect(sizeOf<PkgInfo>(), equals(48));
    });

    test('PkgList is 16 bytes', () {
      expect(sizeOf<PkgList>(), equals(16));
    });

    test('PkgDetails is 48 bytes', () {
      expect(sizeOf<PkgDetails>(), equals(48));
    });
  });

  // ── Library lifecycle tests ─────────────────────────────────────────────

  group('Lifecycle', () {
    setUpAll(setUpPackageManager);
    tearDownAll(tearDownPackageManager);

    test('version returns non-empty string', () {
      expect(PackageManager.version, isNotEmpty);
      expect(PackageManager.version, contains('package_manager'));
    });

    test('version contains C++23 marker', () {
      expect(PackageManager.version, contains('C++23'));
    });
  });

  // ── Query tests (require live PackageKit) ───────────────────────────────

  group('Synchronous queries', () {
    setUpAll(setUpPackageManager);
    tearDownAll(tearDownPackageManager);

    test('getInstalled returns a list', () {
      final result = PackageManager.getInstalled();
      // May be empty if PackageKit is not running, but should not throw.
      expect(result, isA<List<PackageInfo>>());
    });

    test('searchNames returns a list', () {
      final result = PackageManager.searchNames('bash');
      expect(result, isA<List<PackageInfo>>());
    });

    test('getUpdates returns a list', () {
      final result = PackageManager.getUpdates();
      expect(result, isA<List<PackageInfo>>());
    });

    test('getDetails returns null for invalid package', () {
      final result = PackageManager.getDetails(
          'nonexistent;0.0.0;x86_64;unknown');
      // Should return null, not throw.
      expect(result, isNull);
    });

    test('installed packages have valid fields', () {
      if (!isPackageKitAvailable()) {
        // Skip if PackageKit is not running.
        return;
      }

      final installed = PackageManager.getInstalled();
      final first = installed.first;
      expect(first.name, isNotEmpty);
      expect(first.packageId, isNotEmpty);
      expect(first.packageId, contains(';'));
    });

    test('getDetails returns valid details for installed package', () {
      if (!isPackageKitAvailable()) return;

      final installed = PackageManager.getInstalled();
      final details = PackageManager.getDetails(installed.first.packageId);
      expect(details, isNotNull);
      expect(details!.packageId, isNotEmpty);
    });
  });

  // ── PackageInfo model tests ─────────────────────────────────────────────

  group('PackageInfo', () {
    test('toString includes name and version', () {
      const info = PackageInfo(
        packageId: 'test;1.0;x86_64;repo',
        name: 'test',
        version: '1.0',
        arch: 'x86_64',
        summary: 'A test package',
        info: 1,
      );
      expect(info.toString(), contains('test'));
      expect(info.toString(), contains('1.0'));
    });
  });

  group('PackageDetails', () {
    test('toString includes package ID', () {
      const details = PackageDetails(
        packageId: 'test;1.0;x86_64;repo',
        description: 'A test package',
        url: 'https://example.com',
        license: 'MIT',
        size: 1024,
        group: 0,
      );
      expect(details.toString(), contains('test'));
      expect(details.toString(), contains('MIT'));
    });
  });
}

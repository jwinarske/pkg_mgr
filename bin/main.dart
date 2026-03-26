// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 Joel Winarske
//
// bin/main.dart — example usage of the package_manager library.
//
// Demonstrates:
//   1. Library initialization (Dart API DL + PackageKit D-Bus)
//   2. Synchronous queries: list installed, search, get details, get updates
//   3. Asynchronous progress channel for install/remove/refresh
//   4. Clean shutdown

import 'dart:async';
import 'dart:io';

import 'package:package_manager/package_manager.dart';

// ── ANSI color helpers ──────────────────────────────────────────────────
const _cyan = '\x1b[36m';
const _green = '\x1b[32m';
const _yellow = '\x1b[33m';
const _red = '\x1b[31m';
const _bold = '\x1b[1m';
const _reset = '\x1b[0m';

void _banner(String msg) => print('\n$_cyan$_bold▸ $msg$_reset');
void _ok(String msg) => print('$_green  ✓  $msg$_reset');
void _warn(String msg) => print('$_yellow  ⚠  $msg$_reset');
void _fail(String msg) => print('$_red  ✗  $msg$_reset');

void main() async {
  // ── Initialize ──────────────────────────────────────────────────────────
  _banner('Initializing package_manager');

  try {
    PackageManager.initialize();
  } catch (e) {
    _fail('Initialization failed: $e');
    exit(1);
  }

  _ok('Version: ${PackageManager.version}');

  // ── List installed packages ─────────────────────────────────────────────
  _banner('Listing installed packages (first 20)');

  final installed = PackageManager.getInstalled();
  if (installed.isEmpty) {
    _warn('No installed packages returned (PackageKit may not be running)');
  } else {
    _ok('Found ${installed.length} installed packages');
    for (final pkg in installed.take(20)) {
      print('    ${pkg.name} ${pkg.version} (${pkg.arch})');
      print('      ${pkg.summary}');
    }
    if (installed.length > 20) {
      print('    ... and ${installed.length - 20} more');
    }
  }

  // ── Search by name ──────────────────────────────────────────────────────
  _banner('Searching for "firefox"');

  final results = PackageManager.searchNames('firefox');
  if (results.isEmpty) {
    _warn('No results for "firefox"');
  } else {
    _ok('Found ${results.length} matching packages');
    for (final pkg in results.take(5)) {
      print('    ${pkg.name} ${pkg.version} — ${pkg.summary}');
    }
  }

  // ── Get package details ─────────────────────────────────────────────────
  if (installed.isNotEmpty) {
    final first = installed.first;
    _banner('Getting details for: ${first.name}');

    final details = PackageManager.getDetails(first.packageId);
    if (details != null) {
      _ok('Package: ${details.packageId}');
      print('    License    : ${details.license}');
      print('    Size       : ${details.size ~/ 1024} KiB');
      print('    URL        : ${details.url}');
      final desc = details.description.length > 120
          ? '${details.description.substring(0, 120)}...'
          : details.description;
      print('    Description: $desc');
    } else {
      _warn('No details returned');
    }
  }

  // ── Get updates ─────────────────────────────────────────────────────────
  _banner('Checking for updates');

  final updates = PackageManager.getUpdates();
  if (updates.isEmpty) {
    _ok('System is up to date');
  } else {
    _ok('${updates.length} update(s) available');
    for (final pkg in updates.take(10)) {
      print('    ${pkg.name} → ${pkg.version}');
    }
  }

  // ── Async channel demo (refresh cache) ──────────────────────────────────
  _banner('Refreshing package cache (async)');

  final (port, stream) = PackageManager.openChannel();

  final completer = Completer<void>();
  final subscription = stream.listen((progress) {
    if (progress >= 0 && progress <= 100) {
      stdout.write('\r    Progress: $progress%');
      if (progress == 100) {
        print('');
        _ok('Cache refresh complete');
        completer.complete();
      }
    } else {
      print('');
      _warn('Cache refresh returned status: $progress');
      if (!completer.isCompleted) completer.complete();
    }
  });

  PackageManager.refreshCache(force: false);

  // Wait for completion or timeout
  await completer.future.timeout(
    const Duration(seconds: 30),
    onTimeout: () {
      _warn('Cache refresh timed out');
    },
  );

  await subscription.cancel();
  port.close();

  // ── Shutdown ────────────────────────────────────────────────────────────
  _banner('Shutting down');
  PackageManager.shutdown();
  _ok('Done');
}

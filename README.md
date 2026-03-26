# package_manager

A Dart package that provides Linux package management via PackageKit D-Bus, using a C++23 native shared library with FFI bindings.

## Features

**Synchronous queries:**
- List installed packages
- Search packages by name with filters
- Get available system updates
- Retrieve detailed package info (license, size, URL, description)

**Asynchronous operations with progress updates:**
- Install packages
- Remove packages
- Refresh package cache

## Architecture

```
Dart (FFI) ──► C ABI (libpackage_manager.so) ──► PackageKit D-Bus
```

- C++23 shared library with a flat C ABI
- Dart FFI bindings for programmatic access
- sdbus-c++ for D-Bus communication
- Thread-safe, exception-free C++ using `std::expected<T,E>`
- Async progress posted to Dart `ReceivePort`

## Prerequisites

- GCC 13+ (C++23 support)
- CMake 3.14+
- Dart SDK 3.3+
- libsystemd-dev
- PackageKit daemon

## Quick Start

```bash
./build.sh
```

This checks prerequisites, builds the sdbus-c++ submodule, compiles the shared library, fetches Dart dependencies, and runs the example.

## Manual Build

```bash
# Build shared library
make

# Optional: use system-installed sdbus-c++
make USE_SYSTEM_SDBUS=1

# Optional: use official Dart SDK headers
make DART_SDK=/usr/lib/dart

# Verify exported symbols
make verify

# Run tests
dart test

# Run example
export LD_LIBRARY_PATH="./third_party/sdbus-cpp/build/src:$LD_LIBRARY_PATH"
dart run bin/main.dart
```

## Usage

```dart
import 'package:package_manager/package_manager.dart';

// Initialize
PackageManager.initialize();

// Query installed packages
final installed = PackageManager.getInstalled();
for (final pkg in installed) {
  print('${pkg.name} ${pkg.version} — ${pkg.summary}');
}

// Search
final results = PackageManager.searchNames('firefox');

// Get updates
final updates = PackageManager.getUpdates();

// Get details
final details = PackageManager.getDetails(results.first.packageId);
print('License: ${details?.license}, Size: ${details?.size}');

// Async install with progress
final (port, stream) = PackageManager.openChannel();
stream.listen((progress) => print('Progress: $progress%'));
PackageManager.install(results.first.packageId);

// Clean up
PackageManager.shutdown();
```

## Environment Variables

| Variable | Description |
|----------|-------------|
| `PKG_MGR_LIB` | Override shared library path |
| `LD_LIBRARY_PATH` | Include sdbus-c++ library path when using submodule build |
| `DART_SDK` | Path to official Dart SDK (optional) |
| `USE_SYSTEM_SDBUS` | Use system sdbus-c++ instead of submodule |

## PolicyKit

To allow unprivileged cache refresh, install the provided rules file:

```bash
sudo cp data/org.freedesktop.packagekit.rules /usr/share/polkit-1/rules.d/
```

## License

Apache 2.0 — see [LICENSE](LICENSE) for details.

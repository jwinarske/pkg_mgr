#!/usr/bin/env bash
# build.sh — build the C++23 shared library and run the Dart examples.
#
# Prerequisites (Linux x86-64):
#   GCC 13+           (ships with Ubuntu 24.04)
#   cmake 3.14+       (for building sdbus-c++ from submodule)
#   libsystemd-dev    (sd-bus backend)
#   Dart SDK 3.3+
#
# sdbus-c++ is built automatically from the git submodule in third_party/.
# To use a system-installed sdbus-c++ instead:
#   USE_SYSTEM_SDBUS=1 ./build.sh
#
# Optional — if you have the real Dart SDK set DART_SDK:
#   export DART_SDK=/usr/lib/dart
#   ./build.sh
#
# Without DART_SDK the project uses its own bundled dart_api_types.h,
# which reproduces the stable C ABI types from the official header.

set -euo pipefail
SCRIPT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT"

# ── Colors ──────────────────────────────────────────────────────────────
RED='\033[0;31m'; GRN='\033[0;32m'; YEL='\033[0;33m'
CYN='\033[0;36m'; RST='\033[0m'; BOLD='\033[1m'

banner() { echo -e "\n${CYN}${BOLD}▸ $*${RST}"; }
ok()     { echo -e "${GRN}  ✓  $*${RST}"; }
err()    { echo -e "${RED}  ✗  $*${RST}"; exit 1; }

# ── Compiler check ───────────────────────────────────────────────────────
banner "Checking prerequisites"
GXX=$(command -v g++ 2>/dev/null) || err "g++ not found.  Install with: apt install g++"
GCC=$(command -v gcc 2>/dev/null) || err "gcc not found."
DART=$(command -v dart 2>/dev/null) || err "dart not found.  Install from https://dart.dev/get-dart"

GXX_VER=$("$GXX" --version | head -1)
DART_VER=$("$DART" --version 2>&1)

ok "C compiler  : $("$GCC" --version | head -1)"
ok "C++ compiler: $GXX_VER"
ok "Dart SDK    : $DART_VER"

# Check GCC version >= 13 for C++23 features (expected, byteswap, enumerate)
GXX_MAJOR=$("$GXX" -dumpversion | cut -d. -f1)
if [[ $GXX_MAJOR -lt 13 ]]; then
    echo -e "${YEL}  ⚠  GCC $GXX_MAJOR detected.  GCC 13+ recommended for full C++23.${RST}"
fi

# ── Submodule initialization ─────────────────────────────────────────────
banner "Initializing git submodules"
if [ ! -f third_party/sdbus-cpp/CMakeLists.txt ]; then
    git submodule update --init --recursive
    ok "Submodules initialized"
else
    ok "Submodules already present"
fi

# ── sdbus-c++ check ──────────────────────────────────────────────────────
if [[ -n "${USE_SYSTEM_SDBUS:-}" ]]; then
    if ! pkg-config --exists sdbus-c++ 2>/dev/null; then
        err "sdbus-c++ not found.  Install with: apt install libsdbus-c++-dev"
    fi
    ok "sdbus-c++   : $(pkg-config --modversion sdbus-c++) (system)"
else
    CMAKE=$(command -v cmake 2>/dev/null) || err "cmake not found.  Install with: apt install cmake"
    ok "cmake       : $("$CMAKE" --version | head -1)"
    ok "sdbus-c++   : submodule (third_party/sdbus-cpp)"
fi

# ── Build C++ shared library ─────────────────────────────────────────────
banner "Building C++23 shared library"

MAKE_ARGS=""
[[ -n "${DART_SDK:-}" ]] && MAKE_ARGS="DART_SDK=$DART_SDK"
[[ -n "${USE_SYSTEM_SDBUS:-}" ]] && MAKE_ARGS="$MAKE_ARGS USE_SYSTEM_SDBUS=1"

make $MAKE_ARGS
# shellcheck disable=SC2012
ok "libpackage_manager.so ready: $(ls -lh lib/libpackage_manager.so | awk '{print $5}')"

# ── Dart dependencies ────────────────────────────────────────────────────
banner "Fetching Dart dependencies"
"$DART" pub get
ok "pub get complete"

# ── Run ──────────────────────────────────────────────────────────────────
banner "Running examples"
echo ""

# Add locally-built sdbus-c++ to library path when using submodule
if [[ -z "${USE_SYSTEM_SDBUS:-}" ]]; then
    export LD_LIBRARY_PATH="${SCRIPT}/third_party/sdbus-cpp/build/src${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
fi

exec "$DART" run bin/main.dart

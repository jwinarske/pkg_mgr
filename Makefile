# Makefile — package_manager
#
# Builds the shared library that bridges PackageKit D-Bus to Dart via
# dart:ffi and sdbus-c++.
#
# Prerequisites:
#   gcc/g++ 13+      (C++23: std::expected, views::enumerate, [[assume]])
#   sdbus-c++ 2.x    (built from third_party/sdbus-cpp submodule, or system pkg-config)
#   Dart SDK 3.3+    (for dart bin/main.dart)
#
# If you have the real Dart SDK, set DART_SDK:
#   make DART_SDK=/usr/lib/dart
# This replaces our bundled dart_api_types.h with the official dart_api.h.
#
# By default, sdbus-c++ is built from the git submodule in third_party/sdbus-cpp.
# To use the system-installed sdbus-c++ instead:
#   make USE_SYSTEM_SDBUS=1

DART_SDK ?=
USE_SYSTEM_SDBUS ?=

PKG_CONFIG := pkg-config

CC       := gcc
CXX      := g++
CFLAGS   := -O2 -Wall -fPIC
CXXFLAGS := -std=c++23 -O2 -Wall -Wextra -fPIC -fvisibility=hidden
LDFLAGS  := -shared -pthread

# sdbus-c++ — prefer local submodule build, fall back to system pkg-config
SDBUS_BUILD_DIR := third_party/sdbus-cpp/build

ifneq ($(USE_SYSTEM_SDBUS),)
  # System sdbus-c++ via pkg-config
  SDBUS_CFLAGS := $(shell $(PKG_CONFIG) --cflags sdbus-c++ 2>/dev/null)
  SDBUS_LIBS   := $(shell $(PKG_CONFIG) --libs sdbus-c++ 2>/dev/null)
else
  # Local submodule build
  SDBUS_CFLAGS := -Ithird_party/sdbus-cpp/include
  SDBUS_LIBS   := -L$(SDBUS_BUILD_DIR) -lsdbus-c++ -lsystemd
endif

INC      := -Iinclude $(SDBUS_CFLAGS)
ifneq ($(DART_SDK),)
  INC += -I$(DART_SDK)/include
  CFLAGS   += -DUSE_OFFICIAL_DART_SDK
  CXXFLAGS += -DUSE_OFFICIAL_DART_SDK
endif

OUT_DIR  := lib
TARGET   := $(OUT_DIR)/libpackage_manager.so

.PHONY: all clean info verify sdbus-cpp

all: info sdbus-cpp $(TARGET)

# Build sdbus-c++ from submodule (skipped when USE_SYSTEM_SDBUS=1)
sdbus-cpp:
ifeq ($(USE_SYSTEM_SDBUS),)
	@if [ ! -f $(SDBUS_BUILD_DIR)/src/libsdbus-c++.so ] && \
	    [ ! -f $(SDBUS_BUILD_DIR)/src/libsdbus-c++.a ]; then \
		echo "  Building sdbus-c++ from submodule..."; \
		cmake -S third_party/sdbus-cpp -B $(SDBUS_BUILD_DIR) \
			-DCMAKE_BUILD_TYPE=Release \
			-DBUILD_SHARED_LIBS=ON \
			-DSDBUSCPP_INSTALL=OFF \
			-DSDBUSCPP_BUILD_TESTS=OFF \
			-DSDBUSCPP_BUILD_DOCS=OFF \
			-DSDBUSCPP_BUILD_EXAMPLES=OFF \
			-DSDBUSCPP_BUILD_CODEGEN=OFF; \
		cmake --build $(SDBUS_BUILD_DIR) -j$$(nproc); \
	fi
endif

info:
	@echo "══════════════════════════════════════════════════"
	@echo "  package_manager — PackageKit D-Bus ↔ Dart FFI"
	@echo "══════════════════════════════════════════════════"
	@echo "  CC  : $$($(CC)  --version | head -1)"
	@echo "  CXX : $$($(CXX) --version | head -1)"
	@echo "  DART_SDK : $(if $(DART_SDK),$(DART_SDK),(using bundled headers))"
ifneq ($(USE_SYSTEM_SDBUS),)
	@echo "  sdbus-c++: $(shell $(PKG_CONFIG) --modversion sdbus-c++ 2>/dev/null || echo NOT FOUND) (system)"
else
	@echo "  sdbus-c++: submodule (third_party/sdbus-cpp)"
endif
	@echo ""

$(OUT_DIR):
	mkdir -p $@

# dart_api_dl.c MUST be compiled as C (not C++) — it uses C struct initializers
# and the Dart SDK specifies a C ABI for the init protocol.
$(OUT_DIR)/dart_api_dl.o: src/dart_api_dl.c | $(OUT_DIR)
	$(CC) $(CFLAGS) $(INC) -c $< -o $@
	@echo "  CC  $<"

$(OUT_DIR)/packagekit_client.o: src/packagekit_client.cpp include/packagekit_client.h | $(OUT_DIR)
	$(CXX) $(CXXFLAGS) $(INC) -c $< -o $@
	@echo "  CXX $<"

$(OUT_DIR)/package_manager.o: src/package_manager.cpp include/package_manager.h include/dart_api_dl.h include/packagekit_client.h | $(OUT_DIR)
	$(CXX) $(CXXFLAGS) $(INC) -c $< -o $@
	@echo "  CXX $<"

$(TARGET): $(OUT_DIR)/dart_api_dl.o $(OUT_DIR)/packagekit_client.o $(OUT_DIR)/package_manager.o
	$(CXX) $(LDFLAGS) -o $@ $^ $(SDBUS_LIBS)
	@echo ""
	@echo "  Linked: $@"
	@nm --dynamic $@ | grep -E "^[0-9a-f]+ T pkg_mgr_" | sed 's/^/    /'
	@echo ""
	@ls -lh $@

clean:
	rm -f $(OUT_DIR)/*.o $(OUT_DIR)/*.so
	rm -rf $(SDBUS_BUILD_DIR)

# Quick symbol + size verification
verify: $(TARGET)
	@echo ""
	@echo "=== Exported symbols ==="
	@nm --dynamic --defined-only $< | grep " T " | sort | sed 's/^/  /'
	@echo ""
	@echo "=== Library size ==="
	@ls -lh $<
	@echo ""
	@echo "=== ELF sections ==="
	@size $< 2>/dev/null || true

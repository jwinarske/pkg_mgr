// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 Joel Winarske
/*
 * package_manager.cpp — C ABI bridge for the package_manager shared library.
 *
 * Wraps PackageKitClient (C++23 / sdbus-c++) as flat C functions exported
 * with DART_EXPORT, suitable for dart:ffi lookupFunction bindings.
 *
 * C++23 features used
 * ───────────────────
 *  • std::expected<T,E>       — error handling from PackageKitClient
 *  • std::ranges::for_each    — iterate collections
 *  • std::views::enumerate    — indexed iteration
 *  • [[assume(cond)]]         — optimizer hints
 *  • Designated initializers  — struct initialization
 *  • std::atomic              — thread-safe global state
 */

#include "package_manager.h"

#include "packagekit_client.h"

#include <atomic>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <ranges>
#include <shared_mutex>

/* ─────────────────────────────────────────────────────────────────────────
 * Internal state
 *
 * g_client is protected by g_client_mutex (reader-writer lock):
 *   - init/shutdown take a unique (write) lock
 *   - all query/async functions take a shared (read) lock
 * This prevents data races when shutdown is called while queries are
 * in flight on another thread.
 * ───────────────────────────────────────────────────────────────────────── */

static std::atomic<Dart_Port> g_dart_port{ILLEGAL_PORT};
static std::atomic<bool> g_initialized{false};
static std::shared_ptr<PackageKitClient> g_client;
static std::shared_mutex g_client_mutex;

/* ── Helper: duplicate a std::string to C heap ───────────────────────────── */

static char* strdup_or_null(const std::string& s) {
  if (s.empty())
    return nullptr;
  auto* p = static_cast<char*>(std::malloc(s.size() + 1));
  if (p) {
    std::memcpy(p, s.data(), s.size());
    p[s.size()] = '\0';
  }
  return p;
}

/* ── Helper: convert C++ results to C structs ────────────────────────────── */

static PkgList* to_pkg_list(const std::vector<PkgInfoCpp>& items) {
  auto* list = static_cast<PkgList*>(std::calloc(1, sizeof(PkgList)));
  if (!list)
    return nullptr;

  if (items.empty()) {
    list->items = nullptr;
    list->count = 0;
    return list;
  }

  list->items =
      static_cast<PkgInfo*>(std::calloc(items.size(), sizeof(PkgInfo)));
  if (!list->items) {
    std::free(list);
    return nullptr;
  }

  list->count = static_cast<std::uint32_t>(items.size());

  for (auto&& [i, item] : std::views::enumerate(items)) {
    [[assume(i >= 0)]];
    auto& dst = list->items[i];
    dst = PkgInfo{
        .package_id = strdup_or_null(item.package_id),
        .name = strdup_or_null(item.name),
        .version = strdup_or_null(item.version),
        .arch = strdup_or_null(item.arch),
        .summary = strdup_or_null(item.summary),
        .info = item.info,
        ._pad = 0,
    };
  }

  return list;
}

static PkgDetails* to_pkg_details(const PkgDetailsCpp& d) {
  auto* details = static_cast<PkgDetails*>(std::calloc(1, sizeof(PkgDetails)));
  if (!details)
    return nullptr;

  *details = PkgDetails{
      .package_id = strdup_or_null(d.package_id),
      .description = strdup_or_null(d.description),
      .url = strdup_or_null(d.url),
      .license = strdup_or_null(d.license),
      .size = d.size,
      .group = d.group,
      ._pad = 0,
  };
  return details;
}

/* ── Helper: post progress to Dart port ──────────────────────────────────── */

static void post_progress(const std::int64_t value) {
  const Dart_Port port = g_dart_port.load(std::memory_order_acquire);
  if (port == ILLEGAL_PORT)
    return;
  Dart_PostInteger_DL(port, value);
}

/* ─────────────────────────────────────────────────────────────────────────
 * §1  Lifecycle
 * ───────────────────────────────────────────────────────────────────────── */

extern "C" {

intptr_t pkg_mgr_init(void* initialize_api_dl_data) {
  const intptr_t result = Dart_InitializeApiDL(initialize_api_dl_data);
  if (result != 0) {
    std::fprintf(stderr, "[pkg_mgr] Dart API DL initialization FAILED (%td)\n",
                 result);
    return result;
  }

  bool available;
  {
    std::unique_lock lock(g_client_mutex);
    g_client = std::make_shared<PackageKitClient>();
    available = g_client->is_available();
  }

  if (!available) {
    std::fprintf(stderr,
                 "[pkg_mgr] Warning: PackageKit daemon not reachable\n");
    /* Continue anyway — queries will return errors. */
  }

  g_initialized.store(true, std::memory_order_release);
  std::fprintf(stderr, "[pkg_mgr] initialized OK\n");
  return 0;
}

void pkg_mgr_shutdown(void) {
  g_initialized.store(false, std::memory_order_release);
  g_dart_port.store(ILLEGAL_PORT, std::memory_order_release);
  {
    std::unique_lock lock(g_client_mutex);
    g_client.reset();
  }
  std::fprintf(stderr, "[pkg_mgr] shutdown\n");
}

const char* pkg_mgr_version(void) {
  return "package_manager v1.0 (C++23, sdbus-c++, Dart API DL 2.2)";
}

/* ─────────────────────────────────────────────────────────────────────────
 * §3  Synchronous queries
 * ───────────────────────────────────────────────────────────────────────── */

PkgList* pkg_mgr_get_installed(void) {
  std::shared_lock lock(g_client_mutex);
  if (!g_client) {
    std::fprintf(stderr, "[pkg_mgr] get_installed: not initialized\n");
    return nullptr;
  }

  auto result = g_client->get_installed();
  if (!result) {
    std::fprintf(stderr, "[pkg_mgr] get_installed: %s\n",
                 result.error().c_str());
    return nullptr;
  }

  return to_pkg_list(*result);
}

PkgList* pkg_mgr_search_names(const char* query, const uint64_t filter) {
  std::shared_lock lock(g_client_mutex);
  if (!g_client || !query) {
    std::fprintf(stderr, "[pkg_mgr] search_names: invalid args\n");
    return nullptr;
  }

  auto result = g_client->search_names(query, filter);
  if (!result) {
    std::fprintf(stderr, "[pkg_mgr] search_names: %s\n",
                 result.error().c_str());
    return nullptr;
  }

  return to_pkg_list(*result);
}

PkgList* pkg_mgr_get_updates(void) {
  std::shared_lock lock(g_client_mutex);
  if (!g_client) {
    std::fprintf(stderr, "[pkg_mgr] get_updates: not initialized\n");
    return nullptr;
  }

  auto result = g_client->get_updates();
  if (!result) {
    std::fprintf(stderr, "[pkg_mgr] get_updates: %s\n", result.error().c_str());
    return nullptr;
  }

  return to_pkg_list(*result);
}

PkgDetails* pkg_mgr_get_details(const char* package_id) {
  std::shared_lock lock(g_client_mutex);
  if (!g_client || !package_id) {
    std::fprintf(stderr, "[pkg_mgr] get_details: invalid args\n");
    return nullptr;
  }

  auto result = g_client->get_details(package_id);
  if (!result) {
    std::fprintf(stderr, "[pkg_mgr] get_details: %s\n", result.error().c_str());
    return nullptr;
  }

  return to_pkg_details(*result);
}

/* ─────────────────────────────────────────────────────────────────────────
 * §4  Asynchronous operations
 * ───────────────────────────────────────────────────────────────────────── */

void pkg_mgr_register_port(const Dart_Port port) {
  g_dart_port.store(port, std::memory_order_release);
  std::fprintf(stderr, "[pkg_mgr] Dart port registered: %" PRId64 "\n",
               static_cast<int64_t>(port));
}

void pkg_mgr_install(const char* package_id) {
  std::shared_lock lock(g_client_mutex);
  if (!g_client || !package_id) {
    post_progress(-1);
    return;
  }
  g_client->install(package_id, post_progress);
}

void pkg_mgr_remove(const char* package_id) {
  std::shared_lock lock(g_client_mutex);
  if (!g_client || !package_id) {
    post_progress(-1);
    return;
  }
  g_client->remove(package_id, post_progress);
}

void pkg_mgr_refresh_cache(const bool force) {
  std::shared_lock lock(g_client_mutex);
  if (!g_client) {
    post_progress(-1);
    return;
  }
  g_client->refresh_cache(force, post_progress);
}

/* ─────────────────────────────────────────────────────────────────────────
 * §5  Memory management
 * ───────────────────────────────────────────────────────────────────────── */

void pkg_mgr_free_list(PkgList* list) {
  if (!list)
    return;
  if (list->items) {
    for (std::uint32_t i = 0; i < list->count; ++i) {
      std::free(list->items[i].package_id);
      std::free(list->items[i].name);
      std::free(list->items[i].version);
      std::free(list->items[i].arch);
      std::free(list->items[i].summary);
    }
    std::free(list->items);
  }
  std::free(list);
}

void pkg_mgr_free_details(PkgDetails* details) {
  if (!details)
    return;
  std::free(details->package_id);
  std::free(details->description);
  std::free(details->url);
  std::free(details->license);
  std::free(details);
}

void pkg_mgr_free_string(char* str) {
  std::free(str);
}

} /* extern "C" */

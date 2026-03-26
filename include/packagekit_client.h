// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 Joel Winarske
/*
 * packagekit_client.h  —  PackageKit D-Bus client (C++23, sdbus-c++)
 *
 * Internal header; not part of the public C ABI.
 * This class owns the system D-Bus connection and provides typed C++
 * wrappers around PackageKit transaction methods.
 *
 * C++23 features used:
 *   std::expected<T,E>  — error propagation without exceptions
 *   std::string_view    — non-owning string references
 *   std::jthread        — RAII threads for async operations
 *   std::atomic          — thread-safe state
 *   Designated init      — struct initialization
 *   [[nodiscard]]        — enforce result checking
 */

#pragma once
#ifndef PACKAGEKIT_CLIENT_H
#define PACKAGEKIT_CLIENT_H

#include <sdbus-c++/sdbus-c++.h>

#include <atomic>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

/* ── Internal C++ types (not exposed through the C ABI) ──────────────────── */

struct PkgInfoCpp {
  std::string package_id;
  std::string name;
  std::string version;
  std::string arch;
  std::string summary;
  std::uint32_t info{0};
};

struct PkgDetailsCpp {
  std::string package_id;
  std::string description;
  std::string url;
  std::string license;
  std::uint64_t size{0};
  std::uint32_t group{0};
};

/* Progress callback: percentage (0-100) or negative for error/cancel. */
using ProgressCallback = std::function<void(std::int64_t)>;

/* ── PackageKitClient ────────────────────────────────────────────────────── */

class PackageKitClient {
 public:
  PackageKitClient();
  ~PackageKitClient();

  PackageKitClient(const PackageKitClient&) = delete;
  PackageKitClient& operator=(const PackageKitClient&) = delete;

  /** Check if the PackageKit daemon is reachable. */
  [[nodiscard]] bool is_available() const noexcept;

  /* ── Synchronous queries ───────────────────────────────────────────────── */

  /** List installed packages. */
  [[nodiscard]] std::expected<std::vector<PkgInfoCpp>, std::string>
  get_installed();

  /** Search packages by name with optional filter bitmask. */
  [[nodiscard]] std::expected<std::vector<PkgInfoCpp>, std::string>
  search_names(std::string_view query, std::uint64_t filter = 0);

  /** Get available updates. */
  [[nodiscard]] std::expected<std::vector<PkgInfoCpp>, std::string>
  get_updates();

  /** Get detailed information about a specific package. */
  [[nodiscard]] std::expected<PkgDetailsCpp, std::string> get_details(
      std::string_view package_id);

  /* ── Asynchronous operations ───────────────────────────────────────────── */

  /** Install a package; reports progress via callback. */
  void install(std::string_view package_id, ProgressCallback cb);

  /** Remove a package; reports progress via callback. */
  void remove(std::string_view package_id, ProgressCallback cb);

  /** Refresh the package cache; reports progress via callback. */
  void refresh_cache(bool force, ProgressCallback cb);

 private:
  std::shared_ptr<sdbus::IConnection> connection_;
  std::unique_ptr<sdbus::IProxy> daemon_proxy_;
  std::atomic<bool> available_{false};

  /* Active background threads — joined in destructor for clean shutdown.
   * Each entry pairs a jthread with a done flag set by the thread itself
   * just before returning, allowing prune_finished_threads() to reclaim
   * completed entries without blocking. */
  struct AsyncThread {
    std::jthread thread;
    std::shared_ptr<std::atomic<bool>> done;
  };
  std::vector<AsyncThread> async_threads_;
  std::mutex threads_mutex_;

  /** Remove completed threads from async_threads_ (caller must hold
   * threads_mutex_). */
  void prune_finished_threads();

  /** Create a new PackageKit transaction and return its object path. */
  [[nodiscard]] std::expected<sdbus::ObjectPath, std::string>
  create_transaction();

  /**
   * Run a transaction that collects Package signals.
   * @param setup  lambda that calls the transaction method after signal
   *               registration (e.g. GetPackages, SearchNames).
   */
  [[nodiscard]] std::expected<std::vector<PkgInfoCpp>, std::string>
  run_package_transaction(const std::function<void(sdbus::IProxy&)>& setup);

  /** Parse "name;version;arch;repo" into components. */
  static PkgInfoCpp parse_package_id(const std::string& package_id,
                                     std::uint32_t info,
                                     const std::string& summary);
};

#endif /* PACKAGEKIT_CLIENT_H */

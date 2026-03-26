// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 Joel Winarske
/*
 * packagekit_client.cpp — PackageKit D-Bus client (C++23, sdbus-c++)
 *
 * C++23 features used
 * ───────────────────
 *  • std::expected<T,E>       — error propagation without exceptions
 *  • std::string_view         — non-owning string references
 *  • std::jthread             — RAII thread with stop_token
 *  • std::ranges::views::split — tokenize package IDs
 *  • std::views::enumerate    — index + value in range-for
 *  • [[assume(cond)]]         — optimizer hints
 *  • Designated initializers  — struct initialization
 *  • std::atomic              — thread-safe state management
 */

#include "packagekit_client.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <ranges>
#include <span>

using namespace std::chrono_literals;
using namespace std::string_literals;

/* ── Constants ───────────────────────────────────────────────────────────── */

static constexpr auto kServiceName = "org.freedesktop.PackageKit";
static constexpr auto kDaemonPath = "/org/freedesktop/PackageKit";
static constexpr auto kDaemonIface = "org.freedesktop.PackageKit";
static constexpr auto kTxnIface = "org.freedesktop.PackageKit.Transaction";

static constexpr std::uint64_t kFilterInstalled = (1u << 2);

/* ── Helper: parse "name;version;arch;repo" ──────────────────────────────── */

PkgInfoCpp PackageKitClient::parse_package_id(const std::string& package_id,
                                              const std::uint32_t info,
                                              const std::string& summary) {
  PkgInfoCpp result{
      .package_id = package_id,
      .name = {},
      .version = {},
      .arch = {},
      .summary = summary,
      .info = info,
  };

  /* Split on ';' using C++23 ranges::views::split */
  std::size_t idx = 0;
  for (auto part : std::views::split(package_id, ';')) {
    auto sv = std::string_view{part.begin(), part.end()};
    switch (idx++) {
      case 0:
        result.name = std::string{sv};
        break;
      case 1:
        result.version = std::string{sv};
        break;
      case 2:
        result.arch = std::string{sv};
        break;
      default:
        break;
    }
  }
  return result;
}

/* ── Construction / destruction ─────────────────────────────────────────────
 */

PackageKitClient::PackageKitClient() {
  try {
    connection_ =
        std::shared_ptr<sdbus::IConnection>(sdbus::createSystemBusConnection());
    connection_->enterEventLoopAsync();

    daemon_proxy_ =
        sdbus::createProxy(*connection_, sdbus::ServiceName{kServiceName},
                           sdbus::ObjectPath{kDaemonPath});

    available_.store(true, std::memory_order_release);
    std::fprintf(stderr, "[pkg_mgr] PackageKit D-Bus connection established\n");
  } catch (const sdbus::Error& e) {
    std::fprintf(stderr, "[pkg_mgr] Failed to connect to PackageKit: %s\n",
                 e.what());
    available_.store(false, std::memory_order_release);
  }
}

PackageKitClient::~PackageKitClient() {
  available_.store(false, std::memory_order_release);

  /* Join all outstanding async threads before destroying the connection. */
  {
    std::lock_guard lock(threads_mutex_);
    /* Erase completed threads, then join the rest. */
    async_threads_.clear(); /* jthread destructor requests stop + joins */
  }

  daemon_proxy_.reset();
  if (connection_) {
    connection_->leaveEventLoop();
  }
  std::fprintf(stderr, "[pkg_mgr] PackageKit client destroyed\n");
}

bool PackageKitClient::is_available() const noexcept {
  return available_.load(std::memory_order_acquire);
}

/* ── Transaction creation ────────────────────────────────────────────────── */

std::expected<sdbus::ObjectPath, std::string>
PackageKitClient::create_transaction() {
  if (!is_available()) {
    return std::unexpected("PackageKit daemon not available"s);
  }

  try {
    sdbus::ObjectPath txn_path;
    daemon_proxy_->callMethod("CreateTransaction")
        .onInterface(kDaemonIface)
        .storeResultsTo(txn_path);
    return txn_path;
  } catch (const sdbus::Error& e) {
    return std::unexpected("CreateTransaction failed: "s + e.what());
  }
}

/* ── Generic transaction runner (collects Package signals) ───────────────── */

std::expected<std::vector<PkgInfoCpp>, std::string>
PackageKitClient::run_package_transaction(
    const std::function<void(sdbus::IProxy&)>& setup) {
  auto txn_path = create_transaction();
  if (!txn_path) {
    return std::unexpected(txn_path.error());
  }

  auto txn = sdbus::createProxy(*connection_, sdbus::ServiceName{kServiceName},
                                *txn_path);

  std::vector<PkgInfoCpp> results;
  std::mutex mtx;
  std::condition_variable cv;
  bool finished = false;
  std::string error_msg;

  /* Register signal handlers before calling the method */
  txn->uponSignal("Package").onInterface(kTxnIface).call(
      [&](const std::uint32_t info, const std::string& package_id,
          const std::string& summary) {
        std::lock_guard lock(mtx);
        results.push_back(parse_package_id(package_id, info, summary));
      });

  txn->uponSignal("ErrorCode")
      .onInterface(kTxnIface)
      .call([&](const std::uint32_t /*code*/, const std::string& details) {
        std::lock_guard lock(mtx);
        error_msg = details;
      });

  txn->uponSignal("Finished")
      .onInterface(kTxnIface)
      .call([&](const std::uint32_t /*exit_code*/,
                const std::uint32_t /*runtime*/) {
        std::lock_guard lock(mtx);
        finished = true;
        cv.notify_one();
      });

  /* Call the transaction method */
  try {
    setup(*txn);
  } catch (const sdbus::Error& e) {
    return std::unexpected("Transaction method failed: "s + e.what());
  }

  /* Wait for Finished signal (with timeout) */
  {
    std::unique_lock lock(mtx);
    if (!cv.wait_for(lock, 60s, [&] { return finished; })) {
      return std::unexpected("Transaction timed out after 60 seconds"s);
    }
  }

  if (!error_msg.empty()) {
    return std::unexpected(error_msg);
  }

  return results;
}

/* ── Synchronous queries ─────────────────────────────────────────────────── */

std::expected<std::vector<PkgInfoCpp>, std::string>
PackageKitClient::get_installed() {
  return run_package_transaction([](sdbus::IProxy& txn) {
    txn.callMethod("GetPackages")
        .onInterface(kTxnIface)
        .withArguments(kFilterInstalled);
  });
}

std::expected<std::vector<PkgInfoCpp>, std::string>
PackageKitClient::search_names(const std::string_view query,
                               const std::uint64_t filter) {
  auto query_str = std::string{query};
  return run_package_transaction([&query_str, filter](sdbus::IProxy& txn) {
    std::vector<std::string> values{query_str};
    txn.callMethod("SearchNames")
        .onInterface(kTxnIface)
        .withArguments(filter, values);
  });
}

std::expected<std::vector<PkgInfoCpp>, std::string>
PackageKitClient::get_updates() {
  return run_package_transaction([](sdbus::IProxy& txn) {
    txn.callMethod("GetUpdates")
        .onInterface(kTxnIface)
        .withArguments(std::uint64_t{0});
  });
}

std::expected<PkgDetailsCpp, std::string> PackageKitClient::get_details(
    const std::string_view package_id) {
  auto txn_path = create_transaction();
  if (!txn_path) {
    return std::unexpected(txn_path.error());
  }

  auto txn = sdbus::createProxy(*connection_, sdbus::ServiceName{kServiceName},
                                *txn_path);

  PkgDetailsCpp result;
  std::mutex mtx;
  std::condition_variable cv;
  bool finished = false;
  std::string error_msg;
  bool got_details = false;

  txn->uponSignal("Details").onInterface(kTxnIface).call(
      [&](const std::map<std::string, sdbus::Variant>& data) {
        std::lock_guard lock(mtx);
        auto str = [&](const char* key) -> std::string {
          if (auto it = data.find(key); it != data.end())
            return it->second.get<std::string>();
          return {};
        };
        auto u64 = [&](const char* key) -> std::uint64_t {
          if (auto it = data.find(key); it != data.end())
            return it->second.get<std::uint64_t>();
          return 0;
        };
        auto u32 = [&](const char* key) -> std::uint32_t {
          if (auto it = data.find(key); it != data.end())
            return it->second.get<std::uint32_t>();
          return 0;
        };
        result = PkgDetailsCpp{
            .package_id = str("package-id"),
            .description = str("description"),
            .url = str("url"),
            .license = str("license"),
            .size = u64("size"),
            .group = u32("group"),
        };
        got_details = true;
      });

  txn->uponSignal("ErrorCode")
      .onInterface(kTxnIface)
      .call([&](const std::uint32_t /*code*/, const std::string& details) {
        std::lock_guard lock(mtx);
        error_msg = details;
      });

  txn->uponSignal("Finished")
      .onInterface(kTxnIface)
      .call([&](const std::uint32_t /*exit_code*/,
                const std::uint32_t /*runtime*/) {
        std::lock_guard lock(mtx);
        finished = true;
        cv.notify_one();
      });

  try {
    auto pkg_id_str = std::string{package_id};
    std::vector<std::string> ids{pkg_id_str};
    txn->callMethod("GetDetails").onInterface(kTxnIface).withArguments(ids);
  } catch (const sdbus::Error& e) {
    return std::unexpected("GetDetails failed: "s + e.what());
  }

  {
    std::unique_lock lock(mtx);
    if (!cv.wait_for(lock, 30s, [&] { return finished; })) {
      return std::unexpected("GetDetails timed out"s);
    }
  }

  if (!error_msg.empty()) {
    return std::unexpected(error_msg);
  }
  if (!got_details) {
    return std::unexpected("No details returned for package"s);
  }

  return result;
}

/* ── Thread pool maintenance ─────────────────────────────────────────────── */

void PackageKitClient::prune_finished_threads() {
  std::erase_if(async_threads_, [](const AsyncThread& t) {
    return t.done->load(std::memory_order_acquire);
  });
}

/* ── Asynchronous operations ─────────────────────────────────────────────── */

/*
 * Thread-safe helper: run an async D-Bus transaction.
 *
 * The connection is held via shared_ptr so it outlives the thread even if
 * PackageKitClient is destroyed while the operation is in flight.
 * The jthread handle is stored in async_threads_ and joined in the
 * destructor for clean shutdown.
 *
 * Signal handler lifetime: all captures are stack-local to the thread
 * function.  The Finished handler sets 'finished' and notifies the CV
 * *before* returning — the waiting thread posts cb(100) *after* waking,
 * ensuring no use-after-free on the signal handler's captured references.
 */

void PackageKitClient::install(const std::string_view package_id,
                               ProgressCallback cb) {
  auto pkg_id = std::string{package_id};
  auto conn = connection_; /* shared_ptr copy — prevents dangling */

  std::lock_guard tlock(threads_mutex_);
  prune_finished_threads();
  auto done = std::make_shared<std::atomic<bool>>(false);
  async_threads_.push_back(AsyncThread{
      .thread = std::jthread([this, pkg_id = std::move(pkg_id),
                              cb = std::move(cb), conn = std::move(conn),
                              done]() {
        auto txn_path = create_transaction();
        if (!txn_path) {
          cb(-1);
          done->store(true, std::memory_order_release);
          return;
        }

        auto txn = sdbus::createProxy(*conn, sdbus::ServiceName{kServiceName},
                                      *txn_path);

        std::mutex mtx;
        std::condition_variable cv;
        bool finished = false;
        bool had_error = false;

        txn->uponSignal("ItemProgress")
            .onInterface(kTxnIface)
            .call([&cb](const std::string& /*id*/,
                        const std::uint32_t /*status*/,
                        const std::uint32_t percentage) {
              cb(static_cast<std::int64_t>(percentage));
            });

        txn->uponSignal("ErrorCode")
            .onInterface(kTxnIface)
            .call([&](const std::uint32_t code, const std::string& details) {
              std::fprintf(stderr,
                           "[pkg_mgr] InstallPackages ErrorCode %u: %s\n", code,
                           details.c_str());
              std::lock_guard lock(mtx);
              had_error = true;
            });

        txn->uponSignal("Finished")
            .onInterface(kTxnIface)
            .call([&](const std::uint32_t /*exit_code*/,
                      const std::uint32_t /*runtime*/) {
              std::lock_guard lock(mtx);
              finished = true;
              cv.notify_one();
            });

        try {
          txn->callMethod("SetHints")
              .onInterface(kTxnIface)
              .withArguments(std::vector<std::string>{"background=true",
                                                      "interactive=true"});
        } catch (const sdbus::Error& e) {
          std::fprintf(stderr, "[pkg_mgr] SetHints failed (non-fatal): %s\n",
                       e.what());
        }

        try {
          std::vector<std::string> ids{pkg_id};
          txn->callMethod("InstallPackages")
              .onInterface(kTxnIface)
              .withArguments(std::uint64_t{0}, ids);
        } catch (const sdbus::Error& e) {
          std::fprintf(stderr, "[pkg_mgr] InstallPackages call failed: %s\n",
                       e.what());
          cb(-1);
          done->store(true, std::memory_order_release);
          return;
        }

        /* Wait for Finished — then post result from this thread (safe). */
        std::unique_lock lock(mtx);
        if (!cv.wait_for(lock, 600s, [&] { return finished; })) {
          cb(-1); /* timeout */
          done->store(true, std::memory_order_release);
          return;
        }
        lock.unlock();

        /* Unregister signals before posting completion to avoid races. */
        txn->unregister();
        cb(had_error ? -1 : 100);
        done->store(true, std::memory_order_release);
      }),
      .done = done,
  });
}

void PackageKitClient::remove(const std::string_view package_id,
                              ProgressCallback cb) {
  auto pkg_id = std::string{package_id};
  auto conn = connection_;

  std::lock_guard tlock(threads_mutex_);
  prune_finished_threads();
  auto done = std::make_shared<std::atomic<bool>>(false);
  async_threads_.push_back(AsyncThread{
      .thread = std::jthread([this, pkg_id = std::move(pkg_id),
                              cb = std::move(cb), conn = std::move(conn),
                              done]() {
        auto txn_path = create_transaction();
        if (!txn_path) {
          cb(-1);
          done->store(true, std::memory_order_release);
          return;
        }

        auto txn = sdbus::createProxy(*conn, sdbus::ServiceName{kServiceName},
                                      *txn_path);

        std::mutex mtx;
        std::condition_variable cv;
        bool finished = false;
        bool had_error = false;

        txn->uponSignal("ItemProgress")
            .onInterface(kTxnIface)
            .call([&cb](const std::string& /*id*/,
                        const std::uint32_t /*status*/,
                        const std::uint32_t percentage) {
              cb(static_cast<std::int64_t>(percentage));
            });

        txn->uponSignal("ErrorCode")
            .onInterface(kTxnIface)
            .call([&](const std::uint32_t code, const std::string& details) {
              std::fprintf(stderr,
                           "[pkg_mgr] RemovePackages ErrorCode %u: %s\n", code,
                           details.c_str());
              std::lock_guard lock(mtx);
              had_error = true;
            });

        txn->uponSignal("Finished")
            .onInterface(kTxnIface)
            .call([&](const std::uint32_t /*exit_code*/,
                      const std::uint32_t /*runtime*/) {
              std::lock_guard lock(mtx);
              finished = true;
              cv.notify_one();
            });

        try {
          txn->callMethod("SetHints")
              .onInterface(kTxnIface)
              .withArguments(std::vector<std::string>{"background=true",
                                                      "interactive=true"});
        } catch (const sdbus::Error& e) {
          std::fprintf(stderr, "[pkg_mgr] SetHints failed (non-fatal): %s\n",
                       e.what());
        }

        try {
          std::vector<std::string> ids{pkg_id};
          txn->callMethod("RemovePackages")
              .onInterface(kTxnIface)
              .withArguments(std::uint64_t{0}, ids, true, true);
        } catch (const sdbus::Error& e) {
          std::fprintf(stderr, "[pkg_mgr] RemovePackages call failed: %s\n",
                       e.what());
          cb(-1);
          done->store(true, std::memory_order_release);
          return;
        }

        std::unique_lock lock(mtx);
        if (!cv.wait_for(lock, 600s, [&] { return finished; })) {
          cb(-1);
          done->store(true, std::memory_order_release);
          return;
        }
        lock.unlock();

        txn->unregister();
        cb(had_error ? -1 : 100);
        done->store(true, std::memory_order_release);
      }),
      .done = done,
  });
}

void PackageKitClient::refresh_cache(const bool force, ProgressCallback cb) {
  auto conn = connection_;

  std::lock_guard tlock(threads_mutex_);
  prune_finished_threads();
  auto done = std::make_shared<std::atomic<bool>>(false);
  async_threads_.push_back(AsyncThread{
      .thread = std::jthread([this, force, cb = std::move(cb),
                              conn = std::move(conn), done]() {
        auto txn_path = create_transaction();
        if (!txn_path) {
          cb(-1);
          done->store(true, std::memory_order_release);
          return;
        }

        auto txn = sdbus::createProxy(*conn, sdbus::ServiceName{kServiceName},
                                      *txn_path);

        std::mutex mtx;
        std::condition_variable cv;
        bool finished = false;
        bool had_error = false;

        txn->uponSignal("ItemProgress")
            .onInterface(kTxnIface)
            .call([&cb](const std::string& /*id*/,
                        const std::uint32_t /*status*/,
                        const std::uint32_t percentage) {
              cb(static_cast<std::int64_t>(percentage));
            });

        txn->uponSignal("ErrorCode")
            .onInterface(kTxnIface)
            .call([&](const std::uint32_t code, const std::string& details) {
              std::fprintf(stderr, "[pkg_mgr] RefreshCache ErrorCode %u: %s\n",
                           code, details.c_str());
              std::lock_guard lock(mtx);
              had_error = true;
            });

        txn->uponSignal("Finished")
            .onInterface(kTxnIface)
            .call([&](const std::uint32_t /*exit_code*/,
                      const std::uint32_t /*runtime*/) {
              std::lock_guard lock(mtx);
              finished = true;
              cv.notify_one();
            });

        try {
          txn->callMethod("SetHints")
              .onInterface(kTxnIface)
              .withArguments(std::vector<std::string>{"background=true",
                                                      "interactive=true"});
        } catch (const sdbus::Error& e) {
          std::fprintf(stderr, "[pkg_mgr] SetHints failed (non-fatal): %s\n",
                       e.what());
        }

        try {
          txn->callMethod("RefreshCache")
              .onInterface(kTxnIface)
              .withArguments(force);
        } catch (const sdbus::Error& e) {
          std::fprintf(stderr, "[pkg_mgr] RefreshCache call failed: %s\n",
                       e.what());
          cb(-1);
          done->store(true, std::memory_order_release);
          return;
        }

        std::unique_lock lock(mtx);
        if (!cv.wait_for(lock, 300s, [&] { return finished; })) {
          cb(-1);
          done->store(true, std::memory_order_release);
          return;
        }
        lock.unlock();

        txn->unregister();
        cb(had_error ? -1 : 100);
        done->store(true, std::memory_order_release);
      }),
      .done = done,
  });
}

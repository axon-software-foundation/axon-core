#include "data_driver.h"
#include "external_data_process.h"
#include "postgresql_config.h"
#include <condition_variable>
#include <cstdlib>
#include <mutex>
#include <set>
namespace axon {
using Value = AxonValue;
using postgresql::fail;
struct PostgresqlDriver::Impl {
  struct Entry {
    std::shared_ptr<ExternalDataProcess> process;
    Value remote;
  };
  std::mutex mutex;
  std::map<std::string, std::shared_ptr<ExternalDataProcess>> processes;
  std::map<std::string, Entry> entries;
  std::set<std::string> opening;
  std::condition_variable changed;
  uint64_t next = 0;
};
PostgresqlDriver::PostgresqlDriver() : impl(std::make_unique<Impl>()) {}
PostgresqlDriver::~PostgresqlDriver() = default;
void PostgresqlDriver::validate_config(const Value &value,
                                       bool explicit_fields) {
  (void)postgresql::config(value, explicit_fields);
}
Value PostgresqlDriver::call(const std::string &name,
                             const std::vector<Value> &args,
                             std::shared_ptr<const ExecutionControl> inherited,
                             uintptr_t owner) {
  auto parent = inherited ? *inherited : ExecutionControl();
  parent.check();
  if (name == "connect") {
    const auto cfg = postgresql::config(args.at(0));
    std::string executable = cfg.executable;
    if (!args[0].dict.count("executable")) {
      const char *configured = std::getenv("AXON_POSTGRESQL_ADAPTER");
      if (configured)
        executable = configured;
    }
    executable = resolve_data_executable(executable);
    std::shared_ptr<ExternalDataProcess> process;
    for (;;) {
      std::unique_lock<std::mutex> lock(impl->mutex);
      auto found = impl->processes.find(executable);
      if (found != impl->processes.end() && found->second &&
          found->second->alive()) {
        process = found->second;
        break;
      }
      if (impl->opening.count(executable)) {
        impl->changed.wait_for(lock, std::chrono::milliseconds(10));
        lock.unlock();
        parent.check();
        continue;
      }
      impl->opening.insert(executable);
      lock.unlock();
      try {
        process = std::make_shared<ExternalDataProcess>(executable,
                                                        "postgresql", parent);
      } catch (...) {
        lock.lock();
        impl->opening.erase(executable);
        impl->changed.notify_all();
        throw;
      }
      lock.lock();
      impl->processes[executable] = process;
      impl->opening.erase(executable);
      impl->changed.notify_all();
      break;
    }
    auto forwarded = args;
    forwarded[0].dict.erase("executable");
    auto remote =
        process->call("connect", forwarded, owner,
                      parent.child(cfg.connect_timeout, "SQL connection"));
    try {
      std::lock_guard<std::mutex> lock(impl->mutex);
      const auto token = std::to_string(++impl->next);
      impl->entries.emplace(token, Impl::Entry{process, remote});
      return Value::from(token);
    } catch (...) {
      try {
        process->call("close", {remote}, owner,
                      ExecutionControl().child(2, "SQL cleanup"));
      } catch (...) {
      }
      throw;
    }
  }
  Impl::Entry entry;
  {
    std::lock_guard<std::mutex> lock(impl->mutex);
    auto it = impl->entries.find(args.at(0).s);
    if (it == impl->entries.end()) {
      if (name == "is_open" || name == "close")
        return Value::from(false);
      fail("connection is closed");
    }
    entry = it->second;
  }
  if (!entry.process->alive()) {
    if (name == "is_open")
      return Value::from(false);
    if (name == "close") {
      std::lock_guard<std::mutex> lock(impl->mutex);
      impl->entries.erase(args[0].s);
      return Value::from(true);
    }
    fail("external adapter exited; connection is closed; reconnect explicitly");
  }
  const bool query = name == "query" || name == "execute",
             script = name == "script";
  auto bound = postgresql::limits(
      query && args.size() == 4
          ? &args[3]
          : (script && args.size() == 3 ? &args[2] : nullptr));
  auto forwarded = args;
  forwarded[0] = entry.remote;
  auto result = entry.process->call(name, forwarded, owner,
                                    parent.child(bound.timeout, "SQL request"));
  if (name == "close" && result.b) {
    std::lock_guard<std::mutex> lock(impl->mutex);
    impl->entries.erase(args[0].s);
  }
  return result;
}
void PostgresqlDriver::release_owner(uintptr_t owner) noexcept {
  try {
    std::vector<std::shared_ptr<ExternalDataProcess>> processes;
    {
      std::lock_guard<std::mutex> lock(impl->mutex);
      for (const auto &item : impl->processes)
        processes.push_back(item.second);
    }
    for (auto &process : processes)
      if (process && process->alive())
        try {
          process->call("release_owner", {}, owner,
                        ExecutionControl().child(30, "SQL owner cleanup"));
        } catch (...) {
        }
  } catch (...) {
  }
}
} // namespace axon

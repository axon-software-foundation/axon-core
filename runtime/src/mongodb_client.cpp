#include "data_driver.h"
#include "external_data_process.h"
#include "mongodb_config.h"
#include <condition_variable>
#include <cstdlib>
#include <map>
#include <mutex>
#include <set>
namespace axon {
using Value = AxonValue;
using mongodb::fail;
struct MongodbDriver::Impl {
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
MongodbDriver::MongodbDriver() : impl(std::make_unique<Impl>()) {}
MongodbDriver::~MongodbDriver() = default;
void MongodbDriver::validate_config(const Value &value, bool explicit_fields) {
  (void)mongodb::config(value, explicit_fields);
}
Value MongodbDriver::call(const std::string &name,
                          const std::vector<Value> &args,
                          std::shared_ptr<const ExecutionControl> inherited,
                          uintptr_t owner) {
  static const std::set<std::string> methods = {
      "connect",      "close",        "is_open",     "find",       "find_one",
      "insert_one",   "update_one",   "replace_one", "delete_one", "aggregate",
      "create_index", "list_indexes", "drop_index", "begin", "commit", "rollback", "transaction_supported", "bulk_write", "bulk_supported"};
  if (!methods.count(name))
    fail("unsupported operation " + name);
  try {
    return [&]() -> Value {
      auto parent = inherited ? *inherited : ExecutionControl();
      parent.check();
      if (name == "connect") {
        const auto cfg = mongodb::config(args.at(0));
        std::string executable = cfg.executable;
        if (!args[0].dict.count("executable")) {
          const char *configured = std::getenv("AXON_MONGODB_ADAPTER");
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
                                                            "mongodb", parent);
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
        auto remote = process->call(
            "connect", forwarded, owner,
            parent.child(cfg.connect_timeout, "document connection"));
        try {
          std::lock_guard<std::mutex> lock(impl->mutex);
          const auto token = std::to_string(++impl->next);
          impl->entries.emplace(token, Impl::Entry{process, remote});
          return Value::from(token);
        } catch (...) {
          try {
            process->call("close", {remote}, owner,
                          ExecutionControl().child(2, "document cleanup"));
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
        fail("external adapter exited; connection is closed; reconnect "
             "explicitly");
      }
      const bool transaction = name == "begin" || name == "commit" || name == "rollback";
      if (name == "bulk_supported")
        return Value::from(entry.process->supports("mongodb.bulk_write.v1"));
      if (name == "bulk_write" && !entry.process->supports("mongodb.bulk_write.v1"))
        fail("bulk_write requires axon-db-mongodb >=0.3.0; upgrade the external adapter");
      if (name == "bulk_write" &&
          (args.at(2).kind != Value::Kind::List || args[2].list.empty() ||
           args[2].list.size() > mongodb::max_bulk_operations))
        fail("bulk_write requires 1..1000 operation descriptors before transport");
      if (name == "transaction_supported" && !entry.process->supports("mongodb.transactions.v1"))
        return Value::from(false);
      if (transaction && !entry.process->supports("mongodb.transactions.v1"))
        fail("transactions require axon-db-mongodb >=0.2.0; upgrade the external adapter");
      auto bound = mongodb::limits(mongodb::options(name, args));
      auto forwarded = args;
      forwarded[0] = entry.remote;
      auto result =
          entry.process->call(name, forwarded, owner,
                              parent.child(bound.timeout, "document request"));
      if (name == "close" && result.b) {
        std::lock_guard<std::mutex> lock(impl->mutex);
        impl->entries.erase(args[0].s);
      }
      return result;
    }();
  } catch (const ExecutionInterrupted &) {
    throw;
  } catch (const std::runtime_error &error) {
    const std::string message = error.what();
    if (message.rfind("SqlError: external adapter: ", 0) == 0)
      fail(message.substr(10));
    throw;
  }
}
void MongodbDriver::release_owner(uintptr_t owner) noexcept {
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
                        ExecutionControl().child(30, "document owner cleanup"));
        } catch (...) {
        }
  } catch (...) {
  }
}
} // namespace axon

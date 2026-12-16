#include "data_wire.h"
#include "diagnostic_text.h"
#include "native_driver.h"
#include "process_arguments.h"
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <iostream>
#include <map>
#include <mongoc/mongoc.h>
#include <mutex>
#include <set>
#include <thread>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif
namespace {
using namespace axon;
using namespace axon::data_wire;
namespace fs = std::filesystem;
struct Task {
  std::string id, method;
  uintptr_t owner;
  std::vector<V> args;
  std::shared_ptr<std::atomic<bool>> cancelled;
};
class Server {
  fs::path root;
  NativeMongodbDriver driver;
  std::mutex mutex;
  std::condition_variable changed;
  std::deque<Task> tasks;
  std::map<std::string, std::shared_ptr<std::atomic<bool>>> active;
  std::vector<std::thread> workers;
  bool stopping = false;
  std::atomic<bool> failed{false};
  std::string fatal_error;
  void execute() {
    for (;;) {
      Task task;
      {
        std::unique_lock<std::mutex> lock(mutex);
        changed.wait(lock, [&] { return stopping || !tasks.empty(); });
        if (tasks.empty())
          return;
        task = std::move(tasks.front());
        tasks.pop_front();
      }
      auto response = envelope();
      response.dict["id"] = str(task.id);
      try {
        V result;
        if (task.method == "release_owner") {
          driver.release_owner(task.owner);
          result = V::from(true);
        } else
          result = driver.call(
              task.method, task.args,
              std::make_shared<ExecutionControl>(task.cancelled), task.owner);
        response.dict["ok"] = V::from(true);
        response.dict["value"] = encode(result);
      } catch (const ExecutionInterrupted &error) {
        response.dict["ok"] = V::from(false);
        response.dict["kind"] = str("interrupted");
        response.dict["error"] =
            str(axon::mongodb::diagnostic_text(error.what()));
      } catch (const std::exception &error) {
        response.dict["ok"] = V::from(false);
        response.dict["kind"] = str("data");
        response.dict["error"] =
            str(axon::mongodb::diagnostic_text(error.what()));
      }
      try {
        write(root / ("response-" + task.id + ".json"), response);
      } catch (const std::exception &error) {
        std::lock_guard<std::mutex> lock(mutex);
        if (!failed.load()) {
          fatal_error = error.what();
          failed.store(true);
        }
      }
      {
        std::lock_guard<std::mutex> lock(mutex);
        active.erase(task.id);
      }
      data_wire::remove(root / ("cancel-" + task.id));
    }
  }

public:
  explicit Server(fs::path path) : root(std::move(path)) {
    try {
      for (int i = 0; i < 8; ++i)
        workers.emplace_back([this] { execute(); });
    } catch (...) {
      {
        std::lock_guard<std::mutex> lock(mutex);
        stopping = true;
      }
      changed.notify_all();
      for (auto &thread : workers)
        thread.join();
      throw;
    }
  }
  ~Server() {
    {
      std::lock_guard<std::mutex> lock(mutex);
      stopping = true;
      for (auto &task : active)
        task.second->store(true);
    }
    changed.notify_all();
    for (auto &worker : workers)
      worker.join();
  }
  void run(const std::function<bool()> &parent_alive) {
    auto ready = envelope();
    ready.dict["engine_version"] = str(std::string(mongoc_get_version()));
    ready.dict["driver"] = str("mongodb");
    ready.dict["adapter_version"] = str(AXON_MONGO_ADAPTER_VERSION);
    auto features = list();
    features.list.push_back(str("mongodb.transactions.v1"));
    features.list.push_back(str("mongodb.bulk_write.v1"));
    ready.dict["features"] = std::move(features);
    write(root / "ready.json", ready);
    while (parent_alive() && fs::exists(root) && !failed.load()) {
      std::vector<std::string> cancelled;
      {
        std::lock_guard<std::mutex> lock(mutex);
        for (auto &task : active)
          if (fs::exists(root / ("cancel-" + task.first))) {
            task.second->store(true);
            data_wire::remove(root / ("cancel-" + task.first));
          }
        for (auto it = tasks.begin(); it != tasks.end();) {
          if (it->cancelled->load()) {
            cancelled.push_back(it->id);
            active.erase(it->id);
            it = tasks.erase(it);
          } else
            ++it;
        }
      }
      for (const auto &task_id : cancelled) {
        auto response = envelope();
        response.dict["id"] = str(task_id);
        response.dict["ok"] = V::from(false);
        response.dict["kind"] = str("interrupted");
        response.dict["error"] =
            str("CancelledError: queued database request cancelled");
        write(root / ("response-" + task_id + ".json"), response);
      }
      for (const auto &file : fs::directory_iterator(root)) {
        const auto name = file.path().filename().string();
        if (name.rfind("claimed-", 0) == 0) {
          data_wire::remove(file.path());
          continue;
        }
        if (name.rfind("request-", 0) != 0 ||
            file.path().extension() != ".json")
          continue;
        const auto request_id = name.substr(8, name.size() - 8 - 5);
        (void)id(request_id);
        {
          std::lock_guard<std::mutex> lock(mutex);
          if (active.size() >= 128)
            continue;
        }
        const auto claimed = root / ("claimed-" + request_id + ".json");
        std::error_code claim_error;
        fs::rename(file.path(), claimed, claim_error);
        if (claim_error) {
          if (claim_error == std::errc::no_such_file_or_directory)
            continue;
#ifdef _WIN32
          if (claim_error.value() == ERROR_SHARING_VIOLATION ||
              claim_error.value() == ERROR_LOCK_VIOLATION ||
              claim_error.value() == ERROR_ACCESS_DENIED)
            continue;
#endif
          throw fs::filesystem_error("cannot claim database request",
                                     file.path(), claimed, claim_error);
        }
        if (fs::exists(root / ("cancel-" + request_id))) {
          auto response = envelope();
          response.dict["id"] = str(request_id);
          response.dict["ok"] = V::from(false);
          response.dict["kind"] = str("interrupted");
          response.dict["error"] =
              str("CancelledError: pending database request cancelled");
          write(root / ("response-" + request_id + ".json"), response);
          data_wire::remove(claimed);
          data_wire::remove(root / ("cancel-" + request_id));
          continue;
        }
        auto request = read(claimed);
        check_protocol(request);
        if (text(request, "id") != request_id)
          fail("request identifier mismatch");
        auto args = decode(field(request, "args"));
        if (args.kind != V::Kind::List)
          fail("invalid request arguments");
        const auto owner = id(text(request, "owner"));
        if (owner > std::numeric_limits<uintptr_t>::max())
          fail("owner identifier does not fit this adapter");
        Task task{request_id, text(request, "method"),
                  static_cast<uintptr_t>(owner), std::move(args.list),
                  std::make_shared<std::atomic<bool>>(false)};
        static const std::set<std::string> methods = {
            "connect",    "close",        "is_open",      "find",
            "find_one",   "insert_one",   "update_one",   "replace_one",
            "delete_one", "aggregate",    "create_index", "list_indexes",
            "drop_index", "release_owner", "begin", "commit", "rollback", "transaction_supported", "bulk_write"};
        if (!methods.count(task.method))
          fail("unknown database operation");
        {
          std::lock_guard<std::mutex> lock(mutex);
          if (active.size() >= 128)
            continue;
          active.emplace(request_id, task.cancelled);
          tasks.push_back(std::move(task));
        }
        data_wire::remove(claimed);
        changed.notify_one();
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    if (failed.load()) {
      std::lock_guard<std::mutex> lock(mutex);
      throw std::runtime_error("adapter response publication failed: " +
                               fatal_error);
    }
  }
};
} // namespace
int main(int argc, char **argv) {
  try {
    const auto arguments = axon::process_arguments(argc, argv);
    if (arguments.size() == 2 && arguments[1] == "--version") {
      std::cout << "axon-db-mongodb adapter " << AXON_MONGO_ADAPTER_VERSION
                << "; libmongoc " << std::string(mongoc_get_version())
                << "; protocol " << axon::data_wire::protocol << "\n";
      return 0;
    }
    if (arguments.size() != 5 || arguments[1] != "--session-dir" ||
        arguments[3] != "--parent-pid")
      throw std::runtime_error("Use axon-db-mongodb --session-dir PATH "
                               "--parent-pid PID (normally started by Axon)");
    const auto parent = axon::data_wire::id(arguments[4]);
    auto root = std::filesystem::u8path(arguments[2]);
    if (!std::filesystem::is_directory(root))
      throw std::runtime_error("database session directory is missing");
#ifdef _WIN32
    HANDLE process =
        OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(parent));
    if (!process)
      throw std::runtime_error("parent process is unavailable");
    try {
      Server server(root);
      server.run(
          [&] { return WaitForSingleObject(process, 0) == WAIT_TIMEOUT; });
    } catch (...) {
      CloseHandle(process);
      throw;
    }
    CloseHandle(process);
#else
    Server server(root);
    server.run([&] { return static_cast<uint64_t>(getppid()) == parent; });
#endif
    return 0;
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}

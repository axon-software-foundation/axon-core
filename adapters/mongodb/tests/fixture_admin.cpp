// Test-only administration of a disposable, explicitly owned MongoDB fixture.
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <mongoc/mongoc.h>
#include <string>
#include <thread>
int main(int argc, char **argv) {
  const bool replica = argc == 4 && std::string(argv[1]) == "--init-replica";
  const bool fail_commit = argc == 3 && std::string(argv[1]) == "--fail-commit";
  const bool fail_bulk_insert = argc == 3 && std::string(argv[1]) == "--fail-bulk-insert";
  const bool fail_bulk_update = argc == 3 && std::string(argv[1]) == "--fail-bulk-update";
  const bool fail_command = fail_commit || fail_bulk_insert || fail_bulk_update;
  if (!replica && !fail_command && argc != 5)
    return 2;
  const char *uri = std::getenv(argv[replica || fail_command ? 2 : 1]);
  const char *password = replica || fail_command ? nullptr : std::getenv(argv[3]);
  if (!uri || (!replica && !fail_command && !password))
    return 2;
  mongoc_init();
  auto client = mongoc_client_new(uri);
  if (!client) {
    mongoc_cleanup();
    return 2;
  }
  mongoc_client_set_error_api(client, 2);
  bson_t command = BSON_INITIALIZER, reply = BSON_INITIALIZER;
  if (replica) {
    bson_t config, members, member;
    bson_init(&config);
    bson_init(&members);
    bson_init(&member);
    BSON_APPEND_UTF8(&config, "_id", "axon_fixture");
    BSON_APPEND_INT32(&member, "_id", 0);
    BSON_APPEND_UTF8(&member, "host", argv[3]);
    BSON_APPEND_DOCUMENT(&members, "0", &member);
    BSON_APPEND_ARRAY(&config, "members", &members);
    BSON_APPEND_DOCUMENT(&command, "replSetInitiate", &config);
    bson_destroy(&member);
    bson_destroy(&members);
    bson_destroy(&config);
  } else if (fail_command) {
    bson_t mode, data, commands;
    BSON_APPEND_UTF8(&command, "configureFailPoint", "failCommand");
    bson_init(&mode);
    bson_init(&data);
    bson_init(&commands);
    BSON_APPEND_INT32(&mode, "times", fail_commit ? 2 : 1);
    BSON_APPEND_UTF8(&commands, "0", fail_commit ? "commitTransaction" : fail_bulk_insert ? "insert" : "update");
    BSON_APPEND_ARRAY(&data, "failCommands", &commands);
    BSON_APPEND_BOOL(&data, "closeConnection", true);
    BSON_APPEND_DOCUMENT(&command, "mode", &mode);
    BSON_APPEND_DOCUMENT(&command, "data", &data);
    bson_destroy(&commands);
    bson_destroy(&data);
    bson_destroy(&mode);
  } else {
    bson_t roles, role;
    BSON_APPEND_UTF8(&command, "createUser", argv[2]);
    BSON_APPEND_UTF8(&command, "pwd", password);
    bson_init(&roles);
    bson_init(&role);
    BSON_APPEND_UTF8(&role, "role", argv[4]);
    BSON_APPEND_UTF8(&role, "db", std::string(argv[4]) == "root" ? "admin" : "axon_acceptance");
    BSON_APPEND_DOCUMENT(&roles, "0", &role);
    BSON_APPEND_ARRAY(&command, "roles", &roles);
    bson_destroy(&role);
    bson_destroy(&roles);
  }
  bson_error_t error{};
  bool ok = mongoc_client_command_simple(client, "admin", &command, nullptr, &reply, &error);
  if (ok && replica) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    ok = false;
    do {
      bson_reinit(&command);
      bson_reinit(&reply);
      BSON_APPEND_INT32(&command, "hello", 1);
      bson_iter_t primary;
      if (mongoc_client_command_simple(client, "admin", &command, nullptr, &reply, &error) &&
          bson_iter_init_find(&primary, &reply, "isWritablePrimary") &&
          BSON_ITER_HOLDS_BOOL(&primary) && bson_iter_bool(&primary)) {
        ok = true;
        break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    } while (std::chrono::steady_clock::now() < deadline);
  }
  if (!ok)
    std::cerr << "Fixture administration failed: domain=" << error.domain << " code=" << error.code << '\n';
  bson_destroy(&command);
  bson_destroy(&reply);
  mongoc_client_destroy(client);
  mongoc_cleanup();
  return ok ? 0 : 1;
}

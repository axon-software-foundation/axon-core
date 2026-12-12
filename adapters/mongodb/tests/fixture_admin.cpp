// Test-only bootstrap of an isolated fixture through MongoDB's localhost
// exception.
#include <cstdlib>
#include <iostream>
#include <mongoc/mongoc.h>
#include <string>
int main(int argc, char **argv) {
  if (argc != 5)
    return 2;
  const char *password = std::getenv(argv[3]);
  if (!password)
    return 2;
  mongoc_init();
  const char *uri = std::getenv(argv[1]);
  if (!uri) {
    mongoc_cleanup();
    return 2;
  }
  auto client = mongoc_client_new(uri);
  if (!client) {
    mongoc_cleanup();
    return 2;
  }
  bson_t command = BSON_INITIALIZER, roles, role, reply = BSON_INITIALIZER;
  BSON_APPEND_UTF8(&command, "createUser", argv[2]);
  BSON_APPEND_UTF8(&command, "pwd", password);
  bson_init(&roles);
  bson_init(&role);
  BSON_APPEND_UTF8(&role, "role", argv[4]);
  BSON_APPEND_UTF8(&role, "db",
                   std::string(argv[4]) == "root" ? "admin"
                                                  : "axon_acceptance");
  BSON_APPEND_DOCUMENT(&roles, "0", &role);
  BSON_APPEND_ARRAY(&command, "roles", &roles);
  bson_error_t error{};
  const bool ok = mongoc_client_command_simple(client, "admin", &command,
                                               nullptr, &reply, &error);
  if (!ok)
    std::cerr << "Fixture bootstrap failed: domain=" << error.domain
              << " code=" << error.code << '\n';
  bson_destroy(&command);
  bson_destroy(&roles);
  bson_destroy(&role);
  bson_destroy(&reply);
  mongoc_client_destroy(client);
  mongoc_cleanup();
  return ok ? 0 : 1;
}

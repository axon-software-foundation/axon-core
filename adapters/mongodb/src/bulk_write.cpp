#include "bulk_write.h"
#include "data_wire.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <utility>

namespace axon::mongodb {
namespace {
constexpr size_t request_budget = 8U * 1024U * 1024U;
V object() {
  V v;
  v.kind = V::Kind::Dict;
  return v;
}
V list() {
  V v;
  v.kind = V::Kind::List;
  return v;
}
V number(uint64_t n) { return V::from(static_cast<double>(n)); }
void check(const std::shared_ptr<const ExecutionControl> &control) {
  if (control)
    control->check();
}
[[noreturn]] void unknown(const bson_error_t &e) {
  fail("bulk_write outcome is unknown; writes may have been applied; reconcile "
       "identifiers and do not replay "
       "(domain " +
       std::to_string(e.domain) + ", code " + std::to_string(e.code) + ")");
}
// The classic SDK aggregate can retain an earlier indexed write error while a
// later network failure stops an unordered batch. Observe command failures too;
// otherwise the aggregate alone can look like a fully acknowledged partial
// result.
class CommandMonitor {
  mongoc_client_t *client;
  static void on_failed(const mongoc_apm_command_failed_t *event) {
    auto *self = static_cast<CommandMonitor *>(
        mongoc_apm_command_failed_get_context(event));
    if (!self->failed)
      mongoc_apm_command_failed_get_error(event, &self->error);
    self->failed = true;
  }

  static bool accumulate(const bson_t *reply, const char *field,
                         uint64_t &total) {
    constexpr uint64_t exact_max = UINT64_C(9007199254740991);
    bson_iter_t value;
    if (!bson_iter_init_find(&value, reply, field) ||
        (!BSON_ITER_HOLDS_INT32(&value) && !BSON_ITER_HOLDS_INT64(&value)))
      return false;
    const auto n = bson_iter_as_int64(&value);
    if (n < 0 || static_cast<uint64_t>(n) > exact_max - total)
      return false;
    total += static_cast<uint64_t>(n);
    return true;
  }
  static void on_succeeded(const mongoc_apm_command_succeeded_t *event) {
    auto *self = static_cast<CommandMonitor *>(
        mongoc_apm_command_succeeded_get_context(event));
    const char *name = mongoc_apm_command_succeeded_get_command_name(event);
    const bson_t *reply = mongoc_apm_command_succeeded_get_reply(event);
    // Command callbacks never throw across the C ABI. Read original server
    // counts before the classic SDK folds them into its 32-bit aggregate
    // counters.
    bool valid = true;
    if (std::strcmp(name, "insert") == 0) {
      valid = accumulate(reply, "n", self->inserted);
    } else if (std::strcmp(name, "update") == 0) {
      valid = accumulate(reply, "n", self->updated);
      valid = accumulate(reply, "nModified", self->modified) && valid;
    } else if (std::strcmp(name, "delete") == 0) {
      valid = accumulate(reply, "n", self->deleted);
    } else
      return;
    ++self->commands;
    self->invalid_counts = self->invalid_counts || !valid;
  }

public:
  bool failed = false, invalid_counts = false;
  size_t commands = 0;
  uint64_t inserted = 0, updated = 0, modified = 0, deleted = 0;
  bson_error_t error{};
  explicit CommandMonitor(mongoc_client_t *value) : client(value) {
    std::unique_ptr<mongoc_apm_callbacks_t,
                    decltype(&mongoc_apm_callbacks_destroy)>
        callbacks(mongoc_apm_callbacks_new(), &mongoc_apm_callbacks_destroy);
    mongoc_apm_set_command_failed_cb(callbacks.get(), on_failed);
    mongoc_apm_set_command_succeeded_cb(callbacks.get(), on_succeeded);
    if (!mongoc_client_set_apm_callbacks(client, callbacks.get(), this))
      fail("cannot supervise bulk_write command outcomes before dispatch");
  }
  ~CommandMonitor() {
    mongoc_client_set_apm_callbacks(client, nullptr, nullptr);
  }
};
void forbid_code(const V &v) {
  if (v.kind == V::Kind::Dict) {
    for (const auto &item : v.dict) {
      if (item.first == "$where" || item.first == "$function" ||
          item.first == "$accumulator")
        fail("bulk_write server-side code is unsupported");
      forbid_code(item.second);
    }
  } else if (v.kind == V::Kind::List) {
    for (const auto &item : v.list)
      forbid_code(item);
  }
}
const V &required(const V &v, const char *name) {
  const auto found = v.dict.find(name);
  if (found == v.dict.end() || found->second.kind != V::Kind::Dict)
    fail(std::string("bulk_write requires a dictionary ") + name);
  return found->second;
}
V id_from_bson(const bson_t *document, bool canonical) {
  bson_iter_t id;
  if (!bson_iter_init_find(&id, document, "_id"))
    fail("bulk_write missing identifier");
  Bson wrapper(bson_new());
  BSON_APPEND_VALUE(wrapper.get(), "id", bson_iter_value(&id));
  return from_bson(wrapper.get(), canonical).dict.at("id");
}
V indexed_id(size_t index, const V &id) {
  V item = object();
  item.dict["index"] = number(index);
  item.dict["id"] = id;
  return item;
}
size_t integer(const bson_t *doc, const char *key, size_t maximum,
               const bson_error_t &e) {
  bson_iter_t field;
  if (!bson_iter_init_find(&field, doc, key) ||
      (!BSON_ITER_HOLDS_INT32(&field) && !BSON_ITER_HOLDS_INT64(&field)))
    unknown(e);
  const auto n = bson_iter_as_int64(&field);
  if (n < 0 || static_cast<uint64_t>(n) > maximum)
    unknown(e);
  return static_cast<size_t>(n);
}
bool nonempty_array(const bson_t *doc, const char *key, const bson_error_t &e) {
  bson_iter_t field, entries;
  if (!bson_iter_init_find(&field, doc, key))
    return false;
  if (!BSON_ITER_HOLDS_ARRAY(&field) || !bson_iter_recurse(&field, &entries))
    unknown(e);
  return bson_iter_next(&entries);
}
} // namespace

BulkResult execute_bulk(mongoc_client_t *client,
                        mongoc_collection_t *collection, const V &operations,
                        const bson_t *session_options, const Options &limits,
                        bool ordered, bool in_transaction,
                        std::shared_ptr<const ExecutionControl> control) {
  if (operations.kind != V::Kind::List || operations.list.empty() ||
      operations.list.size() > max_bulk_operations)
    fail("bulk_write requires 1..1000 operation descriptors");
  const size_t total = operations.list.size();
  if (total > limits.rows)
    fail("bulk_write operation metadata exceeds max_rows before dispatch");
  Bson options(bson_copy(session_options));
  BSON_APPEND_BOOL(options.get(), "ordered", ordered);
  std::unique_ptr<mongoc_bulk_operation_t,
                  decltype(&mongoc_bulk_operation_destroy)>
      bulk(mongoc_collection_create_bulk_operation_with_opts(collection,
                                                             options.get()),
           &mongoc_bulk_operation_destroy);
  if (!bulk)
    fail("cannot create bulk_write operation");
  std::map<size_t, V> insert_ids;
  std::set<size_t> upsert_indexes;
  size_t bytes = 0, metadata = 1024 + total * 512;
  for (size_t index = 0; index < total; ++index) {
    check(control);
    const auto &descriptor = operations.list[index];
    if (descriptor.kind != V::Kind::Dict || descriptor.dict.size() != 1)
      fail("bulk_write each descriptor must have exactly one operation");
    const auto &method = descriptor.dict.begin()->first;
    const auto &body = descriptor.dict.begin()->second;
    const bool insert = method == "insert_one",
               update = method == "update_one" || method == "update_many",
               replace = method == "replace_one",
               erase = method == "delete_one" || method == "delete_many";
    if ((!insert && !update && !replace && !erase) ||
        body.kind != V::Kind::Dict)
      fail("unsupported bulk_write operation or descriptor type");
    for (const auto &item : body.dict) {
      const bool valid = (insert && item.first == "document") ||
                         (!insert && item.first == "filter") ||
                         (update && item.first == "update") ||
                         (replace && item.first == "replacement") ||
                         ((update || replace) && item.first == "upsert");
      if (!valid)
        fail("unknown bulk_write descriptor field " + item.first);
    }
    Bson operation_options(bson_new());
    bool upsert = false;
    auto found_upsert = body.dict.find("upsert");
    if (found_upsert != body.dict.end()) {
      if (found_upsert->second.kind != V::Kind::Bool)
        fail("bulk_write upsert must be bool");
      upsert = found_upsert->second.b;
      if (upsert && !limits.canonical)
        fail("bulk_write upsert requires canonical_ejson encoding");
    }
    if (update || replace)
      BSON_APPEND_BOOL(operation_options.get(), "upsert", upsert);
    Bson filter, document;
    if (!insert) {
      const auto &raw_filter = required(body, "filter");
      forbid_code(raw_filter);
      filter = to_bson(raw_filter, limits.canonical);
      bytes += filter->len;
    }
    if (!erase) {
      const auto &raw_document = required(body, insert   ? "document"
                                                : update ? "update"
                                                         : "replacement");
      if (update || replace)
        forbid_code(raw_document);
      if ((insert && !limits.canonical) || replace)
        if (!raw_document.dict.count("_id"))
          fail("bulk_write native inserts and replacements require an explicit "
               "_id");
      document = to_bson(raw_document, limits.canonical);
      if (insert) {
        bson_iter_t id;
        if (!bson_iter_init_find(&id, document.get(), "_id")) {
          bson_oid_t generated;
          bson_oid_init(&generated, nullptr);
          BSON_APPEND_OID(document.get(), "_id", &generated);
        }
        auto value = id_from_bson(document.get(), limits.canonical);
        metadata += json_stringify(data_wire::encode(value), 0).size();
        insert_ids.emplace(index, std::move(value));
      }
      bytes += document->len;
    }
    bytes += 128;
    if (bytes > request_budget)
      fail("bulk_write BSON request exceeds 8 MiB before dispatch");
    if (upsert) {
      upsert_indexes.insert(index);
      // Reserve enough for even an exact identifier supplied by the
      // filter/update.
      metadata += json_stringify(data_wire::encode(body), 0).size();
    }
    if (metadata > limits.bytes)
      fail("bulk_write metadata exceeds max_bytes before dispatch");
    bson_error_t error{};
    bool added = false;
    if (insert)
      added = mongoc_bulk_operation_insert_with_opts(
          bulk.get(), document.get(), operation_options.get(), &error);
    else if (method == "delete_many")
      added = mongoc_bulk_operation_remove_many_with_opts(
          bulk.get(), filter.get(), operation_options.get(), &error);
    else if (erase)
      added = mongoc_bulk_operation_remove_one_with_opts(
          bulk.get(), filter.get(), operation_options.get(), &error);
    else if (replace)
      added = mongoc_bulk_operation_replace_one_with_opts(
          bulk.get(), filter.get(), document.get(), operation_options.get(),
          &error);
    else if (method == "update_many")
      added = mongoc_bulk_operation_update_many_with_opts(
          bulk.get(), filter.get(), document.get(), operation_options.get(),
          &error);
    else
      added = mongoc_bulk_operation_update_one_with_opts(
          bulk.get(), filter.get(), document.get(), operation_options.get(),
          &error);
    if (!added)
      fail("bulk_write invalid descriptor at index " + std::to_string(index) +
           " (domain " + std::to_string(error.domain) + ", code " +
           std::to_string(error.code) + ")");
  }
  // All local descriptors, SDK validation and conservative metadata budgets
  // pass before the first write is sent. Execute exactly once: no application
  // replay.
  check(control);
  Bson reply(bson_new());
  bson_error_t error{};
  CommandMonitor monitor(client);
  const auto server =
      mongoc_bulk_operation_execute(bulk.get(), reply.get(), &error);
  check(control);
  if (monitor.failed)
    unknown(monitor.error);
  if (monitor.invalid_counts || monitor.commands == 0)
    unknown(error);
  try {
    if (nonempty_array(reply.get(), "writeConcernErrors", error) ||
        nonempty_array(reply.get(), "errorReplies", error))
      unknown(error);
    V out = object(), errors = list(), completed = list(), skipped = list(),
      inserted_ids = list(), upserted_ids = list();
    std::set<size_t> failed;
    bson_iter_t field, elements;
    if (!bson_iter_init_find(&field, reply.get(), "writeErrors") ||
        !BSON_ITER_HOLDS_ARRAY(&field) || !bson_iter_recurse(&field, &elements))
      unknown(error);
    while (bson_iter_next(&elements)) {
      if (!BSON_ITER_HOLDS_DOCUMENT(&elements))
        unknown(error);
      const uint8_t *data;
      uint32_t length;
      bson_iter_document(&elements, &length, &data);
      Bson entry(bson_new_from_data(data, length));
      if (!entry.get())
        unknown(error);
      auto index = integer(entry.get(), "index", total - 1, error);
      auto code = integer(entry.get(), "code", UINT32_MAX, error);
      if (!failed.insert(index).second)
        unknown(error);
      V item = object();
      item.dict["index"] = number(index);
      item.dict["code"] = number(code);
      errors.list.push_back(std::move(item));
    }
    std::sort(errors.list.begin(), errors.list.end(),
              [](const V &a, const V &b) {
                return a.dict.at("index").n < b.dict.at("index").n;
              });
    if ((!server && failed.empty()) || (server && !failed.empty()) ||
        (ordered && failed.size() > 1))
      unknown(error);
    const size_t stop = ordered && !failed.empty() ? *failed.begin() : total;
    for (size_t i = 0; i < total; ++i) {
      if (i > stop)
        skipped.list.push_back(number(i));
      else if (!failed.count(i)) {
        completed.list.push_back(number(i));
        const auto id = insert_ids.find(i);
        if (id != insert_ids.end())
          inserted_ids.list.push_back(indexed_id(i, id->second));
      }
    }
    if (bson_iter_init_find(&field, reply.get(), "upserted")) {
      if (!BSON_ITER_HOLDS_ARRAY(&field) ||
          !bson_iter_recurse(&field, &elements))
        unknown(error);
      std::set<size_t> seen;
      while (bson_iter_next(&elements)) {
        if (!BSON_ITER_HOLDS_DOCUMENT(&elements))
          unknown(error);
        const uint8_t *data;
        uint32_t length;
        bson_iter_document(&elements, &length, &data);
        Bson entry(bson_new_from_data(data, length));
        if (!entry.get())
          unknown(error);
        const auto index = integer(entry.get(), "index", total - 1, error);
        if (!upsert_indexes.count(index) || failed.count(index) ||
            index > stop || !seen.insert(index).second)
          unknown(error);
        upserted_ids.list.push_back(
            indexed_id(index, id_from_bson(entry.get(), limits.canonical)));
      }
    }
    std::sort(upserted_ids.list.begin(), upserted_ids.list.end(),
              [](const V &a, const V &b) {
                return a.dict.at("index").n < b.dict.at("index").n;
              });
    const uint64_t nupserted = integer(reply.get(), "nUpserted", total, error);
    if (nupserted > monitor.updated)
      unknown(error);
    const uint64_t ninserted = monitor.inserted,
                   nmatched = monitor.updated - nupserted,
                   nmodified = monitor.modified, nremoved = monitor.deleted;
    if (ninserted != inserted_ids.list.size() ||
        nupserted != upserted_ids.list.size() || nmodified > nmatched)
      unknown(error);
    out.dict["ok"] = V::from(failed.empty());
    out.dict["acknowledged"] = V::from(true);
    out.dict["ordered"] = V::from(ordered);
    out.dict["operation_count"] = number(total);
    out.dict["inserted_count"] = number(ninserted);
    out.dict["matched_count"] = number(nmatched);
    out.dict["modified_count"] = number(nmodified);
    out.dict["deleted_count"] = number(nremoved);
    out.dict["upserted_count"] = number(nupserted);
    out.dict["write_errors"] = std::move(errors);
    out.dict["completed_indexes"] = std::move(completed);
    out.dict["skipped_indexes"] = std::move(skipped);
    out.dict["inserted_ids"] = std::move(inserted_ids);
    out.dict["upserted_ids"] = std::move(upserted_ids);
    out.dict["in_transaction"] = V::from(in_transaction);
    out.dict["transaction_failed"] = V::from(in_transaction && !failed.empty());
    if (json_stringify(data_wire::encode(out), 0).size() > limits.bytes)
      unknown(error);
    return {std::move(out), !failed.empty()};
  } catch (const ExecutionInterrupted &) {
    throw;
  } catch (const std::exception &) {
    // Parsing/conversion/budget failures after dispatch cannot promise no
    // writes.
    unknown(error);
  }
}
} // namespace axon::mongodb

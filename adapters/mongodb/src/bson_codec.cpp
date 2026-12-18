#include "bson_codec.h"
#include "document_io.h"
#include <limits>
#include <set>
namespace axon::mongodb {
namespace {
constexpr size_t request_limit = 8U * 1024U * 1024U;
void validate(const V &v, unsigned depth, bool canonical,
              const std::string &parent = "") {
  if (depth > 20)
    fail("document nesting exceeds 20 levels");
  if (v.kind == V::Kind::Database || v.kind == V::Kind::Collection || v.kind == V::Kind::Context || v.kind == V::Kind::CollectionHandle || v.kind == V::Kind::Embedding || v.kind == V::Kind::EmbeddingClient)
    fail("database declarations are configuration, not BSON document values");
  if (v.kind == V::Kind::Number &&
      (!std::isfinite(v.n) || (canonical && parent != "$timestamp" &&
                               parent != "$minKey" && parent != "$maxKey")))
    fail("canonical numbers require explicit EJSON wrappers; native numbers "
         "must be finite");
  if (v.kind == V::Kind::String &&
      (v.s.size() > request_limit ||
       !bson_utf8_validate(v.s.data(), v.s.size(), true)))
    fail("invalid UTF-8 or oversized string");
  if (v.kind == V::Kind::Bytes && (canonical || v.bytes.size() > request_limit))
    fail("canonical binary requires an EJSON wrapper; native binary exceeds "
         "the limit");
  if (v.kind == V::Kind::Dict) {
    static const std::set<std::string> wrappers = {
        "$oid",        "$date",         "$numberInt",
        "$numberLong", "$numberDouble", "$numberDecimal",
        "$binary",     "$timestamp",    "$regularExpression",
        "$minKey",     "$maxKey"};
    for (const auto &item : v.dict) {
      if (item.first.size() > request_limit ||
          item.first.find('\0') != std::string::npos ||
          !bson_utf8_validate(item.first.data(), item.first.size(), false))
        fail("invalid document key");
      if (canonical && wrappers.count(item.first) && v.dict.size() != 1)
        fail("ambiguous EJSON wrapper");
      if (canonical &&
          (item.first == "$code" || item.first == "$symbol" ||
           item.first == "$undefined" || item.first == "$dbPointer"))
        fail("unsupported legacy or code EJSON type");
      validate(item.second, depth + 1, canonical,
               item.first == "t" || item.first == "i" ? parent : item.first);
    }
  } else if (v.kind == V::Kind::List) {
    for (const auto &item : v.list)
      validate(item, depth + 1, canonical);
  }
}
void append(bson_t *out, const std::string &key, const V &v) {
  const auto k = key.c_str();
  const int len = static_cast<int>(key.size());
  bool ok = false;
  switch (v.kind) {
  case V::Kind::Collection:
  case V::Kind::Context:
  case V::Kind::CollectionHandle:
  case V::Kind::Embedding:
  case V::Kind::EmbeddingClient:
  case V::Kind::Database:
    fail("database declarations are configuration, not BSON document values");
  case V::Kind::Null:
    ok = bson_append_null(out, k, len);
    break;
  case V::Kind::Bool:
    ok = bson_append_bool(out, k, len, v.b);
    break;
  case V::Kind::Number:
    ok = bson_append_double(out, k, len, v.n);
    break;
  case V::Kind::String:
    ok =
        bson_append_utf8(out, k, len, v.s.data(), static_cast<int>(v.s.size()));
    break;
  case V::Kind::Bytes:
    ok = bson_append_binary(out, k, len, BSON_SUBTYPE_BINARY, v.bytes.data(),
                            static_cast<uint32_t>(v.bytes.size()));
    break;
  case V::Kind::Dict:
  case V::Kind::List: {
    Bson child(bson_new());
    const bool array = v.kind == V::Kind::List;
    if (array) {
      for (size_t i = 0; i < v.list.size(); ++i)
        append(child.get(), std::to_string(i), v.list[i]);
    } else {
      for (const auto &item : v.dict)
        append(child.get(), item.first, item.second);
    }
    ok = array ? bson_append_array(out, k, len, child.get())
               : bson_append_document(out, k, len, child.get());
    break;
  }
  }
  if (!ok || out->len > request_limit)
    fail("document exceeds request byte limit or cannot be encoded");
}
V native(const bson_t *document, bool array, unsigned depth) {
  if (depth > 20)
    fail("result nesting exceeds 20 levels");
  V result;
  result.kind = array ? V::Kind::List : V::Kind::Dict;
  bson_iter_t it;
  if (!bson_iter_init(&it, document))
    fail("invalid BSON result");
  while (bson_iter_next(&it)) {
    const std::string key = bson_iter_key(&it);
    V value;
    switch (bson_iter_type(&it)) {
    case BSON_TYPE_NULL:
      break;
    case BSON_TYPE_BOOL:
      value = V::from(bson_iter_bool(&it));
      break;
    case BSON_TYPE_INT32:
      value = V::from(static_cast<double>(bson_iter_int32(&it)));
      break;
    case BSON_TYPE_INT64: {
      const auto n = bson_iter_int64(&it);
      if (n > INT64_C(9007199254740991) || n < -INT64_C(9007199254740991))
        fail("exact int64 requires canonical_ejson encoding");
      value = V::from(static_cast<double>(n));
      break;
    }
    case BSON_TYPE_DOUBLE: {
      const auto n = bson_iter_double(&it);
      if (!std::isfinite(n))
        fail("non-finite result requires canonical_ejson encoding");
      value = V::from(n);
      break;
    }
    case BSON_TYPE_UTF8: {
      uint32_t length = 0;
      auto s = bson_iter_utf8(&it, &length);
      value = V::from(std::string(s, length));
      break;
    }
    case BSON_TYPE_BINARY: {
      bson_subtype_t type;
      uint32_t length;
      const uint8_t *bytes;
      bson_iter_binary(&it, &type, &length, &bytes);
      if (type != BSON_SUBTYPE_BINARY)
        fail("binary subtype requires canonical_ejson encoding");
      value.kind = V::Kind::Bytes;
      if (length)
        value.bytes.assign(bytes, bytes + length);
      break;
    }
    case BSON_TYPE_DOCUMENT:
    case BSON_TYPE_ARRAY: {
      const bool list = bson_iter_type(&it) == BSON_TYPE_ARRAY;
      uint32_t length;
      const uint8_t *data;
      if (list)
        bson_iter_array(&it, &length, &data);
      else
        bson_iter_document(&it, &length, &data);
      bson_t child;
      if (!bson_init_static(&child, data, length))
        fail("invalid nested BSON");
      value = native(&child, list, depth + 1);
      break;
    }
    default:
      fail("BSON type requires canonical_ejson encoding");
    }
    if (array) {
      if (key != std::to_string(result.list.size()))
        fail("invalid BSON array keys");
      result.list.push_back(std::move(value));
    } else if (!result.dict.emplace(key, std::move(value)).second)
      fail("duplicate BSON document key");
  }
  return result;
}
void inspect(const bson_t *document, unsigned depth, bool array = false) {
  if (depth > 20)
    fail("BSON nesting exceeds 20 levels");
  std::set<std::string> keys;
  bson_iter_t it;
  bson_iter_init(&it, document);
  size_t position = 0;
  static const std::set<std::string> reserved = {
      "$oid",        "$date",         "$numberInt",
      "$numberLong", "$numberDouble", "$numberDecimal",
      "$binary",     "$timestamp",    "$regularExpression",
      "$minKey",     "$maxKey"};
  while (bson_iter_next(&it)) {
    const std::string key = bson_iter_key(&it);
    if (array && key != std::to_string(position++))
      fail("invalid BSON array keys");
    if (!array && reserved.count(key))
      fail("literal BSON document collides with canonical EJSON wrapper");
    if (!keys.insert(bson_iter_key(&it)).second)
      fail("duplicate BSON document key");
    auto type = bson_iter_type(&it);
    if (type == BSON_TYPE_CODE || type == BSON_TYPE_CODEWSCOPE ||
        type == BSON_TYPE_DBPOINTER || type == BSON_TYPE_SYMBOL ||
        type == BSON_TYPE_UNDEFINED)
      fail("unsupported legacy or code BSON type");
    if (type == BSON_TYPE_DOCUMENT || type == BSON_TYPE_ARRAY) {
      uint32_t n;
      const uint8_t *data;
      if (type == BSON_TYPE_ARRAY)
        bson_iter_array(&it, &n, &data);
      else
        bson_iter_document(&it, &n, &data);
      bson_t child;
      if (!bson_init_static(&child, data, n))
        fail("invalid nested BSON");
      inspect(&child, depth + 1, type == BSON_TYPE_ARRAY);
    }
  }
}
} // namespace
Bson to_bson(const V &v, bool canonical) {
  if (v.kind != V::Kind::Dict)
    fail("document/filter must be a dictionary");
  validate(v, 0, canonical);
  Bson result;
  if (canonical) {
    const auto json = json_stringify(v);
    if (json.size() > request_limit)
      fail("document exceeds request byte limit");
    bson_error_t error{};
    result.reset(
        bson_new_from_json(reinterpret_cast<const uint8_t *>(json.data()),
                           static_cast<ssize_t>(json.size()), &error));
    if (!result)
      fail("invalid canonical EJSON document");
    inspect(result.get(), 0);
  } else {
    result.reset(bson_new());
    for (const auto &item : v.dict)
      append(result.get(), item.first, item.second);
  }
  if (result->len > request_limit)
    fail("document exceeds request byte limit");
  return result;
}
V from_bson(const bson_t *document, bool canonical) {
  bson_error_t error{};
  const auto flags = static_cast<bson_validate_flags_t>(
      BSON_VALIDATE_UTF8 | BSON_VALIDATE_UTF8_ALLOW_NULL);
  if (!bson_validate_with_error(document, flags, &error))
    fail("invalid BSON result UTF-8/structure");
  if (!canonical)
    return native(document, false, 0);
  inspect(document, 0);
  size_t length = 0;
  char *json = bson_as_canonical_extended_json(document, &length);
  if (!json)
    fail("cannot encode canonical BSON result");
  struct Free {
    char *p;
    ~Free() { bson_free(p); }
  } guard{json};
  return json_parse(std::string(json, length));
}
} // namespace axon::mongodb

#include "bson_codec.h"
#include "document_io.h"
#include <functional>
#include <iostream>
using namespace axon;
using namespace axon::mongodb;
void require(bool ok) {
  if (!ok)
    throw std::runtime_error("codec assertion failed");
}
void rejects(const std::function<void()> &action) {
  try {
    action();
  } catch (const std::runtime_error &e) {
    if (std::string(e.what()).rfind("DataError: mongodb:", 0) == 0)
      return;
    throw;
  }
  throw std::runtime_error("expected codec rejection");
}
int main() {
  try {
    V data = json_parse(
        R"({"null":null,"false":false,"n":42,"s":"a\u0000b","rows":[{},[],{"name":"niño"}]})");
    V bytes;
    bytes.kind = V::Kind::Bytes;
    bytes.bytes = {0, 255, 1};
    data.dict["bytes"] = bytes;
    V declaration;
    declaration.kind = V::Kind::Database;
    declaration.declaration = std::make_shared<DatabaseDeclaration>();
    V resource_document;
    resource_document.kind = V::Kind::Dict;
    resource_document.dict["resource"] = declaration;
    rejects([&] { to_bson(resource_document, false); });
    rejects([&] { to_bson(resource_document, true); });
    for (auto kind : {V::Kind::Embedding, V::Kind::EmbeddingClient, V::Kind::Collection, V::Kind::Context, V::Kind::CollectionHandle}) {
      V resource;
      resource.kind = kind;
      resource_document.dict["resource"] = resource;
      rejects([&] { to_bson(resource_document, false); });
      rejects([&] { to_bson(resource_document, true); });
    }
    auto encoded = to_bson(data, false);
    auto decoded = from_bson(encoded.get(), false);
    require(decoded.dict.at("bytes").bytes == bytes.bytes);
    decoded.dict.erase("bytes");
    data.dict.erase("bytes");
    require(json_stringify(data) == json_stringify(decoded));
    auto canonical = json_parse(
        R"({"long":{"$numberLong":"9223372036854775807"},"decimal":{"$numberDecimal":"123.4500"},"id":{"$oid":"507f1f77bcf86cd799439011"},"date":{"$date":{"$numberLong":"-1"}},"binary":{"$binary":{"base64":"AAECAwQFBgcICQoLDA0ODw==","subType":"04"}},"double":{"$numberDouble":"NaN"},"timestamp":{"$timestamp":{"t":1,"i":2}}})");
    auto bson = to_bson(canonical, true);
    auto restored = from_bson(bson.get(), true);
    require(json_stringify(canonical) == json_stringify(restored));
    rejects([&] { from_bson(bson.get(), false); });
    rejects([&] { to_bson(json_parse(R"({"n":42})"), true); });
    rejects([&] { to_bson(json_parse(R"({"x":{"$oid":"bad"}})"), true); });
    rejects([&] {
      to_bson(json_parse(
                  R"({"x":{"$oid":"507f1f77bcf86cd799439011","extra":true}})"),
              true);
    });
    rejects([&] { to_bson(json_parse(R"({"x":{"$code":"danger"}})"), true); });
    V key = json_parse(R"({"a\u0000b":1})");
    rejects([&] { to_bson(key, false); });
    V invalid = V::from(std::string("\xFF", 1));
    data.dict["invalid"] = invalid;
    rejects([&] { to_bson(data, false); });
    Bson duplicates(bson_new());
    BSON_APPEND_INT32(duplicates.get(), "x", 1);
    BSON_APPEND_INT32(duplicates.get(), "x", 2);
    rejects([&] { from_bson(duplicates.get(), false); });
    rejects([&] { from_bson(duplicates.get(), true); });
    Bson long_value(bson_new());
    BSON_APPEND_INT64(long_value.get(), "x", INT64_C(9007199254740991));
    require(from_bson(long_value.get(), false).dict.at("x").n ==
            9007199254740991.0);
    Bson too_long(bson_new());
    BSON_APPEND_INT64(too_long.get(), "x", INT64_C(9007199254740992));
    rejects([&] { from_bson(too_long.get(), false); });
    V literal = json_parse(R"({"field":{"$oid":"507f1f77bcf86cd799439011"}})");
    auto literal_bson = to_bson(literal, false);
    require(from_bson(literal_bson.get(), false).dict.at("field").kind ==
            V::Kind::Dict);
    rejects([&] { from_bson(literal_bson.get(), true); });
    V nested;
    nested.kind = V::Kind::Dict;
    for (int depth = 0; depth < 22; ++depth) {
      V parent;
      parent.kind = V::Kind::Dict;
      parent.dict["next"] = nested;
      nested = std::move(parent);
    }
    rejects([&] { to_bson(nested, false); });
    V oversized;
    oversized.kind = V::Kind::Dict;
    oversized.dict["text"] = V::from(std::string(8 * 1024 * 1024 + 1, 'x'));
    rejects([&] { to_bson(oversized, false); });
    std::cout << "PASS BSON native/canonical types, exact values and malformed "
                 "rejection\n";
    return 0;
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}

#pragma once
#include "mongodb_config.h"
#include <bson/bson.h>
#include <memory>
namespace axon::mongodb {
// bson_t has an alignment attribute; a concrete owner avoids dropping it in a
// template argument.
class Bson {
  bson_t *value = nullptr;

public:
  explicit Bson(bson_t *p = nullptr) : value(p) {}
  ~Bson() {
    if (value)
      bson_destroy(value);
  }
  Bson(const Bson &) = delete;
  Bson &operator=(const Bson &) = delete;
  Bson(Bson &&other) noexcept : value(other.value) { other.value = nullptr; }
  Bson &operator=(Bson &&other) noexcept {
    if (this != &other) {
      reset(other.value);
      other.value = nullptr;
    }
    return *this;
  }
  bson_t *get() const { return value; }
  bson_t *operator->() const { return value; }
  explicit operator bool() const { return value != nullptr; }
  void reset(bson_t *p = nullptr) {
    if (value)
      bson_destroy(value);
    value = p;
  }
};
Bson to_bson(const V &value, bool canonical);
V from_bson(const bson_t *document, bool canonical);
} // namespace axon::mongodb

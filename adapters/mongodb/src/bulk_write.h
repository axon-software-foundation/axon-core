#pragma once
#include "bson_codec.h"
#include "execution_control.h"
#include <mongoc/mongoc.h>

namespace axon::mongodb {
struct BulkResult {
  V value;
  bool write_errors = false;
};
BulkResult execute_bulk(mongoc_client_t *, mongoc_collection_t *, const V &,
                        const bson_t *, const Options &, bool, bool,
                        std::shared_ptr<const ExecutionControl>);
} // namespace axon::mongodb

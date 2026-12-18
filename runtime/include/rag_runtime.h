#pragma once
#include "embedding_client.h"
#include <mutex>

namespace axon {
struct RagProfile {
  std::string name;
  AxonValue attributes;
};
class RagStore;
inline bool rag_resource(const AxonValue &v) {
  using K = AxonValue::Kind;
  return v.kind == K::Collection || v.kind == K::Context ||
         v.kind == K::CollectionHandle;
}
class RagRuntime {
public:
  RagRuntime();
  ~RagRuntime();
  static AxonValue profile(AxonValue::Kind kind, const std::string &name,
                           const AxonValue &attrs);
  AxonValue call(const std::string &module, const std::string &operation,
                 const std::vector<AxonValue> &args,
                 EmbeddingRuntime &embeddings,
                 std::shared_ptr<const ExecutionControl> control,
                 uintptr_t owner);
  void release_owner(uintptr_t owner) noexcept;

private:
  std::shared_ptr<int> identity = std::make_shared<int>(0);
  std::mutex mutex;
  std::vector<std::weak_ptr<RagStore>> stores;
};
} // namespace axon

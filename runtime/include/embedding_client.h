#pragma once
#include "../interfaces/interfaces.hpp"
#include <mutex>
namespace axon {
struct EmbeddingProfile {
  std::string name;
  std::unordered_map<std::string, AxonValue> attributes;
};
class EmbeddingClient;
class EmbeddingRuntime {
public:
  EmbeddingRuntime();
  ~EmbeddingRuntime();
  EmbeddingRuntime(const EmbeddingRuntime &) = delete;
  EmbeddingRuntime &operator=(const EmbeddingRuntime &) = delete;
  static AxonValue profile(const std::string &name,
                           const AxonValue &attributes);
  AxonValue call(const std::string &operation,
                 const std::vector<AxonValue> &args,
                 std::shared_ptr<const ExecutionControl> control,
                 uintptr_t owner);
  void release_owner(uintptr_t owner) noexcept;
  bool matches_profile(const AxonValue& client,const AxonValue& profile) const;

private:
  std::shared_ptr<int> identity = std::make_shared<int>(0);
  std::mutex mutex;
  std::vector<std::weak_ptr<EmbeddingClient>> clients;
};
} // namespace axon

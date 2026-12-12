#pragma once
#include "data_driver.h"
namespace axon {
class NativeMongodbDriver {
public:
  NativeMongodbDriver();
  ~NativeMongodbDriver();
  AxonValue call(const std::string &, const std::vector<AxonValue> &,
                 std::shared_ptr<const ExecutionControl>, uintptr_t);
  void release_owner(uintptr_t) noexcept {}

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};
} // namespace axon

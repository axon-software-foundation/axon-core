#pragma once
#include "data_driver.h"
namespace axon {
class NativePostgresqlDriver final : public DataDriver {
public:
  DataCapabilities capabilities() const noexcept override {
    return {true, true, true, true, true, false, true};
  }
  NativePostgresqlDriver();
  ~NativePostgresqlDriver() override;
  AxonValue call(const std::string &, const std::vector<AxonValue> &,
                 std::shared_ptr<const ExecutionControl>, uintptr_t) override;
  void release_owner(uintptr_t) noexcept override;
  static void validate_config(const AxonValue &, bool = false);

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};
} // namespace axon

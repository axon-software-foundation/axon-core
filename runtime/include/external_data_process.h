#pragma once
#include "interfaces.hpp"
#include <memory>
#include <string>
namespace axon {
// One external adapter process per interpreter family/executable. Requests can
// run concurrently; every request has its own atomic message and cancellation.
std::string resolve_data_executable(const std::string& executable);
class ExternalDataProcess {
public:
    ExternalDataProcess(const std::string& executable,const std::string& driver,const ExecutionControl& control);
    ~ExternalDataProcess();
    ExternalDataProcess(const ExternalDataProcess&)=delete;
    ExternalDataProcess& operator=(const ExternalDataProcess&)=delete;
    AxonValue call(const std::string&,const std::vector<AxonValue>&,uintptr_t,const ExecutionControl&);
    bool alive() const;
    bool supports(const std::string& feature) const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}

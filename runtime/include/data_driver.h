#pragma once
#include "interfaces.hpp"
#include "execution_control.h"
#include <memory>
#include <cstdint>

namespace axon {
// Driver implementations own embedded or external resources; the facade owns public handles/names.
struct DataCapabilities {
    bool sql=false,transactions=false,bound_parameters=false,query_limits=false,cancellation=false,parquet=false,savepoints=false;
    bool documents=false,aggregation=false,bulk_write=false,indexes=false,canonical_ejson=false,change_streams=false;
};
class DataDriver {
public:
    virtual ~DataDriver()=default;
    virtual DataCapabilities capabilities() const noexcept=0;
    virtual const char* execution_mode() const noexcept {return "embedded";}
    virtual AxonValue call(const std::string&,const std::vector<AxonValue>&,
                          std::shared_ptr<const ExecutionControl>,uintptr_t)=0;
    virtual void release_owner(uintptr_t) noexcept=0;
};
class SqliteDriver final:public DataDriver {
public:
    DataCapabilities capabilities() const noexcept override {return {true,true,true,true,true,false,true};}
    SqliteDriver();
    ~SqliteDriver() override;
    AxonValue call(const std::string&,const std::vector<AxonValue>&,
                   std::shared_ptr<const ExecutionControl>,uintptr_t) override;
    void release_owner(uintptr_t) noexcept override;
    static void validate_config(const AxonValue&,bool=false);
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
class DuckdbDriver final:public DataDriver {
public:
    const char* execution_mode() const noexcept override {return "external_process";}
    DataCapabilities capabilities() const noexcept override {return {true,true,true,true,true,true,false};}
    DuckdbDriver();
    ~DuckdbDriver() override;
    AxonValue call(const std::string&,const std::vector<AxonValue>&,
                   std::shared_ptr<const ExecutionControl>,uintptr_t) override;
    void release_owner(uintptr_t) noexcept override;
    static void validate_config(const AxonValue&,bool=false);
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
class PostgresqlDriver final:public DataDriver {
public:
    const char* execution_mode() const noexcept override {return "external_process";}
    DataCapabilities capabilities() const noexcept override {return {true,true,true,true,true,false,true};}
    PostgresqlDriver();
    ~PostgresqlDriver() override;
    AxonValue call(const std::string&,const std::vector<AxonValue>&,
                   std::shared_ptr<const ExecutionControl>,uintptr_t) override;
    void release_owner(uintptr_t) noexcept override;
    static void validate_config(const AxonValue&,bool=false);
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
class MongodbDriver final:public DataDriver {
public:
    const char* execution_mode() const noexcept override {return "external_process";}
    DataCapabilities capabilities() const noexcept override {
        DataCapabilities caps; caps.documents=true; caps.aggregation=true; caps.indexes=true;
        caps.canonical_ejson=true; caps.query_limits=true; caps.transactions=true; caps.bulk_write=true; return caps;
    }
    MongodbDriver();
    ~MongodbDriver() override;
    AxonValue call(const std::string&,const std::vector<AxonValue>&,
                   std::shared_ptr<const ExecutionControl>,uintptr_t) override;
    void release_owner(uintptr_t) noexcept override;
    static void validate_config(const AxonValue&,bool=false);
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace axon

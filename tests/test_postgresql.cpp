#include "data_wire.h"
#include "sql_client.h"
#include <cstdlib>
#include <functional>
#include <iostream>
#include <thread>
using namespace axon;
using namespace axon::data_wire;
static void require(bool ok, const std::string &message) {
  if (!ok)
    throw std::runtime_error(message);
}
static void error(const std::function<void()> &f,
                  const std::string &part = "SqlError:") {
  try {
    f();
  } catch (const std::exception &e) {
    require(std::string(e.what()).find(part) != std::string::npos, e.what());
    return;
  }
  throw std::runtime_error("expected " + part);
}
static V params(std::initializer_list<V> values) {
  V out = list();
  out.list = values;
  return out;
}
int main() {
  const char *path = std::getenv("AXON_POSTGRESQL_TEST_CONFIG");
  if (!path) {
    std::cerr << "AXON_POSTGRESQL_TEST_CONFIG is required\n";
    return 2;
  }
  V cfg = read(std::filesystem::u8path(path));
  int passed = 0, failed = 0;
  auto test = [&](const char *label, const std::function<void()> &f) {
    try {
      f();
      ++passed;
      std::cout << "PASS " << label << '\n';
    } catch (const std::exception &e) {
      ++failed;
      std::cerr << "FAIL " << label << ": " << e.what() << '\n';
    }
  };
  auto query = [](SqlRuntime &rt, const V &db, const std::string &sql,
                  const V &values = params({})) {
    return rt.call("query", {db, str(sql), values}, nullptr, 1);
  };
  test("real server, shared registry and capabilities", [&] {
    SqlRuntime rt;
    V c = cfg;
    c.dict["name"] = str("pg");
    auto db = rt.call("connect", {c}, nullptr, 1);
    require(db.dict.at("driver").s == "postgresql", "driver metadata");
    auto caps = rt.call("capabilities", {db}, nullptr, 1);
    require(caps.dict.at("savepoints").b && !caps.dict.at("parquet").b &&
                caps.dict.at("execution").s == "external_process",
            "capabilities");
    require(query(rt, db, "SELECT current_database() AS name").list.size() == 1,
            "no server result");
    V other = dict();
    other.dict["name"] = str("pg");
    error([&] { rt.call("connect", {other}, nullptr, 1); }, "already in use");
    require(
        rt.call("connection", {str("pg")}, nullptr, 1).dict.at("driver").s ==
            "postgresql",
        "shared named lookup");
    require(rt.call("close", {db}, nullptr, 1).b &&
                !rt.call("close", {db}, nullptr, 1).b,
            "close lifecycle");
    rt.call("connect", {other}, nullptr, 1);
  });
  test("bound primitive, binary, exact numeric, JSON and date values", [&] {
    SqlRuntime rt;
    auto db = rt.call("connect", {cfg}, nullptr, 1);
    V binary;
    binary.kind = V::Kind::Bytes;
    binary.bytes = {0, 255, 16};
    auto rows = query(
        rt, db,
        "SELECT $1 AS flag,$2::text AS missing,$3::text AS text,$4 AS "
        "binary,9223372036854775807::bigint AS large,-1.2300::numeric(18,4) AS "
        "price, '{\"items\":[1,2]}'::jsonb AS payload,DATE '2026-12-10' AS day",
        params({V::from(true), V(), str("café; ' --"), binary}));
    const auto &row = rows.list[0].dict;
    require(row.at("flag").b && row.at("missing").is_null(), "bool/null");
    require(row.at("binary").bytes == binary.bytes &&
                row.at("text").s == "café; ' --",
            "bytes/text");
    require(row.at("large").s == "9223372036854775807" &&
                row.at("price").s == "-1.2300",
            "numeric precision");
    require(json_parse(row.at("payload").s).dict.at("items").list.size() == 2,
            "explicit JSON");
    error([&] { query(rt, db, "SELECT 'NaN'::float8 AS value"); }, "floating");
    error(
        [&] {
          query(rt, db, "SELECT $1", params({str(std::string("a\0b", 3))}));
        },
        "NUL-free");
    require(query(rt, db, "SELECT 42 AS value").list[0].dict.at("value").n ==
                42,
            "conversion recovery");
  });
  test("statement guard, parameter mismatch and injection isolation", [&] {
    SqlRuntime rt;
    auto db = rt.call("connect", {cfg}, nullptr, 1);
    rt.call("execute", {db, str("CREATE TEMP TABLE guard(value text)")},
            nullptr, 1);
    auto quoted = query(rt, db,
                        "SELECT '$2'::text AS literal,$body$ $3 $body$ AS "
                        "body,$1 AS number /* $9 */",
                        params({V::from(42.0)}));
    require(quoted.list[0].dict.at("number").n == 42,
            "quoted placeholders were miscounted");
    query(rt, db,
          "CREATE FUNCTION pg_temp.axon_echo(integer) RETURNS integer LANGUAGE "
          "SQL RETURN $1");
    require(query(rt, db, "SELECT pg_temp.axon_echo(42) AS value")
                    .list[0]
                    .dict.at("value")
                    .n == 42,
            "unbound SQL function body was misread as a client parameter");
    const auto payload = "x'); DROP TABLE guard; --";
    rt.call("execute",
            {db, str("INSERT INTO guard VALUES($1)"), params({str(payload)})},
            nullptr, 1);
    require(
        query(rt, db, "SELECT value FROM guard").list[0].dict.at("value").s ==
            payload,
        "injection executed");
    error(
        [&] {
          rt.call("execute", {db, str("DELETE FROM guard; SELECT 1")}, nullptr,
                  1);
        },
        "42601");
    require(query(rt, db, "SELECT count(*) AS total FROM guard")
                    .list[0]
                    .dict.at("total")
                    .n == 1,
            "rejected batch changed data");
    error([&] { query(rt, db, "SELECT $1"); });
    error([&] { query(rt, db, "SELECT 1", params({V::from(1.0)})); });
    V named = dict();
    named.dict["value"] = V::from(1.0);
    error([&] { query(rt, db, "SELECT $1", named); }, "positional");
    error([&] { query(rt, db, "SELECT 1 AS duplicate,2 AS duplicate"); },
          "duplicate");
  });
  test("transaction ownership, failed commit and rollback recovery", [&] {
    SqlRuntime rt;
    auto db = rt.call("connect", {cfg}, nullptr, 1);
    rt.call("execute", {db, str("CREATE TEMP TABLE tx(value integer UNIQUE)")},
            nullptr, 1);
    rt.call("begin", {db}, nullptr, 1);
    rt.call("execute", {db, str("INSERT INTO tx VALUES(1)")}, nullptr, 1);
    error([&] { rt.call("query", {db, str("SELECT * FROM tx")}, nullptr, 2); },
          "owned by another");
    error(
        [&] {
          rt.call("execute", {db, str("INSERT INTO tx VALUES(1)")}, nullptr, 1);
        },
        "23505");
    error([&] { rt.call("commit", {db}, nullptr, 1); }, "rollback required");
    rt.call("rollback", {db}, nullptr, 1);
    require(query(rt, db, "SELECT count(*) AS total FROM tx")
                    .list[0]
                    .dict.at("total")
                    .n == 0,
            "rollback lost data boundary");
    rt.call("begin", {db}, nullptr, 1);
    rt.call("execute", {db, str("INSERT INTO tx VALUES(2) RETURNING value")},
            nullptr, 1);
    rt.call("commit", {db}, nullptr, 1);
    require(query(rt, db, "SELECT value FROM tx").list[0].dict.at("value").n ==
                2,
            "commit");
  });
  test("raw savepoints and unfinished owner cleanup", [&] {
    SqlRuntime rt;
    auto db = rt.call("connect", {cfg}, nullptr, 1);
    rt.call("execute", {db, str("CREATE TEMP TABLE sp(value integer UNIQUE)")},
            nullptr, 1);
    rt.call("execute", {db, str("BEGIN")}, nullptr, 7);
    rt.call("execute", {db, str("SAVEPOINT keep")}, nullptr, 7);
    rt.call("execute", {db, str("INSERT INTO sp VALUES(1)")}, nullptr, 7);
    error([&] {
      rt.call("execute", {db, str("INSERT INTO sp VALUES(1)")}, nullptr, 7);
    });
    rt.call("execute", {db, str("ROLLBACK TO keep")}, nullptr, 7);
    rt.call("execute", {db, str("INSERT INTO sp VALUES(2)")}, nullptr, 7);
    rt.release_owner(7);
    require(query(rt, db, "SELECT count(*) AS total FROM sp")
                    .list[0]
                    .dict.at("total")
                    .n == 0,
            "owner rollback");
  });
  test("scripts expose PostgreSQL batch semantics", [&] {
    SqlRuntime rt;
    auto db = rt.call("connect", {cfg}, nullptr, 1);
    auto results =
        rt.call("script",
                {db, str("CREATE TEMP TABLE batch(value integer); INSERT INTO "
                         "batch VALUES(1); SELECT * FROM batch")},
                nullptr, 1);
    require(
        results.list.size() == 3 &&
            results.list.back().dict.at("rows").list[0].dict.at("value").n == 1,
        "ordered script results");
    require(results.list[0].dict.at("changes").n == 0 &&
                results.list[1].dict.at("changes").n == 1 &&
                results.list[2].dict.at("changes").n == 0 &&
                !results.list[2].dict.at("in_transaction").b,
            "DML-only changes and final batch transaction metadata");
    error([&] {
      rt.call("script",
              {db, str("INSERT INTO batch VALUES(2); SELECT missing_column "
                       "FROM batch")},
              nullptr, 1);
    });
    require(query(rt, db, "SELECT count(*) AS total FROM batch")
                    .list[0]
                    .dict.at("total")
                    .n == 1,
            "PostgreSQL implicit batch transaction");
  });
  test("streaming result limits and connection recovery", [&] {
    SqlRuntime rt;
    auto db = rt.call("connect", {cfg}, nullptr, 1);
    V opts = dict();
    opts.dict["max_rows"] = V::from(2.0);
    error(
        [&] {
          rt.call("query",
                  {db, str("SELECT i FROM generate_series(1,10000) i"),
                   params({}), opts},
                  nullptr, 1);
        },
        "row limit");
    opts = dict();
    opts.dict["max_bytes"] = V::from(4.0);
    error(
        [&] {
          rt.call(
              "query",
              {db, str("SELECT repeat('x',10000) AS value"), params({}), opts},
              nullptr, 1);
        },
        "byte limit");
    require(query(rt, db, "SELECT 42 AS value").list[0].dict.at("value").n ==
                42,
            "limits left pending results");
  });
  test("deadline and parent cancellation recover the real connection", [&] {
    SqlRuntime rt;
    auto db = rt.call("connect", {cfg}, nullptr, 1);
    V opts = dict();
    opts.dict["timeout"] = V::from(.05);
    error(
        [&] {
          rt.call("query", {db, str("SELECT pg_sleep(5)"), params({}), opts},
                  nullptr, 1);
        },
        "TimeoutError:");
    auto token = std::make_shared<std::atomic<bool>>(false);
    auto control = std::make_shared<ExecutionControl>(token);
    std::thread cancel([&] {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      token->store(true);
    });
    try {
      error(
          [&] {
            rt.call("query", {db, str("SELECT pg_sleep(5)")}, control, 1);
          },
          "CancelledError:");
    } catch (...) {
      cancel.join();
      throw;
    }
    cancel.join();
    require(query(rt, db, "SELECT 42 AS value").list[0].dict.at("value").n ==
                42,
            "cancel recovery");
  });
  test("concurrent shared writes and independent sessions", [&] {
    SqlRuntime rt;
    auto db = rt.call("connect", {cfg}, nullptr, 1);
    rt.call("execute", {db, str("CREATE TEMP TABLE shared(value integer)")},
            nullptr, 1);
    std::exception_ptr failures[4];
    std::vector<std::thread> jobs;
    for (int i = 0; i < 4; ++i)
      jobs.emplace_back([&, i] {
        try {
          for (int j = 0; j < 10; ++j)
            rt.call("execute",
                    {db, str("INSERT INTO shared VALUES($1)"),
                     params({V::from(static_cast<double>(i))})},
                    nullptr, static_cast<uintptr_t>(i + 1));
        } catch (...) {
          failures[i] = std::current_exception();
        }
      });
    for (auto &job : jobs)
      job.join();
    for (auto &failure : failures)
      if (failure)
        std::rethrow_exception(failure);
    require(query(rt, db, "SELECT count(*) AS total FROM shared")
                    .list[0]
                    .dict.at("total")
                    .n == 40,
            "lost writes");
    auto other = rt.call("connect", {cfg}, nullptr, 2);
    error([&] { query(rt, other, "SELECT * FROM shared"); }, "42P01");
  });
  test("read-only session setting and explicit resource lifecycle", [&] {
    SqlRuntime rt;
    V c = cfg;
    c.dict["readonly"] = V::from(true);
    auto db = rt.call("connect", {c}, nullptr, 1);
    require(query(rt, db, "SHOW default_transaction_read_only")
                    .list[0]
                    .dict.begin()
                    ->second.s == "on",
            "read-only setting");
    rt.call("close", {db}, nullptr, 1);
    require(!rt.call("is_open", {db}, nullptr, 1).b, "closed handle");
  });
  test("lost backend is catchable, never replayed and its name can be released",
       [&] {
         SqlRuntime rt;
         V c = cfg;
         c.dict["name"] = str("lost");
         auto victim = rt.call("connect", {c}, nullptr, 1);
         auto other = rt.call("connect", {cfg}, nullptr, 1);
         const auto pid = query(rt, victim, "SELECT pg_backend_pid() AS pid")
                              .list[0]
                              .dict.at("pid");
         require(query(rt, other,
                       "SELECT pg_terminate_backend($1::integer) AS ended",
                       params({pid}))
                     .list[0]
                     .dict.at("ended")
                     .b,
                 "terminate own test backend");
         error([&] { query(rt, victim, "SELECT 1"); });
         require(!rt.call("is_open", {victim}, nullptr, 1).b,
                 "lost connection health");
         require(rt.call("close", {victim}, nullptr, 1).b,
                 "lost handle not released");
         auto recovered = rt.call("connect", {c}, nullptr, 1);
         require(query(rt, recovered, "SELECT 42 AS value")
                         .list[0]
                         .dict.at("value")
                         .n == 42,
                 "explicit reconnect");
       });
  test("connection strings, environment references and explicit overrides",
       [&] {
         SqlRuntime rt;
         const auto endpoint = query(rt, rt.call("connect", {cfg}, nullptr, 1),
                                     "SELECT current_database() AS name");
         V uri = dict();
         uri.dict["driver"] = str("postgresql");
         // The fixture/profile provides normal fields; libpq parses the
         // connection string and explicit dictionary entries override it
         // without string interpolation.
         for (const auto &item : cfg.dict)
           uri.dict[item.first] = item.second;
         if (!uri.dict.count("connection_string") &&
             !uri.dict.count("connection_string_env"))
           uri.dict["connection_string"] =
               str("dbname=axon_deliberately_missing");
         uri.dict["database"] = endpoint.list[0].dict.at("name");
         uri.dict["application_name"] = str("axon_uri_probe");
         auto db = rt.call("connect", {uri}, nullptr, 1);
         require(query(rt, db, "SELECT current_database() AS name")
                         .list[0]
                         .dict.at("name")
                         .s == endpoint.list[0].dict.at("name").s,
                 "explicit database override");
         require(query(rt, db, "SHOW application_name")
                         .list[0]
                         .dict.begin()
                         ->second.s == "axon_uri_probe",
                 "connection-string application name");
         rt.call("close", {db}, nullptr, 1);
       });
  test("unsupported COPY closes its session and releases its public name", [&] {
    SqlRuntime rt;
    V c = cfg;
    c.dict["name"] = str("copy_session");
    auto db = rt.call("connect", {c}, nullptr, 1);
    error([&] { query(rt, db, "COPY (SELECT 42) TO STDOUT"); },
          "COPY streaming");
    require(!rt.call("is_open", {db}, nullptr, 1).b, "COPY session left open");
    require(rt.call("close", {db}, nullptr, 1).b, "COPY handle not released");
    auto next = rt.call("connect", {c}, nullptr, 1);
    require(query(rt, next, "SELECT 42 AS value").list[0].dict.at("value").n ==
                42,
            "COPY reconnect recovery");
  });
  std::cout << passed << " passed, " << failed << " failed\n";
  return failed ? 1 : 0;
}

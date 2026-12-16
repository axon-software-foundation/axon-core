#!/usr/bin/env python3
"""Execute four real data engines with private profiles and no model calls."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile


def connection(path, driver):
    value = json.loads(path.read_text(encoding="utf-8"))
    if isinstance(value, dict):
        value = value.get("connection", value)
    if not isinstance(value, dict) or value.get("driver") != driver:
        raise ValueError(f"Expected a {driver} connection dictionary")
    value = dict(value)
    value.pop("name", None)
    return value


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("axon", "duckdb-adapter", "postgresql-adapter", "mongodb-adapter",
                 "postgresql-config", "mongodb-config"):
        parser.add_argument("--" + name, required=True, type=Path)
    parser.add_argument("--repeat", type=int, default=2)
    args = parser.parse_args()
    if not 1 <= args.repeat <= 10:
        parser.error("--repeat must be between 1 and 10")
    for name in ("axon", "duckdb_adapter", "postgresql_adapter", "mongodb_adapter"):
        path = getattr(args, name).resolve()
        if not path.is_file():
            parser.error(f"Missing executable: {path}")
        setattr(args, name, path)
    postgres = connection(args.postgresql_config, "postgresql")
    mongo = connection(args.mongodb_config, "mongodb")
    # Select the caller's explicit independent adapters; never install services.
    postgres["executable"] = str(args.postgresql_adapter)
    mongo["executable"] = str(args.mongodb_adapter)
    profile = {"sqlite": {"driver": "sqlite", "database": ":memory:"},
               "duckdb": {"driver": "duckdb", "database": ":memory:", "threads": 1,
                          "memory_limit": "128MB", "executable": str(args.duckdb_adapter)},
               "postgresql": postgres, "mongodb": mongo}
    root = Path(__file__).resolve().parents[1]
    example = root / "examples/validation/data_layer.axon"
    env = dict(os.environ, AXON_DUCKDB_ADAPTER=str(args.duckdb_adapter),
               AXON_POSTGRESQL_ADAPTER=str(args.postgresql_adapter),
               AXON_MONGODB_ADAPTER=str(args.mongodb_adapter))
    expected = {"subject": "math", "services": 3, "total": 62,
                "evidence": [{"id": "b", "total": 22}, {"id": "a", "total": 20},
                             {"id": "d", "total": 20}]}
    with tempfile.TemporaryDirectory(prefix="axon four engine acceptance ") as folder:
        target = Path(folder) / "data-layer-config.json"
        target.write_text(json.dumps(profile), encoding="utf-8")
        if os.name != "nt":
            target.chmod(0o600)
        for index in range(args.repeat):
            result = subprocess.run([str(args.axon), "run", str(example)], cwd=folder, env=env,
                                    stdin=subprocess.DEVNULL, capture_output=True, text=True,
                                    encoding="utf-8", errors="replace", timeout=100)
            print(result.stdout, end="", flush=True)
            if result.returncode or "PASS data layer integration acceptance" not in result.stdout:
                print(result.stderr, end="", flush=True)
                raise RuntimeError("Four-engine acceptance did not complete")
            contexts = [json.loads(line.split("DATA_CONTEXT=", 1)[1]) for line in result.stdout.splitlines()
                        if "DATA_CONTEXT=" in line]
            if contexts != [expected]:
                raise RuntimeError("Unexpected cross-engine context")
            print(f"PASS four-engine result and cleanup run {index + 1}/{args.repeat}", flush=True)
    print("PASS real data layer harness: isolated cwd, four engines and repeatable context")


if __name__ == "__main__":
    main()

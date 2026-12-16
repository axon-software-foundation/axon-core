#!/usr/bin/env python3
"""Compose owned PostgreSQL and MongoDB TLS fixtures for four-engine acceptance."""
import argparse
from pathlib import Path
import subprocess
import sys
from run_postgresql_fixture import fixture, server_diagnostics


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("axon", "duckdb-adapter", "postgresql-adapter", "mongodb-adapter",
                 "postgresql-server-bin", "mongod", "admin-helper"):
        parser.add_argument("--" + name, required=True, type=Path)
    parser.add_argument("--acceptance-root", type=Path, help="Extracted core package containing tests and examples")
    args = parser.parse_args()
    for name in ("axon", "duckdb_adapter", "postgresql_adapter", "mongodb_adapter",
                 "postgresql_server_bin", "mongod", "admin_helper"):
        value = getattr(args, name).resolve()
        if not (value.is_dir() if name == "postgresql_server_bin" else value.is_file()):
            parser.error(f"Missing external resource: {value}")
        setattr(args, name, value)
    root = Path(__file__).resolve().parent
    runner_root = args.acceptance_root.resolve() if args.acceptance_root else root.parent
    runner = runner_root / "tests/run_data_layer_acceptance.py"
    if not runner.is_file() or not (runner_root / "examples/validation/data_layer.axon").is_file():
        parser.error("Acceptance root must contain the runner and Axon example")
    with fixture(args.postgresql_server_bin, tls=True) as (pg_config, env):
        command = [sys.executable, str(root / "run_mongodb_fixture.py"),
                   "--mongod", str(args.mongod), "--admin-helper", str(args.admin_helper),
                   "--axon", str(args.axon), "--adapter", str(args.mongodb_adapter), "--tls",
                   "--command", sys.executable, str(runner),
                   "--axon", str(args.axon), "--duckdb-adapter", str(args.duckdb_adapter),
                   "--postgresql-adapter", str(args.postgresql_adapter),
                   "--mongodb-adapter", str(args.mongodb_adapter),
                   "--postgresql-config", str(pg_config), "--mongodb-config", "{config}"]
        try:
            subprocess.run(command, env=env, check=True, timeout=300)
        except BaseException:
            server_diagnostics(pg_config)
            raise
    print("PASS owned four-engine fixtures: authenticated TLS services and explicit shutdown")


if __name__ == "__main__":
    main()

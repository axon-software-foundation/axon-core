"""Run documented Axon examples with explicit external resources; failpoints are owned-fixture-only."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import uuid


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--axon", required=True)
    parser.add_argument("--adapter", required=True)
    parser.add_argument("--config", required=True)
    parser.add_argument("--admin-helper", help="Owned replica fixture only: arm a commit failpoint")
    parser.add_argument("--standalone", action="store_true")
    parser.add_argument("--bulk-only", action="store_true", help="Run only the document bulk milestone")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    profile = json.loads(Path(args.config).read_text(encoding="utf-8"))
    config = profile.get("connection", profile)
    env = dict(os.environ, AXON_MONGODB_ADAPTER=str(Path(args.adapter).resolve()))
    axon = str(Path(args.axon).resolve())
    with tempfile.TemporaryDirectory(prefix="axon mongodb transaction acceptance ") as folder:
        target = Path(folder) / "examples/config/mongodb.local.json"
        target.parent.mkdir(parents=True)
        target.write_text(json.dumps(config), encoding="utf-8")

        def run(example, marker):
            result = subprocess.run([axon, "run", str(root / "examples/validation" / example)],
                                    cwd=folder, env=env, stdin=subprocess.DEVNULL,
                                    capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=100)
            print(result.stdout, end="")
            if result.returncode or marker not in result.stdout:
                print(result.stderr, end="")
                raise SystemExit("MongoDB example acceptance failed: " + example)

        if args.bulk_only:
            run("mongodb_bulk.axon", "PASS MongoDB bulk acceptance")
            if args.admin_helper:
                for mode, command in [("insert", "--fail-bulk-insert"), ("mixed", "--fail-bulk-update")]:
                    (Path(folder) / "mongodb-bulk-fixture.json").write_text(
                        json.dumps({"collection": "axon_bulk_failure_" + uuid.uuid4().hex, "mode": mode}), encoding="utf-8")
                    subprocess.run([str(Path(args.admin_helper).resolve()), command, "AXON_MONGODB_TEST_URI"],
                                   env=env, check=True, capture_output=True, timeout=15)
                    run("mongodb_bulk_uncertain.axon", "PASS MongoDB bulk unknown outcome")
        else:
            if args.standalone:
                run("mongodb_standalone_transactions.axon", "PASS MongoDB standalone rejects transactions")
            else:
                run("mongodb_transactions.axon", "PASS MongoDB transaction acceptance")
                if args.admin_helper:
                    if "AXON_MONGODB_TEST_URI" not in env:
                        raise SystemExit("Commit failpoints require the owned fixture's test URI")
                    subprocess.run([str(Path(args.admin_helper).resolve()), "--fail-commit", "AXON_MONGODB_TEST_URI"],
                                   env=env, check=True, capture_output=True, timeout=15)
                    run("mongodb_commit_uncertain.axon", "PASS MongoDB unknown commit outcome")
            run("mongodb_json.axon", "PASS MongoDB manual acceptance")
    print("PASS MongoDB " + ("bulk" if args.bulk_only else "transaction") + " harness with explicit external resources")


if __name__ == "__main__":
    main()

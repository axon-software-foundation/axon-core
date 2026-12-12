"""Real MongoDB acceptance using an operator-supplied profile and independent adapter."""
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
    parser.add_argument("--repeat", type=int, default=1)
    args = parser.parse_args()
    if not 1 <= args.repeat <= 5:
        parser.error("repeat must be between 1 and 5")
    axon, adapter = str(Path(args.axon).resolve()), str(Path(args.adapter).resolve())
    profile = json.loads(Path(args.config).read_text(encoding="utf-8"))
    if not isinstance(profile, dict):
        raise SystemExit("Connection profile must be an object")
    if "connection" not in profile:
        profile = {"connection": profile}
    env = dict(os.environ, AXON_MONGODB_ADAPTER=adapter)
    source = Path(__file__).resolve().parents[1] / "examples/validation/mongodb.axon"
    for attempt in range(args.repeat):
        fixture = dict(profile, prefix="axon_accept_" + uuid.uuid4().hex)
        with tempfile.TemporaryDirectory(prefix="axon mongodb acceptance ") as folder:
            Path(folder, "mongodb-config.json").write_text(json.dumps(fixture), encoding="utf-8")
            result = subprocess.run([axon, "run", str(source)], cwd=folder, env=env,
                                    stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, text=True, encoding="utf-8",
                                    errors="replace", timeout=120)
            print(result.stdout, end="")
            if result.returncode or "PASS MongoDB service acceptance" not in result.stdout:
                raise SystemExit("MongoDB acceptance failed")
            print(f"PASS real MongoDB acceptance {attempt + 1}/{args.repeat}")
    print("PASS real MongoDB harness: isolated cwd, unique collection names and explicit external resources")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Reproduce Windows checkout bytes on any host using real Python processes."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--axon", type=Path, required=True)
    args = parser.parse_args()
    axon = args.axon.resolve()
    if not axon.is_file():
        parser.error("Axon executable does not exist")
    source = Path(__file__).resolve().parents[1]
    env = dict(os.environ, AXON_PYTHON=sys.executable)
    with tempfile.TemporaryDirectory(prefix="axon Python LF CRLF acceptance ") as folder:
        root = Path(folder)
        for mode, newline in [("LF", b"\n"), ("CRLF", b"\r\n")]:
            target = root / mode
            examples = target / "examples/validation"
            examples.mkdir(parents=True)
            for name in ["python_line_endings.axon", "python_interop.axon", "interop_parallel.axon", "beta_acceptance.axon"]:
                data = (source / "examples/validation" / name).read_bytes().replace(b"\r\n", b"\n")
                (examples / name).write_bytes(data.replace(b"\n", newline))
            shutil.copytree(source / "examples/validation/python_helpers", examples / "python_helpers")
            for path in (examples / "python_helpers").rglob("*.axon"):
                data = path.read_bytes().replace(b"\r\n", b"\n")
                path.write_bytes(data.replace(b"\n", newline))
            deadline = examples / "python_errors/flow_timeout.axon"
            deadline.parent.mkdir()
            deadline.write_bytes((source / "examples/validation/python_errors/flow_timeout.axon").read_bytes()
                                 .replace(b"\r\n", b"\n").replace(b"\n", newline))
            tests = target / "tests"
            tests.mkdir()
            shutil.copy2(source / "tests/run_beta_acceptance.py", tests / "run_beta_acceptance.py")

            def run(command, marker, status=0, timeout=45):
                completed = subprocess.run(command, cwd=target, env=env, stdin=subprocess.DEVNULL,
                                           capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=timeout)
                output = completed.stdout + completed.stderr
                if completed.returncode != status or marker not in output:
                    print(output, end="", flush=True)
                    raise RuntimeError(f"{mode} acceptance failed: {marker}")
                return output

            for name, marker in [("python_line_endings.axon", "PASS Python source newline acceptance"),
                                 ("python_interop.axon", "PASS Python interop complete acceptance"),
                                 ("interop_parallel.axon", "PASS Python interop in parallel branches")]:
                run([str(axon), "run", str(examples / name)], marker)
                print(f"PASS {mode}: {name}", flush=True)
            output = run([str(axon), "run", str(deadline)], "TimeoutError", status=1, timeout=8)
            if "SHOULD_NOT_RUN" in output or "IndentationError" in output:
                raise RuntimeError("Deadline was replaced by a syntax error or main continued")
            print(f"PASS {mode}: real Python deadline and no continuation", flush=True)
            run([sys.executable, str(tests / "run_beta_acceptance.py"), "--axon", str(axon)],
                "PASS beta harness", timeout=50)
            print(f"PASS {mode}: beta integration with real local HTTP", flush=True)
    print("PASS Python LF/CRLF source integration")


if __name__ == "__main__":
    main()

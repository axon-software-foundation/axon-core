#!/usr/bin/env python3
"""Run current local context preparation in isolated LF/CRLF source trees; no services."""
import argparse
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--axon", required=True, type=Path)
    args = parser.parse_args()
    axon = args.axon.resolve()
    if not axon.is_file():
        parser.error("Axon executable does not exist")
    source = Path(__file__).resolve().parents[1] / "examples/validation/context_preparation.axon"
    with tempfile.TemporaryDirectory(prefix="axon current context audit ") as folder:
        root = Path(folder)
        for mode, ending in [("LF", b"\n"), ("CRLF", b"\r\n")]:
            cwd = root / mode
            cwd.mkdir()
            program = root / f"context-{mode}.axon"
            program.write_bytes(source.read_bytes().replace(b"\r\n", b"\n").replace(b"\n", ending))
            result = subprocess.run([str(axon), "run", str(program)], cwd=cwd, capture_output=True,
                                    text=True, encoding="utf-8", errors="replace", timeout=20)
            output = result.stdout + result.stderr
            if result.returncode or "PASS current local context preparation" not in output:
                print(output, end="", flush=True)
                raise RuntimeError(f"Current context example failed: {mode}")
            if list(cwd.iterdir()):
                raise RuntimeError("Context example did not clean its fixture files")
            print(f"PASS {mode}: current language, local evidence, exact byte budget, persistence and cleanup")
    print("PASS context preparation audit; no embedding service or LLM was used")


if __name__ == "__main__":
    main()

"""Real deferred I/O failure fixture; no production mocks or public services."""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--axon", required=True)
    args = parser.parse_args()
    executable = str(Path(args.axon).resolve())
    if not sys.platform.startswith("linux") or not Path("/dev/full").is_char_device():
        print("SKIP: delayed write failure requires the Linux /dev/full device")
        return 77
    # Small writes expose close-time failures; large writes exercise buffer flushing.
    source = '''
func expect_false(action) {
    if action() != false { raise "A rejected write was reported as successful" }
}
main {
    for payload in ["small", "payload".repeat(16384)] {
        expect_false(func() { return file->write("/dev/full",payload) })
        expect_false(func() { return file->append("/dev/full",payload) })
        expect_false(func() { return json->write("/dev/full",{"value":payload}) })
        expect_false(func() { return csv->write("/dev/full",[{"value":payload}]) })
    }
    if file->write("recovery.txt","recovered") != true { raise "recovery write status" }
    if file->read("recovery.txt",true) != "recovered" { raise "recovery content" }
    if file->delete("recovery.txt") != true { raise "recovery cleanup" }
    print("PASS real delayed write failures and recovery")
}
'''
    with tempfile.TemporaryDirectory(prefix="axon write failure ") as folder:
        program = Path(folder) / "write-failure.axon"
        program.write_text(source, encoding="utf-8")
        result = subprocess.run(
            [executable, "run", str(program)], cwd=folder,
            stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            text=True, encoding="utf-8", errors="replace", timeout=20,
        )
        print(result.stdout, end="")
        if result.returncode or "PASS real delayed write failures and recovery" not in result.stdout:
            return 1
        if (Path(folder) / "recovery.txt").exists():
            raise AssertionError("recovery output was not cleaned up")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

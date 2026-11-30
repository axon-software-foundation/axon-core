"""Real Axon integration against a local HTTP fixture; no model/provider substitute.
Run with external Python 3.9+: python tests/run_beta_acceptance.py --axon build-beta1/axon.exe
"""
import argparse
import collections
import http.server
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import threading


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--axon", required=True, type=Path)
    parser.add_argument("--ollama", action="store_true", help="Also call real local Ollama/llama3.2; no model substitute")
    args = parser.parse_args()
    executable = args.axon.resolve()
    if not executable.is_file():
        parser.error("Axon executable does not exist: " + str(executable))
    program = Path(__file__).resolve().parents[1] / "examples/validation/beta_acceptance.axon"
    rendezvous = threading.Barrier(2)
    requests = collections.Counter()
    lock = threading.Lock()

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            with lock:
                requests[self.path] += 1
            if self.path in ("/a", "/b"):
                try:
                    rendezvous.wait(timeout=6)
                except threading.BrokenBarrierError:
                    self.reply(500, {"error": "requests did not overlap"})
                    return
                items = ({"id": "a", "value": 20}, {"id": "b", "value": 22}) if self.path == "/a" else (
                    {"id": "c", "value": 8}, {"id": "d", "value": 12})
                self.reply(200, {"items": items})
            elif self.path == "/unavailable":
                self.reply(503, {"error": "intentional fixture failure"})
            elif self.path == "/health":
                self.reply(200, {"ok": True})
            else:
                self.reply(404, {"error": "unknown fixture endpoint"})

        def reply(self, status, value):
            body = json.dumps(value).encode("utf-8")
            self.send_response(status)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *_):
            pass

    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    try:
        with tempfile.TemporaryDirectory(prefix="axon beta acceptance ") as work:
            config = {"api_url": "http://127.0.0.1:" + str(server.server_port), "live_llm": args.ollama}
            (Path(work) / "beta-fixture.json").write_text(json.dumps(config), encoding="utf-8")
            environment = dict(os.environ, AXON_PYTHON=sys.executable)
            completed = subprocess.run([str(executable), "run", str(program)], cwd=work,
                                       env=environment, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                       encoding="utf-8", errors="replace", timeout=210 if args.ollama else 40)
            sys.stdout.write(completed.stdout)
            sys.stderr.write(completed.stderr)
            if completed.returncode:
                return 1
            expected = {"/a": 1, "/b": 1, "/unavailable": 1, "/health": 1}
            if dict(requests) != expected or "PASS beta integration acceptance" not in completed.stdout:
                raise RuntimeError("incomplete acceptance or unexpected fixture traffic: " + str(requests))
            print("PASS beta harness: HTTP overlap, isolated working directory and deterministic data")
            return 0
    finally:
        server.shutdown()
        server.server_close()
        thread.join(timeout=5)


if __name__ == "__main__":
    raise SystemExit(main())

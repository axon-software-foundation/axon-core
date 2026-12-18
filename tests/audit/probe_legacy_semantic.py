#!/usr/bin/env python3
"""Characterize legacy semantic behavior for the audit, NOT a desirable-behavior regression suite.
No actual model is used. Only small, controlled vectors and a private disposable index are handled.
"""
import argparse
import http.server
import json
from pathlib import Path
import subprocess
import tempfile
import threading


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--axon", type=Path, required=True)
    args = parser.parse_args()
    axon = args.axon.resolve()
    models = []

    class Handler(http.server.BaseHTTPRequestHandler):
        def log_message(self, *_):
            pass

        def do_POST(self):
            data = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
            models.append(data["model"])
            value = data["input"]
            if value == "invalid-component":
                body = b'{"embeddings":[[1,"bad",2]]}'
            elif value == "unavailable":
                body = b'{"error":"controlled fixture failure"}'
            else:
                vector = [0, 1] if value == "orthogonal" else [1, 0, 0] if value == "new-dimension" else [1, 0]
                body = json.dumps({"embeddings": [vector]}).encode()
            self.send_response(503 if value in ("status-error", "unavailable") else 200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Connection", "close")
            self.end_headers()
            self.wfile.write(body)
            self.close_connection = True

    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    worker = threading.Thread(target=server.serve_forever, daemon=True)
    worker.start()
    try:
        source = '''flow Audit {debug=false}
embedding First {provider="not_implemented" model="first" endpoint="ENDPOINT" dim=2}
embedding Second {provider="not_implemented" model="second" endpoint="ENDPOINT" dim=2}
func check_audit(ok,message) {if ok!=true {raise message}}
main {
    check_audit(memory->index("axis","source-a"),"controlled axis index")
    check_audit(memory->index("orthogonal","source-b"),"controlled second index")
    check_audit(memory->sem_size()==2,"two records")
    hits=memory->search("axis",2)
    check_audit(hits.length()==2 and hits[0]["text"]=="axis","controlled retrieval")
    check_audit(hits[1]["score"]>0.333 and hits[1]["score"]<0.334,"legacy L2 transformation")
    print("OBSERVED: orthogonal unit vectors yield score about 1/3, not cosine 0")
    check_audit(memory->sem_persist("audit.idx"),"valid private persistence")
    check_audit(memory->index("new-dimension"),"controlled dimension change")
    check_audit(memory->sem_size()==1,"legacy dimension change behavior")
    print("OBSERVED: changed embedding dimension replaces previously indexed records")
    check_audit(memory->sem_load("audit.idx") and memory->sem_size()==2,"valid private reload")
    print("OBSERVED: small valid same-platform semantic persistence round-trip works")
    check_audit(memory->embed("status-error").length()==2,"legacy status handling")
    print("OBSERVED: HTTP 503 with a vector body is accepted by legacy embedding transport")
    check_audit(memory->embed("invalid-component").length()==2,"legacy vector parsing")
    print("OBSERVED: invalid vector component is skipped rather than rejected")
    check_audit(memory->search("unavailable",2).length()==0,"legacy unavailable behavior")
    print("OBSERVED: embedding failure becomes an empty search result")
    check_audit(file->delete("audit.idx"),"private fixture cleanup")
}
'''.replace("ENDPOINT", f"http://127.0.0.1:{server.server_port}")
        with tempfile.TemporaryDirectory(prefix="axon legacy semantic audit ") as folder:
            path = Path(folder) / "observations.axon"
            path.write_text(source, encoding="utf-8")
            result = subprocess.run([str(axon), "run", str(path)], cwd=folder, capture_output=True,
                                    text=True, encoding="utf-8", errors="replace", timeout=25)
            print(result.stdout, end="", flush=True)
            if result.returncode:
                print(result.stderr, end="", flush=True)
                raise RuntimeError("Legacy characterization did not complete")
            if not models or any(model != "second" for model in models):
                raise RuntimeError("Unexpected declaration-selection observation")
            if (Path(folder) / "audit.idx").exists() or (Path(folder) / "audit.idx.hnsw_tmp").exists():
                raise RuntimeError("Private index fixture was not cleaned")
            print("OBSERVED: last embedding declaration is selected; unsupported provider label does not prevent Ollama-shaped HTTP calls")
            print("AUDIT COMPLETE: controlled protocol characterization, not live semantic-quality evidence")
    finally:
        server.shutdown()
        server.server_close()
        worker.join(timeout=3)


if __name__ == "__main__":
    main()

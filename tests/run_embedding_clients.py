#!/usr/bin/env python3
"""Real loopback protocol acceptance. Synthetic vectors are test data, not model quality evidence."""
import argparse
from collections import Counter
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import threading
import time


def _expected_client_disconnect(error, responding, mode):
    # Timeout/body-budget cases deliberately make Axon close before the fixture
    # finishes sending. Windows can report that close as WSAECONNABORTED (10053).
    # Do not suppress request-read failures or disconnects on successful cases.
    return (responding and mode in ('slow', 'large', 'truncated')
            and isinstance(error, (BrokenPipeError, ConnectionResetError, ConnectionAbortedError)))


def _check_disconnect_policy():
    for error_type in (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):
        error = error_type(10053, 'controlled fixture disconnect')
        for mode in ('slow', 'large', 'truncated'):
            assert _expected_client_disconnect(error, True, mode)
            assert not _expected_client_disconnect(error, False, mode)
        for mode in (None, 'first', 'overlap-a', 'serial-a', 'recovery', 'status-401'):
            assert not _expected_client_disconnect(error, True, mode)
    for error in (OSError('unrelated I/O'), TimeoutError('server timeout'),
                  ValueError('invalid request'), AssertionError('bad payload')):
        assert not _expected_client_disconnect(error, True, 'slow')


def main():
    _check_disconnect_policy()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--axon', required=True)
    args = parser.parse_args()
    axon = str(Path(args.axon).resolve())
    repo = Path(__file__).resolve().parents[1]
    lock = threading.Lock()
    requests = Counter()
    active = Counter()
    peaks = Counter()
    failures = []
    barrier = threading.Barrier(2)

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *_):
            pass

        def do_POST(self):
            mode = None
            responding = False
            try:
                body = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
                model, texts = body['model'], body['input']
                if model == 'legacy':
                    assert isinstance(texts, str) and self.path == '/legacy/api/embed'
                    vector = [0, 1] if texts == 'orthogonal' else [1, 0]
                    data = json.dumps({'embeddings': [vector]}).encode()
                    self.send_response(200)
                    self.send_header('Content-Length', str(len(data)))
                    self.send_header('Connection', 'close')
                    self.end_headers()
                    self.wfile.write(data)
                    self.close_connection = True
                    return
                assert body['truncate'] is False and isinstance(texts, list)
                assert self.path == ('/other/api/embed' if model == 'fixture-other' else '/primary/api/embed')
                expected = None if model == 'fixture-serial' else 'Bearer fixture-other-key' if model == 'fixture-other' else 'Bearer fixture-primary-key'
                assert self.headers.get('Authorization') == expected
                mode = texts[0]
                with lock:
                    requests[mode] += 1
                    if mode.startswith(('overlap-', 'serial-')):
                        active[model] += 1
                        peaks[model] = max(peaks[model], active[model])
                try:
                    if mode.startswith('overlap-'):
                        barrier.wait(timeout=6)
                        time.sleep(.03)
                    if mode.startswith('serial-'):
                        time.sleep(.06)
                    if mode == 'slow':
                        time.sleep(.3)
                    dimensions = 3 if model == 'fixture-other' else 2
                    vectors = [[i + 1] * dimensions for i, _ in enumerate(texts)]
                    result = {'model': model, 'embeddings': vectors, 'prompt_eval_count': 7}
                    if mode == 'wrong-count':
                        result['embeddings'] = []
                    if mode == 'wrong-dim':
                        result['embeddings'] = [[1]]
                    if mode == 'bad-component':
                        result['embeddings'] = [[True, 1]]
                    if mode == 'zero':
                        result['embeddings'] = [[0, 0]]
                    if mode == 'overflow':
                        result['embeddings'] = [[1e100, 1]]
                    if mode == 'underflow':
                        result['embeddings'] = [[1e-100, 1]]
                    if mode == 'canonical':
                        result['model'] += ':latest'
                    if mode == 'wrong-model':
                        result['model'] = 'unexpected-model'
                    if mode == 'bad-usage':
                        result['prompt_eval_count'] = -1
                    if mode == 'unknown-usage':
                        result.pop('prompt_eval_count')
                    if mode == 'json-node-limit':
                        result['excess'] = [0] * 2000
                    if mode == 'large':
                        result['excess'] = 'x' * 1000
                    data = json.dumps(result, ensure_ascii=False).encode()
                    if mode == 'bad-json':
                        data = b'{invalid'
                    if mode == 'duplicate-json':
                        data = b'{"model":"fixture-embedding","model":"fixture-embedding","embeddings":[[1,2]]}'
                    status = int(mode[7:]) if mode.startswith('status-') else 200
                    if status != 200:
                        data = b'fixture-secret-never-echo-body'
                finally:
                    # Count processing, rather than the lifetime of a response thread.
                    with lock:
                        if mode.startswith(('overlap-', 'serial-')):
                            active[model] -= 1
                responding = True
                self.send_response(status)
                self.send_header('Content-Type', 'application/json')
                if status == 302:
                    self.send_header('Location', '/sink')
                self.send_header('Content-Length', str(len(data) + (50 if mode == 'truncated' else 0)))
                self.end_headers()
                self.wfile.write(data)
                self.close_connection = True
            except Exception as exc:
                if not _expected_client_disconnect(exc, responding, mode):
                    with lock:
                        failures.append(type(exc).__name__ + ': ' + str(exc))
                self.close_connection = True

    server = ThreadingHTTPServer(('127.0.0.1', 0), Handler)
    server.daemon_threads = True
    worker = threading.Thread(target=server.serve_forever, daemon=True)
    worker.start()
    env = dict(os.environ, AXON_PYTHON=sys.executable)
    base = f'http://127.0.0.1:{server.server_port}'
    env.update(AXON_TEST_EMBED_URL=base + '/primary', AXON_TEST_EMBED_KEY='fixture-primary-key',
               AXON_TEST_EMBED_OTHER_URL=base + '/other', AXON_TEST_EMBED_OTHER_KEY='fixture-other-key')
    for key in ('AXON_TEST_EMBED_ABSENT_URL', 'AXON_TEST_EMBED_ABSENT_KEY'):
        env.pop(key, None)

    def run(path, cwd, success=True):
        result = subprocess.run([axon, 'run', str(path)], cwd=cwd, env=env,
                                capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=40)
        output = result.stdout + result.stderr
        assert 'fixture-secret-never-echo-body' not in output and 'fixture-primary-key' not in output, 'Sensitive response leaked'
        if (result.returncode == 0) != success:
            raise AssertionError(f'{path.name}: exit {result.returncode}\n{output}')
        return output

    try:
        with tempfile.TemporaryDirectory(prefix='axon embedding acceptance ') as temp:
            root = Path(temp)
            # The working directory is deliberately unrelated to the source directory.
            cwd = root / 'working directory'
            cwd.mkdir()
            source = root / 'sources'
            source.mkdir()
            shutil.copytree(repo / 'examples/validation/embedding_helpers', source / 'embedding_helpers')
            original = (repo / 'examples/validation/embedding_clients.axon').read_text(encoding='utf-8')
            for newline in ('\n', '\r\n'):
                path = source / 'embedding_clients.axon'
                path.write_bytes(original.replace('\n', newline).encode())
                output = run(path, cwd)
                assert 'PASS named embedding client acceptance' in output
            assert peaks['fixture-embedding'] == 2, f'Expected paired overlap, saw {peaks}'
            assert peaks['fixture-serial'] == 1, f'Admission limit violated: {peaks}'
            for mode in ('status-401', 'status-503', 'status-302', 'wrong-count', 'truncated'):
                assert requests[mode] == 2, f'Unexpected retry: {mode}={requests[mode]}'
            before = sum(requests.values())
            pure = source / 'pure.axon'
            pure.write_text('''embedding Pure {
 provider ollama
 model fixture-embedding
 base_url_env="AXON_TEST_EMBED_ABSENT_URL"
 api_key_env="AXON_TEST_EMBED_ABSENT_KEY"
 ca_file="does-not-exist.pem"
 dimensions=2
}
main { c=embedding->open(Pure) embedding->validate(Pure) embedding->close(c) print("PASS pure") }
''', encoding='utf-8')
            assert 'PASS pure' in run(pure, cwd)
            assert sum(requests.values()) == before, 'Declaration/open performed network I/O'
            cases = {
                'duplicate-profile': 'embedding E {} embedding E {} main {}',
                'duplicate-key': 'embedding E {dimensions=2 dimensions=2} main {}',
                'unknown-option': 'embedding E {dimensons=2} main {}',
                'unknown-provider': 'embedding E {provider unsupported} main {}',
                'dimension-zero': 'embedding E {dimensions=0} main {}',
                'dimension-fraction': 'embedding E {dimensions=2.5} main {}',
                'dimension-conflict': 'embedding E {dimensions=2 dim=2} main {}',
                'url-conflict': 'embedding E {endpoint="http://localhost" base_url="http://localhost"} main {}',
                'inline-secret': 'embedding E {api_key="DO-NOT-PRINT-SECRET"} main {}',
                'dynamic-config': 'embedding E {dimensions=1+1} main {}',
                'nested-main': 'main {embedding E {}}',
                'nested-agent': 'agent A {embedding E {}} main {}',
                'flow-missing': 'flow F {embedding Absent} main {}',
                'flow-duplicate': 'embedding E {} flow F {embedding E embedding E} main {}',
                'function-conflict': 'embedding E {} func E() {} main {}',
            }
            for name, text in cases.items():
                path = source / (name + '.axon')
                path.write_text(text, encoding='utf-8')
                assert 'DO-NOT-PRINT-SECRET' not in run(path, cwd, False)
            legacy = source / 'legacy.axon'
            legacy.write_text('''flow F {debug=false}
embedding Legacy {provider="ollama" model="legacy" endpoint="LEGACY_URL" dim=2}
embedding Additive {provider ollama model fixture-embedding base_url_env="AXON_TEST_EMBED_URL" api_key_env="AXON_TEST_EMBED_KEY" dimensions=2}
func check_legacy(ok) {if ok!=true {raise "legacy semantic regression"}}
main {
 check_legacy(memory->embed("axis")[0]==1)
 check_legacy(memory->index("axis","source-a"))
 check_legacy(memory->index("orthogonal","source-b"))
 c=embedding->open(Additive)
 embedding->encode(c,["independent"])
 check_legacy(memory->sem_size()==2)
 hits=memory->search("axis",2)
 check_legacy(hits[0]["text"]=="axis")
 check_legacy(hits[1]["score"]>0.333 and hits[1]["score"]<0.334)
 check_legacy(memory->sem_persist("private.idx"))
 check_legacy(memory->sem_load("private.idx") and memory->sem_size()==2)
 embedding->close(c)
 print("PASS legacy compatibility")
}
'''.replace('LEGACY_URL', base + '/legacy'), encoding='utf-8')
            assert 'PASS legacy compatibility' in run(legacy, cwd)
            # Parent deadlines cannot be swallowed by a per-request exception handler.
            deadline = source / 'deadline.axon'
            deadline.write_text('''embedding E {
 provider ollama
 model fixture-embedding
 base_url_env="AXON_TEST_EMBED_URL"
 api_key_env="AXON_TEST_EMBED_KEY"
 dimensions=2
 request_timeout=5
}
flow F {debug=false timeout=0.08}
main { c=embedding->open(E) try {embedding->encode(c,["slow"])} catch err {print("caught")} print("UNREACHABLE") }
''', encoding='utf-8')
            output = run(deadline, cwd, False)
            assert 'TimeoutError:' in output and 'UNREACHABLE' not in output
            if failures:
                raise AssertionError(failures)
            print('PASS named embedding protocol: LF/CRLF, pure declarations, bounded concurrency, strict errors, ownership and parent deadline')
    finally:
        server.shutdown()
        worker.join(timeout=5)
        server.server_close()


if __name__ == '__main__':
    main()

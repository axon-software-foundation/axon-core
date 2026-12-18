#!/usr/bin/env python3
"""Private HTTP + real SQLite RAG acceptance. Fixture vectors/generation do not prove model quality."""
import argparse
from collections import Counter
from contextlib import closing, contextmanager
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import shutil
import sqlite3
import subprocess
import sys
import tempfile
import threading
import time


@contextmanager
def fixture_database(path):
    # sqlite3.Connection's own context manager commits/rolls back; it does not
    # close the handle. Close deterministically before TemporaryDirectory exits.
    with closing(sqlite3.connect(path)) as db:
        with db:
            yield db


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--axon', required=True)
    args = parser.parse_args()
    axon = str(Path(args.axon).resolve())
    repo = Path(__file__).resolve().parents[1]
    lock = threading.Lock()
    failures, requests = [], Counter()
    query_pair, write_pair = threading.Barrier(2), threading.Barrier(2)

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *_):
            pass

        def do_POST(self):
            expected_disconnect=False
            try:
                data = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
                if self.path == '/api/chat':
                    assert data['model'] == 'fixture-answer'
                    messages = json.dumps(data['messages'], ensure_ascii=False)
                    assert '[S1]' in messages and 'alpha evidence' in messages
                    assert 'beta evidence' not in messages
                    result = {'message': {'role': 'assistant', 'content': 'Alpha fixture evidence [S1].'},
                              'done': True, 'prompt_eval_count': 9, 'eval_count': 5}
                    with lock:
                        requests['generation'] += 1
                else:
                    assert self.path == '/api/embed' and data['model'] == 'fixture-rag'
                    assert data['truncate'] is False and isinstance(data['input'], list)
                    texts = data['input']
                    with lock:
                        for text in texts:
                            requests[text] += 1
                    if texts[0].startswith('parallel-alpha-'):
                        query_pair.wait(timeout=6)
                    if texts[0].startswith('race-'):
                        write_pair.wait(timeout=6)
                    if texts[0] == 'slow-failure':
                        time.sleep(.3)
                        expected_disconnect=True
                    if texts[0] == 'provider-failure':
                        body = b'{"error":"controlled failure"}'
                        self.send_response(503)
                        self.send_header('Content-Length', str(len(body)))
                        self.end_headers()
                        self.wfile.write(body)
                        return
                    vectors = [[0, 4] if 'beta' in text else [1, 1] if text == 'diagonal question' else [3, 0] if text.startswith('alpha evidence:') else [1, 0] for text in texts]
                    result = {'model': 'fixture-rag', 'embeddings': vectors, 'prompt_eval_count': 7}
                body = json.dumps(result).encode()
                self.send_response(200)
                self.send_header('Content-Length', str(len(body)))
                self.end_headers()
                self.wfile.write(body)
            except Exception as exc:
                if not (expected_disconnect and isinstance(exc, (BrokenPipeError, ConnectionResetError, ConnectionAbortedError))):
                    with lock:
                        failures.append(type(exc).__name__ + ': ' + str(exc))
            finally:
                self.close_connection = True

    server = ThreadingHTTPServer(('127.0.0.1', 0), Handler)
    worker = threading.Thread(target=server.serve_forever, daemon=True)
    worker.start()
    env = dict(os.environ, AXON_PYTHON=sys.executable,
               AXON_RAG_EMBED_URL=f'http://127.0.0.1:{server.server_port}',
               AXON_RAG_GENERATE_URL=f'http://127.0.0.1:{server.server_port}')

    def run(path, cwd, success=True, extra_env=None):
        result = subprocess.run([axon, 'run', str(path)], cwd=cwd,
                                env=extra_env or env, capture_output=True, text=True,
                                encoding='utf-8', errors='replace', timeout=45)
        output = result.stdout + result.stderr
        if (result.returncode == 0) != success:
            raise AssertionError(f'{path}: exit {result.returncode}\n{output}')
        return output

    try:
        with tempfile.TemporaryDirectory(prefix='axon RAG acceptance ') as folder:
            root = Path(folder)
            for name, newline in [('LF', b'\n'), ('CRLF', b'\r\n')]:
                target = root / name
                sources, cwd = target / 'sources', target / 'unrelated working directory'
                sources.mkdir(parents=True)
                cwd.mkdir()
                shutil.copytree(repo / 'examples/validation/rag_helpers', sources / 'rag_helpers')
                source = sources / 'rag.axon'
                original = (repo / 'examples/validation/rag.axon').read_bytes().replace(b'\r\n', b'\n')
                source.write_bytes(original.replace(b'\n', newline))
                (cwd / 'alpha.txt').write_bytes('alpha evidence: niño 💡\r\nSecond line.'.encode())
                output = run(source, cwd)
                assert 'PASS complete RAG protocol acceptance' in output
                print(output)
                with fixture_database(cwd / 'rag-store/collection.sqlite') as db:
                    assert db.execute('SELECT count(*) FROM documents').fetchone()[0] == 0
                    assert db.execute('SELECT count(*) FROM chunks').fetchone()[0] == 0
                    assert db.execute('PRAGMA integrity_check').fetchone()[0] == 'ok'

            test = root / 'negative and persistence'
            test.mkdir()
            shutil.copytree(repo / 'examples/validation/rag_helpers', test / 'rag_helpers')
            source = test / 'case.axon'
            prefix = 'import "./rag_helpers/profiles.axon"\nflow F {debug=false}\n'
            source.write_text(prefix + '''main {
 c=embedding->open(RagEmbedding)
 s=collection->create(Documents,c)
 collection->upsert(s,"seed",document->from_text("alpha persistent record","seed.txt"))
 collection->close(s)
 embedding->close(c)
}''', encoding="utf-8")
            run(source, test)
            db_path = test / 'rag-store/collection.sqlite'
            query = prefix + '''main {
 c=embedding->open(RagEmbedding)
 s=collection->open(Documents,c)
 print(collection->search(s,"alpha question",Evidence))
 collection->close(s)
 embedding->close(c)
}'''
            # Reopening/status are entirely local, even when endpoint variables no longer exist.
            source.write_text(prefix + '''main {
 c=embedding->open(RagEmbedding) s=collection->open(Documents,c)
 if collection->status(s)["documents"]!=1 {raise "lost persistent data"}
 collection->close(s) embedding->close(c)
 print("PASS offline open")
}''', encoding="utf-8")
            offline = dict(env)
            offline.pop('AXON_RAG_EMBED_URL')
            before = sum(requests.values())
            assert 'PASS offline open' in run(source, test, extra_env=offline)
            assert sum(requests.values()) == before
            source.write_text(query, encoding="utf-8")
            for column, replacement in [('text', 'altered record'), ('vector', b'\0' * 8)]:
                with fixture_database(db_path) as db:
                    old = db.execute(f'SELECT {column} FROM chunks').fetchone()[0]
                    db.execute(f'UPDATE chunks SET {column}=?', (replacement,))
                output = run(source, test, False)
                assert 'checksum mismatch' in output, output
                with fixture_database(db_path) as db:
                    db.execute(f'UPDATE chunks SET {column}=?', (old,))
            run(source, test)
            # Provider timeout occurs before publication: the previous generation remains intact.
            timeout_source = '''embedding Timed {
 provider ollama
 model fixture-rag
 base_url_env="AXON_RAG_EMBED_URL"
 dimensions=2
 revision="controlled-test-v1"
 request_timeout=0.05
}
collection Existing {
 embedding Timed
 path="rag-store"
 chunk_max_bytes=64
 overlap_max_bytes=8
 max_document_bytes=4096
 max_documents=32
 max_chunks=128
}
flow F {debug=false}
main {
 c=embedding->open(Timed) s=collection->open(Existing,c)
 before=collection->status(s)["generation"]
 timed=false
 try {collection->upsert(s,"seed",document->from_text("slow-failure","seed.txt"))}
 catch err {timed=err.find("TimeoutError:")==0}
 if timed!=true or collection->status(s)["generation"]!=before {raise "Timeout changed generation"}
 collection->close(s) embedding->close(c)
 print("PASS RAG timeout preservation")
}
'''
            source.write_text(timeout_source, encoding="utf-8")
            assert 'PASS RAG timeout preservation' in run(source, test)
            # An expired flow budget cannot be swallowed by a local try/catch.
            parent_timeout=timeout_source.replace('request_timeout=0.05','request_timeout=5').replace('flow F {debug=false}','flow F {debug=false timeout=0.08}')
            source.write_text(parent_timeout, encoding="utf-8")
            output=run(source,test,False)
            assert 'TimeoutError:' in output and 'PASS RAG timeout preservation' not in output
            with fixture_database(db_path) as db:
                assert db.execute('SELECT generation FROM manifest').fetchone()[0]==1
                assert db.execute('SELECT count(*) FROM chunks').fetchone()[0]==1
            source.write_text(query, encoding="utf-8")
            run(source, test)
            # Separate tiny profile forces boundaries through multibyte source text.
            unicode_text = 'A💡é漢字 alpha\nRepeated multilingual text. A💡é漢字 alpha'
            source.write_text(prefix + 'collection Small {embedding RagEmbedding path="unused" chunk_max_bytes=8 overlap_max_bytes=3}\nmain {print("CHUNKS=",json->stringify(document->chunk(document->from_text(' + json.dumps(unicode_text, ensure_ascii=False) + ',"unicode.txt"),Small)))}', encoding="utf-8")
            output = run(source, test)
            parts = json.loads(next(line.split('CHUNKS=',1)[1] for line in output.splitlines() if 'CHUNKS=' in line))
            raw = unicode_text.encode()
            assert len(parts)>2
            for part in parts:
                assert raw[part['start_byte']:part['end_byte']].decode()==part['text']
                assert len(part['text'].encode())<=8
            assert parts[0]['start_byte']==0 and parts[-1]['end_byte']==len(raw)
            assert not (test/'unused').exists()
            source.write_text(query, encoding="utf-8")
            # A profile/format mismatch must fail without a service call or migration.
            with fixture_database(db_path) as db:
                db.execute('UPDATE manifest SET version=999')
            before = sum(requests.values())
            output = run(source, test, False)
            assert 'incompatible collection version' in output and sum(requests.values()) == before
            with fixture_database(db_path) as db:
                db.execute('UPDATE manifest SET version=1')
            (test/'bad.txt').write_bytes(b'\xff\xfeinvalid')
            source.write_text(prefix+'main {document->read("bad.txt")}', encoding="utf-8")
            assert 'invalid UTF-8' in run(source,test,False)
            cases = {
                'unknown-option': 'collection C {embedding RagEmbedding path="none" typo=1} main {}',
                'unknown-embedding': 'collection C {embedding Missing path="none"} main {}',
                'overlap': 'collection C {embedding RagEmbedding path="none" chunk_max_bytes=8 overlap_max_bytes=8} main {}',
                'metric': 'collection C {embedding RagEmbedding path="none" metric="unsupported"} main {}',
                'duplicate': 'collection C {embedding RagEmbedding path="none" path="again"} main {}',
                'dynamic': 'collection C {embedding RagEmbedding path="none" max_chunks=1+1} main {}',
                'context': 'context C {collection Documents top_k=9 max_candidates=8} main {}',
                'nested': 'main {collection C {embedding RagEmbedding path="none"}}',
                'flow': 'flow Bad {collection Missing} main {}',
                'flow-duplicate': 'flow Bad {collection Documents collection Documents} main {}',
                'name': 'collection C {embedding RagEmbedding path="none"} func C() {} main {}',
            }
            for name, text in cases.items():
                source.write_text(prefix + text, encoding="utf-8")
                output = run(source, test, False)
                assert 'RagError:' in output, (name, output)
            assert not (test / 'none').exists(), 'Declaration performed filesystem I/O'
            if failures:
                raise AssertionError(failures)
            assert requests['alpha evidence: niño 💡\nSecond line.'] == 2, 'Idempotent/identical chunks were sent to the provider again'
            assert requests['slow-failure'] == 2, 'Timeout calls were replayed'
            assert requests['generation'] == 2
            assert requests['provider-failure'] == 2, 'Failed embeddings were replayed'
            print('PASS RAG harness: LF/CRLF, persistent SQLite, HTTP overlap, mutation conflicts, corruption rejection, offline reopen and strict schemas')
    finally:
        server.shutdown()
        worker.join(timeout=5)
        server.server_close()


if __name__ == '__main__':
    main()

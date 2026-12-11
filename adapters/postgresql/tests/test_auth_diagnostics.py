#!/usr/bin/env python3
"""Protocol-only regression: localized pre-auth errors must not terminate the adapter.
The loopback fixture only rejects startup; it is not evidence of real SQL functionality.
"""
from __future__ import annotations
import argparse
import json
import os
from pathlib import Path
import socketserver
import struct
import subprocess
import tempfile
import threading
import time

MESSAGES = [
    b'autentificaci\xf3n fallida para el usuario de prueba',
    b'invalid preauth bytes \xc0\xaf \xed\xa0\x80 \xf4\x90\x80\x80',
    'autenticación fallida — 用户'.encode('utf-8'),
]


def exact(sock, size):
    result = b''
    while len(result) < size:
        part = sock.recv(size - len(result))
        if not part:
            raise RuntimeError('startup connection closed')
        result += part
    return result


class RejectStartup(socketserver.BaseRequestHandler):
    def handle(self):
        self.request.settimeout(3)
        while True:
            size = struct.unpack('!I', exact(self.request, 4))[0]
            if not 8 <= size <= 65536:
                raise RuntimeError('unexpected startup size')
            packet = exact(self.request, size - 4)
            if size == 8 and struct.unpack('!I', packet)[0] in (80877103, 80877104):
                self.request.sendall(b'N')
                continue
            break
        # PostgreSQL ErrorResponse, SQLSTATE invalid_password. No authentication succeeds.
        fields = b'SFATAL\0C28P01\0M' + self.server.message + b'\0\0'
        self.request.sendall(b'E' + struct.pack('!I', len(fields) + 4) + fields)


def encode(value):
    if isinstance(value, dict):
        return ['dict', {key: encode(item) for key, item in value.items()}]
    if isinstance(value, list):
        return ['list', [encode(item) for item in value]]
    if isinstance(value, (int, float)):
        return ['number', value]
    return ['string', value]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--adapter', type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='axon auth diagnostic ') as folder:
        root = Path(folder)
        process = subprocess.Popen([str(args.adapter.resolve()), '--session-dir', str(root),
                                    '--parent-pid', str(os.getpid())],
                                   stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        def wait(path):
            deadline = time.monotonic() + 10
            while not path.exists():
                if process.poll() is not None:
                    raise RuntimeError('Adapter terminated on a connection error: ' +
                                       process.stderr.read().decode('utf-8', errors='replace'))
                if time.monotonic() >= deadline:
                    raise RuntimeError('Adapter protocol response timed out')
                time.sleep(.005)
            return json.loads(path.read_text(encoding='utf-8'))
        next_id = 0
        def request(method, values):
            nonlocal next_id
            next_id += 1
            key = str(next_id)
            value = {'protocol': 'axon.db/1', 'id': key, 'owner': '1',
                     'method': method, 'args': encode(values)}
            temporary = root / ('request-' + key + '.tmp')
            temporary.write_text(json.dumps(value), encoding='utf-8')
            temporary.replace(root / ('request-' + key + '.json'))
            result = wait(root / ('response-' + key + '.json'))
            if result.get('id') != key:
                raise RuntimeError('Response correlation mismatch')
            return result
        try:
            wait(root / 'ready.json')
            original_pid = process.pid
            for index, message in enumerate(MESSAGES):
                with socketserver.TCPServer(('127.0.0.1', 0), RejectStartup) as server:
                    server.message = message
                    thread = threading.Thread(target=server.serve_forever, daemon=True)
                    thread.start()
                    try:
                        config = {'driver': 'postgresql', 'database': 'postgres',
                                  'host': '127.0.0.1', 'port': server.server_address[1],
                                  'user': 'fixture_missing_user', 'sslmode': 'disable',
                                  'connect_timeout': 2, 'password': 'fixture_only'}
                        response = request('connect', [config])
                    finally:
                        server.shutdown()
                        thread.join(timeout=3)
                if response.get('ok') is not False or response.get('kind') != 'sql':
                    raise RuntimeError('Expected a SQL rejection, not success or transport failure')
                error = response.get('error', '')
                if not error.startswith('SqlError: postgresql:'):
                    raise RuntimeError('Original SQL error category was lost')
                if index == 0 and '\\xF3' not in error:
                    raise RuntimeError('Unknown raw diagnostic byte was not preserved')
                if index == 2 and message.decode('utf-8') not in error:
                    raise RuntimeError('Valid UTF-8 diagnostic was changed')
                if request('release_owner', []).get('ok') is not True:
                    raise RuntimeError('Adapter no longer accepts requests after rejection')
                if process.pid != original_pid or process.poll() is not None:
                    raise RuntimeError('Adapter was replaced or terminated')
            print('PASS pre-auth diagnostic errors are catchable; same adapter process survives')
        finally:
            if process.poll() is None:
                process.terminate()
            process.wait(timeout=5)
            process.stdout.close()
            process.stderr.close()
    return 0


if __name__ == '__main__':
    raise SystemExit(main())

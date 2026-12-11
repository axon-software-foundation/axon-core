#!/usr/bin/env python3
"""Run acceptance in a disposable PostgreSQL container, exposing loopback only."""
from __future__ import annotations
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import uuid


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--axon', type=Path, required=True)
    parser.add_argument('--adapter', type=Path, required=True)
    parser.add_argument('--cpp-tests', type=Path)
    parser.add_argument('--image', default='postgres:17')
    parser.add_argument('--repeat', type=int, default=1)
    args = parser.parse_args()
    docker = shutil.which('docker')
    if not docker:
        parser.error('Docker is required for this explicitly selected test mode')
    name = 'axon-pg-acceptance-' + uuid.uuid4().hex[:16]
    command = [docker, 'run', '--detach', '--rm', '--name', name,
               '-p', '127.0.0.1::5432', '-e', 'POSTGRES_USER=axon_fixture',
               '-e', 'POSTGRES_PASSWORD=axon_fixture_only', '-e', 'POSTGRES_DB=axon_fixture',
               '-e', 'POSTGRES_HOST_AUTH_METHOD=scram-sha-256', args.image]
    created = False
    try:
        subprocess.run(command, check=True, stdout=subprocess.PIPE, text=True)
        created = True
        deadline = time.monotonic() + 90
        while True:
            ready = subprocess.run([docker, 'exec', name, 'pg_isready', '-h', '127.0.0.1', '-U', 'axon_fixture', '-d', 'axon_fixture'],
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            if ready.returncode == 0:
                break
            if time.monotonic() >= deadline:
                raise RuntimeError('PostgreSQL container startup timed out')
            time.sleep(.5)
        info = json.loads(subprocess.check_output([docker, 'inspect', name], text=True))[0]
        port = int(info['NetworkSettings']['Ports']['5432/tcp'][0]['HostPort'])
        config = {'driver': 'postgresql', 'database': 'axon_fixture', 'host': '127.0.0.1',
                  'port': port, 'user': 'axon_fixture', 'password_env': 'AXON_POSTGRES_PASSWORD',
                  'sslmode': 'disable', 'connect_timeout': 5}
        with tempfile.TemporaryDirectory(prefix='axon pg docker ') as folder:
            path = Path(folder) / 'postgresql-config.json'
            path.write_text(json.dumps(config), encoding='utf-8')
            env = os.environ.copy()
            env['AXON_POSTGRES_PASSWORD'] = 'axon_fixture_only'
            script = Path(__file__).with_name('run_postgresql_acceptance.py')
            cmd = [sys.executable, str(script), '--axon', str(args.axon.resolve()),
                   '--adapter', str(args.adapter.resolve()), '--config', str(path),
                   '--repeat', str(args.repeat), '--scram-checks']
            if args.cpp_tests:
                cmd += ['--cpp-tests', str(args.cpp_tests.resolve())]
            return subprocess.run(cmd, env=env).returncode
    finally:
        if created:
            subprocess.run([docker, 'rm', '--force', name], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)


if __name__ == '__main__':
    raise SystemExit(main())

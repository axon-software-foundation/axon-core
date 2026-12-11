#!/usr/bin/env python3
"""Run real PostgreSQL acceptance against a configured user-managed service."""
from __future__ import annotations
import argparse
import json
import os
from pathlib import Path
import socket
import subprocess
import tempfile


def execute(command, *, env, cwd):
    result = subprocess.run([str(item) for item in command], env=env, cwd=cwd,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, encoding='utf-8', errors='replace', timeout=90)
    print(result.stdout, end='')
    if result.returncode:
        raise RuntimeError(f'Acceptance command failed with exit code {result.returncode}')
    return result.stdout


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--axon', type=Path, required=True)
    parser.add_argument('--adapter', type=Path, required=True)
    parser.add_argument('--config', type=Path, required=True)
    parser.add_argument('--cpp-tests', type=Path)
    parser.add_argument('--repeat', type=int, default=1)
    parser.add_argument('--scram-checks', action='store_true', help='Only for a fixture known to require SCRAM authentication')
    args = parser.parse_args()
    if not 1 <= args.repeat <= 100:
        parser.error('--repeat must be between 1 and 100')
    axon, adapter = args.axon.resolve(), args.adapter.resolve()
    cpp = args.cpp_tests.resolve() if args.cpp_tests else None
    for binary in [axon, adapter] + ([cpp] if cpp else []):
        if not binary.is_file():
            parser.error(f'Executable is missing: {binary}')
    source = Path(__file__).resolve().parent.parent
    config = json.loads(args.config.read_text(encoding='utf-8'))
    if not isinstance(config, dict) or config.get('driver') != 'postgresql':
        parser.error('--config must contain a PostgreSQL connection dictionary')
    config['executable'] = str(adapter)
    # Test copies use independent sessions; do not consume an application-provided name.
    config.pop('name', None)
    env = os.environ.copy()
    env['AXON_POSTGRESQL_ADAPTER'] = str(adapter)
    with tempfile.TemporaryDirectory(prefix='axon PostgreSQL acceptance ') as folder:
        work = Path(folder)
        path = work / 'postgresql-config.json'
        path.write_text(json.dumps(config), encoding='utf-8')
        if os.name != 'nt':
            path.chmod(0o600)
        env['AXON_POSTGRESQL_TEST_CONFIG'] = str(path)
        for repeat in range(args.repeat):
            print(f'PostgreSQL acceptance run {repeat + 1}/{args.repeat}', flush=True)
            if cpp:
                execute([cpp], env=env, cwd=work)
            output = execute([axon, 'run', source / 'examples/validation/postgresql.axon'], env=env, cwd=work)
            if 'PASS PostgreSQL service acceptance' not in output:
                raise RuntimeError('Axon acceptance did not reach its completion marker')
        if all(key in config for key in ('host', 'database', 'user')):
            uri_config = dict(config)
            uri_config.pop('connection_string', None)
            uri_config['connection_string_env'] = 'AXON_POSTGRESQL_ACCEPTANCE_URI'
            env['AXON_POSTGRESQL_ACCEPTANCE_URI'] = 'application_name=axon_uri_acceptance'
            # Retain explicit endpoint/TLS/credential fields so this still targets only
            # the selected fixture. The caller's configuration file is never changed.
            path.write_text(json.dumps(uri_config), encoding='utf-8')
            output = execute([axon, 'run', source / 'examples/validation/postgresql.axon'], env=env, cwd=work)
            if 'PASS PostgreSQL service acceptance' not in output:
                raise RuntimeError('Connection-string environment acceptance did not complete')
            path.write_text(json.dumps(config), encoding='utf-8')
        cases = []
        recovery_cases = []
        missing_role = dict(config, user='axon_role_deliberately_missing_3f4c851')
        cases.append({'label': 'missing user', 'config': missing_role})
        recovery_cases.append(cases[-1])
        missing = dict(config, database='axon_database_deliberately_missing_741bec')
        cases.append({'label': 'missing database', 'config': missing})
        recovery_cases.append(cases[-1])
        missing_secret = dict(config, password_env='AXON_POSTGRES_SECRET_DELIBERATELY_MISSING')
        missing_secret.pop('password', None)
        env.pop('AXON_POSTGRES_SECRET_DELIBERATELY_MISSING', None)
        cases.append({'label': 'missing explicit secret reference', 'config': missing_secret})
        if args.scram_checks:
            bad = dict(config, password_env='AXON_POSTGRES_BAD_PASSWORD')
            bad.pop('password', None)
            env['AXON_POSTGRES_BAD_PASSWORD'] = 'deliberately-invalid-fixture-password'
            cases.append({'label': 'rejected credentials', 'config': bad})
            recovery_cases.append(cases[-1])
        if config.get('sslmode') == 'verify-full' and config.get('sslrootcert'):
            cases.append({'label': 'untrusted or missing certificate authority',
                          'config': dict(config, sslrootcert=str(work / 'missing-ca.crt'))})
            wrong_host = dict(config, host='invalid.axon.test', hostaddr='127.0.0.1')
            cases.append({'label': 'TLS hostname mismatch', 'config': wrong_host})
        with socket.socket() as refused:
            refused.bind(('127.0.0.1', 0))
            bad = dict(config, host='127.0.0.1', hostaddr='127.0.0.1',
                       port=refused.getsockname()[1], connect_timeout=1)
            cases.append({'label': 'refused local endpoint', 'config': bad})
            (work / 'postgresql-negative-configs.json').write_text(json.dumps(cases), encoding='utf-8')
            output = execute([axon, 'run', source / 'examples/validation/postgresql_connection_errors.axon'], env=env, cwd=work)
            if 'PASS PostgreSQL connection error acceptance' not in output:
                raise RuntimeError('Connection-error acceptance did not complete')
        (work / 'postgresql-auth-recovery-configs.json').write_text(json.dumps(recovery_cases), encoding='utf-8')
        for repeat in range(args.repeat):
            print(f'PostgreSQL rejected-connection recovery {repeat + 1}/{args.repeat}', flush=True)
            output = execute([axon, 'run', source / 'examples/validation/postgresql_auth_recovery.axon'], env=env, cwd=work)
            if 'PASS PostgreSQL authentication recovery' not in output:
                raise RuntimeError('Authentication recovery acceptance did not complete')
        if not args.scram_checks:
            print('SKIP wrong-password recovery: use --scram-checks only with a server requiring password authentication')
    print('PASS real PostgreSQL harness: isolated working directory and explicit external resources')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())

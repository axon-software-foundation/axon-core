#!/usr/bin/env python3
"""Own a disposable PostgreSQL fixture; never stop or reconfigure a user's service."""
from __future__ import annotations
import argparse
import contextlib
import json
import os
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import time


def run(args, **kwargs):
    try:
        return subprocess.run([str(x) for x in args], check=True, **kwargs)
    except subprocess.CalledProcessError as error:
        def decoded(value):
            return value.decode('utf-8', errors='replace') if isinstance(value, bytes) else (value or '')
        details = '\n'.join(value for value in (decoded(error.stdout), decoded(error.stderr)) if value)
        raise RuntimeError(f'Fixture command failed ({error.returncode}): {args[0]}\n{details}') from error


def server_diagnostics(config_file: Path):
    """Report only this disposable server's log, before its directory is removed."""
    log_path = config_file.parent / 'server.log'
    try:
        # Bound the diagnostic output even if a failing query produced a large log.
        with log_path.open('rb') as stream:
            stream.seek(0, os.SEEK_END)
            stream.seek(max(0, stream.tell() - 65536))
            tail = stream.read().decode('utf-8', errors='replace')
        print('\n--- Owned PostgreSQL fixture server log (last 64 KiB) ---', file=sys.stderr, flush=True)
        print(tail, file=sys.stderr, flush=True)
        print('--- End owned PostgreSQL fixture server log ---', file=sys.stderr, flush=True)
    except OSError as error:
        print(f'Cannot read owned PostgreSQL fixture log: {error}', file=sys.stderr, flush=True)


@contextlib.contextmanager
def fixture(bin_dir: Path, tls: bool = False):
    suffix = '.exe' if os.name == 'nt' else ''
    initdb = bin_dir / ('initdb' + suffix)
    postgres = bin_dir / ('postgres' + suffix)
    pg_ctl = bin_dir / ('pg_ctl' + suffix)
    for tool in (initdb, postgres, pg_ctl):
        if not tool.is_file():
            raise RuntimeError(f'PostgreSQL fixture tool is missing: {tool}')
    with tempfile.TemporaryDirectory(prefix='axon pg service ') as folder:
        root = Path(folder)
        data = root / 'data'
        password = root / 'password.txt'
        password.write_text('axon_fixture_only\n', encoding='utf-8')
        if os.name != 'nt':
            password.chmod(0o600)
        run([initdb, '-D', data, '-U', 'axon_fixture', '--locale=C', '--encoding=UTF8',
             '--auth-local=trust', '--auth-host=scram-sha-256', f'--pwfile={password}', '--no-instructions'],
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        with socket.socket() as reservation:
            reservation.bind(('127.0.0.1', 0))
            port = reservation.getsockname()[1]
        config = {'driver': 'postgresql', 'database': 'postgres', 'host': '127.0.0.1',
                  'port': port, 'user': 'axon_fixture', 'password_env': 'AXON_POSTGRES_PASSWORD',
                  'sslmode': 'disable', 'connect_timeout': 5}
        if tls:
            openssl = shutil.which('openssl')
            if not openssl:
                raise RuntimeError('openssl is required for the TLS fixture')
            key, cert = data / 'server.key', data / 'server.crt'
            # Own the fixture's TLS configuration instead of inheriting OPENSSL_CONF
            # from another installed application (for example a PostgreSQL ODBC client).
            tls_config = root / 'fixture-openssl.cnf'
            tls_config.write_text(
                '[req]\nprompt=no\ndistinguished_name=dn\nx509_extensions=server\n'
                '[dn]\nCN=localhost\n'
                '[server]\nsubjectAltName=DNS:localhost\n'
                'basicConstraints=critical,CA:TRUE\n'
                'keyUsage=critical,digitalSignature,keyEncipherment,keyCertSign\n'
                'extendedKeyUsage=serverAuth\n', encoding='ascii')
            openssl_env = os.environ.copy()
            openssl_env['OPENSSL_CONF'] = str(tls_config)
            run([openssl, 'req', '-x509', '-newkey', 'rsa:2048', '-noenc', '-days', '2',
                 '-batch', '-config', tls_config, '-keyout', key, '-out', cert],
                stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=openssl_env)
            if os.name != 'nt':
                key.chmod(0o600)
            with (data / 'postgresql.conf').open('a', encoding='utf-8') as out:
                out.write("\nssl=on\nssl_cert_file='server.crt'\nssl_key_file='server.key'\n")
            config.update(host='localhost', hostaddr='127.0.0.1', sslmode='verify-full', sslrootcert=str(cert))
        log_path = root / 'server.log'
        log = None
        process = None
        try:
            if os.name == 'nt':
                # pg_ctl uses PostgreSQL's own restricted-token launcher on Windows.
                # Direct postgres.exe inherits an elevated hosted-runner token and refuses it.
                options = f'-h 127.0.0.1 -p {port} -k "" -F'
                # A detached server can inherit a pipe handle through pg_ctl on
                # Windows. communicate() then waits for EOF until the server stops.
                # Use a regular file: wait only for pg_ctl, not its descendants' pipes.
                ctl_log = root / 'pg-ctl-start.log'
                with ctl_log.open('wb') as ctl_output:
                    try:
                        run([pg_ctl, '-D', data, '-l', log_path, '-w', '-t', '20',
                             '-o', options, 'start'], stdin=subprocess.DEVNULL,
                            stdout=ctl_output, stderr=subprocess.STDOUT, timeout=30)
                    except BaseException:
                        ctl_output.flush()
                        print(ctl_log.read_text(encoding='utf-8', errors='replace'),
                              file=sys.stderr, flush=True)
                        server_diagnostics(root / 'postgresql-config.json')
                        raise
            else:
                log = log_path.open('w+', encoding='utf-8')
                process = subprocess.Popen([str(postgres), '-D', str(data), '-h', '127.0.0.1',
                                            '-p', str(port), '-k', '', '-F'],
                                           stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT)
                deadline = time.monotonic() + 20
                while True:
                    if process.poll() is not None:
                        log.seek(0)
                        raise RuntimeError('PostgreSQL fixture exited:\n' + log.read())
                    try:
                        with socket.create_connection(('127.0.0.1', port), timeout=.1):
                            break
                    except OSError:
                        if time.monotonic() >= deadline:
                            raise RuntimeError('PostgreSQL fixture startup timed out')
                        time.sleep(.05)
            config_file = root / 'postgresql-config.json'
            config_file.write_text(json.dumps(config), encoding='utf-8')
            env = os.environ.copy()
            env['AXON_POSTGRES_PASSWORD'] = 'axon_fixture_only'
            env['AXON_POSTGRESQL_TEST_CONFIG'] = str(config_file)
            yield config_file, env
        finally:
            owned_running = (process is not None and process.poll() is None) or (
                process is None and (data / 'postmaster.pid').exists())
            if owned_running:
                with (root / 'pg-ctl-stop.log').open('wb') as ctl_output:
                    stopped = subprocess.run([str(pg_ctl), '-D', str(data), '-m', 'fast',
                                              '-t', '10', '-w', 'stop'], stdin=subprocess.DEVNULL,
                                             stdout=ctl_output, stderr=subprocess.STDOUT, timeout=15)
                    if process is None and stopped.returncode:
                        run([pg_ctl, '-D', data, '-m', 'immediate', '-t', '10', '-w', 'stop'],
                            stdin=subprocess.DEVNULL, stdout=ctl_output,
                            stderr=subprocess.STDOUT, timeout=15)
            if process is not None:
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(timeout=5)
            if log is not None:
                log.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--server-bin', required=True, type=Path)
    parser.add_argument('--tls', action='store_true')
    parser.add_argument('command', nargs=argparse.REMAINDER,
                        help='Command; {config} is replaced by the temporary JSON config path')
    args = parser.parse_args()
    command = args.command
    if command and command[0] == '--':
        command = command[1:]
    if not command:
        parser.error('a command after -- is required')
    suffix = '.exe' if os.name == 'nt' else ''
    run([args.server_bin.resolve() / ('postgres' + suffix), '--version'])
    with fixture(args.server_bin.resolve(), args.tls) as (config, env):
        command = [arg.replace('{config}', str(config)) for arg in command]
        try:
            result = subprocess.run(command, env=env)
        except BaseException:
            server_diagnostics(config)
            raise
        if result.returncode:
            server_diagnostics(config)
        return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())

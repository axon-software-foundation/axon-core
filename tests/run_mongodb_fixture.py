"""Owned loopback MongoDB fixture; never starts/stops the operator's existing service."""
import argparse
import json
import os
from pathlib import Path
import secrets
import shutil
import socket
import subprocess
import sys
import tempfile
import time
from urllib.parse import quote


def tls_files(root, ip_identity=False, cluster_identity=False):
    openssl = shutil.which("openssl")
    if not openssl:
        raise SystemExit("OpenSSL is required for the TLS fixture")
    # Do not inherit an unrelated/stale PostgreSQL or ODBC OPENSSL_CONF.
    conf = root / "openssl.cnf"
    identity = "IP:127.0.0.1" if ip_identity else "DNS:localhost"
    subject = "127.0.0.1" if ip_identity else "localhost"
    # A CA and its signed leaf must be distinct certificates. Reusing a single
    # self-signed CA as the server leaf fails in mongod's Windows TLS backend
    # when it inserts both certificates into the same memory certificate store.
    conf.write_text(
        "[req]\ndistinguished_name=dn\nprompt=no\n"
        f"[dn]\nCN={subject}\n"
        "[ca]\nbasicConstraints=critical,CA:TRUE,pathlen:0\n"
        "keyUsage=critical,keyCertSign,cRLSign\nsubjectKeyIdentifier=hash\n"
        f"[server]\nsubjectAltName={identity}\n"
        "basicConstraints=critical,CA:FALSE\n"
        "keyUsage=critical,digitalSignature,keyEncipherment\n"
        f"extendedKeyUsage={'serverAuth,clientAuth' if cluster_identity else 'serverAuth'}\nsubjectKeyIdentifier=hash\n"
        "authorityKeyIdentifier=keyid,issuer\n", encoding="utf-8")
    env = dict(os.environ, OPENSSL_CONF=str(conf))
    commands = [
        ["req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "2",
         "-config", str(conf), "-extensions", "ca", "-subj", "/CN=Axon fixture CA",
         "-keyout", str(root / "ca.key"), "-out", str(root / "ca.crt")],
        ["req", "-new", "-newkey", "rsa:2048", "-nodes", "-config", str(conf),
         "-keyout", str(root / "server.key"), "-out", str(root / "server.csr")],
        ["x509", "-req", "-in", str(root / "server.csr"), "-CA", str(root / "ca.crt"),
         "-CAkey", str(root / "ca.key"), "-set_serial", "2", "-days", "2",
         "-extfile", str(conf), "-extensions", "server", "-out", str(root / "server.crt")],
    ]
    for command in commands:
        completed = subprocess.run([openssl, *command], env=env, capture_output=True,
                                   text=True, errors="replace", timeout=30)
        if completed.returncode:
            raise RuntimeError("MongoDB fixture certificate generation failed: " + completed.stderr)
    pem = root / "server.pem"
    pem.write_bytes((root / "server.key").read_bytes() + (root / "server.crt").read_bytes())
    return pem, root / "ca.crt"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--mongod", required=True)
    parser.add_argument("--admin-helper", required=True)
    parser.add_argument("--axon", required=True)
    parser.add_argument("--adapter", required=True)
    parser.add_argument("--tls", action="store_true")
    parser.add_argument("--tls-ip", action="store_true", help="Use an IP SAN instead of a DNS SAN")
    parser.add_argument("--replica-set", action="store_true", help="Owned single-node replica set for transactions")
    parser.add_argument("--bulk-only", action="store_true", help="Owned fixture for the bulk milestone")
    parser.add_argument("--command", nargs=argparse.REMAINDER, help="Owned fixture command; {config} selects its JSON profile")
    args = parser.parse_args()
    if args.command == [] or (args.command and args.bulk_only):
        parser.error("--command needs a command and cannot be combined with --bulk-only")
    if args.tls_ip and not args.tls:
        parser.error("--tls-ip requires --tls")
    good_host = "127.0.0.1" if args.tls_ip else "localhost"
    wrong_host = "localhost" if args.tls_ip else "127.0.0.1"
    mongod = str(Path(args.mongod).resolve())
    helper = str(Path(args.admin_helper).resolve())
    axon, adapter = str(Path(args.axon).resolve()), str(Path(args.adapter).resolve())
    with tempfile.TemporaryDirectory(prefix="axon mongodb fixture ") as folder:
        root = Path(folder)
        data = root / "data"
        data.mkdir()
        with socket.socket() as port_socket:
            port_socket.bind(("127.0.0.1", 0))
            port = port_socket.getsockname()[1]
        cmd = [mongod, "--dbpath", str(data), "--bind_ip", "127.0.0.1", "--port", str(port),
               "--auth", "--quiet"]
        if os.name != "nt":
            cmd.append("--nounixsocket")
        if args.replica_set:
            key = root / "replica.key"
            key.write_text(secrets.token_urlsafe(48).replace("-", "A").replace("_", "B"), encoding="ascii")
            key.chmod(0o600)
            cmd += ["--replSet", "axon_fixture", "--keyFile", str(key),
                    "--setParameter", "enableTestCommands=1"]
        tls = ""
        if args.tls:
            pem, ca = tls_files(root, args.tls_ip, cluster_identity=args.replica_set)
            cmd += ["--tlsMode", "requireTLS", "--tlsCertificateKeyFile", str(pem),
                    "--tlsCAFile", str(ca), "--tlsAllowConnectionsWithoutCertificates"]
            tls = "&tls=true&tlsCAFile=" + quote(str(ca).replace("\\", "/"), safe="")
        plain_options = f"directConnection=true&serverSelectionTimeoutMS=5000{tls}"
        bootstrap = f"mongodb://{good_host}:{port}/admin?{plain_options}"
        env = dict(os.environ, AXON_MONGODB_FIXTURE_PASSWORD=secrets.token_urlsafe(24), AXON_MONGODB_BOOTSTRAP_URI=bootstrap)
        with (root / "mongod.log").open("wb") as log:
            server = subprocess.Popen(cmd, stdin=subprocess.DEVNULL, stdout=log, stderr=log)
            try:
                deadline = time.monotonic() + 30
                while True:
                    if server.poll() is not None:
                        raise RuntimeError("Owned mongod exited during startup: " + (root / "mongod.log").read_text(errors="replace")[-8000:])
                    try:
                        with socket.create_connection(("127.0.0.1", port), timeout=0.2):
                            break
                    except OSError:
                        if time.monotonic() >= deadline:
                            raise TimeoutError("Owned mongod did not start")
                        time.sleep(0.1)
                if args.replica_set:
                    subprocess.run([helper, "--init-replica", "AXON_MONGODB_BOOTSTRAP_URI", f"{good_host}:{port}"],
                                   env=env, check=True, capture_output=True, timeout=45)
                subprocess.run([helper, "AXON_MONGODB_BOOTSTRAP_URI", "axon_fixture", "AXON_MONGODB_FIXTURE_PASSWORD", "root"],
                               env=env, check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=20)
                password = quote(env["AXON_MONGODB_FIXTURE_PASSWORD"], safe="")
                good = f"mongodb://axon_fixture:{password}@{good_host}:{port}/?authSource=admin&{plain_options}"
                env["AXON_MONGODB_TEST_URI"] = good
                env["AXON_MONGODB_READ_PASSWORD"] = secrets.token_urlsafe(24)
                subprocess.run([helper, "AXON_MONGODB_TEST_URI", "axon_read", "AXON_MONGODB_READ_PASSWORD", "read"],
                               env=env, check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=20)
                env["AXON_MONGODB_READ_URI"] = good.replace("axon_fixture:", "axon_read:", 1).replace(password, quote(env["AXON_MONGODB_READ_PASSWORD"], safe=""), 1)
                env["AXON_MONGODB_BAD_AUTH_URI"] = good.replace(password, "deliberately_wrong", 1)
                env["AXON_MONGODB_BAD_USER_URI"] = good.replace("axon_fixture:", "axon_missing_role:", 1)
                with socket.socket() as unused:
                    unused.bind(("127.0.0.1", 0))
                    refused = unused.getsockname()[1]
                env["AXON_MONGODB_REFUSED_URI"] = f"mongodb://127.0.0.1:{refused}/?directConnection=true"
                base = {"driver": "mongodb", "database": "axon_acceptance",
                        "connection_string_env": "AXON_MONGODB_TEST_URI", "connect_timeout": 2}
                negative = []
                for name in ["AXON_MONGODB_BAD_AUTH_URI", "AXON_MONGODB_BAD_USER_URI", "AXON_MONGODB_REFUSED_URI"]:
                    negative.append(dict(base, connection_string_env=name, connect_timeout=0.2))
                if args.tls:
                    env["AXON_MONGODB_UNTRUSTED_URI"] = good.replace("&tlsCAFile=" + quote(str(ca).replace("\\", "/"), safe=""), "")
                    env["AXON_MONGODB_HOSTNAME_URI"] = good.replace(f"@{good_host}:", f"@{wrong_host}:")
                    negative += [dict(base, connection_string_env=name, connect_timeout=0.2)
                                 for name in ["AXON_MONGODB_UNTRUSTED_URI", "AXON_MONGODB_HOSTNAME_URI"]]
                profile = root / "fixture.json"
                profile.write_text(json.dumps({"connection": base, "negative_configs": negative,
                                                "readonly_config": dict(base, connection_string_env="AXON_MONGODB_READ_URI")}), encoding="utf-8")
                if args.command:
                    command = [item.replace("{config}", str(profile)) for item in args.command]
                    subprocess.run(command, env=env, check=True, timeout=240)
                elif args.bulk_only:
                    command = [sys.executable, str(Path(__file__).with_name("run_mongodb_transactions.py")),
                               "--axon", axon, "--adapter", adapter, "--config", str(profile), "--bulk-only"]
                    if args.replica_set:
                        command += ["--admin-helper", helper]
                    subprocess.run(command, env=env, check=True, timeout=140)
                else:
                    subprocess.run([sys.executable, str(Path(__file__).with_name("run_mongodb_acceptance.py")),
                                    "--axon", axon, "--adapter", adapter, "--config", str(profile)],
                                   env=env, check=True, timeout=130)
                    if args.replica_set:
                        subprocess.run([sys.executable, str(Path(__file__).with_name("run_mongodb_transactions.py")),
                                        "--axon", axon, "--adapter", adapter, "--config", str(profile),
                                        "--admin-helper", helper], env=env, check=True, timeout=140)
                    else:
                        subprocess.run([sys.executable, str(Path(__file__).with_name("run_mongodb_transactions.py")),
                                        "--axon", axon, "--adapter", adapter, "--config", str(profile),
                                        "--standalone"], env=env, check=True, timeout=130)
                print("PASS owned MongoDB fixture: real SCRAM service" + (", verified TLS and negative identities" if args.tls else ""))
            except Exception:
                diagnostic = (root / "mongod.log").read_text(errors="replace")[-16000:]
                for name in ["AXON_MONGODB_FIXTURE_PASSWORD", "AXON_MONGODB_READ_PASSWORD"]:
                    if env.get(name):
                        diagnostic = diagnostic.replace(env[name], "[redacted]")
                print("Owned MongoDB failure diagnostics:\n" + diagnostic, file=sys.stderr)
                raise
            finally:
                if server.poll() is None:
                    server.terminate()
                    try:
                        server.wait(timeout=15)
                    except subprocess.TimeoutExpired:
                        server.kill()
                        server.wait(timeout=5)


if __name__ == "__main__":
    main()

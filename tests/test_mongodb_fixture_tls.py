"""Verify the real disposable certificate chains without a server or system trust changes."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from unittest.mock import patch

from run_mongodb_fixture import tls_files


class FixtureCertificates(unittest.TestCase):
    def test_replica_identity_supports_internal_tls_client_connections(self):
        with tempfile.TemporaryDirectory(prefix="axon replica certificate ") as directory:
            root = Path(directory)
            _, ca = tls_files(root, cluster_identity=True)
            for purpose in ("sslserver", "sslclient"):
                completed = subprocess.run(
                    [shutil.which("openssl"), "verify", "-no-CApath", "-no-CAstore", "-CAfile", str(ca),
                     "-purpose", purpose, "-verify_hostname", "localhost", str(root / "server.crt")],
                    capture_output=True, text=True, errors="replace", timeout=20,
                    env=dict(os.environ, OPENSSL_CONF=str(root / "openssl.cnf")))
                self.assertEqual(completed.returncode, 0, completed.stderr)

    def test_separate_ca_and_verified_dns_ip_leaves(self):
        openssl = shutil.which("openssl")
        self.assertIsNotNone(openssl, "OpenSSL is required for the TLS fixture")
        with tempfile.TemporaryDirectory(prefix="axon certificate regression ") as directory:
            root = Path(directory)
            profiles = []
            for ip_identity in (False, True):
                folder = root / ("ip" if ip_identity else "dns")
                folder.mkdir()
                # Stale PostgreSQL/ODBC configuration must not affect generation.
                with patch.dict(os.environ, {"OPENSSL_CONF": str(root / "missing.cnf")}):
                    pem, ca = tls_files(folder, ip_identity)
                profiles.append((folder, pem, ca, ip_identity))

            for folder, pem, ca, ip_identity in profiles:
                with self.subTest(ip_identity=ip_identity):
                    leaf = folder / "server.crt"
                    self.assertNotEqual(ca.read_bytes(), leaf.read_bytes())
                    self.assertEqual(pem.read_bytes(), (folder / "server.key").read_bytes() + leaf.read_bytes())
                    self.assertNotIn(ca.read_bytes(), pem.read_bytes())

                    def run(*arguments):
                        return subprocess.run(
                            [openssl, *map(str, arguments)], capture_output=True, text=True,
                            errors="replace", timeout=20,
                            env=dict(os.environ, OPENSSL_CONF=str(folder / "openssl.cnf")))

                    def succeeds(*arguments):
                        completed = run(*arguments)
                        self.assertEqual(completed.returncode, 0, completed.stderr)
                        return completed.stdout

                    self.assertIn("CA:TRUE", succeeds("x509", "-in", ca, "-noout", "-ext", "basicConstraints"))
                    self.assertIn("CA:FALSE", succeeds("x509", "-in", leaf, "-noout", "-ext", "basicConstraints"))
                    self.assertEqual(succeeds("x509", "-in", leaf, "-pubkey", "-noout"),
                                     succeeds("pkey", "-in", folder / "server.key", "-pubout"))
                    common = ["verify", "-no-CApath", "-no-CAstore", "-purpose", "sslserver"]
                    identity = ["-verify_ip", "127.0.0.1"] if ip_identity else ["-verify_hostname", "localhost"]
                    succeeds(*common, "-CAfile", ca, *identity, leaf)
                    wrong = ["-verify_hostname", "localhost"] if ip_identity else ["-verify_ip", "127.0.0.1"]
                    self.assertNotEqual(run(*common, "-CAfile", ca, *wrong, leaf).returncode, 0)
                    other_ca = profiles[0 if ip_identity else 1][2]
                    self.assertNotEqual(run(*common, "-CAfile", other_ca, *identity, leaf).returncode, 0)
                    self.assertNotEqual(run(*common, "-no-CAfile", *identity, leaf).returncode, 0)


if __name__ == "__main__":
    unittest.main()

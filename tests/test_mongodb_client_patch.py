"""Use the actual pinned upstream source to check staging, idempotence and drift rejection."""
import argparse
import hashlib
from pathlib import Path
import tarfile
import tempfile
from patch_mongodb_client import ORIGINAL_SHA256, PATCHED_SHA256, RELATIVE_SOURCE, patch_client


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--archive", required=True)
    args = parser.parse_args()
    with tarfile.open(args.archive) as archive:
        original = archive.extractfile("mongo-c-driver-2.5.8/" + RELATIVE_SOURCE.as_posix()).read()
    assert hashlib.sha256(original).hexdigest() == ORIGINAL_SHA256
    with tempfile.TemporaryDirectory(prefix="axon mongodb source patch ") as directory:
        root = Path(directory)
        target = root / RELATIVE_SOURCE
        target.parent.mkdir(parents=True)
        target.write_bytes(original)
        assert patch_client(root) is True
        patched = target.read_bytes()
        assert hashlib.sha256(patched).hexdigest() == PATCHED_SHA256
        assert patch_client(root) is False and target.read_bytes() == patched
        assert b"X509_verify_cert(ctx) == 1" in patched
        assert b"ASN1_STRING_get_length(ext_data)" in patched
        for changed in [original + b"\n/* unknown change */\n", patched.replace(b"configured == 1", b"configured == 0")]:
            target.write_bytes(changed)
            try:
                patch_client(root)
            except ValueError:
                assert target.read_bytes() == changed
            else:
                raise AssertionError("Unreviewed source was accepted")
    print("PASS MongoDB SDK patch: reviewed bytes, idempotence and no writes on source drift")


if __name__ == "__main__":
    main()

"""Explicit CI/developer fixture prerequisites; never invoked by the Axon core build."""
import argparse
import hashlib
from pathlib import Path, PurePosixPath
import shutil
import tarfile
import tempfile
import time
import urllib.request
import zipfile
from patch_mongodb_client import patch_client

COMPONENTS = {
    "client": ("https://codeload.github.com/mongodb/mongo-c-driver/tar.gz/refs/tags/2.5.8",
               "824718c8cff845c866038c7c9fc988a172b9d756cffe9fefc4ca9073785374c5"),
    "linux-server": ("https://fastdl.mongodb.org/linux/mongodb-linux-x86_64-ubuntu2204-7.0.30.tgz",
                     "2a6eb856a481a8bca47601a1ad62d26a58adf1999f1a023595de42f94f900d2a"),
    "windows-server": ("https://fastdl.mongodb.org/windows/mongodb-windows-x86_64-7.0.30.zip",
                       "656050b5cc1739ebe7ed2ef5a60b5c983fb3d8791f1a4bcc4bb4686a5c007822"),
}


def digest(path):
    value = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            value.update(chunk)
    return value.hexdigest()


def safe_path(root, name):
    relative = PurePosixPath(name)
    if relative.is_absolute() or ".." in relative.parts or "\\" in name or ":" in name:
        raise ValueError("Unsafe prerequisite archive path")
    target = root.joinpath(*relative.parts)
    if root.resolve() not in target.resolve().parents and target.resolve() != root.resolve():
        raise ValueError("Archive member escapes extraction root")
    return target


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("component", choices=COMPONENTS)
    parser.add_argument("--destination", required=True)
    args = parser.parse_args()
    url, expected = COMPONENTS[args.component]
    root = Path(args.destination).resolve()
    root.mkdir(parents=True, exist_ok=True)
    archive = root / (args.component + ".archive")
    if not archive.exists() or digest(archive) != expected:
        for attempt in range(3):
            temporary = None
            try:
                with tempfile.NamedTemporaryFile(dir=root, delete=False) as output:
                    temporary = Path(output.name)
                    with urllib.request.urlopen(url, timeout=30) as response:
                        shutil.copyfileobj(response, output)
                if digest(temporary) != expected:
                    raise ValueError("Prerequisite SHA256 mismatch")
                temporary.replace(archive)
                break
            except Exception:
                if temporary:
                    temporary.unlink(missing_ok=True)
                if attempt == 2:
                    raise
                time.sleep(attempt + 1)
    # Extract regular files/directories only; these pinned upstream archives contain no links.
    if zipfile.is_zipfile(archive):
        with zipfile.ZipFile(archive) as source:
            for item in source.infolist():
                target = safe_path(root, item.filename)
                if item.is_dir():
                    target.mkdir(parents=True, exist_ok=True)
                else:
                    target.parent.mkdir(parents=True, exist_ok=True)
                    with source.open(item) as stream, target.open("wb") as out:
                        shutil.copyfileobj(stream, out)
    else:
        with tarfile.open(archive) as source:
            for item in source:
                target = safe_path(root, item.name)
                if item.isdir():
                    target.mkdir(parents=True, exist_ok=True)
                elif item.isfile():
                    target.parent.mkdir(parents=True, exist_ok=True)
                    with source.extractfile(item) as stream, target.open("wb") as out:
                        shutil.copyfileobj(stream, out)
                    target.chmod(item.mode & 0o777)
                else:
                    raise ValueError("Prerequisite archive contains a non-regular member")
    if args.component == "client":
        patch_client(root / "mongo-c-driver-2.5.8")
        print("PASS reviewed MongoDB client OpenSSL 4.1 compatibility patch")
    print("PASS verified external prerequisite:", args.component)


if __name__ == "__main__":
    main()

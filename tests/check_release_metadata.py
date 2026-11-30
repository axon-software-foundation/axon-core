"""Validate the exact source/build/tag release identity without external services."""
import argparse
import os
from pathlib import Path
import re
import subprocess
import sys

VERSION_PATTERN = r"(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)(?:-(?:alpha|beta|rc)\.(?:0|[1-9][0-9]*))?"


def validate(root, executable, environment):
    version = (root / "VERSION").read_text(encoding="utf-8").strip()
    if not re.fullmatch(VERSION_PATTERN, version):
        raise ValueError("Invalid VERSION: " + repr(version))
    changelog = (root / "CHANGELOG.md").read_text(encoding="utf-8")
    entries = re.findall(r"^## \[([^\]]+)\]", changelog, re.MULTILINE)
    releases = [entry for entry in entries if entry != "Unreleased"]
    if not releases or releases[0] != version:
        raise ValueError("First release in CHANGELOG.md must match VERSION=" + version)
    notes_heading = (root / "docs/RELEASE_NOTES.md").read_text(encoding="utf-8").splitlines()[0]
    if notes_heading != "# Axon " + version:
        raise ValueError("Release-note heading must match VERSION=" + version)
    if environment.get("GITHUB_REF_TYPE") == "tag":
        tag = environment.get("GITHUB_REF_NAME", "")
        if tag != "v" + version:
            raise ValueError("Tag " + tag + " does not match v" + version)
    completed = subprocess.run([str(executable), "version"], stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE, encoding="utf-8", errors="replace", timeout=5)
    if completed.returncode:
        raise ValueError("CLI version failed: " + completed.stderr)
    output = re.sub(r"\x1b\[[0-9;]*m", "", completed.stdout)
    found = re.search(r"^\s*Version\s*:\s*(\S+)", output, re.MULTILINE)
    if not found or found.group(1) != version:
        raise ValueError("CLI does not report exact VERSION=" + version)
    print("PASS release metadata: VERSION, first changelog entry, notes, CLI and CI tag agree (" + version + ")")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--axon", type=Path, required=True)
    args = parser.parse_args()
    try:
        validate(Path(__file__).resolve().parents[1], args.axon.resolve(), os.environ)
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print("FAIL release metadata: " + str(error), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

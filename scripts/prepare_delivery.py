#!/usr/bin/env python3
"""Controlled delivery: validate an exact main commit, verify packages, prepare a draft only."""
import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tarfile
import urllib.error
import urllib.parse
import urllib.request
import zipfile

REPOSITORY = "axon-software-foundation/axon-core"
VERSION_RE = r"(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)(?:-(?:alpha|beta|rc)\.(?:0|[1-9][0-9]*))?"
PLATFORMS = {"windows-x64": "zip", "linux-x86_64": "tar.gz"}


def git(*args):
    return subprocess.check_output(["git", *args], text=True).strip()


class GitHub:
    def __init__(self):
        token = os.environ.get("GH_TOKEN") or os.environ.get("GITHUB_TOKEN")
        if not token:
            raise ValueError("GitHub Actions token is required")
        self.headers = {"Authorization": "Bearer " + token,
                        "Accept": "application/vnd.github+json",
                        "X-GitHub-Api-Version": "2022-11-28",
                        "User-Agent": "axon-controlled-delivery"}

    def request(self, path, data=None, method="GET", missing_ok=False):
        payload = None if data is None else json.dumps(data).encode("utf-8")
        return self._request("https://api.github.com/repos/" + REPOSITORY + path,
                             payload, method, "application/json", missing_ok)

    def _request(self, url, data, method, content_type, missing_ok=False):
        headers = dict(self.headers)
        headers["Content-Type"] = content_type
        request = urllib.request.Request(url, data=data, method=method, headers=headers)
        # Do not forward an authenticated request to an unexpected redirect host.
        class NoRedirect(urllib.request.HTTPRedirectHandler):
            def redirect_request(self, *args, **kwargs):
                return None
        try:
            with urllib.request.build_opener(NoRedirect).open(request, timeout=120) as response:
                return json.load(response)
        except urllib.error.HTTPError as error:
            if error.code == 404 and missing_ok:
                return None
            raise ValueError(f"GitHub request failed with HTTP {error.code}: {method}") from None

    def upload(self, release, file):
        base = release["upload_url"].split("{", 1)[0]
        parsed = urllib.parse.urlsplit(base)
        expected = f"/repos/{REPOSITORY}/releases/{release['id']}/assets"
        if parsed.scheme != "https" or parsed.netloc != "uploads.github.com" or parsed.path != expected or parsed.query:
            raise ValueError("Unexpected GitHub asset-upload endpoint")
        return self._request(base + "?name=" + urllib.parse.quote(file.name, safe=""),
                             file.read_bytes(), "POST", "application/octet-stream")


def validate_version(root, version):
    if not re.fullmatch(VERSION_RE, version):
        raise ValueError("Version must be X.Y.Z[-alpha.N|-beta.N|-rc.N], without v")
    if (root / "VERSION").read_text().strip() != version:
        raise ValueError("Requested version does not match VERSION at the selected commit")
    entries = re.findall(r"^## \[([^\]]+)\]", (root / "CHANGELOG.md").read_text(), re.M)
    released = [entry for entry in entries if entry != "Unreleased"]
    if not released or released[0] != version:
        raise ValueError("First changelog release must match VERSION")
    notes = (root / "docs/RELEASE_NOTES.md").read_text()
    if not notes.splitlines() or notes.splitlines()[0] != "# Axon " + version:
        raise ValueError("Release notes do not match VERSION")
    return notes


def check_tag(api, version, sha):
    obj = api.request("/git/ref/tags/" + urllib.parse.quote("v" + version, safe=""), missing_ok=True)
    if obj is None:
        return  # The maintainer may create the tag when publishing the draft in the web UI.
    obj = obj["object"]
    for _ in range(8):
        if obj["type"] == "commit":
            if obj["sha"] != sha:
                raise ValueError("Existing release tag points to a different source commit")
            return
        if obj["type"] != "tag":
            break
        obj = api.request("/git/tags/" + obj["sha"])["object"]
    raise ValueError("Cannot resolve the existing release tag to a commit")


def find_release(api, version):
    # Listing includes authenticated drafts; tag lookup alone can miss a draft without a tag.
    page = 1
    matches = []
    while True:
        releases = api.request(f"/releases?per_page=100&page={page}")
        matches.extend(r for r in releases if r["tag_name"] == "v" + version)
        if len(releases) < 100:
            break
        page += 1
    if len(matches) > 1:
        raise ValueError("Multiple releases match the requested tag; review them manually")
    return matches[0] if matches else None


def require_empty_draft(release):
    if release is not None:
        if not release.get("draft"):
            raise ValueError("This version is already published; published releases are never modified")
        if release.get("assets"):
            raise ValueError("Draft already has assets; review/clear only its candidate assets manually before retrying")


def trusted_ci(api, sha):
    data = api.request("/actions/workflows/ci.yml/runs?head_sha=" + sha + "&event=push&per_page=100")
    runs = [run for run in data["workflow_runs"]
            if run["head_sha"] == sha and run["head_branch"] == "main" and run["event"] == "push"]
    if not runs:
        raise ValueError("No push CI run exists for this exact main commit; wait for Axon CI")
    latest = max(runs, key=lambda r: (r["run_number"], r.get("run_attempt", 1)))
    if latest["status"] != "completed" or latest["conclusion"] != "success":
        raise ValueError("Latest Axon CI for this exact main commit has not completed successfully")
    return latest["html_url"]


def gate(root, version, api):
    validate_version(root, version)
    sha = git("rev-parse", "HEAD")
    if not re.fullmatch(r"[0-9a-f]{40}", sha):
        raise ValueError("Expected an exact source commit SHA")
    if git("status", "--porcelain", "--untracked-files=normal"):
        raise ValueError("Delivery requires a clean source checkout")
    subprocess.run(["git", "merge-base", "--is-ancestor", sha, "origin/main"], check=True)
    check_tag(api, version, sha)
    release = find_release(api, version)
    if release is None:
        raise ValueError("Create and save the release draft in GitHub web before running delivery")
    require_empty_draft(release)
    ci_url = trusted_ci(api, sha)
    return {"sha": sha, "version": version, "ci_url": ci_url}


def archive_name(version, platform):
    return f"axon-v{version}-{platform}.{PLATFORMS[platform]}"


def inspect_archive(path, version, sha, platform):
    root = f"axon-v{version}-{platform}/"
    if path.suffix == ".zip":
        with zipfile.ZipFile(path) as package:
            info = package.read(root + "BUILD_INFO.txt").decode("utf-8")
            packaged_version = package.read(root + "VERSION").decode("utf-8").strip()
    else:
        with tarfile.open(path, "r:gz") as package:
            info_file = package.extractfile(root + "BUILD_INFO.txt")
            version_file = package.extractfile(root + "VERSION")
            if info_file is None or version_file is None:
                raise ValueError("Archive metadata files are missing")
            info = info_file.read().decode("utf-8")
            packaged_version = version_file.read().decode("utf-8").strip()
    lines = info.splitlines()
    if packaged_version != version or not all(line in lines for line in (
            "Axon " + version, "Platform: " + platform,
            "Source commit: " + sha, "Source state: clean", "Configuration: Release")):
        raise ValueError("Archive source/version/platform/clean-state metadata mismatch")


def verify_platform(directory, version, sha, platform):
    name = archive_name(version, platform)
    package = directory / name
    checksum = directory / (name + ".sha256")
    digest = hashlib.sha256(package.read_bytes()).hexdigest()
    if checksum.read_bytes() != f"{digest}  {name}\n".encode():
        raise ValueError("Checksum filename/hash or LF line ending mismatch: " + name)
    inspect_archive(package, version, sha, platform)
    return {"archive": name, "sha256": digest}


def record(directory, version, sha, platform, ci_url):
    verified = verify_platform(directory, version, sha, platform)
    data = dict(verified, version=version, source_sha=sha, platform=platform, ci_url=ci_url)
    (directory / ("delivery-" + platform + ".json")).write_text(json.dumps(data, indent=2) + "\n")


def collect(directory, version, sha):
    expected = set()
    assets = []
    ci_urls = set()
    for platform in PLATFORMS:
        verified = verify_platform(directory, version, sha, platform)
        meta_name = "delivery-" + platform + ".json"
        data = json.loads((directory / meta_name).read_text())
        for key, value in dict(verified, version=version, source_sha=sha, platform=platform).items():
            if data.get(key) != value:
                raise ValueError("Delivery manifest disagrees with verified package")
        ci_urls.add(data.get("ci_url"))
        for name in [verified["archive"], verified["archive"] + ".sha256", meta_name]:
            expected.add(name)
            assets.append(directory / name)
    if {p.name for p in directory.iterdir()} != expected:
        raise ValueError("Expected exactly two archives, two checksums and two delivery manifests")
    if len(ci_urls) != 1 or not isinstance(next(iter(ci_urls)), str) or not re.fullmatch(
            r"https://github\.com/axon-software-foundation/axon-core/actions/runs/[0-9]+", next(iter(ci_urls))):
        raise ValueError("Candidate manifests must reference the same trusted CI run")
    return assets


def publish_draft(root, directory, version, sha, api):
    notes = validate_version(root, version)
    if git("rev-parse", "HEAD") != sha:
        raise ValueError("Draft job checkout differs from the package source")
    assets = collect(directory, version, sha)
    check_tag(api, version, sha)
    ci_url = trusted_ci(api, sha)
    for platform in PLATFORMS:
        if json.loads((directory / ("delivery-" + platform + ".json")).read_text())["ci_url"] != ci_url:
            raise ValueError("CI run changed since candidate preparation; review before retrying")
    release = find_release(api, version)
    require_empty_draft(release)
    # A maintainer creates the draft in GitHub web. No tag/release creation or publication here.
    if release is None:
        raise ValueError("The maintainer-created release draft no longer exists")
    release = api.request("/releases/" + str(release["id"]),
        {"target_commitish": sha, "draft": True, "prerelease": "-" in version}, method="PATCH")
    if not release.get("draft"):
        raise ValueError("GitHub did not return a draft release")
    for file in assets:
        state = api.request("/releases/" + str(release["id"]))
        if not state.get("draft"):
            raise ValueError("Release was published during upload; stop and review it manually")
        uploaded = api.upload(release, file)
        digest = "sha256:" + hashlib.sha256(file.read_bytes()).hexdigest()
        if uploaded.get("state") != "uploaded" or uploaded.get("name") != file.name or uploaded.get("digest") != digest:
            raise ValueError("GitHub upload digest/state mismatch; draft remains for manual review")
    state = api.request("/releases/" + str(release["id"]))
    actual = {asset["name"]: asset for asset in state.get("assets", [])}
    if not state.get("draft") or set(actual) != {p.name for p in assets}:
        raise ValueError("Draft or asset set changed during delivery; review manually")
    for file in assets:
        if actual[file.name].get("digest") != "sha256:" + hashlib.sha256(file.read_bytes()).hexdigest():
            raise ValueError("Final GitHub asset digest mismatch")
    return state["html_url"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=["gate", "record", "draft"])
    parser.add_argument("--version", required=True)
    parser.add_argument("--sha")
    parser.add_argument("--directory", type=Path)
    parser.add_argument("--platform", choices=list(PLATFORMS))
    parser.add_argument("--ci-url")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    if os.environ.get("GITHUB_REPOSITORY", REPOSITORY) != REPOSITORY:
        raise ValueError("Delivery is restricted to the official repository")
    if not re.fullmatch(VERSION_RE, args.version):
        raise ValueError("Invalid version")
    if args.command == "gate":
        result = gate(root, args.version, GitHub())
        with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as output:
            for key, value in result.items():
                output.write(f"{key}={value}\n")
        print("Delivery gate passed for " + result["sha"])
    else:
        if not args.sha or not re.fullmatch(r"[0-9a-f]{40}", args.sha) or args.directory is None:
            parser.error("--sha and --directory are required")
        if args.command == "record":
            if not args.platform or not args.ci_url:
                parser.error("record requires --platform and --ci-url")
            record(args.directory, args.version, args.sha, args.platform, args.ci_url)
            print("Verified package: " + args.platform)
        else:
            url = publish_draft(root, args.directory, args.version, args.sha, GitHub())
            print("Draft ready for manual review: " + url)
            if os.environ.get("GITHUB_STEP_SUMMARY"):
                with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf-8") as output:
                    output.write(f"## Draft prepared\n\n[Review the draft]({url})\n\nSource: `{args.sha}`\n\n")
                    output.write("Both packages passed native tests and extracted-package checks. Review model/clean-machine acceptance before publishing. No hosting deployment was performed.\n")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, subprocess.SubprocessError, zipfile.BadZipFile, tarfile.TarError) as error:
        print("Delivery failed: " + str(error), file=sys.stderr)
        sys.exit(1)

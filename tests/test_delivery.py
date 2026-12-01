"""Service-free delivery regressions. No GitHub mutation or model service is used."""
import copy
import hashlib
import importlib.util
import io
import json
from pathlib import Path
import tarfile
import tempfile
import unittest
from unittest.mock import patch
import zipfile

SPEC = importlib.util.spec_from_file_location("axon_delivery", Path(__file__).resolve().parents[1] / "scripts/prepare_delivery.py")
D = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(D)
SHA = "a" * 40
VERSION = "0.4.0-beta.2"
CI_URL = "https://github.com/axon-software-foundation/axon-core/actions/runs/123"


def successful_run(**changes):
    run = {"head_sha": SHA, "head_branch": "main", "event": "push", "run_number": 1,
           "run_attempt": 1, "status": "completed", "conclusion": "success", "html_url": CI_URL}
    run.update(changes)
    return run


class API:
    def __init__(self, release=True):
        self.release = {"id": 7, "tag_name": "v" + VERSION, "draft": True, "assets": [],
            "upload_url": "https://uploads.github.com/repos/axon-software-foundation/axon-core/releases/7/assets{?name,label}",
            "html_url": "https://github.com/axon-software-foundation/axon-core/releases/tag/v" + VERSION} if release else None
        self.calls = []
        self.uploaded = []
        self.publish_during_upload = False

    def request(self, path, data=None, method="GET", missing_ok=False):
        self.calls.append((path, data, method))
        if path.startswith("/git/ref/"):
            return None
        if path.startswith("/actions/workflows/"):
            return {"workflow_runs": [successful_run()]}
        if path.startswith("/releases?"):
            return [copy.deepcopy(self.release)] if self.release else []
        if path == "/releases/7":
            if method == "PATCH":
                self.release.update(data)
            elif self.publish_during_upload:
                self.release["draft"] = False
            return copy.deepcopy(self.release)
        raise AssertionError("Unexpected request " + path)

    def upload(self, release, file):
        asset = {"name": file.name, "state": "uploaded", "digest": "sha256:" + hashlib.sha256(file.read_bytes()).hexdigest()}
        self.uploaded.append(file.name)
        self.release["assets"].append(asset)
        return copy.deepcopy(asset)


class DeliveryTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        (self.root / "docs").mkdir()
        (self.root / "VERSION").write_text(VERSION + "\n")
        (self.root / "CHANGELOG.md").write_text("# Changes\n\n## [Unreleased]\n\n## [" + VERSION + "]\n")
        (self.root / "docs/RELEASE_NOTES.md").write_text("# Axon " + VERSION + "\n\nCandidate notes.\n")
        self.assets = self.root / "assets"
        self.assets.mkdir()

    def tearDown(self):
        self.temp.cleanup()

    def package(self, platform, source_sha=SHA):
        name = D.archive_name(VERSION, platform)
        prefix = "axon-v" + VERSION + "-" + platform + "/"
        info = f"Axon {VERSION}\nPlatform: {platform}\nSource commit: {source_sha}\nSource state: clean\nConfiguration: Release\n"
        files = {prefix + "VERSION": VERSION.encode(), prefix + "BUILD_INFO.txt": info.encode()}
        path = self.assets / name
        if platform == "windows-x64":
            with zipfile.ZipFile(path, "w") as archive:
                for key, value in files.items():
                    archive.writestr(key, value)
        else:
            with tarfile.open(path, "w:gz") as archive:
                for key, value in files.items():
                    member = tarfile.TarInfo(key)
                    member.size = len(value)
                    archive.addfile(member, io.BytesIO(value))
        digest = hashlib.sha256(path.read_bytes()).hexdigest()
        (self.assets / (name + ".sha256")).write_bytes(f"{digest}  {name}\n".encode())
        return path

    def all_packages(self):
        for platform in D.PLATFORMS:
            self.package(platform)
            D.record(self.assets, VERSION, SHA, platform, CI_URL)

    def test_version_rejects_mismatch_and_injected_input(self):
        for version in ["0.4.0-beta.3", "v" + VERSION, "1.0.0;echo unsafe", "01.0.0"]:
            with self.subTest(version=version), self.assertRaises(ValueError):
                D.validate_version(self.root, version)

    def test_first_changelog_and_notes_must_match(self):
        (self.root / "CHANGELOG.md").write_text("## [0.4.0-alpha.1]\n## [" + VERSION + "]\n")
        with self.assertRaises(ValueError):
            D.validate_version(self.root, VERSION)
        (self.root / "CHANGELOG.md").write_text("## [" + VERSION + "]\n")
        (self.root / "docs/RELEASE_NOTES.md").write_text("# Axon old\n")
        with self.assertRaises(ValueError):
            D.validate_version(self.root, VERSION)

    def test_tag_missing_is_allowed_without_creating_it(self):
        api = API()
        D.check_tag(api, VERSION, SHA)
        self.assertTrue(all(method == "GET" for _, _, method in api.calls))

    def test_tag_commit_mismatch_is_rejected(self):
        api = API()
        with patch.object(api, "request", return_value={"object": {"type": "commit", "sha": "b" * 40}}):
            with self.assertRaises(ValueError):
                D.check_tag(api, VERSION, SHA)

    def test_annotated_tag_is_resolved(self):
        api = API()
        with patch.object(api, "request", side_effect=[{"object": {"type": "tag", "sha": "c" * 40}}, {"object": {"type": "commit", "sha": SHA}}]):
            D.check_tag(api, VERSION, SHA)

    def test_ci_requires_exact_main_push_and_latest_success(self):
        variants = [[], [successful_run(head_sha="b" * 40)], [successful_run(event="pull_request")],
                    [successful_run(head_branch="feature")], [successful_run(status="in_progress")],
                    [successful_run(conclusion="failure")],
                    [successful_run(), successful_run(run_number=2, conclusion="failure")]]
        api = API()
        for runs in variants:
            with self.subTest(runs=runs), patch.object(api, "request", return_value={"workflow_runs": runs}):
                with self.assertRaises(ValueError):
                    D.trusted_ci(api, SHA)

    def test_published_or_populated_draft_is_not_modified(self):
        for value in [{"draft": False, "assets": []}, {"draft": True, "assets": [{"name": "existing.zip"}]}]:
            with self.subTest(value=value), self.assertRaises(ValueError):
                D.require_empty_draft(value)

    def test_gate_requires_maintainer_saved_draft(self):
        with patch.object(D, "git", side_effect=[SHA, ""]), patch.object(D.subprocess, "run"):
            with self.assertRaisesRegex(ValueError, "save the release draft"):
                D.gate(self.root, VERSION, API(release=False))

    def test_gate_outputs_exact_source_and_ci(self):
        with patch.object(D, "git", side_effect=[SHA, ""]), patch.object(D.subprocess, "run"):
            self.assertEqual(D.gate(self.root, VERSION, API()), {"sha": SHA, "version": VERSION, "ci_url": CI_URL})

    def test_both_package_formats_and_manifests_verify(self):
        self.all_packages()
        self.assertEqual(len(D.collect(self.assets, VERSION, SHA)), 6)

    def test_wrong_source_inside_archive_is_rejected(self):
        self.package("windows-x64", source_sha="b" * 40)
        with self.assertRaisesRegex(ValueError, "metadata mismatch"):
            D.verify_platform(self.assets, VERSION, SHA, "windows-x64")

    def test_corrupt_archive_or_crlf_checksum_is_rejected(self):
        path = self.package("windows-x64")
        checksum = path.with_name(path.name + ".sha256")
        checksum.write_bytes(checksum.read_bytes().replace(b"\n", b"\r\n"))
        with self.assertRaises(ValueError):
            D.verify_platform(self.assets, VERSION, SHA, "windows-x64")
        self.package("windows-x64")
        path.write_bytes(path.read_bytes() + b"corruption")
        with self.assertRaises(ValueError):
            D.verify_platform(self.assets, VERSION, SHA, "windows-x64")

    def test_extra_assets_and_mixed_manifests_are_rejected(self):
        self.all_packages()
        extra = self.assets / "unexpected.txt"
        extra.write_text("unexpected")
        with self.assertRaises(ValueError):
            D.collect(self.assets, VERSION, SHA)
        extra.unlink()
        meta = self.assets / "delivery-windows-x64.json"
        data = json.loads(meta.read_text())
        data["source_sha"] = "b" * 40
        meta.write_text(json.dumps(data))
        with self.assertRaises(ValueError):
            D.collect(self.assets, VERSION, SHA)

    def test_draft_upload_never_creates_or_publishes_release(self):
        self.all_packages()
        api = API()
        with patch.object(D, "git", return_value=SHA):
            url = D.publish_draft(self.root, self.assets, VERSION, SHA, api)
        self.assertIn("releases", url)
        self.assertEqual(len(api.uploaded), 6)
        self.assertTrue(api.release["draft"])
        self.assertEqual(api.release["target_commitish"], SHA)
        writes = [(path, data, method) for path, data, method in api.calls if method != "GET"]
        self.assertEqual(len(writes), 1)
        self.assertEqual(writes[0][2], "PATCH")
        self.assertIs(writes[0][1]["draft"], True)

    def test_draft_already_published_or_removed_causes_no_upload(self):
        self.all_packages()
        for removed in [False, True]:
            api = API(release=not removed)
            if api.release:
                api.release["draft"] = False
            with self.subTest(removed=removed), patch.object(D, "git", return_value=SHA):
                with self.assertRaises(ValueError):
                    D.publish_draft(self.root, self.assets, VERSION, SHA, api)
            self.assertEqual(api.uploaded, [])

    def test_publication_during_upload_stops_delivery(self):
        self.all_packages()
        api = API()
        api.publish_during_upload = True
        with patch.object(D, "git", return_value=SHA), self.assertRaises(ValueError):
            D.publish_draft(self.root, self.assets, VERSION, SHA, api)
        self.assertEqual(api.uploaded, [])

    def test_upload_digest_mismatch_fails_without_publication(self):
        self.all_packages()
        api = API()
        with patch.object(D, "git", return_value=SHA), patch.object(api, "upload", return_value={"state": "uploaded", "name": "bad", "digest": "sha256:bad"}):
            with self.assertRaises(ValueError):
                D.publish_draft(self.root, self.assets, VERSION, SHA, api)
        self.assertTrue(api.release["draft"])


if __name__ == "__main__":
    unittest.main()

# Publish Axon 0.4.0-beta.1 from GitHub

Official repository: https://github.com/axon-software-foundation/axon-core.
Alpha.2 is published. This guide prepares a separate beta prerelease; it does not create tags,
change settings or publish anything automatically. Preserve existing release tags/assets.

## 1. Merge and validate the preparation

Merge the beta.1 preparation PR through the main ruleset after required checks and review.
Confirm the merged source contains all of the following before creating a tag:

- VERSION contains exactly 0.4.0-beta.1.
- The first versioned CHANGELOG.md section is [0.4.0-beta.1].
- docs/RELEASE_NOTES.md begins with '# Axon 0.4.0-beta.1'.
- Required native CI passes all 55 CTest entries, including beta.integration and release.metadata.
- The acceptance evidence and remaining manual checks in BETA_SCOPE.md are reviewed.

Do not commit delivery aids, generated archives, build folders, environments, local databases or secrets.
A green run for an earlier commit does not validate the new beta commit.

## 2. Create the tag on the reviewed commit

In the repository's Tags page, use the create-tag control if it is available. Otherwise use
Releases > Draft a new release > Choose a tag > Create new tag, targeting the reviewed merged
commit on main. Use v0.4.0-beta.1, title 'Axon 0.4.0-beta.1', and mark it as a prerelease.
Copy docs/RELEASE_NOTES.md into the public description and save a draft.

Saving a draft may leave a new tag uncreated. Verify the tag actually exists on the Tags page;
do not assume a draft started CI. If the tag remains absent, stop before claiming a tag build exists; create it using the
repository's available tag controls and verify its exact target. Do not publish an empty release
just to trigger a build.

Check the source VERSION at the tag and the commit SHA before proceeding. If a tag already exists,
inspect it and stop on a mismatch; do not force-move a published tag. A tag does not itself provide
release notes, binary assets or publication.

## 3. Download and accept the tag artifacts

Open the Axon CI execution whose ref is v0.4.0-beta.1 and verify its SHA is the reviewed tag commit.
Wait for all required jobs, and inspect experimental macOS separately because it is non-blocking.
At the bottom of that run download windows-x64-candidate-<TAG_SHA> and linux-validation-<TAG_SHA>.

Extract those Actions ZIP containers. The files to attach to the release are the INNER archives:

- axon-v0.4.0-beta.1-windows-x64.zip and its matching .zip.sha256
- axon-v0.4.0-beta.1-linux-x86_64.tar.gz and its matching .tar.gz.sha256

Do not upload the Actions containers as runtime downloads. They have different hashes.
These downloads do not automatically populate a local source checkout's dist folder.
Verify the archive checksums and extracted MANIFEST.sha256; inspect BUILD_INFO.txt for the exact
source SHA and clean state. Run PORTABLE.md on each target OS, including the integrated runner.
Native smoke tests do not require Python; Python/integrated acceptance requires the host interpreter.
Record OS/compiler/Python/model details and actual results in the release evidence.

## 4. Complete the draft and publish

Edit the draft, choose the existing verified tag, and attach only archives/checksums that passed
acceptance. Preserve third-party notices in the packages; optionally attach THIRD_PARTY_NOTICES.md
from the exact tag as a separate convenience asset. Keep the public release body in English and
state only platforms actually accepted. Leave 'Set as a pre-release' enabled.

Publish the reviewed draft as a separate final action. Open the published page and test download
links. Do not advertise stable/latest status, macOS packages, signing or registry images that do
not exist. Report release defects with a concrete reproduction; do not replace published files
silently. Website deployment is owned separately; this Core preparation does not change it.

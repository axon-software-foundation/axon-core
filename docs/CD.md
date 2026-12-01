# Controlled continuous delivery

Axon CI remains responsible for the existing platform and integration checks. Axon CD adds a
manual delivery path: verify an exact accepted main commit, rebuild native packages, check their
identity and hashes, then attach them to a maintainer-created GitHub release draft. Publishing
remains a maintainer action in GitHub web. No hosting/cPanel deployment is included.

## Triggers and permissions

- Pull requests and pushes affecting the delivery workflow/helper/tests run only service-free
  delivery regression checks. They do not build packages or edit releases.
- Actual delivery requires workflow_dispatch on main with the exact VERSION value (without v).
- Validation/build jobs have read-only repository permissions. The source gate additionally reads
  Actions results. Only the final draft job has contents:write to attach assets and pin its draft target.
- The workflow uses the built-in short-lived GITHUB_TOKEN, not a new personal access token.
  Organization Actions policies may restrict these permissions; do not weaken main protections.
- Actions are pinned to commit SHAs. No user input is interpolated directly into shell source.
  Concurrent delivery for the same version is serialized.

## Before running delivery

1. Merge the workflow/helper/tests through the protected-main PR process and let required CI finish.
2. For the next intended release, update VERSION, the first changelog release and the release-note
   heading together through a reviewed PR. Do not rename or overwrite an already published version.
3. After the version PR merges, wait for the exact main commit's latest push run of ci.yml to succeed.
4. In GitHub web, create and save a draft for vVERSION targeting main. You may select a new tag in
   the release editor; the delivery helper does not require that tag to exist yet. If a tag already
   exists, it must resolve to the same commit selected for delivery.
5. In Actions → Axon CD → Run workflow, select main and enter VERSION without v.

The workflow checks out the commit associated with the manual run, not a moving tag. Do not advance
main to a different intended candidate while preparing delivery. The final step pins the existing
empty draft target to the built commit. Existing draft title/body are preserved. For alpha/beta/rc
versions it sets the prerelease flag; for an unsuffixed version it clears that flag while keeping draft=true.
It never invokes tag creation, release creation, release publication, asset deletion or asset overwrite.

## Checks and assets

The gate requires a clean checkout, source membership in main, matching version/changelog/notes,
a saved draft without assets, and a successful latest main push CI run for that exact SHA. PR-only CI,
a successful run for another SHA, a stale successful run followed by a failed one, and incomplete CI
are not accepted.

Both native platform jobs run scripts/package.sh, which configures/builds/tests Release with
AXON_WARNINGS_AS_ERRORS=ON and executes the extracted portable acceptance checks. Each archive must
contain the expected VERSION, Release configuration, platform, source SHA and clean-state provenance.
Each external checksum file must contain the archive's verified SHA256 and exact filename with LF endings.

For VERSION the draft receives six assets:

- axon-vVERSION-windows-x64.zip and .zip.sha256
- axon-vVERSION-linux-x86_64.tar.gz and .tar.gz.sha256
- delivery-windows-x64.json and delivery-linux-x86_64.json

The two JSON files record source SHA, version, platform, archive name/hash and accepted CI URL. They
are provenance records, not cryptographic signatures or a promise of platform-wide compatibility.
The final job downloads only this workflow run's platform artifacts, requires the exact expected file
set, revalidates archive identity/checksums, rechecks CI/tag/release state, then compares each uploaded
asset digest with GitHub's returned sha256 digest and checks the final asset set.
macOS packages, Docker registry publication, code signing and hosted-site deployment are outside this scope.

## Review and publish in GitHub web

Wait for all Axon CD jobs to finish successfully before touching the draft. Review its source SHA,
assets, notes and applicable clean-machine/live-model acceptance. Download and verify the exact
candidate where required. Publish from the release editor; choose prerelease for alpha/beta/rc.
When GitHub creates the tag on publication, confirm that it points to the source recorded in both
manifests. Existing CI will also run on tag pushes under its current configuration.

The workflow does not claim factual model quality, clean-machine acceptance on every platform,
Linux cross-distribution ABI compatibility or macOS binaries. Keep release claims within actual evidence.
After publication, upload the chosen archive/checksum pairs to the corresponding hosting release
folders and update the static website separately. The CD never receives hosting credentials.

## Recovery

- Missing draft, mismatched version/tag, incomplete CI or published version: delivery stops before
  package attachment; resolve the specific condition rather than bypassing the gate.
- A draft with assets is rejected without deleting anything. If an upload fails partway through,
  inspect that draft, preserve anything valuable and manually remove only those candidate assets
  before retrying. Candidate artifacts also remain in the workflow run for 14 days.
- Do not publish or edit the draft during delivery. GitHub asset uploads are separate requests,
  not an atomic transaction. The helper stops if it observes publication, but cannot undo a concurrent
  human publication or external edits between API calls. Review a raced/partial result manually.
- Published releases are never changed by this workflow. Use a new version for a changed candidate.

## Local regression checks

```bash
python -m unittest discover -s tests -p test_delivery.py -v
```

These tests use synthetic archive metadata and mocked GitHub responses. They verify gates, digest/
identity checks and draft-only behavior, not live GitHub writes or Windows/Linux compilation. Required
repository CI and the first real delivery must still pass before claiming end-to-end deployment evidence.

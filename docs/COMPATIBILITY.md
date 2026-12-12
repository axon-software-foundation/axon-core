# Compatibility and major-version transitions

This policy sets the direction for future stable Axon versions. The current development
version remains the prerelease recorded in VERSION; this change creates no release or branch.

## Stable version meaning

- A stable patch release corrects defects without intentionally breaking the documented syntax
  or API of that stable line. Document fixes and regression cases.
- A stable minor release adds compatible features. New identifiers, module namespaces and
  configuration keys need collision review; calling an addition "minor" is not proof of compatibility.
- An intentional incompatible stable syntax or API change requires a new major version and
  explicit migration documentation. Avoid breaks when an additive extension solves the problem.

For example, a future redesigned syntax may belong in 2.x while existing applications continue
using 1.x. A major increment is not required just because an external provider/model changes
or an optional adapter is added. Define each supported component's compatibility boundary.
External adapter versions and protocol compatibility must be negotiated explicitly; an adapter's
version number is not automatically tied to the language's major number.

## Maintain the previous stable line during migration

Before releasing a new incompatible major version:

1. Publish the old/new supported scope, platform matrix and migration guide with runnable examples.
2. Keep a maintenance branch for the previous supported stable major line, with separate CI and
   release artifacts. Limit that line to reviewed bug/security fixes and necessary compatibility work.
3. Publish the actual support window and end-of-support date for that line, based on maintenance
   capacity. Do not promise indefinite support or a Python-length lifetime by analogy.
4. Test representative old programs on the old line and migrated equivalents on the new line.
   Preserve import, configuration, adapter and data-exchange contracts or document their migration.
5. Announce deprecations and removals before the stable break where practical. Never silently
   replace published archives, tags or checksums, and do not silently reinterpret old source files.

The supported previous line remains available for existing applications during its announced
window; receiving fixes there does not imply backporting every new feature. Publish which fixes
are backported. A release decision must state actual support dates rather than leave them implicit.
Separate major installations must be documented so users can choose their executable explicitly.

## Current prerelease work

No stable 1.x or 2.x line exists under this policy yet. During 0.x prereleases, preserve already
working documented behavior and tests. If a break is unavoidable, describe it in the changelog,
update examples and migration notes, and reassess the release candidate. Pre-1.0 is not an excuse
to discard existing behavior without evidence. See [STABLE_RELEASE.md](STABLE_RELEASE.md).

Current dictionary presence adds a module namespace; it does not replace dictionary syntax,
change scalar kinds, reserve the ordinary identifier dict or implement the proposed MongoDB API.

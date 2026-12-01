# Axon community

The website is a directory of community channels. Publishing, replies, attachments and identity
are handled on GitHub; there is no website account, local posting form or synchronized activity feed.
English is the canonical reference language; questions and reports in English or Spanish are welcome.

## Where to participate

| Goal | Place |
| --- | --- |
| Ask for help | [Discussions](https://github.com/axon-software-foundation/axon-core/discussions), Help category |
| Explore an idea | Discussions, Ideas category |
| Share a project | Discussions, Show and Tell category |
| Propose a substantial language/API/architecture change | Discussions, RFCs category, then a [draft RFC PR](../rfcs/README.md) |
| Report a reproducible bug or incorrect documentation | [Issue chooser](https://github.com/axon-software-foundation/axon-core/issues/new/choose) |
| Implement an agreed task | A focused branch/fork and pull request linked to its issue |
| Follow changes | Announcements and Releases discussions, plus [release assets](https://github.com/axon-software-foundation/axon-core/releases) |
| Report a vulnerability | Follow [SECURITY.md](../SECURITY.md); do not post private details publicly |

The website does not advertise an official Discord invite until maintainers provide a verified one.
GitHub is the authoritative place for decisions, task status and project history, even if chat is added.

## Maintainer category setup

Discussions and Issues are enabled. At preparation time, Announcements and Releases were the only
visible discussion categories. Category YAML templates do not create categories automatically.
Create the following categories in Discussions → Categories → edit/manage categories:

| Name | Expected slug | Format |
| --- | --- | --- |
| Announcements | announcements | Announcement (maintainers publish) |
| Releases | releases | Keep the existing category; avoid changing current release discussions |
| General | general | Open-ended discussion |
| Help | help | Question/Answer (supports marking a useful answer) |
| Ideas | ideas | Open-ended discussion |
| Show and Tell | show-and-tell | Open-ended discussion |
| RFCs | rfcs | Open-ended discussion |

The templates in .github/DISCUSSION_TEMPLATE use these exact slugs. Verify the slug created by GitHub;
rename the template in a follow-up PR if it differs. General can remain free-form. Do not delete
existing discussions or rename categories just to fit a template without reviewing the impact.
Pin a welcome discussion with links to this guide, CONTRIBUTING.md, the roadmap and Code of Conduct.
Use category-specific posting permissions for announcements; do not require community write access
for ordinary help/ideas discussions. A GitHub account is required to participate; public reading is open.

## Labels and triage

Definitions live in .github/community-labels.json. Existing labels are preserved by the setup script.
After this PR merges, use Actions → Community labels → Run workflow on main. Preview with apply=false,
then run with apply=true to create missing definitions. The workflow is manual-only, uses GitHub's
short-lived repository token, and does not change code or branch rules. GitHub organization policies
may need to permit issues:write. No long-lived token belongs in website code or this repository.

- Type: bug, enhancement, documentation, question, rfc.
- State: status:needs-triage, status:needs-info, status:confirmed, status:blocked.
- Area: area:runtime/language/agents/http/data/interop/documents/memory/build/web.
- Impact priority: priority:high/normal/low, set by maintainers after review.
- Platform: platform:windows/linux/macos, only when relevant.
- Contributor entry points: good first issue and help wanted, selected by maintainers.

Issue templates apply type and needs-triage labels once those definitions exist. They do not infer
areas/platforms from form text. Triage checks reproduction, current supported contract, duplicates,
security implications and a practical next step. Request missing information explicitly; label
confirmation and priority when there is evidence. Do not claim response-time guarantees.

## Working together

Use small public synthetic examples, exact versions and commands, and constructive discussion.
Follow the [Code of Conduct](../CODE_OF_CONDUCT.md). Keep credentials and private documents out of
issues/logs. Ask before implementing major syntax/dependency changes. Acceptance of a proposal is
not a promise of a release date or a claim that the feature is available.

For planning, a maintainer may create a public GitHub Project named Axon development with Inbox,
Ready, In progress, In review and Done statuses. Link actual issues/PRs and use milestones for an
agreed release scope. This guide does not itself create a Project or assign future features to beta.
GitHub Projects are optional; the issue/PR workflow remains usable without them.

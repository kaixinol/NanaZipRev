# Agent instructions

## Follow the contribution guide

Read [CONTRIBUTING.md](CONTRIBUTING.md) word by word before writing code, and check every change against it before committing.

The `## AI/LLM use when contributing` section does not apply, except that commit messages and pull request descriptions must be in English.

A commit message is one sentence, then an optional paragraph of detail, then an optional `See M2Team/NanaZip#N` line for each upstream reference, separated by blank lines. Omit the detail when the change is simple or the code comments already explain it. Do not hard-wrap commit messages; the subject and each body paragraph are single lines.

Add the `See` line only when the change addresses upstream behavior; fixing what an earlier commit of this fork introduced gets no reference, even when it edits inherited code.

For a non-merge commit, strip attribution noise from the subject, including parentheticals such as `(Thanks to ...)` and `(Collaborate with ...)`, and move any full GitHub issue URL directly embedded in the subject into a `See M2Team/NanaZip#N` body line. Leave the native GitHub `(#N)` pull-reference suffix in the subject. Do not apply this message cleanup to merge commits or rewrite their pull-request references.

## Keep changes minimal

Reuse the existing code structure and interfaces. Do not refactor unrelated modules, add dependencies, or reformat code the change does not touch.

## CONTRIBUTING.md is never synced from upstream

CONTRIBUTING.md belongs to this fork. Skip an upstream commit that touches only it; when a commit touches it alongside other files, take the other files and leave CONTRIBUTING.md as it is.

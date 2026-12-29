# Contributing

By submitting a contribution to this repository, you agree that:

1. your contribution may be licensed under the repository's public Open Source
   license; and
2. you grant the project maintainer/copyright holder a non-exclusive,
   perpetual, worldwide right to also include your contribution in separate
   commercial/proprietary license offerings for this project.

You confirm that you have the right to submit the contribution under these
terms.

If you cannot agree to this, please do not submit the contribution.

## Developer Certificate of Origin

For new pull requests, sign off each commit you author. Pull requests already
open when this policy was introduced keep the previous rules.

By signing off, you certify the [Developer Certificate of Origin 1.1](https://developercertificate.org/).
Read it before signing. It covers your right to submit the contribution under
the applicable open source license. The separate commercial licensing terms
above still apply.

Git adds a `Signed-off-by` line using your configured name and email address.
These details become part of the public, permanent commit history. Check them
with `git var GIT_AUTHOR_IDENT` and `git var GIT_COMMITTER_IDENT` before you commit.

```sh
git commit -s -m "Describe your change"
```

If you forgot the sign-off on your own most recent commit and have not pushed
it yet, run `git commit --amend --no-edit -s`. Only sign off for yourself.

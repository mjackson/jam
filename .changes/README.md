# Pending Changes

This directory holds release notes for upcoming releases of `jam`.

## Adding a change file

Create a markdown file named `[major|minor|patch].<short-description>.md` describing the user-visible change:

- `patch.<slug>.md` — bug fixes and backwards-compatible improvements
- `minor.<slug>.md` — new features (and breaking changes while on `0.x`, prefixed with `BREAKING CHANGE: `)
- `major.<slug>.md` — breaking changes for `1.0.0+` (prefixed with `BREAKING CHANGE: `)

Do not start the file with `-` or `*` — bullets and PR/commit links are added automatically when the release PR builds `CHANGELOG.md`. Headings inside a change file must be level 4–6 (`####`–`######`).

## Local commands

```sh
make changes-validate   # validate all files in .changes/
make changes-preview    # preview the next version and CHANGELOG.md entry
```

## Release flow

1. Pushing changes with files in `.changes/` automatically opens or updates the `Release vX.Y.Z` pull request (`release-pr/main` -> `main`).
2. Merging that pull request bumps `npm/package.json`, all five `packages/{web,ts,compiler,runtime,cli}/package.blood` manifests, and `packages/cli/src/version.blood`, updates `CHANGELOG.md`, and clears `.changes/*.md`.
3. Once merged to `main`, the `Publish` workflow builds release binaries for `darwin-arm64`, `linux-x64`, and `linux-arm64`, creates the `vX.Y.Z` GitHub Release with attached archives, `SHA256SUMS.txt`, CycloneDX SBOM, and SLSA provenance attestations, and publishes `jam` to npm via OIDC Trusted Publishing.

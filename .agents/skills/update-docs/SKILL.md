---
name: update-docs
description: Audit and update Jam documentation (`docs/`, `README.md`, `examples/`, and contributor/architecture docs) in the same change (commit/push or PR) whenever adding, modifying, or removing features, CLI commands or flags, configuration, Web/Node.js APIs, security behavior, or build/runtime semantics.
---

# Update Docs

## Overview

Keep Jam's documentation accurate in the **same change** (commit/push or PR) as the code change. Whenever you add a new feature or modify or remove an existing user-facing feature, do a quick scan across the docs and update every affected page before landing.

## When to Update

- **User-facing feature additions, changes, or removals:** Always scan `docs/`, `README.md`, and `examples/` for affected pages and update them in the same change.
- **CLI, config, API, security, or runtime limit changes:** Update the matching chapters and reference tables so flags, defaults, error codes, and compatibility status stay exact.
- **Purely internal refactors, test-only changes, or CI tweaks:** Usually need no `docs/` updates. Still check `DEVELOPMENT.md` or `DESIGN.md` if build commands, workspace packages, verification gates, or core architecture changed.
- **Completed milestones:** Prune shipped milestones from `ROADMAP.md` and renumber the remaining milestones sequentially from `Milestone 1`.

## Documentation Structure

### User Guide (`docs/`)

| File | Purpose |
| --- | --- |
| `docs/README.md` | Table of Contents grouped under *Getting Started*, *Running & Deploying*, *Reference*, and *Appendices*, plus *Further Reading* and the `Next:` footer link. |
| `docs/01-getting-started.md` | Installation (`npm`/`npx`, GitHub Releases, building from source), prerequisites (`clang` vs. zero-toolchain `.jam`), quickstart, and examples list. |
| `docs/02-writing-workers.md` | The `fetch(req)` contract, inspecting requests, returning responses, typed `async`/`await` for pure AOT (`mode=aot`), and multi-file projects. |
| `docs/03-serving-workers.md` | `jam serve` usage and flags, `jam.json` (JSONC) configuration schema and defaults, multi-tenant routing (`Host`, `path_prefix`, `strip_prefix`, `default`), sticky worker pooling, unified `kqueue`/`epoll` event loop, and enforced runtime limits / HTTP error codes (`408`, `502`, `503`, `507`). |
| `docs/04-security-and-isolation.md` | Threat model table, `JAM1` artifact and load-time verification, in-memory loading (`memfd`/unlinked FD + `SCM_RIGHTS`), Linux vs. macOS OS isolation layers, and the Blood/C memory-safety boundary. |
| `docs/05-building-and-packaging.md` | `jam build` usage and output fields, `mode=aot` vs. `mode=hybrid`, `JAM1` artifact layout summary, and automatic supply-chain guardrails (symlink escape prevention, `package.json` lifecycle script auditing). |
| `docs/06-cli-reference.md` | Complete `jam` CLI usage line, commands table (`jam serve`, `jam build`, `--version`, `--help`), flags summary, exit codes, and environment notes. Internal tools under `tools/` stay out of the public CLI reference and belong in `DEVELOPMENT.md`. |
| `docs/appendix-a-web-apis.md` | Web Platform API compatibility matrix (`✅ Supported`, `🟡 Partial`, `❌ Not supported`) with MDN Web Docs links, plus `## Partial Support Details` (`Supported` / `Not supported` bullets). |
| `docs/appendix-b-node-apis.md` | Node.js globals and built-in `node:*` modules compatibility matrix with official Node.js docs links, plus `## Partial Support Details`. |

### Companion Docs

| File | Purpose |
| --- | --- |
| `README.md` | Concise front door (highlights, install, quick example, links to `docs/README.md`, `bench/README.md`, and `examples/`). Keep it tight; put detailed guides in `docs/`. |
| `examples/` & `examples/README.md` | Runnable worker apps (`hello`, `aot-compute`, `web-api`, `multi-file`). Update or add an example when a major user-facing capability warrants a runnable demo. |
| `DEVELOPMENT.md` | Contributor setup, workspace packages, `Makefile` targets, conformance suites, and local dev workflow. |
| `DESIGN.md` | Internal architecture (TypeScript frontend, LLVM IR lowering, `JAM1` binary format, isolation, IPC protocol, host networking). |
| `ROADMAP.md` | Unshipped milestones only. Prune completed milestones and renumber sequentially from `Milestone 1`. |
| `bench/README.md` | Official benchmark summary and reproduction steps. Update only with verified isolated Linux `benchbox` results. |

## Quick-Scan Checklist (Same Change)

1. **Map your change to affected pages:**

| Type of change | Pages to check |
| --- | --- |
| CLI command, flag, or exit code | `docs/06-cli-reference.md`, `docs/03-serving-workers.md` (`serve`), `docs/05-building-and-packaging.md` (`build`), `docs/01-getting-started.md` |
| `jam.json` schema, routing, pooling, or runtime limits | `docs/03-serving-workers.md`, `docs/06-cli-reference.md`, `docs/04-security-and-isolation.md` |
| Worker handler API, AOT mode, or multi-file bundling | `docs/02-writing-workers.md`, `docs/05-building-and-packaging.md`, `examples/`, `README.md` |
| Web Platform APIs | `docs/appendix-a-web-apis.md`, `docs/02-writing-workers.md` (if worker usage changed), `examples/` |
| Node.js globals or `node:*` modules | `docs/appendix-b-node-apis.md`, `docs/02-writing-workers.md` (if worker usage changed) |
| Security, sandboxing, `JAM1`, or supply-chain checks | `docs/04-security-and-isolation.md`, `docs/05-building-and-packaging.md`, `DESIGN.md` |
| Build commands, workspace packages, or dev tools | `DEVELOPMENT.md`, `DESIGN.md` |
| Completed roadmap milestone | `ROADMAP.md` (plus cross-references in `DESIGN.md` and `tools/wpt/manifest.json`) |

2. **Search for stale references** across `docs/`, `README.md`, and `examples/` so defaults, limits, names, and cross-references stay consistent everywhere:

   ```sh
   rg -n "<flag|key|api|error>" docs/ README.md examples/
   ```

3. **Check whether a new chapter is warranted** (see below).
4. **Verify accuracy and links:** Match code snippets, flags, defaults, and HTTP status codes against the implementation and tests. Confirm all relative links, anchors, `docs/README.md` TOC entries, and chapter prev/next footers are valid.

## When and How to Add a New Chapter

### Criteria

Add a new chapter in `docs/` when introducing a large subsystem or user workflow that does not fit cleanly as a subsection of an existing chapter — for example: outbound `fetch()` and capabilities, storage/VFS/`node:sqlite`, observability/logging, or a major new CLI/runtime workflow.

For incremental changes (new flags, config keys, Web/Node.js APIs, or limits), update the existing chapter instead.

### Naming & Placement

- Use two-digit kebab-case filenames (`docs/NN-topic.md`) with `# N. Title` as the H1.
- Keep `CLI Reference` as the final numbered chapter under `### Reference`, right before the appendices. If you insert a new chapter before `CLI Reference`, renumber subsequent chapters cleanly and update every link across the repo.
- For new reference matrices, use `docs/appendix-<letter>-<topic>.md` with `# Appendix <Letter>: <Title>` as the H1.

### Required Wiring Checklist

1. Update `docs/README.md`: add the chapter under the right group with its title and a one-line summary (and update the `Next:` footer if chapter 1 changed).
2. Update the `---` navigation footer (`[← Prev](./prev.md) · [Table of Contents](./README.md) · [Next →](./next.md)`) on the new chapter and both adjacent chapters.
3. Search the repo for links to any renamed or renumbered chapters and update them:

   ```sh
   rg -n 'docs/' README.md docs/ DEVELOPMENT.md DESIGN.md examples/
   ```

## Editorial Standards

- **Current shipped behavior only:** Keep `docs/` and `README.md` focused on what ships today — no "What's Next" sections or milestone numbers in the user guide. Brief `Planned` notes are allowed in `❌ Not supported` rows of Appendices A and B.
- **Plain, user-facing language:** Avoid internal implementation jargon (for example, write "pre-warmed template process" or "worker launcher" instead of "zygote").
- **Consistent compatibility matrices:** In Appendices A and B, use `✅ Supported`, `🟡 Partial`, and `❌ Not supported`, link every entry to MDN (Web APIs) or `nodejs.org/api/` (Node.js APIs), and keep `## Partial Support Details` synchronized with every `🟡 Partial` row (remove a subsection when an API graduates to `✅ Supported`).
- **No AI/agent attribution:** Do not include AI or agent branding/attribution in docs, examples, commits, or PR descriptions.

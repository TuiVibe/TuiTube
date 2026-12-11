# Working on TuiTube

This guide is for coding agents contributing to this repository. Use it to find
relevant code, preserve project constraints, and verify changes. Read
[CONTRIBUTING.md](CONTRIBUTING.md) for contributor and release procedures.

## Where to start

TuiTube is a lightweight C17 YouTube client with native Linux/Wayland and Windows
applications and an mpv C plugin. Keep shared application logic independent of
its host backend; avoid unnecessary dependencies and heavy UI frameworks.

Consult [ARCHITECTURE.md](docs/ARCHITECTURE.md) for modules and concurrency,
[CONFIGURATION.md](docs/CONFIGURATION.md) for settings,
[UPSTREAM_MAINTENANCE.md](docs/UPSTREAM_MAINTENANCE.md) for YouTube changes, and
[INSTALLER.md](docs/INSTALLER.md) for installation contracts. Keep architecture
descriptions in those documents; use this guide for actionable project rules.
For documentation edits, follow [Contributing: Documentation changes](CONTRIBUTING.md#documentation-changes):
update the canonical section, remove superseded text, and check links and packaged access.

## Constraints to preserve

Read the affected implementation, callers, ownership contracts, and adjacent
regressions before editing. Follow existing patterns and keep changes focused.
Explain significant architectural or dependency changes before implementing them.

- **Host boundaries:** Changes to shared code can affect both standalone apps and
  the plugin. The `WaylandApp` interface also serves Windows and mpv; do not infer
  a Wayland implementation dependency from its name. Preserve the Windows
  loader/payload separation and plugin ABI;
  adding runtime dependencies to the loader can prevent mpv from loading it.
- **Thread ownership:** UI state and Cairo surfaces belong to the main/host
  thread. Workers perform network work and decode images into raw `ImageBuffer`
  pixels. Keep network I/O off the UI thread, retain job priorities and generation
  cancellation, and join workers before freeing storage they may still access.
- **Memory ownership:** Honor borrowed/owned contracts and allocation failures.
  Request helpers reset borrowed CURL handles without destroying them. Failed
  copies must preserve the source and leave partial destinations safely freeable.
  Preserve buffer/dimension bounds and C rules for resources used after `longjmp`.
- **Subprocesses:** Use existing argument-array and platform quoting helpers.
  Never interpolate user-controlled URLs, titles, or paths into shell commands.
- **Persistence and packaging:** Preserve existing user configuration, history,
  and installer ownership semantics. Asset moves must update documentation,
  release packaging, and test references together; preserve packaged filenames
  and installed paths unless the task deliberately changes that contract.
- **Generated files:** Change source inputs or generators rather than editing
  generated protocol code under `build/`.

## How to verify

Use the Makefile target flags rather than inventing a separate production build.
C code targets C17; lint treats warnings as errors. Add regressions for changed
behavior where useful, and keep core tests offline and compositor-free. Parser
fixes need sanitized payloads covering new and existing shapes. Failure injection
must stay in isolated test objects, not production code or dependency allocations.
Selected UI paths can be tested through narrow, header-compatible host stubs.

| Change | Verification |
| --- | --- |
| C source or headers | `make lint`, `make test`, and builds of affected targets |
| Allocation, ownership, HTTP pool, or decoder failure paths | Also `make test-safety` on Linux |
| Shared code, build rules, or platform integration | `make release` and `make debug`; check affected platforms where available |
| Shell installer or Linux packaged assets | `sh tests/install/test_install.sh` |
| PowerShell installer or Windows packaged assets | `powershell.exe -NoProfile -File tests/install/test_install.ps1` on Windows |
| Documentation only | Review accuracy, referenced paths/links, and `git diff --check` |

A full Linux C check is:

```sh
make release && make debug && make lint && make test && make test-safety
```

Linux `make test` uses ASan/UBSan and checks plugin exports/dependencies.
Windows `make test` runs native tests and PE checks without the Linux sanitizer
flags. `make test-safety` is Linux-only and builds independent `build/safety/`
objects. Successful headless tests do not establish GUI behavior, race freedom,
or Windows runtime compatibility; report those gaps when relevant.

Use `make clean` for stale-build diagnosis or reproducibility checks; it removes
build outputs, binaries, and `dist/`. Follow the full pre-PR procedure in
CONTRIBUTING.md when preparing a pull request.

## Delivering changes

- Review the complete diff and working tree; preserve unrelated work and exclude
  local tool state, credentials, and generated artifacts from commits.
- Report what changed, the exact verification commands and results, and remaining
  limitations. Distinguish environmental failures from implementation failures;
  never count an unexecuted check as passing.
- Commit or push only when requested. Group commits around cohesive changes and
  include a description of the problem, resulting behavior, and validation.
- Treat publishing releases as a separate action requiring explicit direction;
  follow CONTRIBUTING.md for release preparation and tagging.

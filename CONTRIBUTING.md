# Contributing to TuiTube

Thank you for helping improve TuiTube!

## Development Standards

- **Language:** Pure C17 (`-std=c17 -D_POSIX_C_SOURCE=200809L`).
- **Compiler Cleanliness:** All code in `src/` and `tests/` must compile with **zero warnings** under `make lint` (`-Wall -Wextra -Wpedantic -Werror`).
- **Memory Safety:** Every change must pass `make test` under AddressSanitizer and UndefinedBehaviorSanitizer (`-fsanitize=address,undefined`).
- **No Unnecessary Dependencies:** Keep TuiTube free of GTK, Qt, Electron, or heavy runtime frameworks.

## Before Opening a Pull Request

Run the full verification suite locally:

```bash
make clean && make release && make debug && make lint && make test
```

## Preparing a Release

1. Review the changes since the previous stable tag. Add a `### What's New in vX.Y.Z` section to `RELEASE_NOTES.md` and check that the heading matches the intended tag exactly.
2. Review versioned examples in the README and installer guide, plus the fallback tag in both installers. Keep the fallback on a known-good release unless this release deliberately updates it.
3. Put the release preparation changes in one commit named `release: prepare vX.Y.Z`, following the v0.1.2–v0.1.4 pattern. Push the commit and wait for CI to pass on that exact commit.
4. Create an annotated `vX.Y.Z` tag on the verified commit and push the tag to start the Release workflow. Confirm the published release has the expected notes, archives, and checksums.

## Updating YouTube Parsers

When YouTube updates InnerTube JSON structures (such as adding new `lockupViewModel` variants or changing renderer fields):

1. Capture a minimal, sanitized JSON snippet demonstrating the new payload.
2. Update the relevant parser in `src/innertube.c`.
3. Add an offline regression test in `tests/test_runner.c` covering both the previous and new payload shapes so existing support never regresses.
4. Update `docs/UPSTREAM_MAINTENANCE.md` if new endpoints, headers, or `clientVersion` values are required.

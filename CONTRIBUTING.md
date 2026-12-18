# Contributing to RecoverX

Anyone is welcome to contribute - bug reports, documentation, tests, and code alike. Open an
issue or pull request; no prior sign-off needed. Participation is governed by our
[Code of Conduct](CODE_OF_CONDUCT.md).

## Building

Requirements: CMake >= 3.21, a C++20 compiler, Ninja, Qt 6.5+ (Core, Gui, Qml, Quick,
QuickControls2, Concurrent, Test, Dialogs), SQLite3, OpenSSL, GoogleTest. On Windows the
supported toolchain is MSYS2 UCRT64.

```
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
```

`-DRX_BUILD_GUI=OFF` skips the Qt desktop app and builds only `recoverx_core` (Qt-free) and
`rxcli` (the headless CLI). See `README.md` for app-specific run instructions.

## Before opening a pull request

- All tests must pass: `ctest --test-dir build --output-on-failure`. This includes the
  `ui_smoke_*` tests (headless, offscreen QML rendering) and `packaging_smoke` (a full
  `cmake --install` exercised standalone) - both have caught real regressions that unit tests
  alone did not, so don't skip them.
- Add or extend tests for any behavior change; see `docs/TRACEABILITY.md` for how tests map to
  SRS requirements.
- Keep `CHANGELOG.md` up to date for any user-visible change (see "Releasing" below).

## Releasing

A release is any point where the version in `CMakeLists.txt` changes. Every commit on `main`
does not need one - bundle related fixes/features into a release when they're ready to ship.

1. **Bump the version** in the single `project(RecoverX VERSION X.Y.Z ...)` line at the top of
   `CMakeLists.txt`. This is the one source of truth: it flows through
   `core/include/recoverx/version.hpp.in` into `rx::kVersion`, which both the engine
   (`core/src/session.cpp`) and the app (`app/src/backend.h`, shown in the sidebar and reports)
   read from. Nothing else should hardcode a version string.
2. **Add a `CHANGELOG.md` entry** at the top, under `## [X.Y.Z] - YYYY-MM-DD`, following
   [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) (`### Added`/`Fixed`/`Changed`/etc).
3. **Rebuild clean and run the full suite**:
   ```
   cmake -S . -B build
   cmake --build build
   ctest --test-dir build --output-on-failure
   ```
   All tests must pass before tagging - a release is not "done" because it compiles.
4. **Commit, tag, push**:
   ```
   git add CHANGELOG.md CMakeLists.txt
   git commit -m "Bump version to X.Y.Z (<one-line reason>)"
   git tag -a vX.Y.Z -m "vX.Y.Z: <one-line summary>"
   git push origin main vX.Y.Z
   ```
5. **Package from a clean build** (don't reuse the dev `build/` tree - it may carry stale test
   artifacts):
   ```
   cmake -S . -B build_clean -DRX_BUILD_TESTS=OFF
   cmake --build build_clean
   cd build_clean && cpack -G ZIP && cpack -G NSIS
   ```
6. **Verify the package standalone** before publishing it to anyone - install it to an isolated
   directory and run it with `PATH` reduced to just the Windows system directories, so it can't
   be silently relying on dev-machine DLLs or QML files that won't exist on a user's machine:
   ```
   # silent install to an isolated prefix, e.g. with the NSIS installer's /S /D=<dir> flags
   # then, from that install's bin/ directory, with PATH trimmed:
   RecoverX.exe --screenshot t.png --page 0   # exit 0 and a real (non-blank) PNG
   rxcli.exe scan --image <demo.img>           # exits cleanly, no DLL-not-found errors
   ```
   Three real packaging bugs (a missing QML module, an exe/DLL directory split, and a QML import
   path policy mismatch) were only ever caught this way, never by a build or unit-test pass alone.
7. **Publish the GitHub release** with both artifacts attached:
   ```
   gh release create vX.Y.Z build_clean/RecoverX-X.Y.Z-win64.zip build_clean/RecoverX-X.Y.Z-win64.exe \
     --title "vX.Y.Z" --notes "<summary, link to CHANGELOG.md>"
   ```
   Verify the assets actually uploaded: `gh release view vX.Y.Z --json assets`.

## License

RecoverX itself is MIT-licensed (see `LICENSE`). Third-party dependency licenses (Qt, SQLite,
OpenSSL) are documented separately in `THIRD_PARTY_NOTICES.md`.

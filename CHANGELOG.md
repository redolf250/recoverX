# Changelog

All notable changes to RecoverX are recorded here. Format loosely follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/); versioning follows
[Semantic Versioning](https://semver.org/) once a 1.0 ships. The version string is generated from
the single `project()` call in the top-level `CMakeLists.txt` (`core/include/recoverx/version.hpp.in`).

## [0.8.4] - 2026-12-18
### Added
- A proper app icon (blue gradient "R" badge matching the in-app logo) for the title bar, taskbar
  and Explorer, instead of the default Qt icon.

## [0.8.3] - 2026-12-18
### Fixed
- Main window opened pinned to the screen's top-left corner (no `x`/`y` had ever been set, so Qt
  defaulted to the origin). It is now centered on the primary screen at launch.

## [0.8.2] - 2026-12-18
### Added
- Collapsible sidebar: a chevron toggle collapses the navigation sidebar to an icon-only 64px
  strip (hover tooltips carry the full page names), giving more width to the main content area.
  The state persists across restarts like the other settings.

## [0.8.1] - 2026-12-16
### Fixed
- MP4 carving silently truncated files at any top-level box type outside a fixed whitelist
  (`ftyp`, `moov`, `mdat`, `free`, `skip`, `wide`, `uuid`, `moof`, `mfra`, `styp`, `sidx`, `pdin`,
  `meta`, `pnot`). Real phone/camera recordings routinely carry other box types (e.g. `prft`,
  vendor metadata); the carver now walks any printable-ASCII box type, per the ISO/IEC 14496-12
  spec, instead of stopping at the first one it doesn't recognise. Previously this could report a
  candidate as **Complete / High confidence** while having silently dropped real trailing media -
  the reported symptom was "some carved videos play, others marked complete don't." Also hardened
  the 64-bit box-size path against overflow. 3 new regression tests.

## [0.8.0] - 2026-12-15
First hardening/release-candidate build, covering milestones M0 through M8 of the SRS:
### Added
- **M0-M2**: project foundation; Qt-free `recoverx_core` engine and `rxcli`; read-only storage
  abstraction (`IBlockSource`, no write path anywhere in the API); SHA-256; a persistent,
  resumable, bounded-retry acquisition engine with a byte-range map that never represents
  unreadable/missing data as zeros.
- **M1b**: real device enumeration (Windows verified; Linux adapter written, untested here) and a
  strictly read-only raw-device source.
- **M3**: MBR/GPT/EBR partition parsing (CRC32-validated, backup-GPT fallback) and multi-indicator
  filesystem identification (FAT32, exFAT, NTFS, ext2/3/4) with a lost-partition structure scan.
- **M4**: FAT32 metadata recovery (allocated + deleted files, long names, deleted directories);
  signature carving (JPEG/PNG/PDF/ZIP+OOXML/MP4) with format-specific validators; safe, inert
  preview; selective export with manifest, collision handling and path-traversal protection.
- **M5**: the Qt 6/QML desktop application (Overview, Devices, New Recovery wizard, Acquisition,
  Scan Results, Hex Viewer, Settings), dark/light themes, full keyboard/Accessible labelling.
- **M6**: SQLite-backed sessions, a tamper-evident SHA-256 hash-chained audit trail, Forensic Mode
  (attributable actions, image-first, source hashed before/after each scan), retention-locked
  evidence, and PDF/JSON/CSV reports with observed/derived/inferred field provenance.
- **M7**: experimental two-fragment ("bifragment") reconstruction for PNG and stored-entry ZIP,
  verified only by the format's own checksums, evaluated against a contiguous-carving baseline
  (0% -> 100% exact recovery on a synthetic corpus, 0 false candidates).
- **M7b**: credential-based LUKS1 (aes-xts-plain64) volume unlock; detection-only for LUKS2,
  BitLocker and VeraCrypt/TrueCrypt. RecoverX never bypasses encryption - no cracking, no exploits.
### Security
- Found and fixed an unbounded-allocation/CPU-time DoS in the LUKS1 unlock path (untrusted header
  fields `stripes`/iteration counts had no upper bound); see `docs/SECURITY_REVIEW.md`.
- Build hardening (stack protector, ASLR, DEP, `_FORTIFY_SOURCE`, libstdc++ assertions), verified
  against the compiled binaries, not just the compiler flags.
### Added (packaging)
- CPack ZIP and NSIS installer for Windows, verified by actually installing and running the
  packaged binaries standalone (`packaging_smoke` ctest guards this permanently).
- `THIRD_PARTY_NOTICES.md`, `docs/RELEASE_CHECKLIST.md` (SRS §13.4 criteria walked one by one).
### Known limitations (see `docs/SRS_ERRATA.md` and `docs/RELEASE_CHECKLIST.md`)
- Linux has not been built or tested in this environment (Windows/MSYS2 only).
- No hardware/OS write-protection workflow (FR-ACQ-010) - software read-only is never represented
  as equivalent to a hardware write blocker.
- No coverage-guided fuzzer (libFuzzer/AFL) was run; deterministic mutation-fuzz tests exist for
  every parser that reads untrusted structure.
- No `LICENSE` file yet for RecoverX's own source - a decision left to the project owner.

## [0.1.0] - 2026-12-15
Initial commit: the Software Requirements Specification only.

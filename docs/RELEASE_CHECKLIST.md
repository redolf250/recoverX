# Release acceptance checklist (SRS §13.4)

Each SRS §13.4 criterion below, with the concrete evidence for it and, where the criterion is not
fully met, an explicit waiver rather than a silent gap. Cross-reference `docs/TRACEABILITY.md` for
the full requirement-by-requirement mapping and `docs/SECURITY_REVIEW.md` for the security review.

## 1. All P0 requirements have passing verification evidence or an approved, documented waiver
Met, with one documented waiver:
- **FR-ACQ-010** (write-protection workflow): not implemented. Genuine hardware write-blocking is a
  property of the storage controller/bridge or the OS, not something a userspace application can
  reliably switch on for an arbitrary USB/SATA/NVMe device across controllers. RecoverX already
  satisfies the second half of this requirement (software read-only is never represented as
  equivalent to a hardware write blocker: `sourceWarnings()`, tested by
  `RawSource.SourceFileIsNotModifiedByReading`, `Devices.MountedSourcesProduceActionableWarnings`,
  and the Devices-page confirmation dialog). **Waiver**: ship without an active write-protection
  toggle; the UI and CLI continue to recommend a hardware write blocker for valuable evidence
  (`WarningBox` on the Acquisition page; SRS §9.1 wording reproduced in reports).
- Every other P0 requirement in `docs/TRACEABILITY.md` is marked ✅ with a named test.

## 2. No known test can cause an out-of-bounds read/write, unbounded allocation, or source modification
Met. `IBlockSource` has no write method anywhere in the engine (checked by inspection: grep for a
`write` member across `core/include/recoverx/*.hpp` finds none on the source interface). Mutation-
fuzz tests exist for every parser that reads untrusted structure: `Partition.MutationFuzzNeverCrashes`,
`Fat32.MutationFuzzNeverCrashesOrReadsOutOfBounds`, `Carver.MalformedInputNeverCrashes`,
`Luks1Unlock.MutationFuzzNeverCrashesOrHangs`, `Luks1Unlock.TruncatedHeaderAtEveryLengthNeverCrashes`.
The one unbounded-allocation defect found during this milestone's review (LUKS1 `stripes`/iteration
counts) was fixed and is covered by `Luks1Unlock.ImplausibleStripeCountIsRejectedNotAllocated` and
siblings - see `docs/SECURITY_REVIEW.md`. **Caveat**: this is mutation fuzzing with a fixed, seeded
PRNG, not a coverage-guided fuzzer run over an extended unattended period (libFuzzer/AFL++ were not
available in this toolchain) - see the "Fuzzing" section of the security review.

## 3. Fault-injection tests confirm bounded retries, unreadable-range mapping, resumable acquisition, safe partial-image analysis
Met. `Acquire.RetriesAreBounded`, `Acquire.InjectedErrorsAppearInMapAndLog`,
`Acquire.ResumeKeepsVerifiedRanges`, `Acquire.ResumeRejectsMismatchedMap`,
`PartialImage.MissingRangesAreReportedNotZeroFilled`, `Carver.PartialImageMissingRangesAreSkippedNotZeroFilled`.

## 4. Acquisition hash verification passes on known-good images and accurately reports injected errors
Met. `Acquire.CleanImageMatchesSourceAndHash`, `Acquire.VerifyDetectsTamperedImage`,
`Acquire.InjectedErrorsAppearInMapAndLog` (exact offsets/lengths/codes/retry counts).

## 5. Supported partition/filesystem fixtures are identified and parsed within documented limitations
Met, with documented scope. See `docs/SRS_ERRATA.md` E-5 and E-7: FAT32 has full metadata recovery;
exFAT/NTFS/ext2-3-4 are identification-only (carving still works on them); LUKS1 (aes-xts-plain64)
unlocks with a credential, LUKS2/BitLocker/VeraCrypt detect but do not unlock. None of these are
silently unsupported - each produces an explicit status/warning rather than a wrong answer.

## 6. The curated signature set has positive, negative, truncated, and malformed tests
Met. JPEG/PNG/PDF/ZIP(+OOXML)/MP4 each have: a positive case (`Carver.FindsAllSupportedTypesWithExactBoundaries`),
negative cases (`Carver.NoiseAndBareHeadersAreNotReported`), truncated cases
(`Carver.TruncatedFilesArePartial`, `Carver.Mp4CutOffAtEndOfSourceIsPartial`), and malformed-input
robustness (`Carver.MalformedInputNeverCrashes`, `Carver.PngWithCorruptedChunkIsPartial`).

## 7. Recovered files are written only to a separate destination and have export records
Met. `Export.OnlySelectedFilesAreWrittenWithManifest`, `Destination.RefusesSourceAndSourceVolume`,
`Export.HostilePathsCannotEscapeDestination`, `Export.CollisionsAreResolvedDeterministicallyAndNeverOverwrite`.

## 8. PDF and machine-readable reports include required provenance and limitation fields
Met. `Report.PdfContainsRequiredSectionsFactsAndLimitations` (checks for every required section
plus every line of `reportLimitations()`), `Report.JsonIsValidAndCarriesProvenanceAndAllFindings`
(schema `recoverx.report/1`, `fieldBasis` object, per-field observed/derived/inferred labels).

## 9. The application remains responsive during long-running operations and survives cancellation/interruption
Met. All scanning/imaging/export runs via `QtConcurrent::run` off the UI thread
(`BackendTests::scanFindsDeletedAndCarvedFiles` asserts `busy()` while the Qt event loop is still
running); cancellation is tested end-to-end (`BackendTests::cancelStopsScan`,
`Acquire.StopsAfterConsecutiveFailures`, `EndToEnd.CancelStopsScan`).

## 10. Windows and Linux release candidates pass platform-specific device-access and permission tests
**Partially met - explicit waiver for Linux.** This entire project was developed and tested on
Windows (MSYS2 UCRT64/GCC). Windows device enumeration and raw access are verified against real
hardware on the build machine (`rxcli devices` lists the machine's actual physical drive and
volumes; `openRawSource` opens them `GENERIC_READ`-only). The Linux adapter in `device.cpp`
(`/sys/block` enumeration, `O_RDONLY` raw access, `BLKGETSIZE64`/`BLKSSZGET`) is **written to the
same interface and to the documented Linux conventions, but has never been compiled or run**, because
no Linux build environment was available here. **Waiver**: do not represent Linux as a verified
release candidate; either build and test it on a real Linux machine before shipping a Linux build,
or ship Windows-only for this release and revisit Linux as a follow-up milestone. This is the same
position already recorded in `docs/SRS_ERRATA.md` E-3 and is repeated here because it is the one
release-blocking gap in this checklist.

## Packaging (ZIP and NSIS installer)
Both produced and verified by actually running the *packaged* output, not just by confirming CPack
exits with 0:
- `cpack -G ZIP` and `cpack -G NSIS` both succeed.
- The ZIP, extracted to a clean directory, and the NSIS installer, silently installed (`/S`) to an
  isolated prefix, both produce a `RecoverX.exe`/`rxcli.exe` that run correctly with `PATH` reduced
  to `C:\Windows\system32;C:\Windows` only (i.e. with no MSYS2, no build tree, nothing this project's
  own development environment provides) - confirmed by an actual scan of a disk image producing real
  results on screen, not merely a process that starts.
- The NSIS uninstaller runs silently (`/S`) and removes every file it installed, leaving only files
  created afterward by running the app (which it correctly does not touch).
- This was not trivial to get right: three distinct packaging bugs were found and fixed in the
  process (windeployqt not bundling the app's own embedded QML module without `--qmldir`; the
  Windows loader not finding DLLs windeployqt placed in a different directory than the executable;
  and a QML resource import-path policy mismatch between the build tree, where the app loads
  `Main.qml` from disk, and a packaged build, where it must load it from the compiled-in resource).
  Each was invisible to the existing `ui_smoke_*` tests, which only ever exercise the build tree.
  `app/tests/packaging_smoke.cmake` (wired up as the `packaging_smoke` ctest) now installs to an
  isolated prefix and runs the installed binaries standalone on every test run specifically so none
  of these can silently regress again.

## Outstanding decision for the project owner
No `LICENSE` file exists for RecoverX's own source code. This is not a gap this build can close on
its own - it is a decision for whoever owns the project (open-source license choice, or a
proprietary/commercial license, changes what downstream users may legally do with it). Packaging
proceeds without a license page in the installer rather than guessing one.

## Summary
9 of 10 criteria are fully met with test evidence. Criterion 1 carries one named P0 waiver
(FR-ACQ-010). Criterion 10 is the one genuine release blocker for a Linux build specifically - the
Windows build and its test suite (175/175 passing at the time of writing, including the packaging
regression test above) are release-ready against this checklist, pending the project owner's
decision on a license for the source itself.

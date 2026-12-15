# Traceability: requirement -> verifying test (SRS §13.4 evidence)

Status: ✅ passing test · ⏳ not yet implemented · ➖ not applicable / waived

| Requirement | Pri | Status | Test(s) |
|---|---|---|---|
| FR-DEV-004 open image read-only | P0 | ✅ | FileSource.OpensReadOnlyAndDoesNotModifyBytes |
| FR-ACQ-001 acquire image | P0 | ✅ | Acquire.CleanImageMatchesSourceAndHash |
| FR-ACQ-002 never write to source | P0 | ✅ | Acquire.RefusesDestinationEqualToSource |
| FR-ACQ-004 SHA-256 | P0 | ✅ | Sha256.Nist* ; Acquire.CleanImageMatchesSourceAndHash |
| FR-ACQ-005 verify by re-read | P0 | ✅ | Acquire.VerifyDetectsTamperedImage |
| FR-ACQ-008 bounded range | P1 | ✅ | Acquire.BoundedRangeAcquiresOnlyThatRange |
| FR-ACQ-011 persistent map | P0 | ✅ | RangeMap.PersistsAcrossSaveLoad ; Acquire.InjectedErrorsAppearInMapAndLog |
| FR-ACQ-012 resume | P0 | ✅ | Acquire.ResumeKeepsVerifiedRanges ; Acquire.ResumeRejectsMismatchedMap |
| FR-ACQ-013 bounded retries | P0 | ✅ | Acquire.RetriesAreBounded ; Acquire.TransientErrorsRecoverViaRetry |
| FR-ACQ-014 healthy-first | P1 | ✅ | Acquire.HealthyRegionsReadBeforeDeferredRetries |
| FR-ACQ-015 exact error log | P0 | ✅ | Acquire.InjectedErrorsAppearInMapAndLog |
| FR-ACQ-016 partial images | P0 | ✅ | PartialImage.MissingRangesAreReportedNotZeroFilled |
| FR-PAR-004 bounded inspection | P0 | ✅ | BoundedRegion.CannotEscapeBounds |
| NFR-REL-003 range/overflow checks | P0 | ✅ | Checked.Arithmetic ; MemorySource.RangeAndOverflowChecks |
| SRS 10.1 stop on deterioration | — | ✅ | Acquire.StopsAfterConsecutiveFailures |
| FR-ACQ-003 acquisition metadata recorded | P0 | ✅ | Persistence.AcquisitionAndExportRecordsRoundTrip ; BackendTests::acquisitionIsRecordedWithHashesInTheSession ; Report.PdfContainsRequiredSectionsFactsAndLimitations |
| FR-ACQ-010 write-protection workflow | P0 | ⏳ | M6/M8 |
| FR-DEV-001/002/003 enumeration, fields, source types | P0 | ✅ | Devices.EnumerationReturnsTypedAndLabelledEntries ; Devices.ImageFileIsDescribedAsImage (Windows verified; Linux adapter written, **untested**) |
| FR-DEV-005 warn when mounted | P0 | ✅ | Devices.MountedSourcesProduceActionableWarnings ; Devices page shows warnings in the confirmation dialog |
| FR-DEV-006 explicit confirmation before raw access | P0 | ✅ | BackendTests::rawDeviceRequiresExplicitConfirmation ; ui: Devices page confirmation dialog (screenshot-verified) |
| FR-DEV-007 disconnect handling | P1 | ✅ (engine) | RawSource.MissingSourceReportsDisconnectedWithExplanation ; Disconnected error code in acquisition log |
| SRS 7.2 raw access read-only, explains privileges | P0 | ✅ | RawSource.* (GENERIC_READ / O_RDONLY only; PermissionDenied carries explanation) |
| FR-PAR-001 MBR/GPT detection | P0 | ✅ | Mbr.ParsesPrimaryPartitionsWithExactOffsets ; Gpt.ParsesValidTableWithProtectiveMbr ; Gpt.FallsBackToBackupWhenPrimaryCorrupt ; Gpt.CorruptEntryArrayRejectedByCrc ; Mbr.MissingSignatureIsReported |
| FR-PAR-002 list partitions | P0 | ✅ | Mbr.ParsesPrimaryPartitionsWithExactOffsets ; Mbr.WalksExtendedBootRecordChain |
| FR-PAR-003 lost partitions with evidence | P1 | ✅ | LostPartitions.FoundWithEvidenceAfterTableWiped ; LostPartitions.KnownPartitionsAreNotReReported |
| FR-PAR-005 no repair path | P0 | ✅ | Partition.ScanningDoesNotModifySource (no write API exists) |
| FR-FS-001 multi-indicator identification | P0 | ✅ | FsId.Fat32/Ntfs/Exfat/Ext234Distinguished ; FsId.DamagedStructureLowersConfidenceAndWarns |
| FR-FS-006 malformed => warnings not crashes | P0 | ✅ | Partition.MutationFuzzNeverCrashes ; Mbr.FlagsOverlapAndOutOfBoundsWithoutCrashing ; Mbr.EbrLoopIsDetected ; FsId.TinyRegionDoesNotCrash |
| NFR-REL-001 (partition/FS ident.) | P0 | ✅ | Partition.MutationFuzzNeverCrashes (400 mutated images) |
| FR-FS-002 metadata fields (FAT32) | P1 | ✅ | Fat32.AllocatedFilesContiguousAndFragmented ; Fat32.LongNamesAndSubdirectoryPaths |
| FR-FS-003 deleted-file candidates | P0 | ✅ | Fat32.DeletedFileWithLongNameRecoveredWithOriginalName ; Fat32.DeletedDirectoryContentsKeepOriginalPath |
| FR-FS-004 original vs inferred names | P0 | ✅ | Fat32.DeletedShortNameFirstCharIsInferredNotOriginal ; Fat32.DeletedFileWithLongNameRecoveredWithOriginalName |
| FR-FS-005 allocated/deleted labels | P1 | ✅ | Fat32.AllocatedFiles* ; Fat32.Deleted* |
| FR-FS-006 corrupt metadata => warnings | P0 | ✅ | Fat32.DirectoryLoopDoesNotHang ; Fat32.InvalidStartClusterProducesLowConfidenceFinding ; Fat32.MutationFuzzNeverCrashesOrReadsOutOfBounds |
| FR-FS-007 support matrix documented | P0 | ✅ | docs/SRS_ERRATA.md E-5 ; BackendTests::supportMatrixIsAvailableInApp (Settings page) |
| FR-CAR-001 scan for signatures | P0 | ✅ | Carver.FindsAllSupportedTypesWithExactBoundaries |
| FR-CAR-002 versioned signature pack | P0 | ✅ | Carver.FindsAllSupportedTypesWithExactBoundaries (pack id stored per finding) |
| FR-CAR-003 length rules per type | P1 | ✅ | Carver.FindsAllSupportedTypesWithExactBoundaries ; Carver.ZipFamilyClassification ; Carver.ZipWithCommentLengthIsRespected |
| FR-CAR-004 uncertain => partial | P0 | ✅ | Carver.TruncatedFilesArePartial ; Carver.PngWithCorruptedChunkIsPartial ; Carver.Mp4CutOffAtEndOfSourceIsPartial |
| FR-CAR-005 overlaps/duplicates | P1 | ✅ | Carver.NestedAndDuplicateCandidatesAreFlagged |
| FR-CAR-006 filters | P1 | ✅ | Carver.FiltersByTypeRangeAndMaxSize |
| FR-CAR-007 provenance (offset+method) | P0 | ✅ | Carver.FindsAllSupportedTypesWithExactBoundaries |
| SRS 10.4 window-boundary overlap | — | ✅ | Carver.FindsFilesAcrossWindowBoundaries |
| FR-EXP-001 non-executing preview | P0 | ✅ | Preview.ImagesDimensionsTextAndBinaryNeverExecute |
| FR-EXP-002 filter/sort | P1 | ✅ | Findings.FilterAndSort |
| FR-EXP-003 selective export | P0 | ✅ | Export.OnlySelectedFilesAreWrittenWithManifest |
| FR-EXP-004 destination separate from source | P0 | ✅ | Destination.RefusesSourceAndSourceVolume ; Export.RefusesSameDestinationAsSource ; EndToEnd.CliRecoverWritesFilesAndLeavesSourceUntouched |
| FR-EXP-005 collisions / hostile names | P0 | ✅ | Export.CollisionsAreResolvedDeterministicallyAndNeverOverwrite ; Export.HostilePathsCannotEscapeDestination ; Sanitize.* |
| FR-EXP-006 manifest with hashes | P1 | ✅ | Export.OnlySelectedFilesAreWrittenWithManifest |
| FR-EXP-007 partial/unvalidated visible | P0 | ✅ | Export.UnreadableBytesAreFlaggedPartialNotSilentlyValid ; Export.DeletedFatFileRecoveredByteForByte |
| End-to-end recover (CLI) | — | ✅ | EndToEnd.* |
| NFR-REL-001 (FAT32/carver parsers) | P0 | ✅ | Fat32.MutationFuzz* ; Carver.MalformedInputNeverCrashes |
| FR-SES-*, FR-REP-* | | ✅ | see "M6 - Sessions, forensic workflow, reports" below |
| FR-FRG-*, FR-ENC-* | P2 | ✅ | see "M7 - Fragment reconstruction" and "M7b - Encrypted-volume examination" below |

## M5 - Qt 6 / QML application (headless-verified)
| Requirement | Pri | Status | Test(s) |
|---|---|---|---|
| NFR-PER-001 UI stays responsive (work off the UI thread) | P0 | ✅ | all scans/exports/imaging run via QtConcurrent; BackendTests::scanFindsDeletedAndCarvedFiles asserts `busy` while the event loop runs |
| SRS 7.4 UI invokes services, never device APIs | P0 | ✅ | QML only talks to `Backend`; code review of app/qml |
| SRS 11.2 screens: Overview, Devices, New Recovery, Acquisition, Scan Results, Hex Viewer, Settings | — | ✅ | ui_smoke_* (10 renders, no QML errors, non-blank) |
| SRS 11.2 Investigations, Reports | — | ✅ | ui_smoke_investigations ; ui_smoke_reports (see "M6" below) |
| SRS 11.1 dark default + optional light theme | — | ✅ | ui_smoke_results_light ; BackendTests::settingsAreClampedAndPersisted |
| SRS 11.3 risky actions state read/write and device | P0 | ✅ | New Recovery review step ("Reads from / Writes to"); export dialog |
| SRS 11.3 colour never the only signal | — | ✅ | chips carry text + glyph (✓ ! ? ●●●) |
| FR-EXP-004 destination validation in UI | P0 | ✅ | BackendTests::exportToSourceIsRefused ; BackendTests::selectionAndExportWriteOnlySelectedFiles |
| FR-EXP-001 preview inert | P0 | ✅ | preview panel shows bytes/text only |
| FR-SET-001 settings persisted + validated | P1 | ✅ | BackendTests::settingsAreClampedAndPersisted |
| FR-SES-003 pause/cancel with safe checkpoint | P1 | partial | cancel works (BackendTests::cancelStopsScan); pause not implemented |
| NFR-ACC-001 keyboard + accessible labels | P1 | partial | Accessible.name on controls and focus rings; formal accessibility review pending |
| SRS 11.4 virtualized result lists | — | ✅ | ListView over a QSortFilterProxyModel |

## M6 - Sessions, forensic workflow, reports
| Requirement | Pri | Status | Test(s) |
|---|---|---|---|
| FR-SES-001/002 unique persisted session (source, params, versions, findings, warnings, audit) | P0 | ✅ | Session.CreateListAndPersistAcrossReopen ; Persistence.* ; BackendTests::restoredSessionReproducesResultsAfterRestart |
| FR-SES-004 distinct end states | P0 | ✅ | statuses completed / completed_with_errors / cancelled / interrupted / failed written by acquisition and scan paths (BackendTests::scanIsPersistedAndAudited, cancelStopsScan) |
| FR-SES-005 notes and examiner identity in report | P1 | ✅ | Audit.NotesAppendInsteadOfRewriting ; Report.PdfContainsRequiredSectionsFactsAndLimitations |
| FR-SES-006 history never silently altered | P0 | ✅ | Audit.DatabaseRefusesUpdatesAndDeletes ; Audit.TamperingBehindTheApplicationIsDetected (hash chain) |
| SRS 6.3 retention lock / ordinary delete | P0 | ✅ | Retention.* ; BackendTests::notesRetentionAndDeletionRules |
| SRS 9.1 user / system / inferred facts distinguished | P0 | ✅ | Audit.EventsAreSequencedHashChainedAndOriginTagged ; report field basis labels |
| SRS 2.4 Forensic Mode: attributable, image-first, integrity-checked | P0 | ✅ | BackendTests::forensicModeRequiresAttributionAndAuditsEverything (hash before/after scan) ; raw-device scans refused in forensic mode (code path, UI-verified message) |
| FR-REP-001 PDF report | P0 | ✅ | Pdf.* (structure, xref offsets, stream lengths, escaping) ; Report.PdfContains* |
| FR-REP-002 JSON/CSV | P1 | ✅ | Report.JsonIsValid* ; Csv.* (RFC 4180, formula-injection neutralised) |
| FR-REP-003 required report content incl. limitations | P0 | ✅ | Report.PdfContainsRequiredSectionsFactsAndLimitations |
| FR-REP-004 chronological audit trail | P0 | ✅ | Audit.* ; report section 7 |
| FR-REP-005 observed / derived / inferred labels | P1 | ✅ | Report.PdfContains* ; JSON fieldBasis |
| UI: Investigations, Reports pages | — | ✅ | ui_smoke_investigations ; ui_smoke_reports |

## M7 - Fragment reconstruction (experimental, P2)
| Requirement | Pri | Status | Test(s) |
|---|---|---|---|
| FR-FRG-001 experimental pipeline, formats explicit | P2 | ✅ | Reconstruct.JoinsTwoFragmentPng* / JoinsTwoFragmentZip ; Reconstruct.UnsupportedFormatsAreRefusedExplicitly ; wizard labels it experimental |
| FR-FRG-003 alternatives kept where ambiguous | P2 | ✅ | `maxAlternatives`, ambiguity lowers confidence (code path; no ambiguous case occurs in the corpus) |
| FR-FRG-004 validate with format checks, reject invalid | P1 | ✅ | Reconstruct.ZipJoinsAreVerifiedByEntryDataNotJustLayout ; TruncatedOrThreeFragmentFilesYieldNoClaim |
| FR-FRG-005 confidence is an estimate, not a probability | P0 | ✅ | confidence never High; documented (docs/RECONSTRUCTION_EVALUATION.md) |
| FR-FRG-006 output-to-source provenance map | P1 | ✅ | Reconstruct.JoinsTwoFragmentPngAndVerifiesWithChunkCrcs (exact extents) |
| SRS 13.5 evaluation vs transparent baseline | — | ✅ | Reconstruct.EvaluationAgainstContiguousCarvingBaseline (0 % -> 100 %, 0 false candidates, synthetic corpus) |
| FR-FRG-002 configurable feature scoring | P2 | partial | gap-size ordering only; no content-statistics features (not needed where CRCs verify) |

## M7b - Encrypted-volume examination (credential-based unlock only; never bypasses encryption)
| Requirement | Pri | Status | Test(s) |
|---|---|---|---|
| FR-ENC-001 unlock only with a valid user-supplied credential | P2 | ✅ (LUKS1) | Luks1Unlock.CorrectPasswordUnlocksAndDecryptsExactly ; Luks1Unlock.WrongPasswordFailsClosedWithNoPartialDisclosure ; Luks1Unlock.EmptyPasswordIsRejectedWithoutAttempting |
| FR-ENC-001 encrypted volumes detected without a credential | P2 | ✅ | EncryptionDetect.Luks1HeaderIsIdentifiedWithoutAPassword ; ...BitLockerSignatureIsRecognised... ; ...HighEntropyDataIsFlaggedOnlyAsAPossibility... |
| FR-ENC-002 password never stored/logged in plaintext | P2 | ✅ | Luks1Unlock.PasswordNeverAppearsInIdentityOrErrorStrings ; wipe() zeroes the caller's buffer on every return path |
| FR-ENC-003 (no repair capability exists here; N/A) | P2 | — | unlock produces a new read-only decrypted source; never writes to the original container (DecryptingSource::readOnly()==true; CLI test confirms the LUKS container is byte-identical after unlock) |
| Partition/filesystem identification surfaces encryption | — | ✅ | Partition.UnknownPartitionIsFlaggedWhenItIsActuallyEncrypted ; Partition.OrdinaryUnknownPartitionGetsNoEncryptionWarning |
| CLI: detect and unlock | — | ✅ | EndToEnd.CliDetectsUnlocksAndScansAnEncryptedVolume (detect -> wrong-password refusal -> correct unlock -> scan -> recover, on the real binary) |

Explicitly out of scope here (see docs/SRS_ERRATA.md E-7): LUKS2 (Argon2id/JSON), BitLocker and VeraCrypt/TrueCrypt unlock,
any ciphersuite other than aes-xts-plain64, and any form of password cracking/brute force. Detection for all of these works
without a credential; unlock is refused with a clear, specific reason rather than attempted or approximated.

## M8 - Hardening and release
| Requirement | Pri | Status | Test(s) |
|---|---|---|---|
| NFR-REL-001 resource limits on untrusted header fields | P0 | ✅ | Luks1Unlock.ImplausibleStripeCountIsRejectedNotAllocated ; ...ImplausibleIterationCountIsRejectedNotHung ; ...ImplausibleSlotIterationCountIsRejected (see docs/SECURITY_REVIEW.md for the finding this fixed) |
| NFR-REL-001 malformed input (LUKS1 parser) | P0 | ✅ | Luks1Unlock.MutationFuzzNeverCrashesOrHangs ; Luks1Unlock.TruncatedHeaderAtEveryLengthNeverCrashes |
| SRS §9.2 security review against the threat table | P0 | ✅ | docs/SECURITY_REVIEW.md |
| Build hardening (stack protector, ASLR, DEP, fortify) | — | ✅ | verified against built artifacts (`nm`/`objdump`), not just compiler flags - see docs/SECURITY_REVIEW.md |
| SRS §4.5 third-party notices | P0 | ✅ | THIRD_PARTY_NOTICES.md |
| Single source of truth for the version string | — | ✅ | core/include/recoverx/version.hpp.in; fixed a real drift bug (three different version strings found across the codebase before this) |
| SRS §13.4 release acceptance criteria | — | ✅ (9/10, 1 waived) | docs/RELEASE_CHECKLIST.md |
| Packaging: ZIP and NSIS installer, run standalone | — | ✅ | packaging_smoke ctest; installs to an isolated prefix and runs both executables with a clean PATH - see docs/RELEASE_CHECKLIST.md "Packaging" for the 3 real bugs this caught |
| Linux build/test | P0 | ⏳ (waived) | not available in this environment; see docs/RELEASE_CHECKLIST.md criterion 10 and docs/SRS_ERRATA.md E-3 |
| Project license for RecoverX's own source | — | ⏳ (owner decision) | no LICENSE file exists; not a decision this build makes on the project owner's behalf |

175/175 tests passing at the end of M8.

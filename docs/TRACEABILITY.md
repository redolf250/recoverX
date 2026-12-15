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
| FR-ACQ-003 metadata recorded | P0 | ⏳ | M6 (session record) |
| FR-ACQ-010 write-protection workflow | P0 | ⏳ | M6/M8 |
| FR-DEV-001/002/003/005/006/007 device discovery | P0/P1 | ⏳ | M1b (device enumeration) |
| FR-PAR-001 MBR/GPT detection | P0 | ✅ | Mbr.ParsesPrimaryPartitionsWithExactOffsets ; Gpt.ParsesValidTableWithProtectiveMbr ; Gpt.FallsBackToBackupWhenPrimaryCorrupt ; Gpt.CorruptEntryArrayRejectedByCrc ; Mbr.MissingSignatureIsReported |
| FR-PAR-002 list partitions | P0 | ✅ | Mbr.ParsesPrimaryPartitionsWithExactOffsets ; Mbr.WalksExtendedBootRecordChain |
| FR-PAR-003 lost partitions with evidence | P1 | ✅ | LostPartitions.FoundWithEvidenceAfterTableWiped ; LostPartitions.KnownPartitionsAreNotReReported |
| FR-PAR-005 no repair path | P0 | ✅ | Partition.ScanningDoesNotModifySource (no write API exists) |
| FR-FS-001 multi-indicator identification | P0 | ✅ | FsId.Fat32/Ntfs/Exfat/Ext234Distinguished ; FsId.DamagedStructureLowersConfidenceAndWarns |
| FR-FS-006 malformed => warnings not crashes | P0 | ✅ | Partition.MutationFuzzNeverCrashes ; Mbr.FlagsOverlapAndOutOfBoundsWithoutCrashing ; Mbr.EbrLoopIsDetected ; FsId.TinyRegionDoesNotCrash |
| NFR-REL-001 (partition/FS ident.) | P0 | ✅ | Partition.MutationFuzzNeverCrashes (400 mutated images) |
| FR-FS-002..005, FR-FS-007, FR-CAR-*, FR-EXP-* | | ⏳ | M4 |
| FR-SES-*, FR-REP-* | | ⏳ | M6 |
| FR-FRG-*, FR-ENC-* | P2 | ⏳ | M7 |

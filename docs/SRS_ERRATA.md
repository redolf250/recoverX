# SRS v1.1 errata and engineering decisions

## E-1 Duplicate acquisition requirement IDs
SRS v1.1 §5.2 lists FR-ACQ-005…010 twice with different content. Engineering renumbering
(the SRS text is unchanged; this file is authoritative for IDs used in code and tests):

| Original (second occurrence) | Renumbered | Summary |
|---|---|---|
| FR-ACQ-005 | **FR-ACQ-011** | Persistent acquisition map (acquired/unreadable/pending/skipped) |
| FR-ACQ-006 | **FR-ACQ-012** | Resume without rewriting verified ranges |
| FR-ACQ-007 | **FR-ACQ-013** | Configurable bounded retry policy (incl. no-retry) |
| FR-ACQ-008 | **FR-ACQ-014** | Healthy-region-first strategy |
| FR-ACQ-009 | **FR-ACQ-015** | Exact offsets/lengths/codes/retries/timestamps preserved |
| FR-ACQ-010 | **FR-ACQ-016** | Partial-image analysis; missing bytes never zero-filled |

The first occurrences of FR-ACQ-001…010 keep their numbers. (The first FR-ACQ-006/007 "record read
errors" / "resumable" requirements are satisfied by FR-ACQ-015 / FR-ACQ-012 respectively.)

## E-2 Missing heading
FR-ENC-001…003 have no section heading in the SRS; treated as §5.11 "Encrypted volumes and repair".

## E-3 Platform scope of this implementation
Developed and tested on Windows (MSYS2 UCRT64, GCC, Qt 6.12). Linux adapters are written but
**untested** in this environment and labelled as such.

## E-4 Test-data policy
All tests read generated fixtures. No test reads a real physical device.

## E-5 Filesystem support matrix (FR-FS-007) - state at M3
| Filesystem | Identification | Metadata parsing / deleted-file recovery |
|---|---|---|
| FAT32 | yes (multi-indicator) | **implemented**: allocated + deleted files, LFN, subdirectories, deleted-directory descent. Deleted-file data assumes contiguous allocation (FAT chain is erased on delete) and is labelled Uncertain/Medium at best |
| exFAT | yes | planned (M4 if time permits; otherwise carving only) |
| ext2/3/4 | yes (ext4 vs ext3 vs ext2 by feature flags) | not implemented in this baseline; carving only |
| NTFS | yes | not implemented in this baseline; carving only (no NTFS fixture generator available on the build host) |
Identification is validated against synthetic boot-structure fixtures; real-world images from mkfs tools are a follow-up item.

## E-6 Carving support matrix (Appendix B) - state at M4
JPEG, PNG, PDF, ZIP (+ docx/xlsx/pptx/jar/apk classification), MP4. Known limits: a truncated MP4/PDF followed by unrelated data may be
indistinguishable from a complete file (reported with Medium/Low confidence and a rationale); headers are tested at sector-aligned
offsets by default (`alignment` = 1 for byte-granular scans); ZIP64 and encrypted/streamed ZIPs without a central directory are Partial.

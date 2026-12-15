# Security review (M8)

Status: internal self-review by the implementing engineer, reading the code with a security lens
and against the threat table in SRS §9.2. This is **not** an independent third-party audit or a
penetration test, and no coverage-guided fuzzer (libFuzzer/AFL/honggfuzz) was run against this
codebase in this environment - see "Fuzzing" below for what was and wasn't done, and why.

## Scope
Everything that parses or handles data the engine does not fully trust: partition tables (MBR/GPT),
filesystem metadata (FAT32), file-carving validators, the encrypted-volume module (newest and
highest-risk, since it both parses untrusted headers and handles a secret), the exporter's path
handling, and the report writers (PDF/JSON/CSV).

## Finding and fix: unbounded allocation / CPU time from an untrusted LUKS1 header
**Where:** `core/src/crypto_volume.cpp`, `unlockLuks1()`.

**What:** the LUKS1 key-slot fields `stripes`, `iterations` and the header's `mkDigestIterations`
are 32-bit values read directly from the container header, which is untrusted (it comes from
whatever image or device the examiner opens). Before this fix, `unlockLuks1()` used them directly:

- `matBytes = stripes * keyBytes` sized a `Bytes` allocation with no upper bound. A crafted or
  corrupted header with `stripes` near `0xFFFFFFFF` would attempt to allocate roughly 256 GiB,
  which fails as an uncontrolled resource consumption (`std::bad_alloc`/abort) rather than a clean,
  reported error.
- `iterations` fed straight into PBKDF2 as the iteration count. A pathological value (also near
  `0xFFFFFFFF`) would make a single unlock attempt run for an impractical length of time - in effect
  a hang, from the examiner's point of view.

This is exactly the class of issue SRS §9.2 calls out ("maliciously crafted filesystem metadata" /
"resource limits") and that `NFR-REL-001` requires guarding against; the fix follows the same
philosophy already used for GPT's entry-count/entry-size caps (`kMaxGptEntries`,
`kMaxGptEntrySize`) and FAT32's directory-entry limit (`maxDirEntries`).

**Fix:** added `kMaxStripes` (65 536 - material capped at 8 MiB; real containers use 4 000) and
`kMaxPbkdf2Iterations` (50 000 000 - real containers are calibrated to roughly a second of CPU
time) in `crypto_volume.cpp`. Slots or a master-key digest exceeding either bound are refused
before any allocation or PBKDF2 call, with a clear reason.

**Verified by:** `Luks1Unlock.ImplausibleStripeCountIsRejectedNotAllocated`,
`Luks1Unlock.ImplausibleIterationCountIsRejectedNotHung`,
`Luks1Unlock.ImplausibleSlotIterationCountIsRejected` - each completes in well under a second,
which is only possible because the cap exists (without it, the stripe test would attempt a ~256 GiB
allocation and the iteration tests would run PBKDF2-SHA1 for 4+ billion rounds). I did not
reproduce the un-fixed behaviour on this machine, since deliberately forcing a 256 GiB allocation
or a multi-hour PBKDF2 call risks destabilising the build environment; the arithmetic
(`stripes (up to 2^32-1) * keyBytes (<=128)`) was instead traced by inspection, which is sufficient
to be confident in the failure mode being guarded against.

## Codebase-wide check for the same bug class
Searched every allocation in `core/src/*.cpp` sized from a value that ultimately comes from file
content, to confirm the LUKS1 case above was not one of several instances:

| Location | Sized from | Bounded by |
|---|---|---|
| GPT entry table (`partition.cpp`) | `n` (entry count), `esz` (entry size) | `kMaxGptEntries`, `kMaxGptEntrySize`, and the allocation is additionally required to fit inside the source (`rangeWithin`) before it is attempted |
| FAT32 directory walk (`fat32.cpp`) | directory entries, chain length | `maxDirEntries`, `maxDepth`, `maxFileBytes` (all configurable, all enforced) |
| Carving candidates (`carver.cpp`) | candidate length | capped by `maxCandidateSize` / per-type `defaultMaxSize` before a candidate is ever read into memory |
| LUKS1 key material (`crypto_volume.cpp`) | `stripes * keyBytes` | **was unbounded; fixed this review** (`kMaxStripes`) |

No other instance of an untrusted-field-sized allocation without an explicit cap was found.

## Threat table walkthrough (SRS §9.2)
| Threat | Mitigation | Where verified |
|---|---|---|
| Maliciously crafted filesystem/container metadata | Bounds-checked parsers, resource limits, mutation fuzzing | `Partition.MutationFuzzNeverCrashes`, `Fat32.MutationFuzzNeverCrashesOrReadsOutOfBounds`, `Carver.MalformedInputNeverCrashes`, `Luks1Unlock.MutationFuzzNeverCrashesOrHangs` (new this review), `Luks1Unlock.TruncatedHeaderAtEveryLengthNeverCrashes` (new this review) |
| Malicious recovered files | No execution; safe, inert preview; file-type validation | `Preview.ImagesDimensionsTextAndBinaryNeverExecute` |
| Accidental source overwrite | Read-only source abstraction (no write path exists on `IBlockSource`), destination separation, explicit confirmation | `Acquire.RefusesDestinationEqualToSource`, `Export.RefusesSameDestinationAsSource`, `Destination.RefusesSourceAndSourceVolume`, `BackendTests::rawDeviceRequiresExplicitConfirmation` |
| Privilege escalation | Least privilege (`GENERIC_READ`/`O_RDONLY` only, no write handle requested anywhere), no persistent privileged daemon | code review of `device.cpp` (`openRawSource`): both the Windows and POSIX paths open with read-only access only |
| Evidence alteration | Hash manifests, append-only audit events with a SHA-256 hash chain | `Audit.DatabaseRefusesUpdatesAndDeletes`, `Audit.TamperingBehindTheApplicationIsDetected` |
| Sensitive data leakage | Local-first, no telemetry; the LUKS1 password is wiped from the caller's buffer on every return path and never appears in logs, errors, the decrypted source's identity, or reports | `Luks1Unlock.PasswordNeverAppearsInIdentityOrErrorStrings`, `NFR-PRIV-001` (no network activity by design - the engine has no network code at all) |
| Corrupt or deceptive image/container metadata | Header validation (magic, version, CRC32 where the format provides one), fails closed | `Gpt.CorruptEntryArrayRejectedByCrc`, `EncryptionDetect.MalformedLuksMagicIsNotClaimedAsALuks1Version` |

## Build hardening
Added and **verified against the built artifacts** (not just "the flag was passed"):
- `-fstack-protector-strong`, `-D_GLIBCXX_ASSERTIONS`, `-Wformat -Wformat-security` (GCC/Clang) -
  confirmed `__stack_chk_fail`/`__stack_chk_guard` references present in a compiled object
  (`nm core/.../crypto_volume.cpp.obj`).
- `-D_FORTIFY_SOURCE=2` for Release/RelWithDebInfo/MinSizeRel builds only (it needs optimisation to
  take effect; gating it avoids a false sense of protection in Debug builds).
- Windows linker hardening (`--dynamicbase --nxcompat --high-entropy-va`) - confirmed via
  `objdump -p cli/rxcli.exe`: `DllCharacteristics` includes `HIGH_ENTROPY_VA`, `DYNAMIC_BASE`
  (ASLR), `NX_COMPAT` (DEP).
- Non-Windows GCC/Clang linking adds `-z relro -z now -pie`; **not verified on this machine**
  (Windows-only build environment - see docs/SRS_ERRATA.md E-3).
- MSVC: `/guard:cf /sdl` and `/DYNAMICBASE /NXCOMPAT /GUARD:CF`; **not built with MSVC in this
  environment**, so this path is unverified (the project builds with MinGW/GCC here).

## Fuzzing
What exists: deterministic, seeded mutation-fuzz tests (random byte flips at random offsets, fixed
PRNG seed so failures are reproducible) over MBR/GPT, FAT32, the content carver, and now LUKS1 -
several hundred mutated inputs per parser, run on every test build. These caught real bugs during
earlier milestones (documented in `docs/RECONSTRUCTION_EVALUATION.md`) and are part of the regular
test suite, not a one-off exercise.

What does not exist: a coverage-guided fuzzer (libFuzzer, AFL++, honggfuzz) run for an extended,
unattended period. This environment's toolchain is MinGW/GCC via MSYS2, which does not provide
libFuzzer; AFL++ is not installed. This is a genuine gap relative to the SRS's "fuzz testing of
partition, filesystem, metadata, and file-format parsers" (§13.1) and is recorded as an open item
for the release checklist (`docs/RELEASE_CHECKLIST.md`) rather than silently assumed done.

## Residual risks (known, not fixed here)
- **Password memory is not locked against swap.** `unlockLuks1()` wipes the password from the
  caller's `std::string` on every return path, but nothing prevents the OS from having paged that
  memory to disk before the wipe runs (no `VirtualLock`/`mlock` is used). On a system with disk
  encryption this is low-risk; on one without it, a password could theoretically persist in a swap
  file. Not fixed in this review; documented so it is a known, deliberate gap rather than an
  unexamined one.
- **CLI `--password <pw>` is visible in argv** (process listings, shell history) on the host
  running `rxcli`. `rxcli unlock --password -` (reads from stdin, not echoed to the terminal but
  also not argv-visible) is the safer option and is documented as such in `README.md`.
- No independent/third-party review has been performed. This is the implementer's own review.

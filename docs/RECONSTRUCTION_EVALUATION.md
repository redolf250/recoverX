# Fragment reconstruction - evaluation (SRS 13.5)

Status: **EXPERIMENTAL**, off by default (`ScanOptions::reconstruct`, "Try to reconstruct split files" in the wizard).

## Method
Bifragment gap carving: a carved candidate that is not complete is re-examined by joining its first `k` clusters with a second
fragment found `g` clusters later, for all `(k, g)` in a bounded search. A join is accepted **only** when the format's own integrity
data proves it:

| Format | Verification | Notes |
|---|---|---|
| PNG | every chunk CRC-32 through IEND | strong |
| ZIP (stored entries) | central directory / EOCD layout **and** CRC-32 of every entry's data | layout alone is not enough (see below) |
| ZIP with compressed entries, DOCX/XLSX/PPTX | refused | cannot be checked without an inflater; reported explicitly |
| JPEG, MP4, PDF | refused | no integrity check exists; any answer would be a plausible fake |

Several different joins that all verify are all returned (ranked, `Low` confidence); a unique verified join is `Medium`.
`High` is never used for a reconstruction. Output carries a two-extent provenance map and an `EXPERIMENTAL` warning.

## Baseline
Transparent baseline: the existing contiguous carver (`carve()`), which is what a user gets with the option off.

## Corpus (synthetic, ground truth known; `Reconstruct.EvaluationAgainstContiguousCarvingBaseline`)
24 PNG + 8 stored-entry ZIP files, each split into exactly two fragments at a random cluster boundary with a random 1-60 cluster gap
of unrelated noise, placed at random offsets. Fixed seeds; reproducible.

## Results (this build)
| Method | Exact recovery (byte-identical) | Wrong candidates emitted |
|---|---|---|
| Baseline (contiguous carving) | **0 / 32 (0 %)** | 0 (reports partial files) |
| Bifragment reconstruction | **32 / 32 (100 %)** | **0** |

Search cost: about 5,500 validation attempts per file on average (175,202 for the corpus).

## Failure cases that are tested to produce *no claim*
* a file whose second part was overwritten (truncated)
* a file in three fragments (outside the two-fragment model)
* a ZIP with compressed entries
* unsupported formats (JPEG)
* an attempt budget that is exhausted

## A defect this evaluation caught
The first ZIP version verified only the directory layout. On a two-fragment ZIP it returned a *wrong* join in which noise stood in
for the missing data and the directory still lined up. Adding per-entry CRC-32 verification removed all false candidates (23 -> 0).
A second defect: the search started at the end of the contiguous parse, which is a valid lower bound for PNG (chunk CRCs) but not for
ZIP (the local-header walk trusts recorded sizes); ZIP now searches from the first cluster.

## Limits and honest caveats
* The corpus is synthetic. It shows the method is sound where integrity data exists; it is **not** an estimate of real-world recovery rates.
* Real filesystems fragment into more than two pieces more often than this corpus does; those files are not recovered.
* Confidence is an ordering heuristic, not a calibrated probability, and is documented as such in the UI.
* No machine-learning approach was evaluated; there is nothing to compare against the baseline yet (SRS 10.5).

# AGENTS.md

Working agreement for the AV2 Vulkan encoder project. Read this before any work.

**Rules vs records.** The rules below are binding. The measured numbers below
them are point-in-time observations, not permanent facts: re-measure before
quoting, and treat `reference.lock.json` plus the pinned artifacts as
authoritative for what was captured. This file was created on 2026-12-27,
adapted from the AV1 project's `AGENTS.md` (CuSV1, at
`C:\Users\Dabaski\Documents\Programming Projects\Av1_cuda 12.2\AGENTS.md`),
and rewritten for AV2 / AVM v1.0.0 / Vulkan compute / RTX 30 series and newer.
On 2026-12-27 the owner set the GPU target to **Vulkan**, superseding the
earlier CUDA 13+ target.

**Bootstrap state.** The reference material is captured. The project has a
root CMake/CTest harness, a first Vulkan compute slice in `src/l2_gpurt`
(dynamic loader, device enumeration, build-time SPIR-V shader, synchronous
compute dispatch), a spec-table code generator (`tools/codegen/`) with
generated output in `generated/`, a parity gap locator (`tools/parity_gap/`),
and first AVM-parity primitives (`VulkanCompute::Satd`, `VulkanCompute::Sad`,
`VulkanCompute::Fdct4x4`, `VulkanCompute::HighbdDcPredictor`,
`VulkanCompute::HighbdQuantizeB`, `VulkanCompute::HighbdIwht4x4`,
`VulkanCompute::HighbdIdct4x4Add`, `VulkanCompute::HighbdFdct8x8`,
`VulkanCompute::HighbdIdct8x8Add`, `VulkanCompute::HighbdFwht4x4`),
plus a quantizer-parameter builder in `src/l3_transforms`, a first composed
encoder path in `src/l6_pipeline`, a host entropy writer
in `src/l7_entropy`, and bitstream bit writer / OBU+IVF framing / sequence
header writer in `src/l8_bitstream`. There is no complete AV2 encoder pipeline
yet. `docs/` holds
`docs/index.md` and the record documents listed there. Anything described below
as "planned" is a rule or a target for future work, NOT a claim that the file
or tool exists.

## 1. Project identity and strategy - READ THIS BEFORE ANY WORK

This project is an AV2 encoder, written as software and accelerated with
**Vulkan compute** (SPIR-V shaders). It targets **Vulkan** on **GeForce RTX 30
series and newer** GPUs (RTX 30 = Ampere, compute capability 8.6; later
families are higher). The development machine's GPU is an RTX 3090 with
24,576 MiB, driver 591.86 (measured 2026-12-27 with `nvidia-smi`); its Vulkan
loader is 1.4.321.0 and the device reports Vulkan API version 1.4.325
(measured 2026-12-27 with `vulkaninfo --summary`).

AV2 is the next-generation video codec of the Alliance for Open Media
(AOMedia), building on AV1. The official reference software is the **AOMedia
Video Model (AVM)**. The official specification is the **AV2 Bitstream &
Decoding Process Specification**. The point of this project is to produce a
real SOFTWARE AV2 encoder that uses Vulkan, including on consumer RTX 30-series
and newer hardware, and to optimize it for those GPUs.

The GPU API target was changed by the owner from CUDA to Vulkan on 2026-12-27.
The earlier CUDA 12.9 vs CUDA 13.x investigation at
`docs/cuda_toolchain_compatibility_2026-12-27.md` is kept as historical
evidence; it no longer defines the project's GPU API target.

### 1.1 Pinned inputs (the only sources of truth)

| Input | Version / revision | Local location |
|---|---|---|
| AV2 specification | AV2 Bitstream & Decoding Process Specification **v1.0.0**, "Current release", 28 May 2026, PDF name `20260528_38f28e7_AV2_Spec_v1.0.0.pdf` | `spec/av2_v1.0.0/` |
| Reference software | AOMedia Video Model (AVM), git tag **`v1.0.0`** = commit **`966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`** (commit date 2026-05-26) | `third_party/avm/` |
| Machine-readable pin | schema `av2-cuda-refpin/1`, generated 2026-12-27 | `reference.lock.json` |

Provenance, as fetched on 2026-12-27:

- `https://av2.aomedia.org/` lists v1.0.0 as the current release and names AVM
  `v1.0.0` as the corresponding reference software. The release page provides
  the online specification, the PDF, the Syntax Browser, the Additional Tables
  and the AVM link.
- `https://github.com/AOMediaCodec/avm/tree/v1.0.0` resolves to commit
  `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`
  ("README: Separate CTC section and link to CTC document (#5012)").
  `third_party/avm/CHANGELOG` reads `2026-05-29 v1.0.0` /
  `First released version of AV2`.
- Upstream AVM `main` had already moved on: its HEAD was
  `f99a6bb5619da936c820f12783710ad4df81d2b8` dated 2026-12-23. That newer
  code is NOT this project's reference. See the reference pinning rule in
  section 3.
- The AVM v1.0.0 README links the AV2 Common Test Conditions document
  `https://aomedia.org/docs/CWG-G082_AV2_CTC_v9.pdf`; a copy is stored at
  `spec/ctc/CWG-G082_AV2_CTC_v9.pdf`.

Verify the pin at any time with:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\refpin\Test-ReferenceLock.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File tools\refpin\Test-ReferenceLock.ps1 -SelfTest
```

### 1.2 THE STRATEGY IS CORRECTNESS FIRST, OPTIMIZATIONS LATER

This is deliberate and is the single most important thing to understand before
touching this code:

1. **Phase 1 (NOW): bit-exact parity with the pinned reference.** The target
   is 1:1 parity with AVM `v1.0.0` (the encoder mode, rate-control mode,
   settings and input configuration under test must always be named). Every
   slice is verified against the reference (goldens, byte-exact bitstream
   comparisons, decode gates, mutation checks). Speed is NOT a goal in this
   phase. Correctness-first execution is SLOW - and that slowness is EXPECTED,
   not a defect.
2. **Phase 2 (LATER): optimization for RTX 30 series and newer.** Pipelining,
   batching, command-buffer reuse, descriptor and pipeline-cache management,
   removing per-dispatch waits, faster shaders, memory layout for Ampere and
   later. Real-time/throughput is the goal of this phase. It is gated behind
   correctness, because you cannot optimize something that is not yet correct.

DO NOT MISREAD THE CURRENT SLOWNESS AS A DEAD END. If you catch yourself
thinking "this encoder cannot run in real time yet, so what is the point," that
is the wrong conclusion, and it is NOT a reason to refuse, stall, or redesign
the work. The point of the project is the correct software AV2 encoder itself.
Real-time throughput is a later-phase possibility, not the current gate, and
was never the definition of done. Build the correct encoder first;
optimizations (and any real-time use) come after.

## 2. Prime directive: incremental TDD only (the Three Laws)

You do not write a feature, function, or file in one pass. Follow Robert C.
Martin's Three Laws of TDD as a **nano-cycle** - run on almost a second-by-second
basis, not test-file-by-test-file:

1. You may not write production code until you have written a failing test.
2. You may not write more of a test than is sufficient to fail - and a
   compilation or syntax error counts as a failure.
3. You may not write more production code than is sufficient to pass the one
   currently failing test.

These are training wheels, not superstition - the point is staying in small,
always-verified steps instead of writing a pile of code and hoping it is right.
Treat "one behavior" as far smaller than a feature: often one assertion,
sometimes just enough to fail to compile. If a step can be split into two
smaller ones, split it.

**Never write implementation code before there is a failing test that requires
it.** **Never write more test than is needed to fail (including "fails to
compile").** **Never write more implementation than the minimum needed to pass
the current test.**

### The loop (repeat constantly - a nano-cycle, not a per-feature cycle)

1. **Pick the smallest next slice.** Smaller than you think. One assertion, or
   one line that will not even compile yet. Not "handle the whole function" -
   just the next tiny fact about its behavior.
2. **RED - write just enough test to fail.**
   - Write only the test. Do not touch implementation files in this step.
   - Stop as soon as it fails or fails to compile - do not pre-write further
     assertions "while you are in there."
3. **Run the test suite and confirm it fails.**
   - Actually run it. Do not assume it fails - show the failure or compiler
     output.
   - A compile error is a valid, expected RED state - treat it as step 2's
     natural first failure, then move to step 4 to make it compile and fail
     correctly, or pass, whichever comes first.
   - If it passes immediately with zero new code, the test is wrong or
     redundant - fix the test, do not touch implementation.
4. **GREEN - write the minimum code to pass.**
   - Minimum literally means minimum: hardcode a return value if that is all
     the current test demands. Generalization comes later, driven by a test
     that forces it - not written speculatively now.
   - No extra abstraction, no handling of cases you have not written a test
     for yet.
5. **Run the full test suite and confirm everything passes.**
   - Not just the new test - the whole suite. Regressions count as failure.
   - Do not stack new increments on top of a red suite.
6. **REFACTOR (only on green, and only here do you step back from the Three
   Laws).**
   - Clean up naming, remove duplication, generalize hardcoded values into
     real logic if the accumulated tests now justify it - behavior must not
     change.
   - Rerun the full suite after refactoring. Must stay green before continuing.
7. **Report status, then go back to step 1.**
   - One line: what tiny slice was added, test name, pass/fail state.
   - Do not batch multiple loop iterations into a single summary - report each
     one.

### Slice discipline

- If a task looks big, decompose it into an ordered list of small slices before
  writing any test. Show that list before starting the loop.
- Do not write a test you already know will pass. If it passes on the first run
  without new code, you skipped ahead or the test is too weak.
- Do not write more than one new assertion at a time. Two things to test means
  two trips through the loop.
- Do not generalize ahead of the tests. Hardcoded/special-cased GREEN code is
  correct and expected early on - let a future failing test force the
  generalization; do not anticipate it.
- If you get stuck failing the same test after a couple of honest attempts,
  stop and explain what you are seeing rather than guessing repeatedly.

## 3. Hard rules

### 3.1 Evidence and measurement

- **RED evidence is mandatory in every slice report**: the failing test line
  (or compile error) is shown before GREEN. Refactor-only slices declare
  themselves and show green-before/green-after instead. A test that passes on
  first build must be proven discriminating (mutation check) or it counts as a
  skipped RED.
- **Commit messages carry measured values only** - sample counts, SADs, MSEs,
  bit counts, hashes and timings quoted in a commit message come from an
  actual run, never from memory or estimation. Reports follow the same rule.
- **NEVER make a performance change without a before/after bench measurement**
(the project benchmark harness `tools/bench/av2vk_bench`; same config,
  same machine, both numbers in the commit message). A perf claim without
  paired bench lines is not done.
- **Citation rule: existence and negative-existence claims are grep-verified
  against the tree before being written.** Never cite a symbol as missing (or
  present) without checking. Name the exact path and line you checked.
- **Citation rule: `file:line` citations into `src/` or `tools/` are
  re-verified against the current file before being written.** Those files
  move with every commit, so a line number written three commits ago is a
  guess. An automated citation audit is planned; until it exists, run the grep
  yourself and quote its output. External citations (spec sections, AVM files)
  must name the pinned version and the exact file/section.
- **Every reference-derived constant, table or algorithm must carry its
  source**: a spec section number plus local spec file, or a path under
  `third_party/avm/` with the function or line that defines it.

### 3.2 Reference, goldens, and fidelity

- **REFERENCE PINNING**: the project's 1:1 reference is the VENDORED AVM
  snapshot in `third_party/avm/`, tag `v1.0.0`, commit
  `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d` (2026-05-26; CHANGELOG entry
  2026-05-29). It is pinned and is NOT to be updated, rebased, patched or
  switched to another tag without a court order: updating it would invalidate
  every golden and provenance citation. The north star is "bit-exact 1:1 with
  the pinned AVM v1.0.0 reference", not with current upstream `main`.
- **SPECIFICATION PINNING**: the normative specification text is
  `spec/av2_v1.0.0/index.html` (with the matching PDF and
  `syntax_browser.html`). `spec/av2_v1.0.0/attachments/all_tables.h` and the
  245 per-table headers under `spec/av2_v1.0.0/attachments/` are extracted
  Section 9 tables. If the specification and the pinned AVM code disagree, do
  not silently pick one: record the discrepancy (spec section, AVM file:line,
  observed behavior) in the slice report and treat AVM v1.0.0 as the bit-exact
  behavioral oracle until the owner decides.
- **Reference trees are read-only inputs.** Never edit files under
  `third_party/avm/` or `spec/`. Never build in-source into `third_party/avm/`.
  Build out-of-tree under `build/` (reference build directory:
  `build/avm_ref/`). The pin verifier fails if tracked files under
  `third_party/avm` are modified or unlisted files appear under `spec/`.
  Note: upstream AVM CMake extracts its stored TFLite archives into
  `third_party/avm/third_party/` during configure; those generated, untracked
  build inputs are not edits, are never committed, and do not fail the pin
  verifier. Never modify a tracked file in the reference tree.
- **Goldens come from a committed generator**, cited with generator line +
  pinned reference provenance. Hand-traces are commentary, never expected
  values. Never hand-write or hand-edit a golden, and never regenerate a
  committed expected file to make a failing comparison pass. The first oracle
  is AVM v1.0.0 itself (CPU `avmenc`/`avmdec` built from the pin);
  `tools/golden_gen/` contains the first committed generators
  (`avm_satd_golden.cpp`, `avm_sad_golden.cpp`, `avm_entropy_golden.cpp`,
  `avm_fdct4x4_golden.cpp`, `avm_dc_pred_golden.cpp`,
  `avm_bitwriter_golden.cpp`, `avm_quantize_golden.cpp`,
  `avm_iwht4x4_golden.cpp`, `avm_block_encode_golden.cpp`,
  `avm_intra_modes_golden.cpp`, `avm_quantize_adaptive_golden.cpp`,
  `avm_idct4x4_golden.cpp`, `avm_fdct8x8_golden.cpp`,
  `avm_idct8x8_golden.cpp`, `avm_dc_edge_golden.cpp`,
  `avm_frame_encode_golden.cpp`, `avm_fwht4x4_golden.cpp`,
  `avm_entropy_reader_golden.cpp`, `avm_quant_builder_golden.cpp`,
  `avm_block8x8_golden.cpp`, `avm_fdct16x16_golden.cpp`, `avm_idct16x16_golden.cpp`, `avm_block16x16_golden.cpp`, `avm_fdct32x32_golden.cpp`, `avm_idct32x32_golden.cpp`, `avm_block32x32_golden.cpp`).
- **Deviations and limitations are named in the slice report**, never silent.
  If a port intentionally differs from the reference, say so, with the reason.
- **Range conditions are enumerated, never spot-checked** (audit rule,
  R-series): any mode/size/index range in a port must be checked against the
  reference for EVERY value it admits, not just the ones the current tests
  exercise. A spot-checked subset can hide an acute bug and a latent
  divergence at the same time.
- **A slice's test and its implementation land in the SAME commit**, and the
  suite is GREEN at commit time. There are no red commits and no test-only
  commits. Write the test, run it, capture the failing output, write the
  implementation, re-run the FULL suite, then commit both together.
- **RED evidence does not live in the tree, it lives in the commit message.**
  The test, the failing output that motivated the code, the pass after, and the
  full-suite result are all quoted in the message, because the tree at that
  commit can only show the green state. A slice with no RED evidence in its
  message is incomplete even if its tree is green.

### 3.3 Code generation and verifiers (owner directive, 2026-12-27)

- **Prefer a committed code generator over hand transcription** whenever a
  table, enum, mapping, CDF set, dispatch list, syntax constant or test vector
  can be derived mechanically from the pinned specification or from AVM.
  Generated code is easier to keep correct than hand-copied constants and is
  itself usable as reference material.
- **Every generator ships with its output and a verifier** (and a self-test)
  in the same commit. The generator must record its inputs (spec section, AVM
  file, pinned commit); the verifier must re-check the output against those
  inputs; the self-test must prove the verifier rejects a deliberately
  tampered input, not only that it accepts good input.
- Working examples: the reference-pin pair (`tools/refpin/`, generator +
  verifier with `-SelfTest`) and the reference tooling in section 14
  (`tools/codegen/`, `tools/parity_gap/`), each with a verifier and self-test.
- **Never hand-edit generated output.** Change the generator and regenerate.
- **Generated code is not ported behavior.** Transcribing a data table does
  not move encoder behavior and never counts as conformance progress or as a
  verified port because it compiles (see section 13).

### 3.4 Authoring

- **ASCII-only authoring: never write em-dashes or ANY non-ASCII characters in
  source, docs, commit messages, or reports.** Use "-" or "->" instead.
  Non-ASCII bytes are the mojibake class: PowerShell's default-encoding writes
  (`Set-Content` without `-Encoding utf8`) have corrupted files in the sister
  project three times. Byte-level writes must be explicit UTF-8 without a BOM;
  the edit tools are safe.
- Do not delete files you do not understand, change global system
  configuration, or clean up another agent's worktree.
- **Preserve upstream license and provenance.** AVM is BSD 3-Clause Clear
  (`third_party/avm/LICENSE`) with the Alliance for Open Media Patent License
  1.0 (`third_party/avm/PATENTS`). Reference-derived code keeps the notice and
  records its source mapping.

## 4. Documentation: keep it readable for the average person

Docs come in two classes, and the rule for each is different. Classifying the
file is the FIRST step of every doc edit, before a single word is written.

The project `docs/` tree is at bootstrap: it contains `docs/index.md`, the
historical CUDA toolchain compatibility report
(`docs/cuda_toolchain_compatibility_2026-12-27.md`), the reference-tooling
record (`docs/reference_tooling_2026-12-27.md`), and the AVM SATD golden
record (`docs/avm_satd_golden_2026-12-27.md`), AVM SAD golden record
(`docs/avm_sad_gpu_2026-12-27.md`), entropy writer record
(`docs/avm_entropy_writer_2026-12-27.md`), FDCT4x4 record
(`docs/avm_fdct4x4_gpu_2026-12-27.md`), DC predictor record
(`docs/avm_dc_pred_gpu_2026-12-27.md`), bitstream bit writer record
(`docs/avm_bitwriter_2026-12-27.md`), and quantization record
(`docs/avm_quantize_gpu_2026-12-27.md`). `README.md` and the other docs named
below do not exist yet. When they are created, the tree follows the same
scheme as the sister AV1 project:

- **Readable docs** are written for a person who is not a codec expert:
  `README.md` (the front door), `docs/index.md` (the map), the "At a glance"
  intro of `docs/project_status.md`, and `docs/development.md` (the how-to).
  Plain language, short sentences, every term of art explained the first
  time it appears. A reader who has never heard of AV2, AVM, Vulkan or CUDA must be
  able to finish the README and know what this project is, why it exists,
  where it stands, and how to build it.
- **Record docs** are evidence: `docs/provenance.md`, `docs/todo.md`, the
  dated design/close/reset records, `docs/decode_conformance.md`, the
  conformance matrix, and the "Verified milestones" record below the intro of
  `docs/project_status.md`. They are precise, measured, citation-heavy, and
  NOT required to read like prose. Never rewrite a record into polished prose
  and never strip its measured values - the density IS the function. Records
  are fixed forward (a wrong number is corrected in place, correction named),
  never quietly regenerated.

Hard rules for readable docs:

- **No walls of hashes, sha fragments, or byte counts in the README.** Those
  numbers belong in status and record docs. The README carries a handful of
  dated, verified headline numbers and links to the rest.
- **Every number in a readable doc is measured against the tree before it is
  written, and dated.** Counts, test targets, artifact counts and matrix
  verdicts come from an actual check, never from memory or from the previous
  version of the same doc. A stale number is worse than no number, because it
  reads as current. If you cannot re-measure it, do not write it.
- **Honesty is not negotiable.** A readable doc must say what the project is
  NOT: at bootstrap it has no encoder; correctness comes before speed; coverage
  is a progress measure, not a completion measure. Cleanup must never become
  hype, and "experimental" must never disappear.
- **`docs/index.md` is the map and is updated in the SAME edit as the doc it
  describes.** Every tracked doc gets exactly one one-line description there.
  A new doc without an index line is an orphan; a deleted doc with an index
  line is a broken link.
- **Avoid `file:line` citations in readable docs.** Put provenance in
  `docs/provenance.md` and the record docs, and keep readable docs to file
  names and links.
- **Fix-on-touch:** while editing any doc, a stale number, a broken link, or a
  wrong claim found in that same doc is corrected forward in the same edit,
  and named in the slice report.
- **ASCII-only applies to docs doubly** (see section 3.4).

The procedure for any doc edit, in order:

1. Classify the file: readable doc or record doc.
2. Readable doc: verify every number you state or leave against the tree; keep
   the plain-language register; update `docs/index.md` if the doc set changed;
   fix forward anything stale you find in the same file.
3. Record doc: fix forward only; keep the measured values; never restyle.
4. Before finishing: ASCII-check what you wrote, and re-run any citation audit
   that exists.

`spec/` and `third_party/avm/` are external reference material, not project
docs: never restyle or edit them.

## 5. Parallel-work protocol

- Each agent works ONLY its assigned partition (directories named in the
  assignment). Any file outside it requires a court order first.
- The reference pin (`reference.lock.json`, `tools/refpin/`), the future
  golden gate (`tools/golden_gen`) and its expected file are SHARED
  infrastructure: generator additions are serialized through the user; never
  edit expected outputs concurrently.
- Every commit: full test suite green and reference pin verifier PASS.
- Commit cadence: one slice = one commit, RED evidence, measured values,
  citation rule.
- Branch strategy: agents commit to the main branch sequentially through the
  user (small slices make rebasing trivial); no force-push.

## 6. Build, test, and gates

Determine the project's test command before starting work. This project is
the CMake + CTest case (step 5 of the generic detection order: `package.json`,
`Cargo.toml`, `pyproject.toml`/`setup.py`/`pytest.ini`, `go.mod`,
`CMakeLists.txt`/`Makefile`, `*.csproj`/`*.sln`, or a documented custom
script). If a new component has no test runner yet, its first task is to add
the minimal harness via the nano-cycle; the first test is "the runner can run a
trivial passing test".

### 6.1 This project's commands (current state)

Measured working on 2026-12-27 with CMake 4.3.2 and Visual Studio 2022
(17.14.33), Vulkan SDK 1.4.370.0:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Run the full suite before every commit. Run a single test by name only while
iterating on one RED/GREEN step (`ctest --test-dir build -C Release -R
vk_compute --output-on-failure`), then always re-run the full suite.

### 6.2 The reference-software build (upstream AVM v1.0.0; VERIFIED 2026-12-27)

The CPU reference oracle is `third_party/avm/` (tag `v1.0.0`, commit `966a7d7c...`), built with MSVC 2022 and CMake 4.3.2. Upstream `avmenc`/`avmdec` require `ENABLE_EXAMPLES=ON` (`CMakeLists.txt:415-480`). Build procedure, smoke run and historical failures are in `docs/avm_reference_build_2026-12-27.md`. Summary: configure/build exit 0; `avmenc.exe` 32,480,768 B, `avmdec.exe` 32,408,576 B, `avm.lib` 37,915,768 B.

### 6.3 The golden gate (planned; does not exist yet)

There is no golden gate yet. When one exists it will be separate from CTest,
byte-exact, and built from a committed generator, exactly as in the sister
project: the generator output is compared byte-for-byte with a committed
expected file, and the write encoding is part of the gate (Windows PowerShell
5.1 `>` writes UTF-16LE with a BOM; use explicit UTF-8 without BOM). Never
"fix" a mismatch by regenerating the expected file. Until then the oracle is
the pinned AVM v1.0.0 CPU output, and every comparison must name the exact
configuration and input.

### 6.4 Instruments

Only the project test suite and (once it exists) the byte-exact golden gate
gate a commit. Everything else is an instrument.

| Instrument | Answers | Status |
|---|---|---|
| `tools/refpin/Test-ReferenceLock.ps1` | Do the working-directory spec files and AVM checkout match `reference.lock.json`? | EXISTS, PASS on 2026-12-27; reference audit, not a build input |
| `tools/refpin/Test-ReferenceLock.ps1 -SelfTest` | Does the pin verifier reject a tampered lock? | EXISTS, PASS on 2026-12-27 |
| `tools/refpin/New-ReferenceLock.ps1` | Regenerates the pin (generator). | EXISTS; run only on a legitimate pin change |
| `tools/codegen/av2_spec_tables.py verify` | Are all 245 spec Section 9 tables generated completely and exactly from the pinned files? | EXISTS; PASS on 2026-12-27 (245 tables, 234 numeric, 11 symbolic, 288,400 leaves) |
| `tools/codegen/av2_spec_tables.py selftest` | Does the codegen verifier reject a tampered value and a missing table? | EXISTS; PASS on 2026-12-27 (both rejected) |
| `tools/codegen/av2_spec_tables.py benchmark` | How fast is generation/verification? | EXISTS; 2026-12-27: generate median 664.86 ms, verify median 698.27 ms (5 iterations) |
| `tools/parity_gap/parity_gap.py selftest` | Does the parity gap extractor/matcher work on synthetic fixtures? | EXISTS; PASS on 2026-12-27 |
| `tools/parity_gap/parity_gap.py scan` | Which pinned AVM encoder/common functions have no name-matched counterpart in `src/`? | EXISTS; 2026-12-27 baseline: 3,377 definitions / 3,363 unique names, 0 matched, 3,363 unmatched unique names |
| `tools/parity_gap/parity_gap.py benchmark` | How fast is a full reference scan? | EXISTS; 2026-12-28 median 6,039.49 ms (3 iterations) |
| CTest suite | Does the project suite pass? | EXISTS; 88 tests on 2026-12-28, 88/88 passed (19.58 s) |
| `tools/golden_gen/avm_*_golden.cpp` (SATD, SAD, entropy, FDCT4x4, FDCT8x8, FDCT16x16, FDCT32x32, FWHT4x4, DC pred, DC edge, bitwriter, quantize, adaptive quantize, IWHT4x4, IDCT4x4, IDCT8x8, IDCT16x16, IDCT32x32, block encode, block8x8, block16x16, block32x32, frame encode, intra modes) | Do goldens come from AVM and stay untampered? | EXIST; `--verify` and `--selftest` PASS 2026-12-27 (SATD 12,010 B/6; SAD 3,554 B/35; entropy 2,024 B/4; entropy reader 4,352 B/5; FDCT4x4 3,157 B/6; FDCT8x8 6,287 B/6; FDCT16x16 18,310 B/6; FDCT32x32 63,782 B/6; FWHT4x4 3,189 B/6; DC pred 294,144 B/75; DC edge 8,854 B/125; bitwriter 3,509 B/6+29; quantize 44,176 B/5; adaptive quantize 166,158 B/7; quant builder 5,064 B/8; IWHT4x4 8,299 B/12; IDCT4x4 4,495 B/6; IDCT8x8 9,137 B/6; IDCT16x16 26,625 B/6; IDCT32x32 93,971 B/6; block encode 14,105 B/10; block8x8 19,004 B/6; block16x16 58,740 B/6; block32x32 208,597 B/6; frame encode 9,524 B/2; intra modes 388,821 B/100); full bitstream golden gate still planned |
| `tools/bench/av2vk_bench` | Kernel/pipeline latencies, before/after | EXISTS (non-CTest); 15/15 benchmarks PASS 2026-12-27 after AVM-golden verification; baseline in `docs/benchmark_harness_2026-12-27.md` |
| `tools/cite_check.ps1` | Are `file:line` doc citations still true? | Planned; does not exist |

Treat "looks like it worked" as the review question, not "looks like it
failed." A visible failure is the safe case; the dangerous failures are the
ones whose output agrees with what you hoped. Measure the subject, not the exit
code. Prefer a check whose coverage you can demonstrate - one that prints its
input identity (file hashes, reference pin) and carries a self-test - to one
whose silence reads as health.

## 7. Current measured state (2026-12-27, point-in-time)

These are bootstrap measurements taken on 2026-12-27, not permanent facts and
not a substitute for re-running the check. Counts are in the units named.

### 7.1 Project

- **Project encoder source**: `src/l2_gpurt` (Vulkan loader, compute device
  enumeration, build-time SPIR-V shaders: fill, SATD, SAD, FDCT 4x4/8x8/16x16/32x32,
  DC/intra prediction, quantization, IWHT/IDCT 4x4/8x8/16x16),
  `src/l6_pipeline` (composed 4x4/8x8/16x16 intra paths, 16x16 frame loop),
  `src/l7_entropy` (host entropy writer/reader) and `src/l8_bitstream` (host bit
  writer, OBU/IVF framing, sequence header). The full AV2 encoder pipeline does
  not exist yet; the layer map is still mostly a plan.
- **GPU code**: Vulkan compute in place (`av2vk_gpurt` static library, shaders in
  `shaders/`). No CUDA code. Target is Vulkan compute (see section 7.3).
- **Tests**: 88 CTest tests on 2026-12-28; 88/88 passed (19.58 s). Names are
  in README.md and `docs/reference_tooling_2026-12-27.md`.
- **First AV2 primitives on Vulkan**: `VulkanCompute::Satd` matches pinned AVM
  v1.0.0 `avm_satd_c` (`avm_dsp/avg.c:210`) bit-exactly on 6 golden cases in
  `generated/avm_satd_golden.h` (lengths 16/64/256/1024; expected 64, 990311,
  4293562, 16361516, 2088960, 0). Generator:
  `tools/golden_gen/avm_satd_golden.cpp`. `VulkanCompute::Sad` matches all 35
  pinned AVM `avm_highbd_sad<W>x<H>_c` sizes from `avm_dsp/sad.c` bit-exactly
  on `generated/avm_sad_golden.h` (including 256x256 expected 89792203, 4x4
  expected 19809); generator: `tools/golden_gen/avm_sad_golden.cpp`.
- **First AV2 transform on Vulkan**: `VulkanCompute::Fdct4x4` matches pinned
  AVM v1.0.0 `avm_fdct4x4_c` (`avm_dsp/fwd_txfm.c`) bit-exactly on 6 golden
  cases in `generated/avm_fdct4x4_golden.h` (strides 5-8, 8/10/12-bit
  residuals). Generator: `tools/golden_gen/avm_fdct4x4_golden.cpp`.
- **Forward 8x8 DCT on Vulkan**: `VulkanCompute::HighbdFdct8x8` matches pinned
  AVM `avm_highbd_fdct8x8_c` (`avm_dsp/fwd_txfm.c:141`) bit-exactly on 6 golden
  cases in `generated/avm_fdct8x8_golden.h`; generator:
  `tools/golden_gen/avm_fdct8x8_golden.cpp`.
- **Forward 16x16 DCT on Vulkan**: `VulkanCompute::HighbdFdct16x16` matches
  pinned AVM `fwd_txfm_c` (`av2/encoder/hybrid_fwd_txfm.c:948`) for TX_16X16
  DCT_DCT bit-exactly on 6 golden cases in `generated/avm_fdct16x16_golden.h`;
  generator: `tools/golden_gen/avm_fdct16x16_golden.cpp`.
- **Forward 32x32 DCT on Vulkan**: `VulkanCompute::HighbdFdct32x32` matches
  pinned AVM `fwd_txfm_c` (`av2/encoder/hybrid_fwd_txfm.c:948`) for TX_32X32
  DCT_DCT bit-exactly on 6 golden cases in `generated/avm_fdct32x32_golden.h`;
  generator: `tools/golden_gen/avm_fdct32x32_golden.cpp`.
- **General inverse transforms on Vulkan**: `HighbdIdct4x4Add`, `HighbdIdct8x8Add`,
  `HighbdIdct16x16Add`, `HighbdIdct32x32Add` match `inv_txfm_c` for
  TX_4X4/8X8/16X16/32X32 DCT_DCT bit-exactly on 6 golden cases each; 32x32 uses
  `generated/avm_idct32x32_golden.h` and generator
  `tools/golden_gen/avm_idct32x32_golden.cpp`.
- **Forward Walsh-Hadamard (FWHT4x4) on Vulkan**: `VulkanCompute::HighbdFwht4x4`
  matches pinned AVM `av2_highbd_fwht4x4_c` (`av2/encoder/hybrid_fwd_txfm.c:847`)
  bit-exactly on 6 golden cases in `generated/avm_fwht4x4_golden.h`; generator:
  `tools/golden_gen/avm_fwht4x4_golden.cpp`. `l6_pipeline` uses it when
  `lossless == true`.
- **First AV2 intra predictor on Vulkan**: `VulkanCompute::HighbdDcPredictor`
  matches pinned AVM `avm_highbd_dc_predictor_<W>x<H>_c` (`avm_dsp/intrapred.c`)
  bit-exactly on all 25 sizes x bit depths 8/10/12 (75 golden cases in
  `generated/avm_dc_pred_golden.h`); generator:
  `tools/golden_gen/avm_dc_pred_golden.cpp`.
- **Availability DC boundary modes on Vulkan**: `VulkanCompute::HighbdIntraPredictor`
  modes `kDc128=4`, `kDcLeft=5`, `kDcTop=6` match
  `avm_highbd_dc_128/dc_left/dc_top_predictor_<W>x<H>_c`
  (`avm_dsp/intrapred.c:382-428`) on 125 golden cases in
  `generated/avm_dc_edge_golden.h` (dc_128 bd 8/10/12 plus dc_left/dc_top);
  generator: `tools/golden_gen/avm_dc_edge_golden.cpp`.
- **Additional AV2 intra predictors on Vulkan**: `VulkanCompute::HighbdIntraPredictor`
  matches pinned AVM `avm_highbd_paeth_predictor_<W>x<H>_c`,
  `avm_highbd_smooth_predictor_<W>x<H>_c`, `avm_highbd_smooth_v_predictor_<W>x<H>_c`
  and `avm_highbd_smooth_h_predictor_<W>x<H>_c` (`avm_dsp/intrapred.c:262-380`)
  bit-exactly on all 25 sizes (100 golden cases in
  `generated/avm_intra_modes_golden.h`); generator:
  `tools/golden_gen/avm_intra_modes_golden.cpp`.
- **First AV2 quantization on Vulkan**: `VulkanCompute::HighbdQuantizeB`
  matches pinned AVM `avm_highbd_quantize_b_c` (`avm_dsp/quantize.c:204`) for
  qcoeff, dqcoeff and eob on 5 golden cases in
  `generated/avm_quantize_golden.h` (n=16/64/256/1024; log_scale 0/1/2);
  generator: `tools/golden_gen/avm_quantize_golden.cpp`. The adaptive variants
  (`avm_highbd_quantize_b_adaptive_c`, `_32x32_adaptive_c`, `_64x64_adaptive_c`,
  including the EOB-adjustment branch and rounded odd zbins) match on 7 further
  golden cases in `generated/avm_quantize_adaptive_golden.h`; generator:
  `tools/golden_gen/avm_quantize_adaptive_golden.cpp`.
- **First AV2 inverse transform on Vulkan**: `VulkanCompute::HighbdIwht4x4`
  matches pinned AVM `av2_highbd_iwht4x4_16_add_c` / `_1_add_c`
  (`av2/common/av2_inv_txfm2d.c`) bit-exactly on 12 golden cases in
  `generated/avm_iwht4x4_golden.h` (eob 0/1/2/16 x bit depth 8/10/12; strides
  5-7); generator: `tools/golden_gen/avm_iwht4x4_golden.cpp`.
- **Bitstream bit writer (host)**: `src/l8_bitstream` ports AVM
  `avm_write_bit_buffer` (`avm_wb_*`), OBU header, ULEB128 and trailing-bit
  helpers; 6 byte cases (99/25/2/1/8/14 bytes) and 29 count cases are bit-exact.
  Generator: `tools/golden_gen/avm_bitwriter_golden.cpp`.
- **Entropy writer (host)**: `src/l7_entropy` ports AVM `od_ec` range coder,
  `update_cdf` and `avm_writer` helpers; 4 golden cases are byte- and
  bit-exact (26/26, 26/26, 32/32, 16/16 bytes; 207, 201, 253, 124 bits).
  Generator: `tools/golden_gen/avm_entropy_golden.cpp`.
- **Entropy reader (host)**: `src/l7_entropy` ports AVM `od_ec_dec` and
  `avm_reader`; 5 AVM-encoded/AVM-decoded golden cases match for decoded
  values, `Tell()`, `TellFrac()` and overflow. Generator:
  `tools/golden_gen/avm_entropy_reader_golden.cpp`.
- **First composed encoder path (`l6_pipeline`)**: `EncodeIntraBlock4x4` runs
  `HighbdDcPredictor` -> residual -> `Fdct4x4` -> `HighbdQuantizeB` ->
  (`HighbdIwht4x4` if lossless, else `HighbdIdct4x4Add`), with non-adaptive or
  adaptive quantization. All 10 AVM-composed golden cases match for
  prediction, coeff, qcoeff, dqcoeff, eob and recon (lossless/non-lossless,
  adaptive/non-adaptive, eob 16/1/0); generator:
  `tools/golden_gen/avm_block_encode_golden.cpp`.
- **8x8 composed block path (`l6_pipeline`)**: `EncodeIntraBlock8x8` runs
  `HighbdIntraPredictor` (8x8, `kDc` default) -> residual -> `HighbdFdct8x8` ->
  `HighbdQuantizeB` (n=64, adaptive flag) -> `HighbdIdct8x8Add`; all 6
  AVM-composed golden cases match (bd 8/10/12, log_scale 0/1, adaptive, zero residual).
  Generator: `tools/golden_gen/avm_block8x8_golden.cpp`.
- **16x16 composed block path (`l6_pipeline`)**: `EncodeIntraBlock16x16` runs
  `HighbdIntraPredictor` (16x16) -> residual -> `HighbdFdct16x16` ->
  `HighbdQuantizeB` (n=256, adaptive flag) -> `HighbdIdct16x16Add`; all 6
  AVM-composed golden cases match (bd 8/10/12, log_scale 0/1, adaptive, zero residual).
  Generator: `tools/golden_gen/avm_block16x16_golden.cpp`.
- **32x32 composed block path (`l6_pipeline`)**: `EncodeIntraBlock32x32` runs
  `HighbdIntraPredictor` (32x32) -> residual -> `HighbdFdct32x32` ->
  `HighbdQuantizeB` (n=1024, adaptive flag) -> `HighbdIdct32x32Add`; all 6
  AVM-composed golden cases match (bd 8/10/12, log_scale 0/1, adaptive, zero residual).
  Generator: `tools/golden_gen/avm_block32x32_golden.cpp`.
- **First frame-level intra encode core (`l6_pipeline`)**: `EncodeIntraFrameDc4x4`
  walks 4x4 blocks in raster order using availability DC modes (`kDc128`/
  `kDcLeft`/`kDcTop`/`kDc`), FDCT4x4, quantization and IWHT4x4/IDCT4x4
  reconstruction with pixel feedback. Both 16x16 AVM-composed golden frames
  match for recon plane, qcoeff and eob (lossless bd8 non-adaptive and
  IDCT+adaptive bd10).
- **AV2 sequence header writer (`l8_bitstream`)**: `WriteSequenceHeader` and
  `AppendSequenceHeaderObu` reproduce AVM's sequence-header payload and full
  OBU bytes for the single-picture artifact (11/11 payload, 13/13 OBU) and the
  `--full-still-picture-hdr` artifact (19/19 payload, 21/21 OBU). Defaults
  match the AVM smoke encode; tile info, segment info, layer dependency info
  and sequence extensions return explicit errors.
- **Quantizer parameter derivation (`l3_transforms`)**: `BuildQuantizerParams`,
  `DcQuantQtx`, `AcQuantQtx` reproduce AVM `av2_build_quantizer` Y/U/V DC/AC
  outputs (`quant`, `quant_shift`, `zbin`, `round`, `dequant`) on 8 golden
  cases (8/10/12-bit, edge/max qindex, non-zero deltas).

### 7.2 AV2 specification snapshot

- 250 files, 14,922,187 bytes under `spec/` (index.html, dated PDF, syntax_browser.html, `all_tables.h` + 245 table headers, CTC v9 PDF); all SHA-256 in `reference.lock.json`.

### 7.3 Environment (this machine)

- Windows, RTX 3090 (24 GiB), driver 591.86, Vulkan 1.4.321/GPU0 1.4.325, SDK 1.4.370.0; CMake 4.3.2, Python 3.12.10, VS 2022; no CUDA 13. AVM built 2026-12-27.

### 7.4 Gates

- Test suite: EXISTS, CMake + CTest, 88/88 passed on 2026-12-28 (19.58 s).
- Golden gate: does not exist yet.
- Benchmark baseline: EXISTS, `tools/bench/av2vk_bench`, 15/15 PASS on
  2026-12-27; Phase-1 per-call medians include Vulkan setup/wait (e.g.
  `vk_fill_1024` 0.6863 ms, `vk_fdct4x4` 1.1903 ms, `vk_idct8x8_add`
  1.1279 ms, `pipeline_encode_block_4x4` 5.4373 ms,
  `pipeline_encode_frame_16x16` 87.0292 ms); full record in
  `docs/benchmark_harness_2026-12-27.md`. No bitstream-level encoder
  benchmark exists yet.

## 8. General dev environment guidance

- **Before writing any code**, read the project's existing structure,
  conventions, and neighboring files. Mimic the style already present - naming,
  formatting, imports, error handling, logging. In `third_party/avm/` the style
  is Google C/C++ style enforced with `clang-format` and `cmake-format`
  (upstream README).
- **Never assume a library is available**, even if it is well known. Check the
  project's manifest (`CMakeLists.txt` when it exists) for dependencies actually
  declared. The reference's dependencies are not automatically this project's
  dependencies.
- **Language/framework conventions take precedence over personal preference.**
  Follow the surrounding code and any configured linter or formatter.
- **Run lint and typecheck** after reaching GREEN, alongside the test suite, if
  the project has them configured. If the repo documents no such commands,
  check CI configuration for the exact commands. If still unknown, ask the user
  and record the answer.
- **Environment-specific skips:** tests that require hardware, a specific OS
  feature, an external service, or a large binary skip gracefully rather than
  fail. Detect availability at runtime and return early with a clear message
  starting with `SKIP:` so it is visible in CI output but does not fail the
  build.
- **Platform notes:** this machine runs Windows. Prefer cross-platform commands
  where possible. When a Windows-specific tool is needed, quote paths
  containing spaces and prefer full cmdlet names in PowerShell. Build with the
  Visual Studio generator (`-G "Visual Studio 17 2022" -A x64`) and select
  `--config Release`; output belongs under `build/`.
- Do not modify global system state or delete files outside the task's
  partition. Local build output belongs under `build/`. Do not install or
  change global toolchains (including CUDA or the Vulkan SDK) as a side effect
  of a slice.

## 9. Vulkan/GPU-specific addendum (AV2, Vulkan compute, RTX 30 series and newer)

The Three Laws still apply, but "GREEN" needs sharper definitions for GPU code
than for ordinary application code. Correctness and performance are separate
axes here, and a naive shader can be functionally correct while being close to
useless. Do not conflate them.

- **API target: Vulkan compute with SPIR-V shaders, per the owner's decision
  on 2026-12-27.** CUDA is NOT the project target. Do not silently build a
  CUDA backend and call it compliant, and do not depend on a CUDA toolkit or
  CUDA runtime. Host code may use C++ and the Vulkan C API; device code is
  SPIR-V compute shaders compiled at build time (GLSL or HLSL to SPIR-V with
  `glslc`, `glslangValidator` or `dxc`, or committed SPIR-V generated by a
  committed generator). No shader source may be compiled at runtime unless a
  later slice explicitly designs and tests that.
- **Hardware floor: GeForce RTX 30 series (Ampere, compute capability 8.6)
  and newer.** Later families are supported targets too (RTX 40 = Ada, RTX 50
  = Blackwell). The RTX 3090 here is the baseline development device. The
  exact Vulkan API version floor, enabled extensions and feature bits are
  pinned when the first Vulkan slice lands; do not guess them.
  Device details are measured in section 7.3.
- **Build-time Vulkan tooling is required; the runtime is driver-only.** End users need only the display driver. Developers need Vulkan headers and a SPIR-V shader compiler (SDK at `C:\VulkanSDK\1.4.370.0`); if absent, fail clearly rather than substitute CUDA.
- **Correctness-green is not performance-acceptable.** A passing shader test
  only claims "produces correct output," never "is fast enough to ship." Do not
  mark a slice done on the strength of a passing correctness test if the task
  was a performance-motivated port. Track perf status separately.
- **Parity is judged against the pinned AVM v1.0.0 CPU output.** Many AVM
  operations are fixed-point/integer; those must be bit-exact. Floating-point
  comparisons need an explicit tolerance, decided up front: before writing the
  first RED test that compares GPU floating-point output to a CPU reference,
  decide and document the tolerance (ULP-based or epsilon, whichever fits the
  operation) in the test file itself as a comment. Do not pick a tolerance ad
  hoc per test - inconsistent tolerances make it impossible to tell a real
  regression from noise. If a comparison fails and you are not sure whether it
  is a bug or expected rounding divergence, stop and explain; do not guess and
  loosen the tolerance.
- **GPU availability is an environment skip, not a failure.** Tests requiring
  a Vulkan loader, a Vulkan-capable physical device, RTX 30-series-or-newer
  hardware, or more VRAM than available must use the `SKIP:`-prefixed
  early-return pattern. Do not "fix" a missing-GPU skip by weakening or
  removing the assertion - the skip exists so the suite stays honest on
  machines without the hardware, not so the test becomes meaningless
  everywhere. RTX 30-series VRAM varies by SKU (8 GB class up to 24 GB on the
  RTX 3090); tests must state and check their requirement.
- **A shader can pass and still be badly formed.** Occupancy problems,
  register pressure, uncoalesced memory access, and workgroup divergence are
  invisible to a functional correctness test. When a shader reaches GREEN,
  note in the step report whether the Vulkan validation layers
  (`VK_LAYER_KHRONOS_validation` with `VK_EXT_debug_utils`) were run and
  whether any shader compiler diagnostics or profiling check (for example
  NVIDIA Nsight Graphics/Systems when installed) were reviewed. Vulkan does
  not expose CUDA-style `ptxas -v` register/spill counts; record only what was
  actually measured and never invent register numbers. This is a checklist item
  during REFACTOR, not a reason to add unrequested generalization.
- **Synchronization must be correct in Phase 1 and fast in Phase 2.**
  Correctness-first code may submit and wait synchronously for each dispatch,
  but buffer memory barriers, execution dependencies, pipeline barriers and
  queue submission must still be correct. Batching dispatches into reusable
  command buffers, removing per-dispatch waits, and reducing descriptor and
  barrier overhead are Phase 2 optimizations. Records must say when timings
  include wait overhead.
- **Perf regressions get their own check, run less often than the unit suite.**
  Do not fold throughput assertions into the nano-cycle's RED/GREEN loop - they
  are too slow and too noisy to gate every tiny slice. Maintain a separate
  benchmark pass run at slice-group boundaries, not per assertion. If no
  harness exists when the first performance-sensitive shader lands, say so
  explicitly rather than silently skipping perf verification.
- Hardware measurements include GPU name, Vulkan loader/API version, driver
  version, and clocks at run time. SM clocks on this RTX 3090 are not locked by
  default; record what `nvidia-smi` prints with every benchmark number.

## 10. Benchmarks

- `tools/bench/av2vk_bench` is the project benchmark harness (non-CTest):
  prints GPU/Vulkan/nvidia-smi identity, verifies every timed path against its
  AVM golden, runs warmup + trials, and reports min/median/mean/max per-call
  ms. Options: `--iterations N`, `--warmup W`, `--filter substring`, `--list`.
  First run (2026-12-27): 15/15 PASS; e.g. `vk_fill_1024` 0.6863 ms,
  `vk_fdct4x4` 1.1903 ms, `pipeline_encode_block_4x4` 5.4373 ms,
  `pipeline_encode_frame_16x16` 87.0292 ms median (Phase-1 per-call latencies
  include Vulkan setup + synchronous wait). Full output and methodology:
  `docs/benchmark_harness_2026-12-27.md`.
- **Rule: perf-relevant slices must quote before/after bench lines** (same
  config, same machine, clocks as recorded at run time). A perf slice without
  bench lines is not done.
- The reference baseline is the pinned AVM v1.0.0 CPU encoder
  (`avmenc`, built from `third_party/avm/`) with a named configuration. AV2
  CTC sequences and conditions are described in
  `spec/ctc/CWG-G082_AV2_CTC_v9.pdf`; the AVM v1.0.0 README points to the CTC
  test set at `https://media.xiph.org/video/aomctc/test_set/`. No test
  sequence has been downloaded into this workspace yet.
- No baseline numbers are recorded yet. Every future number must come from an
  actual run on the machine named, and must not be copied from the sister AV1
  project (different codec, different reference, different GPU code).
- Parked perf ideas for RTX 30+ on Vulkan (do not build unprompted):
  eliminating per-dispatch waits, command-buffer reuse and batching,
  descriptor caching, specialization constants, pipeline caches, memory
  pooling, occupancy/workgroup tuning for Ampere, later Ada/Blackwell tuning,
  clock locking via NVML. None is implemented.

## 11. Reference map and where the code lives

### 11.1 Project source (l2_gpurt bootstrap exists; other layers planned)

`src/l2_gpurt` exists with the Vulkan loader/device/compute bootstrap and the
first AV2 primitives (`VulkanCompute::Satd`, `Sad`, `Fdct4x4`, `HighbdFdct8x8`, `HighbdFdct16x16`, `HighbdFdct32x32`,
`HighbdDcPredictor`, `HighbdIntraPredictor`, `HighbdQuantizeB`, `HighbdIwht4x4`, `HighbdIdct16x16Add`, `HighbdIdct32x32Add`);
`src/l6_pipeline`
holds the first composed 4x4 encoder path (`EncodeIntraBlock4x4`);
`src/l7_entropy` exists with the host entropy writer and `src/l8_bitstream`
with the bit writer. The remaining layers are still the
PROPOSED starting plan carried over from the AV1 project and mapped to AVM
concepts, not a description of existing code. When `docs/layers.md` is created
(planned) it becomes the authoritative layer reference.

`generated/` holds generated AV2 Section 9 reference tables
(`generated/av2_spec_tables.h`, `generated/av2_spec_tables_manifest.json`) from
`tools/codegen/av2_spec_tables.py`. They are reference data only, not encoder
source and not counted as ported behavior.

| Layer (planned) | Responsibility | AVM reference area |
|---|---|---|
| `l0_core` | Minimal shared types matching AVM definitions (`av2/common/common.h`, `enums.h`, `blockd.h`). | `av2/common/` |
| `l1_pixels` | Strided pixel plane with padding. | `av2/common/`, `avm_mem/` |
| `l2_gpurt` | Vulkan compute runtime: instance/physical device/device, queues, buffers, command buffers, descriptor sets, SPIR-V compute pipelines; synchronous submits, no batching yet. | new (no AVM counterpart) |
| `l3_transforms` | AVM transforms, inverse transforms, hybrid transforms, quantization. | `av2/encoder/av2_fwd_txfm2d.c`, `hybrid_fwd_txfm.c`, `av2_quantize.c`; `av2/common/av2_txfm.c`, `av2_inv_txfm2d.c`, `quant_common.c` |
| `l4_intra` | Intra prediction: DIP, CFL, smooth/filter modes, edge handling, intra mode search helpers. | `av2/common/intra_dip.cc`, `intra_matrix.c`, `cfl.c`, `reconintra.c`; `av2/encoder/intra_mode_search.c` |
| `l5_motion` | Motion estimation primitives, MV precision, hash motion, global motion, interpolation search. | `hash_motion.c`, `mv_prec.c`, `global_motion*.c`, `interp_search.c`, `motion_search_facade.c`, `av2/common/mvref_common.c` |
| `l6_pipeline` | Block/frame composition, partition search/strategy, mode decision, encode loop. | `encodeframe.c`, `partition_search.c`, `partition_strategy.c`, `rdopt.c`, `encode_strategy.c` |
| `l7_entropy` | Entropy coding, CDFs and symbol surface. | `av2/common/entropy.c`, `entropymode.c`, `entropymv.c`, `odintrin.*`; `av2/encoder/tokenize.c`, `context_tree.c` |
| `l8_bitstream` | Bitstream/OBU writing, headers, committed `.obu` artifacts. | `av2/encoder/bitstream*.c`, `bitstream_ops.c`, `bitstream_buf.c` |
| `l9_analysis` | First pass, lookahead, TPL, content analysis, temporal filtering, noise/banding estimation. | `firstpass.c`, `lookahead.c`, `tpl_model.c`, `temporal_filter.c`, `banding_detection.c`, `av2_noise_estimate.c` |
| `l10_filters` | Loop filters and restoration: deblock, CDEF, CCSO, restoration, GDF, film-grain/noise. | `av2/common/av2_loopfilter.c`, `cdef*.c`, `ccso.c`, `restoration.c`, `gdf*.c`; `av2/encoder/pick*.c` |
| `l11_resize` | Resize and scaling kernels. | `av2/common/resize.c`, `scale.c`; `av2/encoder/scale.c`; `avm_scale/` |
| `l12_convolve` | Convolution and warped-motion interpolation kernels. | `av2/common/convolve.c`, `warped_motion.c`; `avm_dsp/` |
| `l13_palette` | Palette, k-means, segmentation. | `av2/encoder/palette.c`, `k_means_template.h`, `segmentation.c`; `av2/common/seg_common.c` |
| `l14_utility` | Block geometry and utility helpers. | `av2/common/`, `avm_util/`, `avm_ports/` |
| `l15_rc` | Rate control, AQ, lookahead stats. | `av2/encoder/ratectrl.c`, `rc_utils.h`, `aq_complexity.c`, `aq_variance.c`, `aq_cyclicrefresh.c` |
| `l16_rdo` | Rate estimation, RD optimization, trellis, transform search, costs. | `rd.c`, `rdopt.c`, `trellis_quant.c`, `tx_search.c`, `cost.c`, `model_rd.h` |
| `l17_inter` | Inter prediction: motion compensation, compound types, wedge, global motion. | `reconinter_enc.c`, `compound_type.c`, `wedge_utils.c`, `av2/common/reconinter.c` |
| `l18_picmgmt` | Picture management, frame buffers, threading, GOP/sub-GOP. | `frame_buffers.c`, `thread_common.c`, `tile_common.c`; `av2/encoder/gop_structure.c`, `subgop.c`, `encoder_alloc.h` |
| `l19_encoder` | Top-level encoder drivers, strategies, passed state, emission. | `encoder.c`, `encode_strategy.c`, `pass2_strategy.c`, `encoder_utils.c`, `ratectrl.c` |
| `l20_api` + `tools/cli` | C ABI and command-line encoder. | `av2/av2_cx_iface.c`, `av2/av2_dx_iface.c`, `av2/arg_defs.c`; `apps/avmenc.c`, `apps/avmdec.c` |

## 12. The evidence contract: the working directory, not git

**A measurement is durable if the WORKING DIRECTORY holds its subject, and
only then.** Git tracks what it tracks; the working directory is what makes a
claim re-checkable by the next session, and the two are not the same surface.
State the sense every time.

**"Vendored" has two senses and they are not interchangeable.**

| Tree | In the working directory | Tracked by project git |
|---|---|---|
| `third_party/avm/` | PRESENT, AVM v1.0.0 checkout with its own `.git` | NO - listed in `.gitignore` |
| `spec/av2_v1.0.0/`, `spec/ctc/` | PRESENT, downloaded artifacts | Tracked (or re-verifiable via `reference.lock.json`) |

`third_party/avm/` is not vendored in the git sense: it survives a reboot, but
not a fresh clone. Its pin is re-establishable by cloning the tag and running
`tools/refpin/Test-ReferenceLock.ps1`. Use the pinned AVM tree as the
resolution target for every reference citation.

The contract, in the cases that actually arise:

0. **A BRIEF IS NOT A SOURCE.** A figure handed to you in a session is not
   citable until it is re-derived, and a brief that pairs two numbers invites a
   comparison between two different SUBJECTS. If a figure cannot be
   re-derived, that is a finding about the brief, not a defect in the number -
   so measure the subject, and report which subject you measured.
1. **A measurement living only in `%TEMP%` is a RECOLLECTION, not a citation.**
   It is not citable or verifiable, and does not become citable by being
   described accurately in a commit message. Move the subject into the working
   directory, or record the result as a claim in a doc with the command that
   produced it.
2. **A measurement derived from `third_party/avm/` IS citable while the
   working directory stands** - and its subject is the reference source (or a
   build of the pinned source at a named configuration), never an edited copy.
   An instrumented copy is a different thing and a wrong arbiter.
3. **A measurement that touches neither** - a golden diff, a decode check on
   an artifact, a CTest run - is citable because the committed generator, the
   committed artifacts, and the test suite carry it. That is the durable core.

The pinned AVM tree is the arbiter of behavior. There is no instrumented
reference decoder yet; if one is ever built, the real upstream decoder and
the real pinned AVM encoder remain the arbiters, and the instrument's
divergence must be recorded.

**All four classic failures share one property: they look like success.** A
`1>` redirect produced a file that could not match; a narrow gate regex made a
wrong tree report clean; a parser written for a different shape mis-read it; a
delete aimed at a wrong path reported success while removing nothing. Treat
"looks a bit narrow" as a review question, and measure the subject, not the
exit code.

## 13. Coverage metric (progress, not completion)

There is no coverage tool and no coverage number yet. When one exists, these
rules apply:

- **Coverage is a progress measure, never completion and never quality.** A
  high fraction of ported reference lines is not a claim that an area is
  wired, bit-exact, or exercised by the emission.
- **The number is at least three numbers**: the decoder-gated conformance count
  (committed artifacts x decoders verified content-1:1), the WIRED SHARE (the
  share of covered lines in areas wired into the emission), and the
  INDEPENDENCE count (test files whose expected values come from a committed
  independent oracle). Do not quote a bare line percentage without them.
- **A slice counts as progress only if it moves the conformance count or is
  explicitly labeled coverage-only.**
- **The denominator must be generated and pinned**, named exactly, with the
  command that produced it. Never hand-type a percentage or line count.
- **Transcribing data tables is not progress.** The sister project measured a
  single quant-matrix header of 13,424 non-blank lines sitting behind
  `using_qmatrix = 0`; transcribing such tables moves a line metric while
  leaving behavior unchanged. Generated tables (for example from
  `spec/av2_v1.0.0/attachments/all_tables.h`, 245 tables) are labeled
  generated and are never counted as conformance or algorithm progress.
- The north star is bit-exact parity with AVM v1.0.0. That is a QUALITY bar,
  not a PROGRESS bar. Progress is measured by the phase/slice gates plus the
  decoder-verified conformance matrix.

## 14. Reference-derived code generation and parity tooling

Two project tools exist as of 2026-12-27; commands and full measured results
are in `docs/reference_tooling_2026-12-27.md`:

- `tools/codegen/av2_spec_tables.py` - spec-table code generator. Parses all
  245 pinned Section 9 table headers, cross-checks `all_tables.h`, and emits
  `generated/av2_spec_tables.h` (245 `constexpr` arrays: 234 numeric, 11
  symbolic, 288,400 leaves) plus `generated/av2_spec_tables_manifest.json`.
  `verify` re-parses sources and checks complete exact output; `selftest`
  rejects a tampered value and a missing table; `benchmark` measures speed.
  Never hand-edit its output.
- `tools/parity_gap/parity_gap.py` - parity gap locator. Inventories function
  definitions in AVM `av2/encoder` and `av2/common` (excluding `x86`, `arm`,
  `mips`, `ppc`) and matches exact names against definitions in `src/`.
  Baseline 2026-12-27: 268 reference files, 3,377 definitions / 3,363 unique
  names; 0 matched; 3,363 unmatched unique names. `selftest` PASS; `benchmark`
  median 6,039.49 ms (3 iterations). Unmatched is a lower
  bound: renamed, inlined or rewritten equivalents are not detected.

The sister project also has `tools/cuport/` (CuPort M1 inventory +
classification). **No CuPort equivalent exists in this project yet.** When
more such tooling is built for AV2/AVM, these rules apply:

- **Extraction and classification are heuristics.** They can mis-extract or
  mis-classify. `unknown` is not "proven missing" and is never a license to
  generate code without review.
- **Never fabricate** implementations, placeholders, expected values, or tests
  constructed to pass. If a function is outside the toolbox, the record says
  "not suitable" and the agent takes it.
- **Generated code never counts as ported because it compiles.** It counts only
  when it passes behavioral parity against the pinned reference on randomized
  and boundary inputs for the exact build configuration. Compilation is a
  prerequisite, not a verdict.
- **Never promote on heuristic evidence alone.** A row is `verified` only with
  a recorded corpus, seed, pass/fail list, and source mapping.
- **Stage experimental generated port code under `build/` (for example
  `build/generated/`), never directly into `src/`.** The committed
  `generated/av2_spec_tables.h` is reference data only and is never compiled
  into `src/` as encoder behavior. Promotion into `src/` is a separate,
  human-reviewed TDD slice, with RED evidence and the full suite.
- **Preserve the reference license/provenance** (AVM is BSD 3-Clause Clear);
  generated code retains the notice and records the source mapping.
- **Not a gate.** Generated reference code is never an input to the golden
  gate, the conformance matrix, or the coverage judgement, and never rewrites
  the reference.
- Each generator must include a verifier and a self-test, per section 3.3.

## 15. Persistent memory checkpoints (external memory CLI)

A persistent memory database at `D:\qwen4\memory` (invoke `D:\qwen4\memory\memory.cmd <command> [args]`) carries knowledge across sessions, compactions and restarts.

- **RECALL at session start / after compaction:** `D:\qwen4\memory\memory.cmd recall --project av2-cuda --budget 8000`; use `search "<keywords>" --project av2-cuda` on demand.
- **SAVE at every gate close, failure, or goal-state change:** `D:\qwen4\memory\memory.cmd save --category project --project av2-cuda --title "<stable title>" --body "<facts>" --source "<commit hash | test name | file:line | session id>" --tags <tags> --importance <1-5>`. Re-saving an updated title replaces the old row (old row kept for provenance); do not re-save an unchanged fact.
- **Provenance is mandatory.** `--source` must be checkable; hypotheses/estimates need `--confidence 0.5`.

## 16. Where the records live

The records are this file, `reference.lock.json`, the pinned `spec/` and
`third_party/avm/` trees, and the project docs under `docs/`. `docs/index.md`
is the authoritative map of every record; the table below names the main ones.

| Need | Read |
|---|---|
| What AV2 is, normative syntax and decoding process | `spec/av2_v1.0.0/index.html` (or the PDF in the same directory) |
| Lookup tables from spec Section 9 | `spec/av2_v1.0.0/attachments/all_tables.h` and the per-table headers |
| Reference encoder/decoder behavior | `third_party/avm/av2/encoder/`, `av2/common/`, `av2/decoder/`, `av2/av2_cx_iface.c`, `apps/avmenc.c` |
| Reference tests | `third_party/avm/test/` |
| What is pinned and whether it still matches | `reference.lock.json`, `tools/refpin/Test-ReferenceLock.ps1` |
| Common Test Conditions | `spec/ctc/CWG-G082_AV2_CTC_v9.pdf` |
| Generated AV2 Section 9 tables (reference data) | `generated/av2_spec_tables.h`, `generated/av2_spec_tables_manifest.json` |
| Code generator / parity gap tool usage and measured results | `docs/reference_tooling_2026-12-27.md` |
| First AV2 primitive golden and Vulkan parity | `docs/avm_satd_golden_2026-12-27.md` |
| Entropy reader (`l7_entropy`) golden and parity | `docs/avm_entropy_reader_2026-12-28.md` |
| Second AV2 primitive family (SAD) golden and Vulkan parity | `docs/avm_sad_gpu_2026-12-27.md` |
| Entropy writer (`l7_entropy`) golden and parity | `docs/avm_entropy_writer_2026-12-27.md` |
| First AV2 transform (FDCT4x4) golden and Vulkan parity | `docs/avm_fdct4x4_gpu_2026-12-27.md` |
| Intra DC prediction golden and Vulkan parity | `docs/avm_dc_pred_gpu_2026-12-27.md` |
| Availability DC boundary modes (dc_128/dc_left/dc_top) golden and Vulkan parity | `docs/avm_dc_edge_gpu_2026-12-27.md` |
| Forward 8x8 DCT golden and Vulkan parity | `docs/avm_fdct8x8_gpu_2026-12-27.md` |
| Forward 16x16 DCT golden and Vulkan parity | `docs/avm_fdct16x16_gpu_2026-12-28.md` |
| Forward 32x32 DCT golden and Vulkan parity | `docs/avm_fdct32x32_gpu_2026-12-28.md` |
| Inverse 16x16 DCT + add golden and Vulkan parity | `docs/avm_idct16x16_gpu_2026-12-28.md` |
| Inverse 32x32 DCT + add golden and Vulkan parity | `docs/avm_idct32x32_gpu_2026-12-28.md` |
| Forward Walsh-Hadamard (FWHT4x4) golden and Vulkan parity | `docs/avm_fwht4x4_gpu_2026-12-27.md` |
| Sequence header writer (bitstream syntax) record and AVM parity | `docs/avm_sequence_header_2026-12-28.md` |
| Additional intra modes (Paeth, Smooth, Smooth-V, Smooth-H) golden and Vulkan parity | `docs/avm_intra_modes_gpu_2026-12-27.md` |
| Bitstream bit writer (l8_bitstream) golden and parity | `docs/avm_bitwriter_2026-12-27.md` |
| Quantization golden and Vulkan parity | `docs/avm_quantize_gpu_2026-12-27.md` |
| IDCT4x4 golden and Vulkan parity | `docs/avm_idct4x4_gpu_2026-12-27.md` |
| Adaptive quantization golden and Vulkan parity | `docs/avm_quantize_adaptive_gpu_2026-12-27.md` |
| Reference AVM v1.0.0 build procedure and smoke run | `docs/avm_reference_build_2026-12-27.md` |
| Inverse transform (IWHT4x4) golden and Vulkan parity | `docs/avm_iwht4x4_gpu_2026-12-27.md` |
| OBU framing / IVF container golden and parity | `docs/avm_bitstream_container_2026-12-27.md` |
| Composed 4x4 intra encode path (predict/transform/quantize/reconstruct) | `docs/avm_block_encode_2026-12-27.md` |
| Frame-level intra encode loop (DC family + reconstruction feedback) | `docs/avm_frame_encode_gpu_2026-12-27.md` |
| 16x16 composed block encode path | `docs/avm_block16x16_gpu_2026-12-28.md` |
| 32x32 composed block encode path | `docs/avm_block32x32_gpu_2026-12-28.md` |
| 8x8 composed block encode path | `docs/avm_block8x8_gpu_2026-12-28.md` |
| Quantizer parameter derivation (qindex -> per-plane arrays) | `docs/avm_quant_builder_2026-12-28.md` |
| Current GPU API target | `AGENTS.md` sections 1 and 9: Vulkan compute on RTX 30 series and newer |
| CUDA 12.9 vs CUDA 13.x compatibility investigation (historical; preceded the 2026-12-27 switch to Vulkan) | `docs/cuda_toolchain_compatibility_2026-12-27.md` |
| Project status, layers, provenance, todo (planned) | `README.md`, `docs/project_status.md`, `docs/layers.md`, `docs/provenance.md`, `docs/todo.md` - none created yet; `docs/index.md` is the map |

When a doc is added or removed, update `docs/index.md` in the same edit. When a
dated record is superseded, write a new record; do not rewrite history.

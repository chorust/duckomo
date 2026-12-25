# Spec 008 Closure Report — 2026-12-19

## Owner Decisions Applied

1. **SC-009 (1B)**: Calibrated local no-regression benchmark to the fixed real O1280 local file (`HSURF.om`, 2,482,560 bytes, SHA256 `2e8279f8bd12052ba5be5a0bcba2293dc4316097e434d6691f9e6711249e1fd3`) with paired alternating runs on matched official DuckDB v1.5.4 CLI/HTTPFS (`pre-feature` vs clean final build), replacing the sub-2 ms 31 KB `dimensions_perf.om` fixture for latency gating. Historical `dimensions_perf.om` 5/8 failure (2026-11-13) is retained unchanged.
2. **Code Cleanup (2A)**: Retained the 2026-11-14 multi-worker async cancellation lifetime fix (`SharedFile()`, task-owned range buffer & decoder account, lane-counted inflight release) and removed all diagnostic `range_trace` instrumentation (`src/include/duckomo/range_trace.hpp`, `src/om/range_trace.cpp`, and hooks in `CMakeLists.txt`, `reader.{hpp,cpp}`, `remote_file.{hpp,cpp}`, `read_om.cpp`).
3. **Final Build Verification Scope (3A)**: Rebuilt clean v1.5.4, v1.5.6, and v2.0.0 artifacts from the cleaned source tree (`extension_source_sha256` `43d24ded384e10506747c78a8b4ae7f947ff44dc7fab6168c76280422c2f6956`) and re-executed all previously open gates (`SC-009` / T031, `T042` 96-run 256 MB async matrix + 18-case `SC-008` cancellation matrix, and `T047` full `validate.sh` + native/SQL suites). Prior passing `SC-003/004/005` (2026-11-15) and `T036` (2026-11-28 limited rule) remain cited as-is since merge planning logic was unchanged.
4. **Target Lifecycle & Limitations (4: `implemented`)**: Promoted Spec 008 lifecycle in `.specify/memory/roadmap.md` to **`implemented`** (Linux AArch64, DuckDB v1.5.4/v1.5.5/v1.5.6/v2.0.0), with explicit boundaries:
   - `SC-006` remains relaxed (`won't meet ≥20%`, 2026-11-05 owner decision); `T043` stays unchecked (`deferred/relaxed`).
   - `T036` closure remains under the 2026-11-28 limited rule (`v1.5.6/HTTP/full/4w` ±16 B 1-to-1 Range swap); historical 2026-11-16 zero-tolerance 27 PASS / 1 FAIL stays preserved.
   - Controlled loopback SeaweedFS S3 service identity remains `caller_supplied` / not independently verified (accepted by owner on 2026-12-19).

## Final Build Identity (Linux AArch64)

- Git HEAD base: `bcdb8c0739c55217abd7d342f47004164644ec0d` + clean cancel-fix working tree (`extension_source_sha256`: `43d24ded384e10506747c78a8b4ae7f947ff44dc7fab6168c76280422c2f6956`)
- `v1.5.4`: `build_id` `7bd151b3529d85f657216a3ac8c1c540548034219fde35a322e806d65a8d7a9e`, `duckomo` SHA256 `b66ebc91e15b5d57c70289c20271804bc7c186da9af56df347f3fb3bad697704`
- `v1.5.6`: `build_id` `d9241f0f1d00a78fd54525652881a88e989c5e5e9dd056e81435dc7a1ff83a4c`, `duckomo` SHA256 `ccc7084ab50951c0bbb1b7b5bca880eaa511c2b0a51f49d51c3d2d829389060f`
- `v2.0.0`: `build_id` `808d2c7b8d308ee723b3484e49647501303069bceacaa7845dab7b8c17fc97eb`, `duckomo` SHA256 `70b3e21c549a4a4cb4c9780568b55f57b2fc6e7504a58f1277fca709cc268c8f`

Full build/runtime hashes are in [`identity.json`](identity.json).

## Gate Results on Final Clean Build

| Gate / Task | Result | Evidence | Summary |
|---|---|---|---|
| **T031 / SC-009** | **PASS (8/8)** | [`sc009-o1280-local.json`](sc009-o1280-local.json) | Paired alternating 15 repeats on local O1280 (`v1.5.4` pre-feature vs final); 100% result SHA256 match; all 8 slices within **−1.06% to +4.38%** (no-regression ≤ +5%) |
| **T042 / SC-007** | **PASS (12/12 full pairs; 96/96 runs)** | [`async-256mb-analysis.json`](async-256mb-analysis.json), [`async-256mb.json`](async-256mb.json) | 256 MB memory limit, HTTP/S3 × full/selected/polygon/nearest × 1/4w × 3 repeats (local covered separately in SC-009; coordinate-only not in this 96-run remote matrix); 48/48 result hash matches; O1280 async applied on all 36 pairs; full-scan peak RSS ratio **0.9671–1.0438** (< 1.5) |
| **T042 / SC-008** | **PASS (18/18)** | [`sc008-cancellation-matrix.json`](sc008-cancellation-matrix.json) | Controlled HTTP/S3 × (`async-off/w4`, `async-on/w1`, `async-on/w4`) × 3 repeats; 18/18 returned interrupt, `status='cancelled'`, ledger released, 0 incomplete service requests, same-connection recovery OK, cancel-to-terminal **0–7 ms** (< 1,000 ms) |
| **T047 / Quickstart & Unified Validate** | **PASS** | [`identity.json`](identity.json), [`t047-official-httpfs-summary.json`](t047-official-httpfs-summary.json) | `remote_async_test` (incl. 10x 4-worker cancel repeats), `remote_session_test`, `scan_metrics_v4_test`, 27/27 SQL suites (1,476 assertions), and `scripts/validate.sh --pair v2.0.0` with controlled HTTP/HTTPS/S3 **52/52** official HTTPFS cases passed; default settings verified on `v1.5.6` (`async_io=false`) and `v2.0.0` (`async_io=true`). ASan/TSan and spatial-specific region suites are carried forward from prior verified builds (`evidence/008/final/`), not re-run on `43d24ded…` |
| **T043 / SC-006** | **Relaxed / Unchecked** | `evidence/008/performance-gates/report.md` | 2026-11-05 owner decision: ≥20% throughput gate waived (`won't meet`); correctness accepted |

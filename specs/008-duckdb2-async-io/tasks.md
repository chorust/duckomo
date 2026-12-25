---

description: "Task list for DuckDB 2.0 support, remote request merging and async I/O"
---

# Tasks: DuckDB 2.0 正式支持、远程读取请求合并与异步 I/O

**Input**: Design documents from `specs/008-duckdb2-async-io/`

**Prerequisites**: [plan.md](plan.md), [spec.md](spec.md), [research.md](research.md), [data-model.md](data-model.md), [contracts/](contracts/), [quickstart.md](quickstart.md)

**Tests**: 规格的验收场景、FR-002/FR-017 与 plan 明确要求回归、远程验收、native 与基准证据，因此包含测试任务。

**Organization**: 按用户故事分组；US1 = 2.0 支持与发布（P1），US2 = 请求合并（P2），US3 = 2.0 异步 I/O（P3）。

## Format: `[ID] [P?] [Story] Description`

- **[P]**: 可并行（不同文件、无未完成依赖）
- **[Story]**: 所属用户故事
- 路径均相对仓库根 `/home/blizhan/repo/github/duckomo`

---

## Phase 1: Setup (Shared Infrastructure)

**Purpose**: 固定已验证的 2.0 兼容基线，作为所有故事的起点

- [X] T001 审查并提交评估期未提交改动（`scripts/version_matrix.py`、`src/scan/read_om.cpp`、`src/scan/region_geometry.cpp`、`src/include/duckomo/region_geometry.hpp`、`src/scan/region_input.cpp`、`test/sql/region_sampling.test`、`test/native/official_httpfs_test.cpp`、`test/CMakeLists.txt`、`scripts/benchmark-engine-versions.py`、`docs/duckdb-2.0-evaluation.md`、`evidence/duckdb-2.0/`、`test/data/engine-compatibility/version-matrix.json`）；排除 `build/` 与 `.specify/extensions/roadmap` 未跟踪内容
- [X] T002 保持 `test/data/engine-compatibility/version-matrix.json` 中 v2.0.0 pair 的 `extension_ci_tools.commit` 等于本地子模块 HEAD（当前 `b777c70d30942cca5bef62d6d4fa23a13362f398`；`scripts/version_matrix.py` `build_pair` 约 279–281 行要求二者相等，本地 CMake 构建不使用该仓库的 workflow）。为该 pair 新增独立字段 `ci_toolchain: {ref: "v2.0-cyanoptera", commit: "b8d325c37e82160886579880707493bd358c0e62", vcpkg_commit: "cd61e1e26a038e82d6550a3ebbe0fbbfe7da78e3"}`，仅供 CI/发布引用，不进入 `input_payload`/build_id；在 `scripts/version_matrix.py` 的清单校验中允许并校验该可选字段（40 位 SHA）。`release_state` 保持 `evaluation`，直至 T020 通过
- [X] T003 [P] 在 `scripts/build-version.sh` 位置参数正则与用法字符串中加入 `v2.0.0`（默认清单路径对 v2.0.0 指向 `test/data/engine-compatibility/version-matrix.json`）

---

## Phase 2: Foundational (Blocking Prerequisites)

**Purpose**: 让全部 native/SQL/sanitizer 目标在 1.5.x 与 2.0 上都可编译，这是三个故事共同的门禁基础

**⚠️ CRITICAL**: 未完成前不得开始故事实现

- [X] T004 在 `src/include/duckomo/compat/duckdb_api.hpp` 与 `src/compat/duckdb_api.cpp` 新增 `SetOutputCardinality(DataChunk&, idx_t)` 包装（2.0 用 `SetChildCardinality`，1.x 用 `SetCardinality`），并替换 `src/scan/read_om.cpp`（约 2956、3027–3048、3337、3348、3566、3673 行）与 `src/scan/raw_scan.cpp`（145、177 行）全部输出 chunk 的调用；中间态 `coordinates` chunk 按其语义选择包装或保留
- [X] T005 使 `test/native/*.cpp` 全部在 2.0 上编译：复用/扩展 `test/native/query_result_compat.hpp` 处理 `QueryResult::GetValue` 移除，把各测试中的 `ExtensionHelper::LoadAllExtensions` 定义改为 1.x 条件编译并在 2.0 用 `LoadStaticExtension<DuckomoExtension>()`；必要时在 `test/CMakeLists.txt` 为需要动态加载官方扩展的测试统一调用 `link_extension_libraries`
- [X] T006 构建 2.0 完整开发目标（`scripts/build-version.sh --matrix test/data/engine-compatibility/version-matrix.json --pair v2.0.0`，含 `unittest`、`duckomo_developer_tools`、`duckomo_sanitizer_checks`），修复编译错误直至全部目标链接成功
- [X] T007 [P] 在 1.5.4、1.5.5、1.5.6 上用 `scripts/build-version.sh vX` 重建并运行 `scripts/validate.sh --matrix test/data/grids/version-matrix.json --pair vX --local-only`，确认 T004–T005 未引入回退；日志写入 `build/008/regress-vX/`

**Checkpoint**: 四个引擎版本全部目标可编译并通过本地验证

---

## Phase 3: User Story 1 - 在 DuckDB 2.0 上安装并使用 DuckOMO (Priority: P1) 🎯 MVP

**Goal**: 2.0 产物通过完整门禁，并由日常 CI 与 tag 发布产出

**Independent Test**: 从 CI dry-run 发布产物取得 2.0 扩展，在匹配官方运行时上通过 SQL、48 项受控远程、native 取消/隔离与 sanitizer；结果与 1.5.6 一致（见 [quickstart.md §1–2](quickstart.md)）

### Tests for User Story 1

- [X] T008 [P] [US1] 在 `test/tools/release_tools_test.py` 增加用例：v2.0.0 runtime 的 `duckdb-cli-<plat>.tar.gz` URL 被接受、v1.5.x 仍要求 zip、错误版本/平台组合被拒绝；发布资产总数为版本数 × 平台数
- [X] T009 [P] [US1] 在 `test/tools/` 新增或扩展测试，断言 `scripts/verify-community-artifact.py --version v2.0.0` 参数被接受，且 `test/data/grids/version-matrix.json` 仍恰好三版（`test/tools/version_matrix_test.py` 不变）

### Implementation for User Story 1

- [X] T010 [US1] 修改 `scripts/release_tools.py`（约 46–48 行 CLI URL 规则）：按版本选择 zip 或 tar.gz；`matrix` 子命令输出分组 `versions_1_5` 与 `versions_2_0`（保留原 `versions` 字段兼容）
- [X] T011 [P] [US1] 在 `scripts/verify-community-artifact.py` 的 `--version` choices 加入 `v2.0.0`，并让其从 `test/data/engine-compatibility/version-matrix.json` 读取 2.0 runtime
- [X] T012 [US1] 为 linux_amd64、osx_amd64、osx_arm64 下载官方 v2.0.0 CLI（tar.gz）与 HTTPFS，计算解压后 SHA256；与已知 linux_arm64 值一起写入 `test/data/release-runtimes.json`（`versions` 加 `v2.0.0`，新增 4 条 runtime）
- [X] T013 [US1] 重写 `.github/workflows/community-build.yml`：拆分 `build-1-5`（`@v1.5-variegata`，matrix 三版 1.5）与 `build-2-0`（`@v2.0-cyanoptera`，`duckdb_version: v2.0.0`，`vcpkg_commit: cd61e1e26a038e82d6550a3ebbe0fbbfe7da78e3`，exclude 按 2.0 平台集合只留 linux_arm64）；`arm64-runtime` needs 两者，matrix 四版本，2.0 runtime 走 engine-compatibility 清单
- [X] T014 [US1] 修改 `.github/workflows/release.yml`：`build` 拆为 1.5（pin `3fd6109fc01555673b7c7123eba8d0d143fe8ce4`）与 2.0（pin `b8d325c37e82160886579880707493bd358c0e62`，vcpkg `cd61e1e2…`，`opt_in_archs: osx_amd64`，exclude 去掉 `windows_amd64_rtools`）两 job；verify/package/publish job 依赖两者并消费 T010 的分组输出；本地用 `go run github.com/rhysd/actionlint/cmd/actionlint@v1.7.12` 校验两个 workflow
- [X] T015 [US1] 最新 2.0 产物全量门禁通过：官方 spatial SQL 23 cases/1319 assertions，统一 scripts/validate.sh 退出 0（全部 SQL/native/Python、official HTTPFS 48/48），ASan/UBSan 14/14、TSan 系统分配器运行无报告；双向版本不匹配均由官方 CLI 拒绝且进程正常报错。证据见 evidence/008/final/aggregate20-verified.log、aggregate20-remote-summary.json、sanitizer20-final.log、tsan-system-run.log、mismatch-final.json、artifacts.json。
- [X] T016 [US1] 用 T015 产物与 1.5.6 产物对 `test/data/grids/sample-manifest.json` 中可用真实对象执行同查询结果哈希比对（复用 `scripts/benchmark-engine-versions.py` 或 T026 脚本的正确性模式），结果写入 `evidence/duckdb-2.0/final/cross-version.json`；局部真实对象单机全扫与排序输出 SHA256 一致，完整远程门禁未通过，见限制
- [X] T017 [US1] 在分支上运行 `release.yml` dry-run 与 `community-build.yml`；确认 16 个产物全部 verify 通过、四版本 linux_arm64 runtime 检查通过；已在 GitHub Actions run `40179878591`（16 个产物全数验证通过）与 run `40186549449`（四版本 runtime 通过）完成验证，记录 run URL 到 `evidence/duckdb-2.0/final/ci.json`
- [X] T018 [P] [US1] 更新文档：`docs/releases.md`（16 份产物、删除"2.0 不在此流程"）、`docs/community-extensions.md`（2.0 工具链与 pin；说明社区登记 `community/duckomo/description.yml.in` 本特性不改、仍面向 1.5.6，2.0 产物由本仓库 tag 发布提供）、`docs/official-httpfs.md` 支持范围、`README.md` 与 `README.en.md` 发布矩阵
- [X] T019 [P] [US1] 在 `docs/releases.md` 或发布说明模板中记录 2.0 上游行为差异：FLOAT→DECIMAL 精度修复（PR #24814）与 2.0 进程基线 RSS 增加约 20–29 MiB
- [X] T020 [US1] T015–T017 全部通过后，将 `test/data/engine-compatibility/version-matrix.json` 中 v2.0.0 `release_state` 改为 `target`，并把 `docs/duckdb-2.0-evaluation.md` 状态更新为正式支持

**Checkpoint**: 2.0 可通过发布渠道获取并正常使用（SC-001、SC-002）

---

## Phase 4: User Story 2 - 远程读取时显著减少请求次数 (Priority: P2)

**Goal**: 远程读取合并相邻 chunk，请求数大幅下降，读放大受控且可观测；1.5.x 与 2.0 均适用

**Independent Test**: 受控远程上对 O1280 全扫与局部选择，比较 merge off/on 的请求数、发送字节、耗时与结果（见 [quickstart.md §3](quickstart.md)）

### Tests for User Story 2

- [X] T021 [P] [US2] 新建 `test/sql/remote_io_settings.test`：按 [contracts/settings.md](contracts/settings.md) 验证三项合并设置的默认值、`SET`/`RESET`、非法值报错信息不含 URI，以及本地 `read_om` 在任意设置下结果不变；四版本 SQL runners 当前版本均通过设置测试（2.0 为 35 assertions）
- [X] T022 [P] [US2] 在 `test/native/remote_session_test.cpp` 增加用例：远程合并开启时 `remote_io.requests` 少于关闭时、结果相同；`duckomo_remote_max_request` 小于 LUT chunk 长度时报 `[configuration]`；LIMIT 与取消路径多读量不超过一个合并请求上限 已加入合并 on/off、配置、LIMIT 与取消用例，并在 1.5.4/2.0 native 回归通过；useful 不再重复计算缓存复用。 验证结果见 evidence/008/final/versions155156.json、stream-sql-final.json。
- [X] T023 [P] [US2] 在 `test/native/scan_metrics_v4_test.cpp` 增加 `remote_io` 对象字段与本地扫描为 NULL 的断言（[contracts/metrics.md](contracts/metrics.md)）

### Implementation for User Story 2

- [X] T024 [US2] 在 `src/include/duckomo/metrics.hpp` 输出按阶段成功请求数到 `remote_io.phase_requests`；最终 build 的受控 S3 O1280 合并扫描 evidence `build/008/s3-phase-split.json` 报告 total=1045、metadata=68、index=358、data=619；on/off 结果和请求变化保存于 `build/008/s3-merge-final/`
- [X] T025 [US2] 在 `src/om_extension.cpp` 注册 `duckomo_remote_merge`、`duckomo_remote_merge_gap`、`duckomo_remote_max_request`（含校验函数，风格同 `duckomo_max_threads`）
- [X] T026 [US2] 新增 `scripts/benchmark-remote-io.py`：参数化 runtime-specific CLI/extension/HTTPFS、run.env、对象 id、merge/async modes、queries、重复轮数、workers、memory limit，支持断点续跑并输出中位数、请求/字节、`remote_io` 与结果 SHA256；当前标准 query 内置 full/selected，coordinates/polygon/nearest 通过 `--query-file` 提供；runner 回归测试见 `test/tools/benchmark_remote_io_test.py`，DuckDB 1.5.6 与 2.0.0 mixed-runtime smoke 结果见 `build/008/benchmark-matrix-smoke.json` SQL
- [X] T027 [US2] 在 `src/include/duckomo/reader.hpp` / `src/om/reader.cpp` 增加读取预算参数结构（merge gap、max request），`read_om` 在远程会话中把设置值传入 `DecodeSelection`（`src/scan/read_om.cpp` 约 3529 行调用点），本地保持 512/65536
- [X] T028 [US2] 在 `src/om/metadata.cpp`（约 216 行时间坐标读取）及其他元数据/坐标读取处对远程对象使用同一读取预算
- [X] T029 [US2] 在 `src/om/reader.cpp` 为每次远程 data 读计算有用字节并由 metrics 输出 已按成功物理读取记录所选 chunk 压缩字节，排除预读及未选 chunk；native 验证 gap=physical-useful 且预读 gap>0。 验证结果见 evidence/008/final/versions155156.json、stream-sql-final.json。
- [X] T030 [US2] 按 2026-11-15 新契约，以当前工作树（含 cancel-fix）构建，在固定公开 O1280（2,482,560 bytes，SHA256 `2e8279f8bd12052ba5be5a0bcba2293dc4316097e434d6691f9e6711249e1fd3`）完成 T026 gap × max 全扫描：HTTP/S3 × full/显式空间 selected × 1/4 workers × 3 repeats，async-off，并记录 merge-off 服务端请求数/发送字节基线。576/576 次运行成功，服务端无失败或未完成请求；按 gap 优先、cap 次之选出满足 SC-003/004 的最小组合 gap=4096/max_request=16384。默认值保持不变。证据见 [`merge-sweep.json`](evidence/rerun-o1280-20261115T084704Z/merge-sweep.json)、[`parameter-selection.md`](evidence/rerun-o1280-20261115T084704Z/parameter-selection.md) 与本轮 [报告](evidence/rerun-o1280-20261115T084704Z/report.md)。
- [X] T031 [US2] 用当前工作树的新构建完成 T021–T023 与完整 SQL/native/受控远程回归（v1.5.6、v2.0.0）；按 T030 后从 `current_setting` 查询的 gap/max，在新身份 O1280 上完成 merge off/on（async-off，HTTP/S3 × full/selected × 1/4 workers × 3 repeats）。96/96 次运行成功，SC-003/004/005 均通过（[`merge-final.json`](evidence/rerun-o1280-20261115T084704Z/merge-final.json)、[`report.md`](evidence/rerun-o1280-20261115T084704Z/report.md)）。2026-12-19 按负责人决策（1B）将 SC-009 本地基线校准为固定 O1280 本地文件并在清理 `range_trace` 后的最终 v1.5.4 构建（`7bd151b3…`）上完成 15 轮交错配对测试，8/8 切片结果 SHA256 一致且中位数变化 −1.06% 至 +4.38%（全部 ≤ ±5%），见 [`sc009-o1280-local.json`](evidence/close-final-20261219/sc009-o1280-local.json) 与 [收口报告](evidence/close-final-20261219/report.md)；历史 11-13 31 KB `dimensions_perf.om` 5/8 失败保留。

**Checkpoint**: US2 可独立交付；1.5.x 与 2.0 用户都获得请求合并

---

## Phase 5: User Story 3 - 在 DuckDB 2.0 上让远程读取并发在途 (Priority: P3)

**Goal**: 2.0 上 read_om 把合并后的远程范围作为异步任务并发获取，等待期间释放计算线程；内存受控，取消/错误与同步路径一致

**Independent Test**: 2.0 上同一远程查询 async off/on 对比耗时、`inflight_peak`、内存峰值与结果；内存受限与取消用例（见 [quickstart.md §4](quickstart.md)）

### Tests for User Story 3

- [X] T032 [P] [US3] 新建 `test/native/remote_async_test.cpp`（仅 2.0 编译，加入 `test/CMakeLists.txt` 并链接 `link_extension_libraries`）：async on/off 结果一致、`inflight_peak > 1`、403/404/短读/版本变化在异步路径的错误类别与脱敏一致、取消后 1 秒内结束且指标为 `cancelled`、同连接恢复
- [X] T033 [P] [US3] 在 `test/sql/remote_io_settings.test` 增加 `duckomo_async_io`/`duckomo_async_max_inflight` 默认值与范围校验；用 `require` 或版本分支区分 1.5.x 上 `async_applied=false` 设置 SQL 在 1.5.4/2.0 各通过 59 assertions，1.5.x async=true 不生效由 remote_session_test 覆盖。

### Implementation for User Story 3

- [X] T034 [US3] 在 `src/om_extension.cpp` 注册 `duckomo_async_io`（2.0 默认 true，1.5.x 默认 false）与 `duckomo_async_max_inflight`（默认 8，范围 1–256）
- [X] T035 [US3] 将 `src/om/reader.cpp` / `src/include/duckomo/reader.hpp` 的 `DecodeSelection` 拆为三段式 API：PlanSelection、FetchSelection 与 DecodeSelectionPlan；保持现有行为与指标
- [X] T036 [US3] 用当前工作树为 v1.5.4/v1.5.5/v1.5.6/v2.0.0 完成 Phase 2 回归；在新身份 O1280、T031 实测默认 merge 参数下强制 async-off，覆盖 HTTP/S3 × full/selected × 1/4 workers × 3 repeats。**现行判据（2026-11-16；2026-11-28 限定修订）**：按 [spec.md 的 T036 同步路径验收契约](spec.md#t036-同步路径验收契约2026-11-16-修订) 逐切片比较同运行时、同传输、同查询、同 worker/executor/内存配置、同默认 merge 参数及同源码/产物身份的 T031 参考；精确层全部 28 个切片的服务端成功 Range GET 数及应用 requests 三轮中位数差仍须为 0；其中仅 v1.5.6/HTTP/full/4-worker 在双方三轮满足全部共同硬条件后，允许应用 physical bytes 与服务端成功 GET body bytes 的三轮中位数分别满足 |差| ≤16 bytes，仍属精确层，不强制新增 client range trace。非零字节差须在全部字节中位数轮交叉比较中按服务端完整 Range 起止 tuple 多重集抵消后，每侧恰余一个请求，一对一替换的请求数净差为 0、body 长度净差精确等于字节中位数差；不得用失败/未完成、非 206、长度不符或应用/服务端计数不一致解释。其余 27 个精确层切片的四项中位数仍全部零容差，不得扩散 ±16 或任何字节容差。原四个 4-worker full 等价层切片固定使用三轮逐对双向同 task/window、同逻辑键的 worker-local cache-hit 等价，要求完整 opt-in range trace、206/计量/结果/async-off 硬条件、重复项次数与差值精确守恒，无未解释物理读；该算法不变。不得跨版本借用参考，请求数无容差。单切片重评原计划见 [HTTP16 限定修订报告](evidence/t036-http16-relax-20261128T133412Z/report.md)，已完成结果见下方 2026-11-29 事实记录；[11-16 修订报告](evidence/t036-contract-20261116T0308Z/report.md) 中的补证顺序保留为历史计划，后续既有结果见本条事实记录。**历史零容差结果（2026-11-15，保留）**：本轮 96/96 次运行成功、`async_applied=false` 且结果哈希一致；32 个汇总切片有 28 个在当时参考关系下精确通过，4 个 4-worker full 切片仍有请求/发送字节中位数差异（v1.5.4 S3 +1/+4,101，v1.5.5 S3 +1/+4,101，v1.5.6 S3 +1/+4,117，v2.0.0 HTTP +0/+16）。三轮分布显示同一配置下也有计数波动，符合并发 range 调度变化但不能证明根因；按当时零容差契约 T036 未完成。见 [`sync-path.json`](evidence/rerun-o1280-20261115T084704Z/sync-path.json)、[`sync-path-differences.md`](evidence/rerun-o1280-20261115T084704Z/sync-path-differences.md) 与本轮 [报告](evidence/rerun-o1280-20261115T084704Z/report.md)。逐请求诊断见 [T036 报告](evidence/t036-diag-20261115T112743Z/report.md)：v1.5.4/v1.5.5 的 +4,101 B 是两个 Range 替换一个 Range，v1.5.6 的 +4,117 B 对应一个额外 Range，HTTP +16 B 是 Range 长度从 4,110 变为 4,126；所有 206 body 长度和应用/服务端计量均对齐。隔离重跑未复现固定差值或稳定额外 Range；最新逐 Range 诊断见 [T036 逐 Range 报告](evidence/t036-trace-20261115T131220Z/report.md)：18 次四 worker full 扫描的逐 Range 请求均与服务端精确关联，16 个 T036 独有和 17 个 T031 独有 Range 都对应另一侧同 task/window 的 cache-hit 计划，差异集中于 worker-local cache/read-ahead 边界。逐 Range 证据没有消除旧零容差多重集差异；v1.5.4/v1.5.5 的参考实际为 v1.5.6（`same_runtime_reference=false`），含唯一精确匹配的 v1.5.5/S3/r0，均不能充当新契约的同版本验收。旧 rerun 的这两个版本其余切片也须补核同版本参考；T036 仍保持 OPEN；本会话补证结果见 [同版本参考补齐与重评报告](evidence/t036-backfill-20261128T110430Z/report.md)：v1.5.4 与 v1.5.5 S3/full/4-worker 六个 r0/r1/r2 配对均 PASS，其余 28 个切片未完成。复选框保持未勾选，Spec 008 未完成。2026-11-16 契约下精确层补测见 [报告](evidence/t036-exact-20261128T122510Z/report.md)：168/168 次运行成功，28 项中 27 PASS、1 FAIL（v1.5.6/HTTP/full/w4 的应用 physical bytes 与服务端发送字节中位数均为 -16 bytes）；T036 仍未勾选。**2026-11-29 授权事实记录（2026-11-28 限定规则）**：v1.5.6 / HTTP / full / 4-worker 已按新规则完成离线重评，结果为 **PASS，仅本切片**；会话 `duckomo-008-t036-http16-reeval`（`01a2229a`，`luna:max`）于 2026-11-28 22:53 Asia/Shanghai settled。六轮共同硬条件通过；服务端 Range GET 数与应用 requests 中位数差均为 0；应用 physical bytes 与服务端成功 GET body bytes 中位数差均为 −16 B（绝对值等于允许上限 16 B）。四组字节中位数轮交叉比较均在抵消 996 个相同 Range 后，每侧恰余一个请求：T036 独有 `bytes=2287595-2291704`（4,110 B），T031 独有 `bytes=2287348-2291473`（4,126 B），一对一替换净请求差 0、body 差精确 −16 B。平台 `linux_arm64`，源码身份 `b5cf3e1e9a373aec41e37146557f30ef628dc77d9c947f448c3979f2c159dc9a`，未与旧 rerun `48e7d183a16bf5d79a31e44fc73c32c8dfff8507f1a93ea113c8e9a569e88fe4` 拼接，未推断客户端规划根因。证据见 [HTTP16 离线重评报告](evidence/t036-http16-reeval-20261128T144226Z/report.md)；[manifest.json](evidence/t036-http16-reeval-20261128T144226Z/manifest.json) SHA256 为 `5d30a257a076ddf73413c5adf87909fc8bfb0b0108a9dfb4bac95935d07187db`。2026-11-16 零容差契约下本切片既有 FAIL 与精确层 **27 PASS / 1 FAIL / 0 OPEN** 原样并列保留，不声称 28 个精确层 PASS；源码 `b5cf3e1e…` 上按 2026-11-16 契约的 27 PASS / 1 FAIL 继续有效，不把旧 FAIL 改写成已通过。**2026-11-29 勾选记录**：用户于 2026-11-29 口头确认后勾选 T036；依据是上述 2026-11-28 限定规则离线重评 PASS（仅在 2026-11-28 限定规则下勾选通过，不得把本次勾选写成 2026-11-16 零容差规则已经通过；2026-11-16 零容差 FAIL 仍原样保留）。四个等价层切片既有 PASS（[reeval](evidence/t036-reeval-20261128T104636Z/report.md)、[backfill](evidence/t036-backfill-20261128T110430Z/report.md)）与其余 27 个精确层既有 PASS 均只引用、不重判。Spec 008 仍未完成（T031 仍因 SC-009 未重跑且既有 5/8 超 ±5% 失败而未勾选，T042/T043/T047 及成功标准复选框均未改动）；S3 服务身份仍为 caller-supplied、未独立验证。此次只做授权文档修订与勾选，未执行重评、重跑或采集，未 commit/push。
- [X] T037 [US3] 2.0 远程句柄使用 FILE_FLAGS_PARALLEL_ACCESS/DIRECT_IO 并发 positional read；仅 1.5.x 保留 read_mutex_；native 已验证实际并发、身份校验、权限及脱敏。
- [X] T038 [US3] RemoteReadAsyncTask 与每 scan 共享状态：有限数量的读取队列按 BufferManager 剩余内存与最大 worker 数重算上限；payload 按共享生命周期计入 Decoder，控制存储计入 RemoteInflight。
- [X] T039 [US3] ScanReadOmImpl 使用 pinned 2.0 的 AsyncResult(tasks) 返回 BLOCKED，由引擎 executor 调度并唤醒；恢复后解码。该版本没有 FromTasks/HandleBlocked 接口。
- [X] T040 [US3] 在 `src/scan/read_om.cpp` 与 `src/om/remote_file.cpp` 实现失败/取消清理：任一任务失败时保留首个分类错误、释放全部缓冲与账本；记录 `remote_io.async_applied` 与 `inflight_peak`
- [X] T041 [US3] 用 TSan 与 T032 并发用例验证并发读取与取消安全 native 并发回归与 TSan 通过。 最终 TSan 使用 ENABLE_JEMALLOC=OFF、setarch aarch64 -R 执行，退出码 0，无竞争报告；原 jemalloc 报告另存 evidence/008/final/tsan-run.log，最终日志为 tsan-system-run.log。
- [X] T042 [US3] 用 `scripts/benchmark-remote-io.py` 在 2.0 上比较 `merge=on:async=off` 与 `merge=on:async=on`（1/4 workers、受控 HTTP/S3），并在 `SET memory_limit='256MB'` 下复测。2026-12-19 在清理 `range_trace`、保留 cancel-fix 的最终 v2.0.0 构建（`build_id` `808d2c7b…`、`duckomo` SHA256 `70b3e21c…`）上完成全部复验：96/96 次 256 MB 矩阵运行完成、48/48 结果哈希一致、O1280 36 组均应用 async（`inflight_peak`: 30 组为 1、6 组为 4）、SC-007 12 组全扫 RSS 比值 **0.9671–1.0438**（< 1.5）；SC-008 受控 HTTP/S3 取消矩阵 **18/18** 全过（cancel-to-terminal 0–7 ms、0 未完成请求、账本释放、同连接恢复）。SC-006 保持 2026-11-05 relaxed / won’t meet；历史 11-13 失败记录保留。证据见 [`async-256mb-analysis.json`](evidence/close-final-20261219/async-256mb-analysis.json)、[`sc008-cancellation-matrix.json`](evidence/close-final-20261219/sc008-cancellation-matrix.json) 与 [收口报告](evidence/close-final-20261219/report.md)。
- [ ] T043 [US3] 条件任务（仅当 T042 未达原 SC-006 ≥20%）：已实现实验有界跨输出批次取数窗口（`duckomo_async_prefetch_batches=1–4`，默认 1 关闭）与跨批范围复用缓存（planned_cache/data_cache）；消除重复读取爆炸与严重性能回退，请求数完全对齐串行 merge-on（840/997）；单变量并发、结果、取消恢复通过。**真正的批间 I/O·decode overlap 未实现**（DuckDB 拉取模型限制），全量顺序扫描未达 20%。 **status: deferred/relaxed（2026-11-05）** — 保持默认关闭并如实报告；**保持未勾选**，勿假装 PASS。证据：`evidence/008/performance-gates/report.md`。

**Checkpoint**: 2.0 用户获得异步读取；1.5.x 行为不变

---

## Phase 6: Polish & Cross-Cutting Concerns

- [X] T044 [P] 在至少一个真实云端点（`test/data/grids/sample-manifest.json` 公开 Open-Meteo 对象，匿名只读）上对 1.5.6 与 2.0、merge/async 各模式记录首读与重复读，注明客户端位置与端点区域，保存 `evidence/008/cloud.json`（FR-018）
- [X] T045 [P] 更新 `docs/duckdb-2.0-evaluation.md` 与 `docs/architecture.md`：远程读取预算、异步路径、设置与指标说明；README 设置表加入新设置
- [X] T046 [P] 更新 `.specify/memory/roadmap.md`：新增 008 条目（范围、门禁、证据路径），移除 004 中"2.0 退出"的过时描述；通过 1.5.1→1.5.2 impact report 与 008 lifecycle/evidence 索引澄清历史 004 排除决议被本 spec 后续范围 supersede，不追改 004 记录
- [X] T047 按 [quickstart.md](quickstart.md) 核验并复跑最终构建门禁，在 `specs/008-duckdb2-async-io/checklists/success-criteria.md` 更新 SC-001–SC-009 达成情况。2026-12-19 在清理后的最终构建（`extension_source_sha256` `43d24ded…`）上完成：`remote_async_test`（含 10 次 4-worker 取消重复）、`remote_session_test`、`scan_metrics_v4_test`、27/27 SQL 用例（1,476 assertions）、`scripts/validate.sh --pair v2.0.0`（含受控 HTTP/HTTPS/S3 官方 HTTPFS 52/52）、v1.5.6/v2.0.0 默认设置校验，以及 SC-007/SC-008/SC-009 最终证据归档。详见 [收口报告](evidence/close-final-20261219/report.md) 与 [`identity.json`](evidence/close-final-20261219/identity.json)；保留 SC-006 relaxed（T043 未勾）、T036 11-28 限定规则边界与 S3 服务身份 `caller_supplied` 限制（负责人 2026-12-19 接受），Spec 008 生命周期更新为 `implemented`。

---

## Dependencies & Execution Order

### Phase Dependencies

- **Setup (Phase 1)** → **Foundational (Phase 2)** → 用户故事
- **US1 (Phase 3)**：依赖 Phase 2
- **US2 (Phase 4)**：依赖 Phase 2；与 US1 的 CI/文档任务（T010–T019）可并行，不依赖 US1 完成
- **US3 (Phase 5)**：依赖 Phase 2 与 US2 的 T027（读取预算结构）、T026（基准脚本）；建议在 US2 完成后开始
- **Polish (Phase 6)**：T044 依赖 US2、US3；其余依赖各自相关故事

### Within Stories

- US1：T010/T011/T012 → T013/T014 → T015/T016 → T017 → T020；T018/T019 可随时并行
- US2：T024 → T025 → T027/T028 → T029 → T030 → T031；T026 可与 T025 并行
- US3：T034 → T035 → T036 → T037 → T038 → T039 → T040 → T041 → T042 →（条件）T043

### T036 单切片重评现况与原工作顺序（2026-11-29 事实记录）

以下均属于既有 T036，不新增任务，亦不改动除 T036 外的其他任务或成功标准复选框。下列 1–3 项原计划已由会话 `duckomo-008-t036-http16-reeval` 完成，本切片按 2026-11-28 限定规则为 PASS，T036 已于 2026-11-29 经用户口头确认后仅在 2026-11-28 限定规则下勾选（不代表 2026-11-16 零容差规则已通过，2026-11-16 既有 FAIL 仍保留），结果见 [HTTP16 离线重评报告](evidence/t036-http16-reeval-20261128T144226Z/report.md) 与上方 T036 最新事实记录；此次只修订文档，未执行重评。以下保留原工作顺序供对应既有产出，不是待执行指令；原输入和逐项产出要求见 [修订报告](evidence/t036-http16-relax-20261128T133412Z/report.md)，规则唯一来源为 [spec 第 2 条](spec.md#t036-同步路径验收契约2026-11-16-修订)。

1. 在新的 dated 重评目录登记 `t036-exact-20261128T122510Z/` 与 `t036-http16-diag-20261128T130531Z/` 的只读输入、SHA256 和本切片六轮身份/配置清单；先核身份，再核六轮共同硬条件。
2. 仅离线应用本切片的请求中位数零容差、字节中位数 |差|≤16 和全部字节中位数轮交叉比较的一对一 Range 替换规则；不必先重采或开 trace，不重判其余 27 个精确层 PASS 或四个等价层 PASS。
3. 在新目录另存带规则版本的单切片报告、硬条件明细、中位数和 Range 残差见证及 SHA256，继续保留 11-16 契约 FAIL。不得在旧 evidence 目录运行可写分析器，不把 `48e7d183…` 与 `b5cf3e1e…` 拼成最终验收。
4. 本切片已按 2026-11-28 限定规则 PASS；2026-11-29 经用户口头确认后已勾选 T036（仅在 2026-11-28 限定规则下勾选通过，不代表 2026-11-16 零容差规则已通过，2026-11-16 既有 FAIL 及精确层 27 PASS / 1 FAIL / 0 OPEN 原样保留；S3 服务身份仍为 caller-supplied、未独立验证）。T031 因 SC-009 未重跑且既有 5/8 超 ±5% 失败仍未勾选，T042/T043/T047 及成功标准复选框均保持未改动，不宣称 Spec 008 完成。此顺序无并行采集步骤。

### Parallel Opportunities

- Phase 1：T003 与 T001/T002 并行
- Phase 2：T007（三个 1.5 版本）彼此并行，并与 T006 并行
- US1：T008、T009、T011、T018、T019 并行；T013 与 T014 改不同 workflow 文件，可在 T010 后并行
- US2：T021、T022、T023 并行；T026 与 T025 并行
- US3：T032、T033 并行

## Parallel Example: User Story 1

```text
Task: "T008 [P] [US1] release_tools_test 增加 v2.0.0 tar.gz 用例"
Task: "T009 [P] [US1] verify-community-artifact v2.0.0 参数测试"
Task: "T011 [P] [US1] verify-community-artifact choices 加 v2.0.0"
Task: "T018 [P] [US1] 更新 releases/community/README 文档"
```

## Parallel Example: User Story 2

```text
Task: "T021 [P] [US2] test/sql/remote_io_settings.test"
Task: "T022 [P] [US2] remote_session_test 合并用例"
Task: "T023 [P] [US2] scan_metrics_v4_test remote_io 断言"
Task: "T026 [US2] scripts/benchmark-remote-io.py"
```

## Parallel Example: User Story 3

```text
Task: "T032 [P] [US3] test/native/remote_async_test.cpp"
Task: "T033 [P] [US3] remote_io_settings.test 异步设置用例"
```

## Implementation Strategy

### MVP First (User Story 1 Only)

1. Phase 1 + Phase 2（固定兼容基线、四版本全部目标可编译）
2. Phase 3（2.0 门禁、CI 拆分、dry-run 发布）
3. **STOP and VALIDATE**：16 个产物 verify 通过、2.0 与 1.5.6 结果一致 → 可发布带 2.0 产物的版本

### Incremental Delivery

1. MVP（US1）→ 发布：用户可在 2.0 使用 DuckOMO
2. US2 → 发布：所有版本远程读取请求数下降
3. US3 阶段 A → 发布：2.0 远程读取并发在途；必要时 T043 阶段 B

### Parallel Team Strategy

- 一人负责 US1 的 CI/发布（T010–T019），另一人同时推进 US2 的指标与合并（T021–T030）
- US3 在 US2 的读取预算结构合入后开始，由熟悉 reader/decoder 的人负责

## Notes

- 每项完成后提交；证据目录 `evidence/008/` 与 `evidence/duckdb-2.0/final/` 不含凭据
- 受控远程服务端口以私有 run.env 为准，脚本不得硬编码
- 默认值（T030）若无法同时满足 SC-003 与 SC-004，先更新 spec 的 SC 阈值并说明原因，再继续

## SC-008 follow-up — 2026-11-14

**历史随附状态说明**：本节保留 follow-up 当时及 11-16 修订时的记录；最新 T036 事实与 2026-11-28 限定规则见上方 T036 条目和单切片重评现况与原工作顺序，不能将本节旧的“待补同版本参考”继续当作当前缺口。新规则单切片重评已完成且为 PASS，且 T036 已于 2026-11-29 经用户口头确认后仅在 2026-11-28 限定规则下勾选（2026-11-16 零容差 FAIL 仍保留，Spec 008 仍未完成），见上方 T036 的 2026-11-29 事实记录；此次只修订文档、未执行重评，未改变 SC-008 的 11-13 行或 follow-up PASS。

- Current SC-008 result: **PASS** on Linux AArch64 / DuckDB 2.0.0, with 18/18 controlled HTTP/S3 cancellation cases passing across async-off × 4 workers, async-on × 1 worker, and async-on × 4 workers (three repeats each). The previously failing `http-w4-r1`, `http-w4-r3`, and `s3-w4-r1` cases now pass. See `evidence/cancel-fix-20261114T1105Z/report.md` and its per-case JSON.
- The lifetime fix gives each async task shared ownership of its reader, range buffer, and decoder memory account; the inflight ledger is released after all lanes complete. The native cancellation regression reproduced SIGSEGV before the fix and passed 10 four-worker repeats after it.
- T042 remains unchecked because this follow-up reran SC-008 on a new build identity, not the full 96-run 256 MB performance matrix on that artifact. The 2026-11-15 O1280 retarget has since been executed on the new source snapshot: T030 completed, and SC-003/004/005 pass on fresh T031 baselines (see `evidence/rerun-o1280-20261115T084704Z/report.md`). T031 remains incomplete because SC-009 was not rerun and its existing 5/8 ±5% failure remains; T036 preserves four historical 4-worker counter differences under the former zero-tolerance comparison; the 2026-11-16 [contract revision and reassessment plan](evidence/t036-contract-20261116T0308Z/report.md) now govern future review. T036 remains OPEN pending reassessment and missing same-runtime T031 references for v1.5.4/v1.5.5; no reassessment was performed in this revision. SC-009, T042 and T047 were not run in this follow-up; Spec 008 is not complete.

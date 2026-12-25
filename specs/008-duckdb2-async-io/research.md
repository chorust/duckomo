# Research: DuckDB 2.0 正式支持、远程读取请求合并与异步 I/O

依据：三份只读调研（OM 读模式、2.0 异步 API、CI/发布路径，2026-10-23，模型 grok-4.7 medium）与 [2.0 评估](../../docs/duckdb-2.0-evaluation.md)。上游源码 `build/official-matrix/v2.0.0/source/duckdb`（tag v2.0.0 `d54cbbe3df`）。行号为调研时快照。

## R1. 2.0 构建与 API 兼容

- **Decision**: 沿用 `src/compat/duckdb_api.{hpp,cpp}` 以 `DUCKOMO_DUCKDB_API_GENERATION` 分支，一份源码同时编译 1.5.x 与 2.0；把评估阶段已验证的改动（函数签名/catalog、Identifier 大小写、`SetChildCardinality`、native 测试 `Fetch`/静态注册/`link_extension_libraries`、CLI tar.gz）作为本特性第一批提交。
- **Rationale**: 已在 1.5.4/1.5.6/2.0 通过 21 SQL 用例、48 项远程与 native 检查；分支数量可控。
- **Alternatives**: 独立 2.0 分支（维护双份代码，拒绝）；只支持 2.0（违反"继续发布 1.5.x"假设，拒绝）。
- **补充**：`read_om.cpp` 其余 `SetCardinality` 调用点（约 2956、3027–3048、3337、3348、3673 行与 `raw_scan.cpp`）仍是 deprecated 写法，需逐个改用兼容包装，避免同类子向量长度问题。

## R2. 版本清单与 CI 工具链

- **Decision**:
  - 2.0 pair 继续放在独立清单 `test/data/engine-compatibility/version-matrix.json`，升级 `release_state` 为 `target`。该 pair 的 `extension_ci_tools.commit` 保持等于本地子模块 HEAD（`b777c70…`）：`scripts/version_matrix.py` `build_pair` 要求二者相等，而本地 CMake 构建只把它计入构建身份、不使用其 workflow。CI 工具链另记在新增可选字段 `ci_toolchain`（ref `v2.0-cyanoptera`、commit `b8d325c37e82160886579880707493bd358c0e62`、vcpkg `cd61e1e2…`），不进入 build_id。不并入 `test/data/grids/version-matrix.json`（`audit-grid-version-matrix.py`、`fetch-region-runtime.py`、`version_matrix_test.py` 都断言其恰好为三版 1.5）。
  - `community-build.yml` 与 `release.yml` 各拆成 1.5 job（`v1.5-variegata` / pin `3fd6109…`）与 2.0 job（pin `b8d325c3…`），verify/publish 依赖两者。原因：`workflow_call` 的 `uses:` 不能矩阵化。
  - 2.0 vcpkg commit `cd61e1e26a038e82d6550a3ebbe0fbbfe7da78e3`（community-extensions main 对 2.0 的取值）。
  - 发布平台沿用 1.5.6：linux_amd64、linux_arm64、osx_amd64、osx_arm64；2.0 中 `osx_amd64` 是 opt-in，必须传 `opt_in_archs: osx_amd64`。2.0 矩阵无 `windows_amd64_rtools`，exclude 列表按 2.0 平台名重写。
  - `test/data/release-runtimes.json` 增加 v2.0.0 × 4 平台；`scripts/release_tools.py` 按版本接受 `duckdb-cli-<platform>.tar.gz`；`scripts/verify-community-artifact.py` 的 `--version` choices 与 `scripts/build-version.sh` 位置参数正则加入 v2.0.0。
  - 其余 3 个平台的官方 CLI/HTTPFS SHA256 由 `fetch-runtime` 首次下载后冻结进清单。
- **Rationale**: 与社区工具链一致；不打破 1.5 清单的既有断言。
- **Alternatives**: 跟随浮动分支名 `v2.0-cyanoptera`（发布不可复现，仅日常 CI 可接受；发布用 pin）；2.0 单独 workflow 文件（可行，但 verify/publish 汇总更复杂）。
- **未决风险**：社区 main 注释仍写 alpha；2.0 `osx_amd64` 在 `macos-15` 交叉构建，与本仓库 `macos-15-intel` verify runner 的兼容性需 CI 实跑确认；2.0 是否仍跳过 linux_arm64 测试以首次 CI 日志为准。社区登记（`community/duckomo/description.yml.in`）是否切到 2.0 属发布决策，计划中默认**不改登记**，只在 release 产出 2.0 资产。

## R3. 请求次数来源与合并

- **事实**：`DecodeSelection` 默认 `io_size_merge=512`、`io_size_max=65536`（`src/include/duckomo/reader.hpp:54-64`），read_om 全扫调用点未覆盖（`src/scan/read_om.cpp:3529-3533`）。官方 OM C 解码器按"间隙 ≤ io_size_merge 且总长 ≤ io_size_max"合并相邻 chunk（`om_decoder.c:470-477, 640`）。v3 LUT 以 64 个地址为一块。实测平均 356 字节/请求，与"间隙常大于 512，几乎不合并"一致（推断）。
- **Decision**: 合并在解码器规划层完成：为**远程**读取提供两个会话设置并传给 `DecodeSelection` 与元数据/坐标读取：
  - `duckomo_remote_merge_gap`（字节，默认待校准，候选 64 KiB；`0` 或关闭开关时退回 512）
  - `duckomo_remote_max_request`（字节，默认待校准，候选 4 MiB；下限 512，且需 ≥ LUT chunk 长度）
  - `duckomo_remote_merge`（BOOLEAN，默认 true；false 时使用 512/65536，复现当前基线）
  本地文件始终使用 512/65536。
- **Rationale**: 不新增合并层，复用官方规划器的正确性；改动面小；1.5.x 与 2.0 同时受益。
- **Alternatives**: 在 `ReadAtFile` 之上另建读计划合并器（可精确区分有用/间隙字节，但需提前枚举范围，而 data 范围要在 index 解压后才知道，复杂度高，暂不采用）。
- **默认值校准**：2026-10-23 原计划先拆分历史对象的约 11,592 次请求，再扫 gap/max；该数字保留为历史背景。按 2026-11-15 决定，现行校准改在当前公开 O1280（2,482,560 bytes，SHA256 `2e8279f8bd12052ba5be5a0bcba2293dc4316097e434d6691f9e6711249e1fd3`，完整身份见 [spec.md](spec.md#固定输入与基线2026-11-15-修订)）上，用当前工作树含 cancel-fix 的新构建重新测 merge-off 请求/服务端字节基线并拆分 index/data，再对全扫与局部空间选择扫参，取满足 SC-003/SC-004 的最小 gap/max；S3 单 worker 耗时基线也须重测。11-13 的 gap=4096/max_request=16384 仅为旧构建诊断候选，不追认为门禁通过或现行默认值；待执行范围见 [重跑计划](evidence/retarget-o1280-20261115T0834Z/report.md)。若 index 请求占主导，另需评估 index 读的合并（同一参数控制 `next_index_read`）。
- **读放大可观测（FR-011）**：解码器内合并后，逻辑与物理字节一起增大，因此必须另计"有用字节"。data 读的有用字节 = 本 batch 选择所需 chunk 的 [起点, 终点) 长度之和。chunk 边界来自已解压 LUT：解码器正是用相邻 chunk 的绝对偏移决定数据范围（`om_decoder.c:640`），且 index 缓冲在 reader 持有的 `OmDecoderState` 中（`om_reader.hpp:239-247`），故 reader 层可得。index/metadata/coordinate 读的有用字节等于其请求长度。该指标对远程扫描为必填，不设 NULL 退路。

## R4. 2.0 表函数异步接口

- **事实**：扫描回调签名不变；通过 `TableFunctionInput` 的 `async_result`、`results_execution_mode`、`interrupt_state` 进出。`AsyncResult::FromTasks(tasks, TaskSchedulerType::ASYNC)` + `data.HandleBlocked(result)`：TASK_EXECUTOR 模式返回 true 且调用方须以空 chunk 返回；SYNCHRONOUS 模式就地执行任务后返回 false。BLOCKED 时 output 必须为空。最后一个任务完成或抛错时恰好回调一次 `InterruptState`；`AsyncExecutionTask` 不感知查询取消。`table_scan.cpp:448-451` 与 `read_single_csv_file.cpp:397-404` 是非 MultiFile 范例。
- **Decision（阶段 A，批内并发）**：read_om 在每个 batch 中把读分为三段：
  1. **plan**：同步取得（或复用）index LUT，枚举当前 index 块内本 batch 需要的 data 范围（已含合并）。
  2. **fetch**：每个范围一个 `AsyncTask`，写入任务私有缓冲，`GetIOSize` 返回字节数，交给 ASYNC 池；`HandleBlocked` 后以空 chunk 返回，本地状态标记"I/O 已提交"。
  3. **decode**：恢复调用时检查取消，再用已取回缓冲驱动解码并输出 chunk。
  需要把 `OmV3Reader::DecodeSelection` 拆成"规划/喂入缓冲/解码"三步 API（当前严格交替 index→read→data→read→decode，`src/om/reader.cpp:370-435`）。
- **Decision（阶段 B，跨 batch 预取，可选）**：仅当阶段 A 未达 SC-006 时实施：每 worker 自建 `TaskExecutor(ASYNC)` 与 `ManagedAsyncMemoryGovernor`，在解码当前 batch 时预取下一 batch，析构 `CancelAndDrain`，用无任务 BLOCKED 停车。
- **Rationale**: 阶段 A 只依赖公开的表函数协议，生命周期简单（一次提交、一次恢复）；阶段 B 才引入内存治理与流水线。
- **Alternatives**: 伪装成 MultiFile 读取器以复用 `ScanReadAhead`（单对象语义不符、改动大，拒绝）；仅调大 `async_threads`（无效，read_om 不返回 async_result）。
- **1.5.x**：编译期关闭异步，始终同步路径；设置可读写但报告 `applied=false`。

## R5. 远程句柄并发安全

- **事实**：当前打开标志 `READ | DIRECT_IO | DISABLE_LOGGING` + `NO_CACHING`，无 `FILE_FLAGS_PARALLEL_ACCESS`（`src/om/remote_file.cpp:187-189`）。HTTPFS 在 `PARALLEL_ACCESS` 下 range 请求直写调用者缓冲、仅锁更新句柄字段；仅 DIRECT_IO 时不加锁更新字段，存在数据竞争。
- **Decision**: 2.0 异步路径对远程句柄追加 `FILE_FLAGS_PARALLEL_ACCESS`，一个 worker 一个句柄、多个在途范围；以 TSan/并发测试验证。若验证失败，改为每 worker 小型句柄池（每个在途槽一个句柄，各自校验对象身份）。
- **Rationale**: 与 DuckDB 自身并行读者（caching FS、CSV、数据库文件）一致，避免重复 HEAD 与身份校验。
- **未知**：HTTPFS `TryRangeRequest` 内部客户端缓存在 parallel 标志下是否有其他共享可变状态，需并发测试与 sanitizer 证实；本地文件路径不变（`pread` 本已安全）。

## R6. 内存与并发上限

- **Decision**: 阶段 A 就必须内存自适应（FR-013，不依赖条件阶段 B）。每 worker 每次提交前按缓冲管理器已用/上限计算剩余内存：在途字节上限 = `min(duckomo_async_max_inflight × duckomo_remote_max_request, 剩余内存 / (4 × worker 数))`；剩余内存低于 `memory_limit` 的 1/8 时在途请求降为 1，压力解除后恢复。在途字节计入现有 `ScanMemoryAccount`（新组件 `RemoteInflight`），当前上限输出到指标 `inflight_budget_bytes`。阶段 B 若实施，改用 `ManagedAsyncMemoryGovernor` 的预算作为同一上限。
- **Rationale**: 缓冲管理器用量在两版引擎都可读，实现简单，足以满足 US3 场景 2 与 SC-007；内存治理器仅在需要流水线预取时引入。
- **Alternatives**: 只用固定在途上限（不满足"内存紧张时收缩"，拒绝）；阶段 A 就引入内存治理器（需自建 TemporaryMemoryState 生命周期，归入阶段 B）。

## R7. 验证与基准

- **Decision**: 把一次性的 `build/duckdb-2-evaluation/real-benchmark.py` 提升为仓库脚本 `scripts/benchmark-remote-io.py`：参数化端点、对象清单、版本运行时、模式（merge on/off、async on/off）与查询集合（全扫、局部选择、坐标-only、polygon、nearest），断点续跑，输出中位数、请求数、发送字节、有用字节、峰值 RSS、在途峰值。受控 loopback 服务沿用 `scripts/setup-remote-fixtures.py`；真实云端点使用公开 Open-Meteo 对象（`s3://openmeteo/...`，见 `test/data/grids/sample-manifest.json`），只读、匿名访问。
- **Rationale**: 满足 FR-017/FR-018，且基准可在 CI 外复现。

## R8. T036 并发同步路径判据（2026-11-16）

**历史研究快照**：以下记录 11-16 选定分层时的依据与缺口，后续已有四个等价层 PASS 和精确层 27 PASS / 1 FAIL；不将本节旧的待补证据当作当前待办。2026-11-28 唯一限定修订及证据边界见 R9。

- **Decision**: 按 [spec.md 的 T036 契约](spec.md#t036-同步路径验收契约2026-11-16-修订) 固定分层：1-worker 及原精确切片保留中位数零容差；原四个 4-worker full 切片保留覆盖，在三轮同版本同配置、同源码/产物的 T031 参考上，以完整 opt-in trace 证明双向同 task/window、同 decoder chunk/index range 的 worker-local cache-hit 等价。物理相同项按次数精确抵消，剩余每个读须消耗一个对侧同逻辑键 hit，计量差按请求次数和字节精确守恒；结果、async-off、206 与 body 对齐为共同硬条件。只接受已观测的单 decoder range、未 merge、4096-byte read-ahead；不以 planned cache 或任意读放大豁免残差。trace 默认仍关闭。
- **Rationale**: [逐 Range 证据](evidence/t036-trace-20261115T131220Z/report.md) 记录 18 次扫描、17,939 条 client/service Range 多重集精确对齐，全部结果哈希一致。12 组逐轮对照只有一组 Range 多重集完全相同，且是跨版本参考；双向 16/17 个独有 Range 全有对侧同 task/window 的 cache-hit 候选，未见 merge。两个同版本切片中位数差仍为 0/+16（v1.5.6 S3）、0/+27（v2.0.0 HTTP），旧 +1/+4,101、+1/+4,117、+0/+16 未固定复现；证据支持 worker 调度下本地缓存与 read-ahead 边界波动。1-worker trace 开关对照结果、840 个应用请求及服务端 Range 多重集一致，但此观测对照不替代完整 T036 验收。
- **Alternatives**: 只验 1-worker 会移除实际发生波动的配置；单纯放宽请求/字节容差没有稳定差值可提供界限；全量保持 4-worker 中位数零容差不能区分已观测的 cache-hit 等价。选定规则逐读解释残差并保持硬条件，不采用数值容差。
- **Evidence limits**: v1.5.4/v1.5.5 的 trace 对照实际是 v1.5.6 S3（`same_runtime_reference=false`）；唯一精确组也不能作同版本证明。旧 rerun 的这两个版本其余精确切片同样使用跨版本参考。现有分析只给候选见证，未检验新契约的完整 L 键、单次消耗和逐 phase 守恒；重复 tuple 不具备服务端 request ID→worker 唯一映射，规则仅依赖多重集与 client scope。旧零容差失败保留；后续可复用范围、参考补跑和构建身份边界见 [修订报告与重评计划](evidence/t036-contract-20261116T0308Z/report.md)。本次未执行重评、未构建/重跑、未勾选。

## R9. T036 HTTP16 单切片字节中位数规则（2026-11-28）

- **Decision**: 仅 v1.5.6 / HTTP / full / 4-worker 精确层切片，服务端成功 Range GET 数与应用 requests 的三轮中位数差仍为 0；双方三轮全部满足 spec 第 1 条共同硬条件后，应用 physical bytes 与服务端成功 GET body bytes 的三轮中位数分别允许 |差| ≤16 bytes。非零字节差在全部字节中位数轮交叉比较中，按完整 Range 起止 tuple 与重复次数抵消后每侧须恰余一个请求，以一对一替换解释，次数净差 0、body 长度净差等于字节中位数差。该切片不移入等价层、不强制新增 client range trace；其余 27 个精确层切片仍零容差，四个等价层切片算法不变。固定规则见 [spec 第 2 条](spec.md#t036-同步路径验收契约2026-11-16-修订)。
- **Rationale**: 用户只授权本切片字节容差。[既有 exact 报告](evidence/t036-exact-20261128T122510Z/report.md) 记录请求中位数差 0、字节差 −16；[既有离线诊断](evidence/t036-http16-diag-20261128T130531Z/report.md) 记录全部四种字节中位数轮交叉比较均为 T036 独有 `bytes=2287595-2291704`（4,110 B）对 T031 独有 `bytes=2287348-2291473`（4,126 B），其余 996 个 Range 一致。此次仅引用事实，足够安排后续离线应用规则，不必先重采或开启 trace。
- **Alternatives considered**: 将此切片改入等价层、放宽请求数、将字节容差扩散到其余切片均超出授权，未采用；本次没有增加产品修复、默认参数调整或 client trace 先决条件。
- **Evidence limits**: 多重集字节算术不证明 worker/task 规划机制的代码级根因；失败/未完成请求、非 206、body 长度不符及应用/服务端计数不一致仍不能被容差豁免。`b5cf3e1e…` 上 2026-11-16 契约的精确层 **27 PASS / 1 FAIL（0/−16）** 继续保留，未在本会话重评或改判；四个等价层 PASS 和其余 27 个精确层 PASS 均不重判。旧“28 exact PASS”仅适用旧参考关系；历史四项零容差 OPEN 保留；`48e7d183…` 不与当前/trace 身份拼接。
- **Next phase**: [新报告与不执行的重评计划](evidence/t036-http16-relax-20261128T133412Z/report.md) 固定为身份/输入 → 六轮硬条件 → 仅本切片中位数及 Range 对照 → 独立新报告 → 材料审阅。即使新规则下通过也不自动勾选 T036，不自动宣称 008 完成；T031/T036/T042/T043/T047 未勾选，SC-009 的 5/8 ±5% 失败及 SC-008 历史行/follow-up PASS 分段保持。

## Addendum — SC-006 relax (2026-11-05)

阶段 B 的「未达 SC-006 才做跨批预取」前提仍成立：批内异步未达 ≥20%。跨批窗口与 range 复用已落地并消除请求爆炸，但在 DuckDB 拉取扫描模型下仍无法稳定实现批间 I/O·decode 重叠，全量顺序扫描 peak in-flight 常为 1，默认 async 约 ~0%。负责人决定将 SC-006 吞吐硬门禁标为 **relaxed / won’t meet ≥20%**，以结果一致性与实测证据收口；T043 真正 overlap 保持未勾选。详见 `evidence/008/performance-gates/report.md`。

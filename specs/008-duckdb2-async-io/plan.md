# Implementation Plan: DuckDB 2.0 正式支持、远程读取请求合并与异步 I/O

**Branch**: `008-duckdb2-async-io`（规格目录；当前未切换 git 分支） | **Date**: 2026-10-23 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/008-duckdb2-async-io/spec.md`

## Summary

把实验性的 DuckDB 2.0 兼容变为正式支持：提交已验证的兼容改动，2.0 产物进入日常 CI 与 tag 发布（1.5 与 2.0 拆分工具链 job）。远程读取慢的主因是请求过碎（历史 4,087,256-byte O1280 全扫约 11,592 次、约 356 B/次；仅作背景，不是新对象基线），因此分两步优化：

1. **请求合并**：把官方 OM 解码器已有的 `io_size_merge`/`io_size_max` 暴露为远程专用会话设置并校准默认值，1.5.x 与 2.0 同时受益。
2. **2.0 异步 I/O**：read_om 通过 2.0 表函数的 `AsyncResult`/`HandleBlocked` 协议，把每个 batch 的合并后范围作为 ASYNC 池任务并发获取，再恢复解码；必要时再做跨 batch 预取与内存治理。

依据见 [research.md](research.md)。

**固定输入修订（2026-11-15 负责人决定）**：SC-003/004/005 改用当前公开 `s3://openmeteo/data/ecmwf_ifs/static/HSURF.om`（2,482,560 bytes，SHA256 `2e8279f8bd12052ba5be5a0bcba2293dc4316097e434d6691f9e6711249e1fd3`；完整身份见 [spec.md](spec.md#固定输入与基线2026-11-15-修订)）。历史 4,087,256-byte / `ac6564551b14…` 固定件不再要求找回，其记录保留。以 `linux_arm64` 为主，使用当前工作树（含 cancel-fix）重新构建的各版本产物，在受控 HTTP/S3 上重新建立 merge-off 请求数、服务端发送字节、S3 单 worker 全扫耗时基线；不得复用历史约 11,592 次 / 15.8 秒或追认 11-13 诊断通过。后续执行顺序为 **身份核对与新构建 → T030 扫参 → T031 默认 merge off/on 与跨版本回归 → T036 同步路径对照新的 merge-final**；记录对象与扩展 SHA256，保存到新的重跑证据目录。详见 [修订说明与重跑计划](evidence/retarget-o1280-20261115T0834Z/report.md)。本次只改契约和计划，未构建、未重跑、未变更勾选；SC-009 仍 fail，本计划不重跑该项。

## T036 契约修订与重评计划（2026-11-16）

**历史计划快照**：本节保留 2026-11-16 修订时的判据与补证顺序；其中同版本参考补齐及四个等价层重评后来已有 PASS，精确层后来已有 27 PASS / 1 FAIL，不再作为本轮待执行指令。**2026-11-28 现行限定修订与下一步计划见下一节**；本轮仅允许对 v1.5.6/HTTP/full/4-worker 写入字节中位数 |差| ≤16 规则，不重判其他切片。

2026-11-16 修订时采用 [spec.md 的 T036 同步路径验收契约](spec.md#t036-同步路径验收契约2026-11-16-修订)：全部 1-worker 及原精确切片保留三轮中位数零容差；仅原四个 4-worker full 切片使用逐轮双向同 task/window、同逻辑键的 worker-local cache-hit 等价。三对固定 repeat 配对必须全部解释完残差，结果哈希、async-off、206 body、应用/服务端计量及重复项多重集仍为硬条件。trace 在该层双方必须显式开启，产品默认仍关闭；无需把重复 offset/length 的服务端 request ID 唯一分配给 worker。此决定不缩减 4-worker 覆盖，也不引入计数容差。

后续重评按下列依赖执行；本次只修订文档，以下步骤均未执行：

1. **冻结重评输入与资格清单**：在新证据目录登记 32 个切片的固定判定层、三轮目标/参考 run_id、真实 reference_runtime、源码/产物/对象/查询 SHA256、实测默认参数及服务端隔离边界。引用旧证据只读；不能以切片名字或 `slice_role` 推断同版本。不同源码快照或扩展身份不得合并成单一最终验收。
2. **先处理已有 trace 可复用范围**：`t036-trace-20261115T131220Z` 的 v1.5.6/S3/full/4-worker 与 v2.0.0/HTTP/full/4-worker 各有三对同版本同构建目标/参考，可在后续会话用原始 gzip trace 与服务端日志离线重评，不必先重跑这些扫描。现有 `analysis.json` 只证明其旧分析检查与 cache-hit 候选，尚须按新逻辑键、重复次数、单次见证消耗、read-ahead 和差值守恒重新生成审阅材料；不能直接把旧 `all_checks_pass` 当成新结论。
3. **补齐同版本参考后再处理 v1.5.4/v1.5.5**：这两个 S3/full/4-worker 目标各有三轮 trace，但实际参考均为 v1.5.6，当前不能重评为满足新契约。后续授权采集时，先各补三轮同版本同配置 T031 merge-on/async-off 参考，共六次；使用与现有目标相同的已记录 trace 构建/官方运行时并核摘要、默认值、查询、服务端身份。任一身份或配置无法保持时，将该切片目标与参考作为新配对重新采集，不能混搭。旧脚本硬编码 S3→v1.5.6，不能直接重用其参考选择逻辑。
4. **保留精确层并核对覆盖**：旧 rerun 的 28 个精确切片仅保留历史结论；其中 v1.5.4/v1.5.5 的其余各七个精确切片也没有同版本 T031 参考，不能沿用旧跨版本零差。v1.5.6/v2.0.0 的其余各七个精确切片可在原 `48e7d183…` 身份内离线重评；与 trace 的 `b5cf3e1e…` 身份分开出具结果。若要形成覆盖当前 trace 源码的完整 T036 结论，仍需另行授权补齐该身份下 28 个精确切片的目标/同版本参考及适用回归证据；不因两个等价切片可复用而宣称全任务完成。
5. **产出可审阅结果后另行决定勾选**：新目录保存资格矩阵、逐轮硬条件、按 L 的逻辑决策次数、精确抵消项、双向残差与唯一 hit 见证、重复组歧义、请求/字节/phase 守恒及逐切片结论，列出未满足项和缺证。先审阅再考虑任务状态；不连带勾选 T031/T042/T043/T047。SC-003/004/005 已通过口径、SC-006 relaxed、SC-007 已勾、SC-008 follow-up PASS、SC-009 5/8 超 ±5% 均保持。

完整定义、历史四个差值与证据复用表见 [修订报告](evidence/t036-contract-20261116T0308Z/report.md)。此计划不要求重开 T030、007 plan 或执行产品修复；当前会话未编译、未重跑、未重评、未勾选。

## T036 HTTP16 限定修订与离线重评计划（2026-11-28；本会话不执行）

**现况只读指针（2026-11-29）**：本节及上一节的待重评／未执行／未勾选表述保留为原修订时的计划快照，v1.5.6/HTTP/full/4-worker 已按 2026-11-28 限定规则离线重评为 PASS，且 [tasks.md](tasks.md#phase-5-user-story-3---在-duckdb-20-上让远程读取并发在途-priority-p3) 中 T036 已于 2026-11-29 经用户口头确认后仅在 2026-11-28 限定规则下勾选（不代表 2026-11-16 零容差规则已通过），见 [既有重评报告](evidence/t036-http16-reeval-20261128T144226Z/report.md) 和 [tasks.md 最新事实记录](tasks.md#phase-5-user-story-3---在-duckdb-20-上让远程读取并发在途-priority-p3)；2026-11-16 契约下既有 FAIL 及精确层 27 PASS / 1 FAIL / 0 OPEN、S3 服务身份 caller-supplied 且未独立验证的限制、其余未勾选任务（T031/T042/T043/T047）与成功标准复选框均原样保留，Spec 008 仍未完成，此次未执行重评。

**固定规则**：仅 v1.5.6 / HTTP / full / 4-worker 保留在精确层，三轮服务端成功 Range GET 数与应用 requests 的中位数分别与同版本 T031 参考精确相等（差 0）。双方三轮全部满足 [spec 第 1 条硬条件](spec.md#t036-同步路径验收契约2026-11-16-修订) 后，应用 physical bytes 与服务端成功 GET body bytes 的三轮中位数分别允许 `|median(T036) − median(T031)| ≤ 16 bytes`。非零字节差须在所有字节中位数轮交叉比较中，按完整 Range 起止 tuple 及重复次数抵消后，每侧恰余一个请求，以一对一替换解释；请求数净差 0，长度净差等于字节中位数差。不得归因于失败/未完成请求、非 206、body 长度不符或应用/服务端计数不一致。此层判断不强制新增 client range trace；其余 27 个精确层切片仍全部零容差，四个等价层切片算法不变。

**依据与既有状态**：[t036-exact](evidence/t036-exact-20261128T122510Z/report.md) 在源码 `b5cf3e1e…` 上按 2026-11-16 契约的结论仍为 **27 PASS / 1 FAIL**，唯一 FAIL 是本切片 0/−16；[http16-diag](evidence/t036-http16-diag-20261128T130531Z/report.md) 已记录四种字节中位数轮交叉比较中，T036 独有 `bytes=2287595-2291704`（4,110 B）对 T031 独有 `bytes=2287348-2291473`（4,126 B），其余 996 个 Range 一致。只引用既有事实，不在本轮重算或把 FAIL 改为 PASS。

下一次重评的依赖与产出固定如下，详细输入清单见 [新修订报告](evidence/t036-http16-relax-20261128T133412Z/report.md)：

1. 新建独立 dated 重评目录，登记新规则、既有 exact/diag 只读输入及 SHA256；只选择本切片六轮目标/同版本参考，核对源码、产物、对象、查询、受控 HTTP 服务与配置身份。不能把旧 rerun `48e7d183…` 与当前/trace `b5cf3e1e…` 拼成同一最终验收。
2. 用已有离线材料先核对六轮资格与共同硬条件，再分别应用四项中位数判据，并核对全部字节中位数轮交叉比较的 Range 多重集一对一替换、次数及长度净差守恒。**不必为此次规则应用先重采或开 trace**；缺证保留 OPEN，硬条件失败不以容差豁免。
3. 另存单切片新报告与输入/输出摘要，明确并列旧契约 FAIL 和新规则此次重评结果。脚本、副本及输出仅写新目录并保留 SHA256，不在旧 evidence 目录运行可写分析器。其余 27 个精确层 PASS 及四个等价层 PASS 只引用，不重判。
4. 即使本切片按新规则通过，也不自动勾选 T036；材料审阅须核对身份一致性、证据限制及其余未完成门禁后再决定任务状态。不自动宣称 Spec 008 完成。

本轮仅完成 specify/plan/tasks 契约修订与上述计划，未执行计划。2026-11-15 的四项历史零容差 OPEN 与旧参考关系下“28 exact PASS”原样保留；T031 因 SC-009 未重跑且 5/8 ±5% 失败仍未勾选，T036/T042/T043/T047 未勾选，SC-008 的 11-13 行未勾选及后续 follow-up PASS 分段保留。宪法仍为模板；本修订不引入产品接口、设置或生命周期变更，不需改写 data-model 或 contracts。所有产品门禁状态保持既有记录。

## Technical Context

**Language/Version**: C++17（扩展），C11（OM C 编解码器），Python 3.11（验证/发布脚本），GitHub Actions YAML

**Primary Dependencies**: DuckDB v1.5.4/v1.5.5/v1.5.6 与 v2.0.0（`d54cbbe3df`）；官方 HTTPFS 与 spatial 扩展；open-meteo om-file-format（pin `d8855e41`）；duckdb/extension-ci-tools `v1.5-variegata`（`3fd6109`）与 `v2.0-cyanoptera`（`b8d325c3`）

**Storage**: 只读 OM v3 文件（本地、HTTP/HTTPS、S3）；无持久缓存

**Testing**: DuckDB sqllogictest runner（`test/sql/*.test`）、native 测试（`test/native/*`，含 `official_httpfs_test`、`remote_session_test`）、sanitizer 目标、`scripts/validate-official-httpfs.py` 受控远程验收、Python 工具测试（`test/tools/*_test.py`）、基准脚本

**Target Platform**: 发布 linux_amd64、linux_arm64、osx_amd64、osx_arm64；性能与远程验收以 Linux AArch64 为主

**Project Type**: DuckDB 可加载扩展（库）+ 构建/发布工具

**Performance Goals**: SC-003（请求数 −90%，字节 ≤110%）、SC-004（局部字节 ≤125%）、SC-005（S3 单 worker 全扫 −70%）、SC-006（**relaxed 2026-11-05**：结果一致；原异步再 −20% won’t meet，见 performance-gates）、SC-009（本地无回退 ≤ +5%，2026-12-19 决策 1B 校准至固定本地 O1280）

**Constraints**: 结果与 1.5.6 相同；错误分类与凭据脱敏不变；DIRECT_IO、禁止整体下载、对象身份校验不变；内存受查询账本约束（SC-007）；取消 1 s 内结束（SC-008）

**Scale/Scope**: 4 个引擎版本 × 4 平台 = 16 个发布产物；单对象数 MB 到数百 MB（如 354 MB 的 ECMWF 温度 chunk）

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-check after Phase 1 design.*

`.specify/memory/constitution.md` 仍是未填写的模板，没有可执行的原则或门禁。本计划改用项目已有的工作约定作为检查项（来源：`.specify/memory/roadmap.md`、`docs/official-httpfs.md`、`docs/duckdb-2.0-evaluation.md`）：

| 约定 | 本计划 | 状态 |
|---|---|---|
| 每个产物只对应一个引擎版本，官方运行时按 SHA256 固定 | 2.0 独立 pair 与 runtime 条目；发布前逐一 verify | PASS |
| 结论必须有证据，不外推上游数字 | 所有 SC 以本项目基准验证；云端与 loopback 分开报告 | PASS |
| 不引入自有远程缓存，保持官方 HTTPFS 策略 | 合并在解码器规划层；异步只改并发，不缓存 | PASS |
| 1.5 清单断言不被破坏 | 2.0 不并入 `test/data/grids/version-matrix.json` | PASS |
| 凭据与签名 URL 不入日志/证据 | 指标只含计数；基准沿用私有 run.env | PASS |

**Post-design re-check**：Phase 1 产物（settings/metrics/release 契约、数据模型）未引入新的违背项。建议另行用 `$speckit-constitution` 正式落地项目宪法。

## Project Structure

### Documentation (this feature)

```text
specs/008-duckdb2-async-io/
├── plan.md
├── research.md
├── data-model.md
├── quickstart.md
├── contracts/
│   ├── settings.md
│   ├── metrics.md
│   └── release.md
├── checklists/requirements.md
└── tasks.md             # 由 $speckit-tasks 生成
```

### Source Code (repository root)

```text
src/
├── compat/duckdb_api.cpp           # 1.5/2.0 兼容包装（扩充 SetCardinality 等）
├── include/duckomo/
│   ├── compat/duckdb_api.hpp
│   ├── reader.hpp                  # DecodeSelection 拆分为 plan / fetch / decode
│   ├── read_at_file.hpp            # 异步读取接口（2.0）
│   ├── remote_file.hpp
│   └── metrics.hpp                 # remote_io 指标
├── om/
│   ├── reader.cpp                  # 合并参数传递、分阶段解码
│   ├── metadata.cpp                # 元数据/坐标读取使用远程合并参数
│   └── remote_file.cpp             # PARALLEL_ACCESS、在途请求、内存账本
├── scan/read_om.cpp                # 设置读取、AsyncResult/HandleBlocked 集成
└── om_extension.cpp                # 注册新会话设置

test/
├── sql/remote_io_settings.test     # 设置校验、本地无影响
├── native/remote_async_test.cpp    # 并发/取消/错误一致性（2.0）
├── native/official_httpfs_test.cpp
├── CMakeLists.txt
└── data/engine-compatibility/version-matrix.json

scripts/
├── benchmark-remote-io.py          # 由一次性脚本提升
├── release_tools.py                # tar.gz CLI、2.0 版本组
├── verify-community-artifact.py
├── build-version.sh
└── version_matrix.py

.github/workflows/
├── community-build.yml             # build-1-5 / build-2-0 拆分
└── release.yml                     # 同上

test/data/release-runtimes.json
docs/{releases.md,community-extensions.md,duckdb-2.0-evaluation.md,official-httpfs.md}
README.md / README.en.md
```

**Structure Decision**: 沿用现有单扩展仓库结构；新增一个 SQL 测试、一个 native 测试和一个基准脚本，其余为既有文件修改。

## Delivery Phases

| 阶段 | 内容 | 退出门禁 |
|---|---|---|
| P1-a 兼容提交 | 提交评估期改动；清理剩余 `SetCardinality`；1.5.4/1.5.5/1.5.6/2.0 全量回归与 sanitizer；最终源码重建 2.0 pair 并重算 build_id | SC-002 |
| P1-b CI/发布 | workflow 拆分、release-runtimes 增加 2.0、release_tools/verify/build-version 更新、三平台 SHA 冻结、文档与 README 更新；dry-run 发布 | SC-001 |
| P2 请求合并 | 指标拆分 index/data；会话设置与校验；扫参校准默认值；有用/间隙字节指标；基准脚本入库 | SC-003、SC-004、SC-005、SC-009 |
| P3-a 批内异步 | Reader 三段式 API；read_om 接入 HandleBlocked；PARALLEL_ACCESS 或句柄池；随剩余内存收缩的在途预算与内存账本；版本不匹配、取消/错误一致性测试 | SC-006（正确性；≥20% 已 relaxed）、SC-007、SC-008 |
| P3-b 跨批预取（条件） | 已实现实验有界窗口 + 跨批 range 复用；**批间 I/O·decode overlap 未实现**（DuckDB 拉取模型限制）；≥20% 吞吐不再作为本阶段退出门禁 | SC-006（relaxed）、SC-007 |
| 收尾 | 真实云端点测量（FR-018）；评估文档改为正式支持；roadmap 更新 | 全部 SC |

P2 不依赖 P1-b，可与之并行；P3 依赖 P1-a 与 P2。

## Risks

| 风险 | 缓解 |
|---|---|
| 请求以 index 读为主，调大 data 合并无效 | P2 第一步先拆分 phase_requests，再决定是否同时放大 index 合并 |
| 合并读入大量间隙，局部查询变慢 | gap 上限 + SC-004 门禁；默认值以扫参数据选定 |
| HTTPFS 并发读共享状态问题 | TSan + 并发测试；失败则改句柄池 |
| 本地构建身份校验要求清单的 extension-ci-tools commit 等于子模块 HEAD | 清单该字段保持子模块值；CI 工具链另记 `ci_toolchain` 字段（research R2） |
| 2.0 工具链 osx_amd64 交叉构建与 verify runner 不兼容 | dry-run 首跑确认；必要时 2.0 暂缺该平台并在发布记录说明 |
| 社区 main 仍有 alpha 遗留 | 发布 pin 固定提交；登记文件本特性不改 |

## Complexity Tracking

无宪法违背项需要说明。唯一新增的结构复杂度是 Reader 三段式 API（P3-a），由异步协议要求"先提交 I/O、后恢复解码"决定；同步路径复用同一三段式按顺序执行，避免维护两套解码流程。

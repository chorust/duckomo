# Feature Specification: DuckDB 2.0 正式支持、远程读取请求合并与异步 I/O

**Feature Branch**: `main`（仅规格，未切换分支）

**Created**: 2026-10-23

**Status**: Draft

**Input**: User description: "支持2.0 同时CI增加duckdb 2.0插件的发布，实现合并请求， 以及针对2.0的异步I/O 提供支持和优化"

## 背景

2026-10-23 的实验评估（[docs/duckdb-2.0-evaluation.md](../../docs/duckdb-2.0-evaluation.md)）表明：

- DuckOMO 已能在 DuckDB 2.0 上本地编译并通过 SQL、受控远程（48 项）与取消/隔离检查，但改动未提交，没有 2.0 发布产物，CI 和支持矩阵只覆盖 1.5.4–1.5.6。
- 在当时的固定真实对象（ECMWF O1280 地形，4,087,256 字节；现为历史对象）上，升级到 2.0 对远程读取**没有提速**：两版本请求数与字节完全相同。
- 远程耗时由请求数量主导：读完该对象需约 11,592 次范围请求（平均约 356 字节/次）。单 worker 下 loopback HTTP 约 6.4 秒、S3 约 15.8 秒，本地仅 0.17 秒。

本特性把实验性兼容变为正式支持，并通过"减少请求次数"和"让请求并发在途"两条路径改善远程读取。

## User Scenarios & Testing *(mandatory)*

### User Story 1 - 在 DuckDB 2.0 上安装并使用 DuckOMO (Priority: P1)

使用 DuckDB 2.0 的用户希望像在 1.5.x 上一样，通过标准发布渠道获取与 2.0 匹配的 DuckOMO 扩展，加载后所有现有查询（read_om、区域统计、nearest/bilinear 采样、网格信息、远程 HTTP/HTTPS/S3 读取）照常工作、结果不变。

**Why this priority**: 没有可安装的 2.0 产物，用户无法在新版引擎上使用 DuckOMO；这是其余优化能交付到用户手里的前提。

**Independent Test**: 从 CI 发布产物（不是本地编译）取得 2.0 扩展，在对应官方 DuckDB 2.0 运行时上加载，跑完整回归与受控远程验收，结果与 1.5.6 同查询一致。

**Acceptance Scenarios**:

1. **Given** 一个打了发布标签的版本，**When** CI 发布流程运行，**Then** 同时产出 1.5.4、1.5.5、1.5.6 与 2.0.0 各自匹配的扩展产物，且每个产物都在对应官方引擎上通过加载与运行时检查。
2. **Given** 用户使用 DuckDB 2.0，**When** 加载 2.0 产物并执行现有文档中的查询，**Then** 结果与 1.5.6 同查询一致，SQL 接口、参数、返回列与错误类别不变。
3. **Given** 用户误用 1.5.x 产物加载到 2.0（或反之），**When** 尝试加载，**Then** 得到明确的版本不匹配提示，而不是崩溃或错误结果。
4. **Given** 维护者提交代码，**When** 日常 CI 运行，**Then** 2.0 与所有 1.5.x 版本都编译并通过回归；任一版本失败都会阻止合并。

---

### User Story 2 - 远程读取时显著减少请求次数 (Priority: P2)

从 HTTP/HTTPS/S3 读取 OM 文件的用户，希望同样的查询发出的请求大幅减少，从而在高延迟对象存储上更快完成，同时不明显多读无用数据。

**Why this priority**: 实测远程耗时主要来自小请求的往返次数。减少请求次数不依赖引擎版本，1.5.x 与 2.0 用户都能受益，且风险低于异步改造。

**Independent Test**: 在受控远程服务上对固定真实对象执行全扫与局部选择查询，比较服务端记录的请求数、发送字节、耗时与结果，开启/关闭该能力各测一次。

**Acceptance Scenarios**:

1. **Given** 固定真实对象与全扫查询，**When** 通过远程读取，**Then** 服务端请求数相比当前基线显著下降，结果与本地读取完全一致。
2. **Given** 只选择一小块区域或少量时间步的查询，**When** 通过远程读取，**Then** 服务端发送字节不超过当前基线的规定上限，局部读取相对全扫的字节收益仍然成立。
3. **Given** 用户需要旧行为以排查问题，**When** 关闭该能力，**Then** 请求模式回到当前基线，结果相同。
4. **Given** LIMIT 查询或中途取消，**When** 远程读取，**Then** 多读的数据量有明确上限，取消后及时停止并释放资源。

---

### User Story 3 - 在 DuckDB 2.0 上让远程读取并发在途 (Priority: P3)

在 DuckDB 2.0 上读取远程 OM 的用户，希望等待网络的时间不再占住计算线程：多个读取请求同时在途，计算线程在等待期间继续做解码等工作，从而在高延迟存储上进一步缩短耗时。

**Why this priority**: 收益依赖 2.0 引擎能力和 Story 2 的成果，改造面最大、风险最高，放在最后。

**Independent Test**: 在 DuckDB 2.0 上，对同一远程对象与查询分别以异步开启/关闭运行，比较耗时、在途请求并发度、计算线程忙碌情况、内存峰值与结果。

**Acceptance Scenarios**:

1. **Given** DuckDB 2.0 与远程对象，**When** 开启异步读取，**Then** 同时在途的请求数大于 1，耗时低于同版本关闭异步时，结果完全一致。
2. **Given** 内存受限的会话，**When** 开启异步读取，**Then** 预读数据量随内存预算收缩，查询不会因预读而内存溢出，在紧张时退化为接近同步读取。
3. **Given** 用户在 1.5.x 上运行，**When** 执行相同查询，**Then** 行为与同步路径一致，不出现错误。
4. **Given** 异步读取过程中发生网络错误、权限变化、对象版本变化或用户取消，**When** 查询结束，**Then** 错误类别、脱敏规则、取消状态和同连接恢复与同步路径一致，没有遗留在途请求或泄露内存。

---

### Edge Cases

- 对象很小（只有几个 chunk）或只有元数据：合并与预读不得增加请求数或读取量。
- 被选中的数据在文件中高度分散：合并必须受间隙上限约束，避免读入大量不需要的中间字节。
- 远程服务不支持范围请求、返回短读、或中途对象版本变化：与现有同步路径一样明确失败，不返回混合版本数据。
- 多个 worker、多个连接同时读取同一对象：各自结果正确，计量互相隔离。
- 合并后的单次请求超过服务端或引擎对单次读取大小的限制：需要拆分。
- 异步在途请求尚未完成时查询被取消或连接关闭。
- 同一进程中加载多个 DuckDB 实例，后台读取线程总数与内存需可控。
- DuckDB 2.0 发布渠道或社区构建工具链尚未提供某个平台时：该平台产物缺失必须显式报告，不能静默跳过。

## Requirements *(mandatory)*

### Functional Requirements

**DuckDB 2.0 支持与发布**

- **FR-001**: 同一份源码 MUST 能为 DuckDB 1.5.4、1.5.5、1.5.6 与 2.0.0 分别构建匹配的扩展，现有 1.5.x 行为不回退。
- **FR-002**: 2.0 产物 MUST 在对应官方 DuckDB 2.0 运行时及其官方 HTTPFS、spatial 扩展上通过完整回归、受控远程验收、取消/连接隔离检查与内存/线程错误检查。
- **FR-003**: 日常 CI MUST 为每次提交构建并测试 2.0 与全部 1.5.x 目标；任一失败阻止合并。
- **FR-004**: 标签发布流程 MUST 为 2.0.0 产出可分发的扩展产物，平台集合与当前 1.5.6 发布范围一致；每个产物在匹配的官方引擎上校验后才发布。
- **FR-005**: 支持矩阵文档、README 与本仓库发布说明 MUST 列出 2.0.0，并说明每个产物只对应一个引擎版本。社区扩展登记不在本特性范围内（见 Assumptions）。
- **FR-006**: 2.0 与 1.5.6 上相同查询 MUST 返回相同结果；因上游引擎修复导致的差异（如 FLOAT→DECIMAL 精度修复）MUST 在发布说明中记录。

**远程读取请求合并（1.5.x 与 2.0 均适用）**

- **FR-007**: 远程读取 MUST 将同一对象中相邻或间隙较小的待读范围合并为更少的请求，并把结果正确分发给各自的使用方。
- **FR-008**: 合并 MUST 受可配置的上限约束：单次请求最大字节数、可吞并的最大间隙字节数；默认值 MUST 在固定样本上验证读放大不超过规定比例。
- **FR-009**: 用户 MUST 能通过会话设置关闭合并，恢复当前请求模式。
- **FR-010**: 本地文件读取的行为与结果 MUST 不受影响。
- **FR-011**: 远程扫描指标 MUST 报告请求次数、实际传输字节与"有用字节"（选择所需数据的字节数），二者之差即合并引入的多读字节；这些值对每次远程扫描都必须可得。

**DuckDB 2.0 异步 I/O**

- **FR-012**: 在 DuckDB 2.0 上，远程 OM 读取 MUST 能把网络等待交给引擎的异步执行机制，使计算线程在等待期间可处理其他工作。
- **FR-013**: 异步读取 MUST 限制同时在途的请求数与字节数；该上限 MUST 随会话可用内存动态收缩，内存紧张时退化为一次一个请求，压力解除后恢复。
- **FR-014**: 用户 MUST 能通过会话设置关闭异步读取，回到同步路径；1.5.x 构建始终走同步路径。
- **FR-015**: 异步路径的错误分类与脱敏、取消、对象身份校验、访问权限检查、每 worker 状态隔离与查询结束指标 MUST 与同步路径一致。
- **FR-016**: 取消或出错时 MUST 释放全部在途请求与缓冲，不得在查询结束后仍有后台读取。

**验证与证据**

- **FR-017**: MUST 提供可复跑的版本/模式对比基准，覆盖全扫、局部选择、坐标-only、polygon、nearest，至少包含本地、受控 HTTP、受控 S3，并记录耗时分布、请求数、传输字节、内存峰值与结果校验。
- **FR-018**: MUST 至少在一个真实云对象存储端点上记录首读与重复读结果；不得用 loopback 数据推断云端收益。

### T036 同步路径验收契约（2026-11-16 修订）

负责人授权后，T036 采用以下固定分层判据。**2026-11-28 单切片修订**仅将 v1.5.6 / HTTP / full / 4-worker 的字节中位数容差改为 |差| ≤ 16，请求数仍为零容差；第 1 条共同硬条件及第 3–6 条四个等价层切片算法不变。此次只修订 specify/plan/tasks 契约并编写不执行的重评计划，不改变任务勾选，也不改变 SC-003–SC-009 的阈值和状态。最新依据与计划见 [HTTP16 限定修订报告](evidence/t036-http16-relax-20261128T133412Z/report.md)；2026-11-16 修订时的依据、历史差值与待补证据快照见 [原修订报告](evidence/t036-contract-20261116T0308Z/report.md)。

1. **对照资格与共同硬条件**：每个 T036 切片必须与**同运行时版本、同传输/受控端点、同对象、同查询 SQL/排序、同 worker 数、同 executor 配置、同内存配置、同默认 merge 参数**的 T031 merge-on/async-off 参考比较。每对使用相同源码快照、对应版本的相同扩展/CLI/HTTPFS 身份；记录 SHA256、build_id 和 `current_setting` 实测值。当前固定对象为“固定输入与基线”所列 2,482,560-byte O1280；merge=true、gap=4096、max_request=65536、prefetch_batches=1，双方显式 async-off 且 `async_applied=false`。各切片保留三轮，逐轮成功且结果哈希与同查询参考一致；每轮应用请求数等于服务端成功 Range GET 数，应用 physical bytes 等于服务端成功 GET body bytes，全部 Range 为 206 且 body 长度等于请求长度，无失败或未完成请求；HEAD 单列且不计入 Range GET。缺少合格参考或必要观测时保持 OPEN，不得以跨版本零差补足。
2. **精确层（2026-11-28 单切片字节修订）**：32 个原切片中，除第 3 条列明的四个等价层切片，其余 28 个仍属精确层，不得把本条限定切片改入等价层。精确层的全部切片（包含全部 1-worker）都要求三轮**服务端成功 Range GET 请求数与应用 requests 的中位数**分别与同版本合格 T031 参考精确相等，差为 0。其中仅 **v1.5.6 / HTTP / full / 4-worker** 在双方三轮全部满足第 1 条硬条件后，允许**应用 physical bytes 与服务端成功 GET body bytes 的三轮中位数**分别满足 `|median(T036) − median(T031)| ≤ 16 bytes`。字节中位数差非零时，必须对所有取得各自字节中位数的目标轮与参考轮作完整交叉比较：服务端 Range 按完整起止 tuple 及重复次数构成多重集，抵消相同项后每侧恰余一个请求，形成一对一请求替换，请求数净差为 0，剩余 body 长度净差精确等于所报告的字节中位数差；不得挑选有利轮次，不得用失败/未完成请求、非 206、body 长度不符或应用/服务端计数不一致解释差值。**其余 27 个精确层切片**的服务端请求数、成功 GET body bytes 及应用 requests/physical bytes 的三轮中位数仍全部精确相等，容差为零；不得将 ±16 或任何字节容差扩散到它们。三轮各自仍须满足第 1 条。精确层判断不强制新增 client range trace，已有逐 Range 对照的相同项继续按多重集精确保留。旧报告的“28 个精确通过”是旧参考关系下的历史结果，不直接成为 2026-11-16 同运行时契约的结论。
3. **4-worker full 等价层（限定范围）**：仅适用于 v1.5.4/S3、v1.5.5/S3、v1.5.6/S3、v2.0.0/HTTP 的 full × 4-worker 四个切片。双方三轮必须显式设置默认关闭的 `DUCKOMO_RANGE_TRACE_OUTPUT`，每次使用新的输出文件；保存完整 client 起止事件、selection/index/data 计划事件及独立服务端逐请求审计。按预先固定的 repeat 0/1/2 一一配对，三对全部满足第 4–6 条才满足此层；不得挑选三轮中的最佳配对。该层的中位数差只作报告，不再承担判定，也不设置请求/字节容差；四个切片之外不得自动套用此层。
4. **完整性与逻辑键**：每个 client Range 按本次 `range_id` 唯一配对 start/complete，scope、offset/length、成功状态及 response bytes 均一致，index/data 物理读须唯一连接本次 `plan_id/decision_id` 的 miss/read 计划。`selection_planned` 提供 variable/purpose/selection；这些字段通过本次 plan_id 关联，不把 plan_id 当成跨运行身份。逻辑键 `L` 包含对象身份、variable/purpose、task_kind、task_id、window_id、selection 的 read_offset/read_count/cube_offset/cube_dimensions、事件类别和 block_index。data 键再包含 requested_length 及排序后的完整 decoder_ranges 多重集（每项 offset/length/chunk_begin/chunk_end）；index 键再包含 index offset/length。双方所有 index/data 决策（包括 hit）按 L 的次数必须相等。worker_id、plan_id、decision_id、事件 ID 和时间顺序只用于运行内关联，允许跨运行不同。metadata/coordinate Range 多重集按 phase、metadata_stage、variable_path、task_kind、offset/length 精确相等，不能使用 cache-hit 豁免。
5. **双向 cache-hit 等价**：在每个 L 下先按物理 `(offset,length)` 的次数抵消完全相同的请求。每个剩余 T036 物理读必须一一匹配一个 T031 同 L 的 cache-hit 决策；每个剩余 T031 物理读必须一一匹配一个 T036 同 L 的 cache-hit 决策。每个见证事件只能使用一次，剩余物理读未解释数必须为零。data 只接受 `data_cache_hit`、cache_hit=true、cache_source=worker_data_cache，且 hit 的缓存区间完整覆盖该 L 的 decoder range；物理读必须 cache_hit=false、merged=false、仅一个 decoder range，read_offset 等于该 decoder offset，requested_length 等于该 decoder length，read_ahead_bytes=4096，read_length=requested_length+4096，并与实际 Range 相同。index 只接受同 L 的 `index_cache_miss` 对 `index_cache_hit`，后者 cache_hit=true，offset/length 与 block_index 完全相同。planned_cache、pending reuse、merge、不同 task/window、仅区间重叠或同长度均不能作为等价见证；超出这些类型的残差使该对不满足门禁。
6. **重复项与守恒**：不得把 Range 去重为集合。运行内 client/service 以隔离 run_id 下 `(offset,length)` 多重集精确核对；组内每条 service 响应均须为 206 且 body 字节对齐。重复 tuple 仅标记整组关联歧义，保留全部 client scope 和服务端 ID，不要求把某个 service request ID 唯一指派给 worker。跨运行抵消必须在 L 内保留次数；同键多个 client 事件按 client_start_order/range_id 固定排序，hit 见证按 event_id 固定排序，按序消耗。抵消不唯一但同 L/tuple 的事件判据相同；不得借任意服务端 ID 归属选择见证。每对的请求数差与发送字节差必须分别**精确等于**双向剩余物理读的次数净差与长度净和；按 phase 也须守恒，不能用一个方向的新增抵扣另一方向的未解释请求。
7. **结论边界**：缺失等价层所需 trace/scope/计划字段、唯一运行内关联或同版本参考时保持 OPEN 并列证据缺口；硬条件错误、超出第 2 条固定中位数判据或缺失其一对一 Range 替换解释、等价层未覆盖残差或守恒失败均记录不满足门禁。不得以结果哈希正确覆盖这些错误。所有切片按各自固定层满足后，仍须在另行授权的重评会话中审阅证据才可考虑勾选 T036；本修订不勾选 T031/T036/T042/T043/T047，也不声明 Spec 008 完成。

**修订时的事实边界（2026-11-28）**：在源码身份 `b5cf3e1e9a373aec41e37146557f30ef628dc77d9c947f448c3979f2c159dc9a` 上，[既有精确层报告](evidence/t036-exact-20261128T122510Z/report.md) 按 2026-11-16 零容差契约的结论仍是 **27 PASS / 1 FAIL**；唯一 FAIL 是 v1.5.6/HTTP/full/4-worker，请求中位数差 0、字节中位数差 −16。本会话未按新规则重评，不能将该 FAIL 改写为已通过。[既有离线诊断](evidence/t036-http16-diag-20261128T130531Z/report.md) 记录四种字节中位数轮交叉比较均为 T036 独有 `bytes=2287595-2291704`（4,110 B）对 T031 独有 `bytes=2287348-2291473`（4,126 B），其余 996 个 Range 一致；这些事实足够支撑后续仅对该切片的离线规则应用，不要求先重采或开启 trace。四个等价层切片已经 PASS，其余 27 个精确层切片已经 PASS，本修订均不重判。2026-11-15 历史零容差 OPEN（v1.5.4/v1.5.5 S3 +1/+4,101、v1.5.6 S3 +1/+4,117、v2.0.0 HTTP +0/+16）原样保留；旧 `rerun-o1280` 源码 `48e7d183…` 不与当前/trace 源码 `b5cf3e1e…` 拼入同一最终验收。T031 仍因 SC-009 未重跑且既有 5/8 超 ±5% 失败而未勾选，T036/T042/T043/T047 仍未勾选；SC-008 的 11-13 未勾选行与后续 follow-up PASS 分段保留，Spec 008 未完成。

### Key Entities

- **引擎目标（Engine Target）**：一个受支持的 DuckDB 版本与平台组合，关联其官方运行时、官方依赖扩展、构建身份与验证结果。
- **发布产物（Release Artifact）**：针对单一引擎目标构建的扩展文件及其校验摘要、构建来源与验证记录。
- **读取计划（Read Plan）**：一次扫描中对某个对象待读字节范围的集合，以及合并后的实际请求、间隙与分发关系。
- **读取预算（Read Budget）**：限制合并大小、间隙、在途请求数与预读字节的约束，部分来自用户设置，部分来自引擎内存状态。
- **扫描指标（Scan Metrics）**：每次查询的逻辑字节、传输字节、请求次数、读放大、在途并发峰值与终态。

## Success Criteria *(mandatory)*

### 固定输入与基线（2026-11-15 修订）

负责人决定将 SC-003/SC-004/SC-005 的固定输入改为当前公开 Open-Meteo O1280；身份来自 2026-11-14 22:32 Asia/Shanghai 的现场核对：

- S3：`s3://openmeteo/data/ecmwf_ifs/static/HSURF.om`
- URL：`https://openmeteo.s3.us-west-2.amazonaws.com/data/ecmwf_ifs/static/HSURF.om`
- 大小：**2,482,560 bytes**；SHA256：`2e8279f8bd12052ba5be5a0bcba2293dc4316097e434d6691f9e6711249e1fd3`
- MD5 / ETag：`91286afefb256fd70a8e34b18fd4ddf7`；Last-Modified：`2025-10-21T09:36:01Z`（2025-10-21 17:36 Asia/Shanghai）。`meta.json` 仍标注 `Reduced Gaussian Grid O1280 (ECMWF)`，但此文件不是历史固定件。

受控 HTTP/S3 必须提供上述 SHA256 的同内容副本，使用前重新核对对象身份。相对门槛的基线必须用**当前工作树（含 2026-11-14 cancel-fix）重新构建的产物**，在新对象上以 merge-off、async-off 重新建立；merge-on 对照也关闭 async，保持相同引擎、查询、worker、端点与计时口径，逐切片比较。记录扩展 SHA256、对象 SHA256、服务端请求数与发送字节、受控 S3 单 worker 全扫耗时分布及中位数；应用层 physical bytes 不能代替服务端发送字节。

历史固定件 `ecmwf_ifs_static_hsurf_reduced_gaussian_o1280`（4,087,256 bytes，SHA256 前缀 `ac6564551b14`，历史记录 6,599,680 个值）及其约 11,592 次请求 / 约 15.8 秒基线保留为历史说明，**不再作为现行门禁输入或新对象基线**。公开桶 ListVersions 仅 `VersionId=null`，无旧版本可回退；按负责人决定，不再要求找回或支持此历史固定件。2026-11-13 close-gates 在较小对象上的数字只作诊断参考：当时契约要求历史件，且构建早于 cancel-fix，不能追认 SC-003/004/005 通过。修订说明与待执行计划见 [retarget report](evidence/retarget-o1280-20261115T0834Z/report.md)。

### Measurable Outcomes

- **SC-001**: 一次标签发布同时产出 4 个引擎版本（1.5.4、1.5.5、1.5.6、2.0.0）的扩展产物，每个产物 100% 通过其匹配运行时校验。
- **SC-002**: 2.0 产物通过与 1.5.6 相同的全部回归与远程验收项（当前为 21 个 SQL 用例、48 项远程检查、native 取消/隔离、内存/线程检查），失败数为 0。
- **SC-003**: 对上述新身份 O1280 全扫，开启合并后远程请求数比同一新对象上重新测得的 merge-off 基线至少减少 90%，且服务端发送字节不超过该基线的 110%；受控 HTTP/S3、1/4 workers 分别比较，结果一致。
- **SC-004**: 对同一新身份 O1280 的显式局部空间选择查询，开启合并后服务端发送字节不超过该查询重新测得的 merge-off 基线的 125%，并且仍明显少于同配置全扫；受控 HTTP/S3、1/4 workers 分别比较，结果一致。
- **SC-005**: 对同一新身份 O1280，在受控 S3 上单 worker 全扫耗时中位数比同配置重新测得的 merge-off 基线至少缩短 70%；两模式采用同一计时口径。历史约 15.8 秒及其推导的 4.75 秒绝对值不用于此次判定。
- **SC-006**（**relaxed / won’t meet ≥20%**，2026-11-05 负责人放宽）：在 DuckDB 2.0 上，开启异步后同一远程查询**结果与仅开启合并时完全一致**；原「进一步缩短至少 20%」吞吐硬门禁经实测 **won’t meet**，本里程碑不再以 ≥20% 作为收口条件。受控 O1280 全扫默认 async 相对 merge-only 实测约 ~0%（HTTP +0.1%/+0.2%，S3 −1.4%/+0.2%，1/4 workers）；跨批 range 复用已消除请求爆炸并对齐串行 840/997；DuckDB 拉取执行模型下批间 I/O·decode 难重叠，全量顺序扫描 peak in-flight 仍为 1。证据：`evidence/008/performance-gates/report.md`。若上游日后提供真正跨批重叠能力，可另开硬门禁，不追溯伪造本轮 ≥20%。
- **SC-007**: 在规定的内存上限下（如 256 MB）运行远程全扫，开启异步不导致内存溢出，进程峰值内存不超过关闭异步时的 1.5 倍。
- **SC-008**: 取消测试中，100% 的查询在取消后 1 秒内结束，结束后无在途请求、无内存账本残留。
- **SC-009**（2026-12-19 负责人修订，决策 1B）：固定真实本地对象 `HSURF.om`（O1280，2,482,560 bytes，SHA256 `2e8279f8bd12052ba5be5a0bcba2293dc4316097e434d6691f9e6711249e1fd3`）上，同官方运行时（v1.5.4 CLI/HTTPFS）对 pre-feature 与最终扩展成对交错运行（full_agg/selected × 1/4 workers × fresh-process/repeat），100% 结果 SHA256 一致且中位数相对基线无回退（变化 ≤ +5%，实测 8/8 切片均在 −1.06% 至 +4.38%）。历史 31 KB `dimensions_perf.om` 的 2026-11-13 5/8 失败保留为历史诊断记录，不再作为最终延迟门禁输入。

## Assumptions

- 发布平台集合沿用当前 1.5.6 的发布工作流范围；某平台的上游 2.0 工具链或官方扩展若不可用，该平台暂缺并在发布记录中说明，不阻塞其余平台。
- 继续同时支持 1.5.4–1.5.6，不在本特性中停止对 1.5.x 的发布。
- 社区扩展登记（duckdb/community-extensions）本特性不改，仍面向 1.5.6；2.0 产物通过本仓库 tag 发布提供。切换登记属于单独的发布决策。
- 请求合并默认开启，异步读取在 2.0 上默认开启；两者均提供关闭开关。若验证阶段发现默认开启的风险，默认值可调整，但开关必须保留。
- 异步读取只针对远程 HTTP/HTTPS/S3；本地文件维持现有同步路径。
- 不引入应用层持久缓存，也不改变既有的 DIRECT_IO、禁止整体下载、对象版本校验等远程读取策略。
- VARIANT shredding、Parquet 导出与 spatial 计算优化不在本特性范围内。
- 受控远程验收继续使用现有 fixture HTTP/HTTPS 服务与 S3 审计代理；真实云端点测试需要具备读取权限的公开或测试对象。
- 依赖：DuckDB 2.0.0 官方 CLI、HTTPFS、spatial 产物，以及与 2.0 匹配的社区扩展构建工具链。

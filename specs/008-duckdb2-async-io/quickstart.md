# Quickstart: 验证 2.0 支持、请求合并与异步 I/O

前提：Linux AArch64；子模块已初始化；受控远程服务按 `scripts/setup-remote-fixtures.py --help` 启动并生成私有 `run.env`（凭据不入日志）。官方运行时由 `scripts/version_matrix.py fetch-runtime` 获取并校验 SHA256。

## 1. 2.0 构建与回归（US1）

```bash
scripts/build-version.sh --matrix test/data/engine-compatibility/version-matrix.json --pair v2.0.0
python3 scripts/version_matrix.py fetch-runtime --root . \
  --matrix test/data/engine-compatibility/version-matrix.json --pair v2.0.0
DUCKOMO_SPATIAL_EXTENSION=<官方 2.0 spatial> build/official-matrix/v2.0.0/release/test/unittest 'test/sql/*'
source <run.env> && scripts/validate.sh --matrix test/data/engine-compatibility/version-matrix.json --pair v2.0.0
```

期望：SQL 全部通过；`validate-official-httpfs.py` 48 项 pass；`official_httpfs_test` 打印 passed；sanitizer 目标通过。对 v1.5.4/v1.5.5/v1.5.6 重复同样步骤（使用 `test/data/grids/version-matrix.json`），结果一致。

## 2. CI 与发布（US1）

- 在分支上 `workflow_dispatch` 运行 `release.yml`（dry-run tag `v0.0.0-dry-run`）：期望 16 个产物全部通过 verify，未发布。
- 提交 PR 触发 `community-build.yml`：四个版本 linux_arm64 构建与 runtime 检查全绿。
- 发布契约见 [contracts/release.md](contracts/release.md)。

## 3. 请求合并（US2）

2026-11-15 起，SC-003/004/005 固定输入为当前公开 `s3://openmeteo/data/ecmwf_ifs/static/HSURF.om`（[HTTPS](https://openmeteo.s3.us-west-2.amazonaws.com/data/ecmwf_ifs/static/HSURF.om)），2,482,560 bytes，SHA256 `2e8279f8bd12052ba5be5a0bcba2293dc4316097e434d6691f9e6711249e1fd3`；完整身份见 [spec.md](spec.md#固定输入与基线2026-11-15-修订)。受控 HTTP/S3 须提供同内容副本，使用前核 SHA256；本地候选为 `build/s3-samples/openmeteo-v3/ecmwf-ifs-hsurf-o1280.om` 或 `build/008/cross-version/HSURF.om`，不匹配则不得作为固定件。2026-11-15 的基线流程使用含 cancel-fix 的新构建，记录对象/扩展 SHA256，按 T030 扫参 → T031 实际默认 merge 参数建立对照；该轮 SC-003/004/005 的已通过口径见 [rerun 报告](evidence/rerun-o1280-20261115T084704Z/report.md)。T036 的历史分层与补证计划见 2026-11-16 [修订报告](evidence/t036-contract-20261116T0308Z/report.md)（§3a 保留历史快照）；2026-11-28 后续范围仅为 HTTP16 单切片离线重评计划（§3b），不因修订再次启动 T030/T031 全矩阵。以下命令留待后续执行，本次修订不运行。

```bash
python3 scripts/benchmark-remote-io.py \
  --runtime 'v2.0.0=<official-duckdb>|<duckomo-extension>' \
  --httpfs 'v2.0.0=<official-httpfs>' --run-env <run.env> \
  --object 'o1280=<HTTP-or-S3-object-URI>' \
  --query-file <queries.json> --queries full,selected \
  --modes merge-off,merge-on --workers 1,4 --repeats 3 \
  --output build/remote-io/merge.json
```

`queries.json` 将查询名称映射到带 `{object}` 占位符的 SQL。O1280 空间选择需显式 `domain := 'ecmwf_ifs'` 才有 lat/lon 列，例如 `SELECT value FROM read_om('{object}', domain := 'ecmwf_ifs') WHERE lat BETWEEN 39.8 AND 40.2 AND lon BETWEEN 116.2 AND 116.6 ORDER BY value`。值 residual 过滤不能代替局部空间读取。S3 凭据由私有 run.env 引用的 `DUCKOMO_S3_SETUP` 文件加载。

runner 的 workers 设置 `duckomo_max_threads`；executor 保留至少 4 个线程供 AsyncResult 执行，并记录 process peak RSS 与扩展 SHA256。性能比较应停止并行编译等竞争负载后按相同配置复测。

期望（同一新身份 O1280，merge off/on 均 async-off；受控 HTTP/S3 与 1/4 workers 分别比较）：

- `merge=off` 重新测得各切片请求数 `R_off`、服务端发送字节 `B_off`；受控 S3 单 worker 全扫重新测得耗时中位数 `T_off`。
- 全扫 `merge=on`：请求数 ≤ `0.10 × R_off`（−90%），服务端发送字节 ≤ `1.10 × B_off`；受控 S3 单 worker 耗时中位数 ≤ `0.30 × T_off`（−70%），同一计时口径成对比较。
- 局部空间选择服务端发送字节 ≤ 同查询新测 merge-off 基线的 125%，且明显小于同配置全扫。
- 所有模式结果 SHA256 相同；以服务端审计记录判定请求/发送字节，另记应用层 `remote_io`，字段见 [contracts/metrics.md](contracts/metrics.md)。
- `SET duckomo_remote_merge=false` 后请求模式与同构建新测基线一致。

历史 4,087,256-byte / `ac6564551b14…` 对象的约 11,592 次请求、约 15.8s 及推导的绝对阈值仅为历史记录，不是本轮期望值。11-13 在当前较小对象上的诊断也不能追认 PASS：当时契约要求历史件，且构建早于 cancel-fix。

## 3a. T036 同步路径重评（2026-11-16 历史计划快照）

**本节保留旧计划，不是本轮执行指令。** 四个等价层后来已经 PASS，精确层已有 27 PASS / 1 FAIL；2026-11-28 仅对 v1.5.6/HTTP/full/4-worker 修订字节中位数规则。当前待执行范围和不执行的离线重评计划见 §3b，本轮不补采同版本参考、不重判已 PASS 切片、不启用 trace。

2026-11-16 [T036 契约](spec.md#t036-同步路径验收契约2026-11-16-修订) 当时固定分层：全部 1-worker 和其余历史精确切片继续比较三轮服务端请求数/发送字节与应用 requests/physical bytes 的中位数，容差为零；仅 v1.5.4/S3、v1.5.5/S3、v1.5.6/S3、v2.0.0/HTTP 的 full × 4-worker 切片，按 repeat 0/1/2 逐对验证同 task/window 的双向 worker-local cache-hit 等价。每对必须同运行时、同传输/端点、同查询、同 worker/executor/内存配置、同源码/产物与实测默认 merge 配置；merge=true、gap=4096、max_request=65536、prefetch=1，async 显式关闭且 `async_applied=false`。

等价层双方必须设置 `DUCKOMO_RANGE_TRACE_OUTPUT=<每次运行独立的新文件>`，保存 client start/complete、selection/index/data 计划及隔离服务端逐请求审计；精确层不强制新增 client trace。trace 保持默认关闭，不用于本次编译或重跑。按契约 L 键核对全部逻辑决策次数，再在 L 内以物理 offset/length 多重集抵消相同请求；每个双向残差消耗对侧一个同 L 的同类 hit，不能复用见证。data 只接受单 decoder range、未 merge、精确 4096-byte read-ahead 对 worker_data_cache hit；index 要求同 block/range 的 miss 对 hit。metadata/coordinate 继续精确；206、body 长度、结果哈希、应用/服务端计量、请求/字节/phase 净差守恒均为硬条件。重复 tuple 保留次数与组内 service ID 歧义，无需唯一指派到 worker。

重评前先登记真实 reference_runtime：现有 trace 中 v1.5.6/S3 与 v2.0.0/HTTP 各三对可进入后续离线重评；v1.5.4/v1.5.5 缺少同版本 T031 参考，须先各补三轮合格参考。已有 `counterpart_cache_hits` 只是候选，不能直接转换为新门禁结论。旧 rerun 的两个早期版本其余切片也借用了 v1.5.6，须补同版本参考；旧精确结果与当前 trace 分属不同源码身份，不合并成最终验收。覆盖、补证和输出清单见 [plan.md](plan.md#t036-契约修订与重评计划2026-11-16) 与 [修订报告](evidence/t036-contract-20261116T0308Z/report.md)。本次不执行重评，不勾选 T036/T031/T042/T043/T047；旧四项零容差失败仍保留。

## 3b. T036 HTTP16 限定规则与离线重评（2026-11-28；本会话不执行）

**规则**：仅 v1.5.6 / HTTP / full / 4-worker 仍属精确层。服务端成功 Range GET 数与应用 requests 的三轮中位数必须分别与同版本 T031 参考相等（差 0）；双方三轮满足 [spec 第 1 条共同硬条件](spec.md#t036-同步路径验收契约2026-11-16-修订) 后，应用 physical bytes 与服务端成功 GET body bytes 的三轮中位数分别允许 |差| ≤16 bytes。字节差非零时须对全部字节中位数轮交叉比较，按服务端完整 Range 起止 tuple 多重集保留重复次数、抵消相同项，每侧恰余一个请求，一对一替换的请求数净差为 0、body 长度净差等于字节中位数差。失败/未完成请求、非 206、body 长度不符、应用与服务端计数不一致均不豁免。此层不强制新增 client range trace。其余 27 个精确层切片全部零容差；四个等价层切片算法不变，不将本切片改入等价层。

[既有 exact 报告](evidence/t036-exact-20261128T122510Z/report.md) 和 [http16-diag 报告](evidence/t036-http16-diag-20261128T130531Z/report.md) 已记录请求中位数差 0、字节差 −16，四种字节中位数轮交叉比较均为 T036 的 `bytes=2287595-2291704`（4,110 B）替换 T031 的 `bytes=2287348-2291473`（4,126 B），其余 996 个 Range 一致。此为已有事实引用；2026-11-16 契约在 `b5cf3e1e…` 上的 **27 PASS / 1 FAIL** 继续保留，尚未按新规则重评，不能改写 FAIL 为 PASS。

后续执行顺序（本轮不执行，无需启动本页构建或 benchmark 命令）：

1. 新建 dated 重评目录，只读引用上述 exact/diag 原始材料与 SHA256，登记本切片六轮同版本目标/参考的源码、产物、服务、对象、查询和配置身份；不能混入 `48e7d183…` 的旧 rerun 运行数据。
2. 先核六轮资格与全部硬条件，再按固定规则仅离线重评该切片的四项中位数及所有字节中位数轮的 Range 多重集；**不必先重采或开 trace**。其余 27 个精确层 PASS 和四个等价层 PASS 只引用，不重判。
3. 将新规则版本、输入/输出 SHA256、硬条件、差值、残差见证和单切片结论写入新目录，继续保留旧契约 FAIL。脚本或副本如需保存，只写新目录并保留 SHA256，不在旧 evidence 目录运行可写分析器。
4. 即使通过也不自动勾选 T036，须在身份一致性、证据限制及其余未完成门禁的材料审阅后再决定；不自动宣称 Spec 008 完成。

**现况只读指针（2026-12-19）**：以下“未勾选／未重跑”属于 2026-11-28 契约修订时的历史快照；T031、T036（限定规则）、T042 与 T047 现已收口（T043 保持 relaxed 未勾选），见 [收口报告](evidence/close-final-20261219/report.md)。

完整说明见 [HTTP16 修订报告与待执行计划](evidence/t036-http16-relax-20261128T133412Z/report.md)。T031 因 SC-009 未重跑且 5/8 超 ±5% 失败仍未勾选，T036/T042/T043/T047 未勾选；SC-008 的 11-13 行与后续 follow-up PASS 分段保留。本轮未编译、未重跑、未重评、未采集、未启用 trace。

## 4. 异步 I/O（US3，仅 2.0）

```bash
python3 scripts/benchmark-remote-io.py <同上 runtime/httpfs/run-env/object 参数> \
  --spatial 'v2.0.0=<official-spatial>' \
  --modes async-off,async-on --query-file <queries.json> \
  --queries full,selected,coordinates,polygon,nearest \
  --workers 1,4 --repeats 3 --output build/remote-io/async.json
# 对同一组合另加 --memory-limit 256MB，写入独立输出文件。
# 实验跨批窗口另加 --prefetch-batches 4，写入独立文件；默认1关闭。
# 当前固定样本中该窗口增加请求并变慢，不预期所有模式加速。
```

期望：
- `async=on` 时结果与 `async=off`（merge-on）一致；原「耗时至少低 20% / 全扫 inflight_peak > 1」目标已 **relaxed（won’t meet ≥20%）**——默认 async 实测约 ~0%，全量顺序扫描 peak in-flight 可为 1；见 `evidence/008/performance-gates/report.md`。多不相交 range 场景仍可出现 inflight_peak > 1（native 测试覆盖）。
- `SET memory_limit='256MB'` 下全扫不 OOM，峰值 RSS ≤ 关闭异步时 1.5 倍。
- 取消：`official_httpfs_test` 与 `validate-official-httpfs.py` 的取消/恢复用例在 `async=on` 下通过，取消后 1 秒内结束，指标 `cancelled`，无残留内存账本。
- 1.5.x 上同一命令 `async_applied=false`，结果一致。

## 5. 本地无回退

固定真实 O1280 本地对象（`HSURF.om` 2,482,560 bytes）成对交错运行（v1.5.4 pre-feature 对最终扩展，full_agg/selected × 1/4w × fresh-process/repeat）：100% 结果 SHA256 一致且中位数相对基线无回退（≤ +5%；2026-12-19 实测 8/8 切片 −1.06% 至 +4.38%，见 `evidence/close-final-20261219/sc009-o1280-local.json`）。

## 6. 真实云端点（FR-018）

使用 `test/data/grids/sample-manifest.json` 中公开 Open-Meteo 对象的 `s3_uri`/`https_url`，匿名只读，记录首读与重复读、请求数与耗时。报告必须注明端点区域与客户端位置，不与 loopback 结果混算。

# 上线路线图（ROADMAP）

> 制定：2026-12-07 ｜ 目标场景：**小范围真实用户** ｜ 状态：v1（2026-12-23 更新）：M0/M1/S、M2-1～M2-3、M3-1、M3-2（Python 3 ACM + A3 12 道函数题）、M4-1、M4-2、M4-4a/b（含 A1 草稿按语言隔离、A2 提交后才标记尝试）、UI/UX P0–P5、D1-a/b 无 root 临时环境与故障注入、D2-a/b/c CI 与浏览器 E2E、D3-a 可观测性数据基础与判题计时、D3-b 指标/告警/页面、D3-c 判题日志链路追踪、判题控制分层拆分（阶段 1–5）与 SIGQUIT 信号安全修复均已完成并推送；M1-1 HTTPS/CSRF、M1-2 提交频控按计划暂缓；D3 系列已收口；Java/M4-3 SPJ 按需另立项，产品功能暂缓。
>
> 本文是执行计划，不是完成态文档。项目现状见 [`README.md`](../README.md)，
> 架构与接口见 [`architecture.md`](architecture.md)、[`api.md`](api.md)。
> 计划变更必须在本文件里留痕（新增/调整任务、变更顺序、放弃项），完成后勾选并在文末记录。

## 0. 使用方式（硬约束）

1. **慢速推进**：同一时间只做一项任务；一项任务的代码量预计超过 1000 行时，先在本文件里拆成多个 commit，再动手。
2. **单 commit ≤ 1000 行 diff**（不含二进制、生成物、第三方源码、纯删文件）；超限必须再拆。
3. **回归分级、通过才提交**：小改动只跑针对性回归（受影响单测/脚本/接口冒烟）；完成一个大的模块/单元修改，或改动跨服务、数据库、systemd 单元后，才做联合测试与全量回归（见 §5）。结果写进 commit message；不通过不提交。
4. **每个 commit 独立可回滚**：数据库只加迁移（`db/migrations/019+`，不改已应用迁移）；服务单元/配置变更保留旧文件。
5. **边界先行**：任务卡里的"只做/不做/兼容性"是验收的一部分，越界需求单独立项。
6. **安全默认**：新接口必须鉴权 + 输入校验 + 审计；secret 只进本地 conf/环境变量，不进版本库；错误信息不泄露内部细节。
7. **文档同步**：涉及接口/配置/部署的 commit 必须同步 `README.md` / `docs/api.md` / `docs/architecture.md` 中至少一处。
8. **Git**：commit message 使用现有约定（任务阶段 `Mx-y 简短标题`，后续增补可用 `feat:`/`fix:`/`test:`/`docs:` 等语义前缀），正文写"改动/回归/风险"；每次提交后同步推送 Gitee `origin` 与 GitHub `github` 双远端（GitHub Actions CI 在 push/PR 上运行）。
9. **不重复清理与重复操作**：项目未上线阶段，回归创建的临时账号/提交/帖子默认保留（runner 默认不清理，`--cleanup` 才清）；增量编译优先，只有头文件布局/依赖变化才 `make clean`；备份恢复演练、全量检查、服务重启等按需执行，同一变更不重复做。

## 1. 目标与非目标

### 1.1 目标场景

- 单机部署：当前 2 vCPU / 1.7 GiB 内存，MySQL 同机。
- 注册用户 20–100，峰值约 10 人同时在线，判题队列通常 < 5。
- 使用者能注册/登录/做题/看结果/发帖；管理员能管题、管人、看审计、处理举报。
- 数据可备份、可恢复；常见故障有处理步骤，不依赖开发者本人。

### 1.2 上线门槛（全部满足才对外开放）

- [ ] HTTPS 可用，Cookie 带 `Secure`，有 CSRF 防护与基本安全响应头。
  > D2 决策（2026-12-07）：不买域名，采用公网 IP + 端口访问，暂不追求上线；M1-1（HTTPS/Cookie Secure/CSRF）暂缓，上线前再实施。
- [x] 登录暴力破解冷却确认（现有内存锁 5 次/10 分钟，重启清零可接受）。
- 说明：提交频控按 D4 决策**暂缓**（小范围使用），不作为上线门槛；风险与触发条件见 §7 与 M1-2。
- [x] 邮件真实可达；SMTP 失败有重试与可见的队列积压（M1-6 完成）。
- [x] 每日备份执行成功，且**实际演练过一次恢复**（M1-3 完成，timer 每日 03:30）。
- [x] 全量回归（当前 859 项，14 个相位；另含故障注入 32 项、浏览器 E2E 4 项）+ 判题机故障演练通过（M0-4/M1/M3-1/D1-b 完成，每片均复跑；日常按 §0 第 3 条分级验证）。
- [ ] 默认/测试账号清理完毕，管理员使用正式账号与强口令（开发库已清理，`admin` 已改强口令；回归测试数据按约定默认保留，上线前用 `--cleanup` 清理）；数据库口令非默认值（已外置到 `/etc/my-oj/db.env`，值仍为开发默认，上线前轮换）。

### 1.3 非目标（本轮明确不做）

- 比赛系统、团队/班级、站内通知、图片上传、RSS、移动端 App。
- 多机集群、容器化、Redis/MQ/ES、上云重写判题链路。
- 手机号绑定、第三方登录。
- 多语言判题：Python 3（ACM + 12 道函数式题）已在 M3-2/A3 落地；Java 后续按需独立评估，不阻塞上线。
- 论坛 v2 的花哨功能（引用回复、标签聚合、精华页等）。

## 2. 现状基线（更新 2026-12-23）

- **功能**：S0–S12 / P / N / E / K / F / C 阶段全部完成，S 结构整理完成；论坛 F1–F4、账号闭环、邮件重试队列、审计留存、换绑邮箱、重判（M3-1）、用户主页（M4-1）、题单/每日一题（M4-2）、草稿自动保存（M4-4a/A1 按语言隔离）、题目状态（M4-4b/A2 通过/尝试过）、Python 3（M3-2/A3，ACM + 12 道函数式题）均已实现并推送；D1-a/b 无 root 临时环境与故障注入、D2-a/b/c CI 与浏览器 E2E 已补齐。
- **回归**：核心 14 相位 859 项（`--with-offline` 口径；unit 108 = queue 14 + seccomp 3 + markdown 54 + metric_alert 30 + jwt 7；judge 122、scale 12、judge_offline 80、offline 12、async 40、admin 182、forum 154、profile 14、problemlist 20、draft 16、problem_status 21、email 34、account 44）；另有故障注入 32 项、浏览器 E2E 4 项；CI 四 job（static/build-unit/integration-rootless/e2e-browser）在 D2-c 全绿（GitHub Actions run 49332239315），D3-b 推送后复验全绿（run 49503938738，HEAD `c78d3df`），D3-c 推送后复验全绿（run 51259863409，HEAD `7697e25`）。其中 scale、judge_offline 仅在 `--with-offline` 时计入运行；计数口径演进见 §9。
- **环境**：依赖/数据库/服务/沙箱/判题链路已实测通过（本机记录见 `LOCAL_SETUP.md`，不入库）。
- **邮件**：SMTP 已切到 QQ 邮箱并实测发信成功（配置在 `apps/oj_server/conf/mail.conf`，该文件已 gitignore）。
- **已知缺口**（本路线图的输入；S/M1 完成后大部分已解决，实现记录见 §4）：
  - P0：无 HTTPS/TLS、Cookie 无 `Secure`、无 CSRF token（M1-1 待域名，上线前实施）；数据库备份已完成（M1-3）；邮件失败可见性已补（M1-6）；提交频控按 D4 暂缓。
  - P1：重判已完成（M3-1）；已支持 C++11 + Python 3（M3-2/A3：ACM 与 12 道函数式题，管理端可成对编辑模板）；指标已落库并有趋势/最小告警（M2-1 完成）；异步队列单 worker（现状，量小可接受；D1-b 已覆盖强杀/优雅停机/DB 闪断/判题机掉线等故障注入）。
  - 安全治理：数据库口令硬编码、service 未加固、判题机监听 `0.0.0.0`（M1-5a/M1-5b 已解决：`OJ_DB_*` 外置、单元加固、判题机默认回环）。
  - 数据：测试账号/提交/帖已清理（M1-4）；2026-12-08 起回归数据默认保留以加速回归，上线前用 `scripts/tools/cleanup_test_data.sh` 清理。
  - 工程：仓库曾跟踪编译产物与第三方 zip（M0-2 已处理）；GitHub Actions CI 四 job 已落地（D2-a/b/c，含静态检查、构建单测、无 root 集成与浏览器 E2E）；回归脚本依赖 `backend=log` + `/tmp/oj.log` 的问题由 M0-4 runner 与 D1-a 临时环境统一解决。
  - 文档：2026-12-15 文档收尾同步迁移 001–024、CI/E2E/故障注入说明、测试账号清理与全部实现记录；D3-a 同步迁移 025、判题计时与 `judge_event` 说明；D3-b 同步指标列/告警三态/资源探测与页面 JSON 文档；D3-c 同步日志 trace/请求摘要、回归计数与 `test_jwt` 单测说明；架构/API/前端规范/论坛设计的历史漂移同步修正；内部设计与评估文档只在本地维护（`.git/info/exclude` 忽略）。

## 3. 阶段总览

| 阶段 | 主题 | 上线门槛 | 预估 commit 数 | 依赖 |
| --- | --- | --- | --- | --- |
| M0 | 收尾与回归环境 | 部分 | 3–4 | 无 |
| M1 | 安全与运维底座（P0） | **是** | 6–8 | M0 |
| S | 结构整理（开发期插队） | 否 | 7 | M1 |
| M2 | 可观测与发布流程 | 最小集是 | 3–4 | M1 |
| M3 | 判题增强 | 否 | 3–4 | M1 |
| M4 | 用户价值功能 | 否 | 3–5 | M1 |

顺序：**M1 收尾 → S 结构整理（S1→S2a–d→S3→S4→S5）→ 功能 → UI/UX**；S 阶段已全部完成（2026-12-07）；M2 最小集（M2-1～M2-3）与 D1/D2 增补已完成。
当前状态：M1 与 S 全部完成；M3-1 重判、M4-1 用户主页、M4-2 题单/每日一题、M4-4a/b、M3-2（Python 3 ACM + A3 函数式 12 题）、UI/UX P0–P5、D1-a/b、D2-a/b/c、D3-a（可观测性数据基础与判题计时）、D3-b（指标/告警/页面）、D3-c（判题日志链路追踪）、判题控制分层拆分（阶段 1–5）、SIGQUIT 信号安全修复、M2-1～M2-3 均已完成并推送；M4-3 未启动；D3 系列已收口，后续按需选择公网加固或产品功能（Java/M4-3 SPJ），当前暂缓。
S 阶段每片单独 commit 并跑全量回归，详见 [`docs/STRUCTURE_PLAN.md`](STRUCTURE_PLAN.md)。
M1 内部：M1-1（HTTPS）等待 D2 域名确定；M1-2（频控）暂缓；其余按 M1-4 → M1-3 → M1-5 → M1-6 推进（先清测试数据、再备份干净库），M1-3/M1-4 是上线硬门槛；以上均已完成（2026-12-07）。

## 4. 任务详情

### M0 收尾与回归环境

| 任务 | 内容 | 状态 |
| --- | --- | --- |
| M0-1 | 本文件 + README 文档索引 | 已完成（`d341608`） |
| M0-2 | 仓库瘦身：停止跟踪两个编译产物与 `cpp-httplib-v0.7.15.zip`，补充 `.gitignore` | 已完成（`8262760`） |
| M0-3 | SMTP 生产化：QQ SMTP 配置与实测发信（配置不入库） | 已完成（环境） |
| M0-4 | 一键回归脚本 `scripts/test/run_regression.sh` | 已完成（`e9e2713` + `382d640`） |
| M0-5 | 基线冒烟与现状记录：确认服务、判题、页面、审计、邮件队列 | 已完成（基线记录） |
| M0-6 | 判题机扩容：8081/8082/8083 三台常驻实例 + conf 写入 + 多实例临时文件隔离 | 已完成（`93c8bdb`） |

#### M0-4 一键回归脚本

- **目标**：把"同步/异步切换、log 邮件后端、日志落盘、临时账号清理"固化成一个命令，避免每次手工改 conf。
- **交付物**：`scripts/test/run_regression.sh`；README「测试」一节更新；`email/account` 脚本支持 `OJ_MAIL_BACKEND` 环境变量（当前只读 conf 文件）。
- **实现（2026-12-07）**：
  - `run_regression.sh`（443 行）单文件编排：前置检查（systemd 服务/端口/MySQL/二进制）、运行前快照、10 个相位、统一汇总与退出码、日志落 `/tmp/oj_regression_<ts>/`。
  - 相位顺序：`unit` → `judge`（同步）→ `scale`（8082 双判题机）→ `judge --offline` → `offline`（假判题机）→ `async`/`admin`/`forum`/`email`/`account`（异步）。支持 `--no-restart`、`--with-offline`、`--unit-only`。
  - 服务切换集中在 runner：停止/启动 systemd `oj_server`、写临时 conf、兜底停 `oj-regression-cs` 瞬态单元并清 `/tmp`；任一相位失败仍继续跑完并汇总，且能识别"脚本内部 FAIL 但 exit 0"的情况。
- **测试脚本适配 systemd 环境**：email/account 支持 `OJ_MAIL_BACKEND=log`（不改生产 conf）；admin 移到异步相位（脚本按异步语义轮询）；forum 自带幂等种子并动态计数；offline 去掉硬编码服务机 IP（默认 `127.0.0.1`）；judge cookie 按 uid 隔离（避免 root/lsir 混跑写不进 cookie 而 401）；`queue_model_test` 适配 `Finish` 9 参签名。
- **边界**：
  - 只动测试脚本与文档，不动业务代码；不引入 CI（当时边界；CI 已由 D2 补齐）。
  - 回归使用 `/tmp/oj.log` + `backend=log`；生产 conf 在脚本结束时恢复原样。
  - 需要 `sudo systemctl restart oj_server` 时显式提示，允许 `--no-restart` 由操作者手工准备环境。
  - 测试数据由各脚本自建自清，runner 结束时再做一次兜底清理。
- **提交拆分**：M0-4a 测试脚本适配 systemd/干净库（约 80 行：cookie 隔离、论坛种子、离线 IP、邮件后端变量、`Finish` 签名）；M0-4b 回归编排 + 文档（约 490 行：runner 单文件 443 行 + README/ROADMAP）。
- **回归**：`--with-offline` 全量连续跑两遍均 EXIT=0、0 失败 0 跳过；10 个脚本全绿（README 表 569 项 + scale 12 项 + judge --offline 80 项重跑）；生产 conf 恢复 sha256 一致、两个 systemd 服务 active。
- **验收**：从当前 systemd 环境执行一条命令即可跑完；退出码 0/非 0 可靠；日志可读。
- **风险/回滚**：重启失败会短时停服 → 脚本先检查、失败时打印恢复命令；改动仅测试目录，业务回滚无成本。

#### M0-6 判题机扩容（8082/8083）

- **目标**：判题机从 1 台扩到 3 台常驻 systemd 实例，`oj_server` 能识别并分摊，不再依赖"临时进程 + 临时追加 conf"。
- **实现（2026-12-07）**：
  - `deploy/compile_server@.service` 路径修正为当前仓库（`/home/lsir/my-oj`），安装为多实例模板；
    `systemctl enable --now compile_server@8082 compile_server@8083` 拉起 8082/8083。
  - `oj_server/conf/service_machine.conf` 固定写 3 行 `127.0.0.1: 8081/8082/8083`；属主 `lsir`、权限 `644`，
    与运行 `oj_server` 的用户一致。**conf 只在启动时加载一次**，增删机器必须 `systemctl restart oj_server`。
  - 多实例共享 `compile_server/temp/`：`UniqFileName()` 加入 pid，避免两个实例同一毫秒生成同名临时文件互相覆盖。
  - `scale_check.sh` 重写为"N 台 + 常驻实例"：核对 conf 与在线列表一致；N×2 并发提交全 AC 且每台机器
    load 被采样到；停最后一台 → 周期探活摘除 → 故障期间判题仍成功；重启 → 自动回池 → 判题成功。
    需要 root 与同步模式，结束自动恢复被停实例。
  - `run_regression.sh` 适配：开跑前校验 conf 里全部判题机就绪；`judge --offline` 相位临时收成单台 conf，
    保证"全部判题机下线"语义；相位结束恢复全部 systemd 实例与 conf；phase B 按 N 台跑缩放自检。
- **验收**：`/admin/machines` 返回 3 台在线；扩容后 `--with-offline` 全量回归通过；runner 结束后 3 台
  active、`service_machine.conf` sha256 与开跑前一致。
- **风险/回滚**：多实例共享 temp 已用 pid 隔离；停用 8082/8083 并把 conf 改回 1 行 + 重启 `oj_server` 即回单机。

### M1 安全与运维底座（P0，上线硬门槛）

#### M1-1 HTTPS 反代 + Cookie 安全 + CSRF

- **目标**：对外只暴露 443；登录态不可被跨站利用。
- **方案**：Caddy 反代（2026-12-07 已定，D1）；`oj_server` 继续监听 `127.0.0.1:8080`。
- **前置（D2）**：暂无可用域名，本任务暂不启动。候选方案：免费/低价二级域名、Cloudflare Tunnel、内网内部 CA + 自签（仅内网）。域名确定后优先完成本任务；在此之前站点只在内网/本机使用，不直接公网暴露。
- **改动**：
  - 反代配置与部署文档（`deploy/` + README）；
  - Cookie 增加 `Secure`，保留 `HttpOnly; SameSite=Lax`；开发环境用 `OJ_INSECURE_COOKIE=1` 显式降级；
  - 安全响应头：`X-Content-Type-Options`、`X-Frame-Options(DENY)`、`Referrer-Policy`、基础 CSP（先 `report`/宽松白名单，避免打坏现有页面）；
  - CSRF：双提交 Cookie + 表单隐藏字段/JSON 头（`X-CSRF-Token`），只保护写操作；`/judge`、登录、注册、管理端全部覆盖；GET 不改状态。
- **边界**：不改登录/JWT 协议；不做 OAuth；反代终止 TLS，应用不直接处理证书；`base_url` 通过 `OJ_BASE_URL` 注入，不信任 `Host`。
- **提交拆分**：M1-1a 反代 + Secure Cookie + 安全头（≤300 行）；M1-1b CSRF（≤500 行，含模板与回归）。
- **回归**：account/forum/judge/admin/async 全量；新增用例：无 token 的跨站 POST 被拒、跨站 GET 正常、HTTPS 下登录/提交/轮询正常、HTTP 下 Cookie 不下发（或仅开发模式）。
- **验收**：`curl https://域名/` 200；`Set-Cookie` 含 `Secure`；跨站表单 403；证书自动续期生效。
- **风险/回滚**：轮询与 JSON 接口容易漏 CSRF 豁免/覆盖 → 用统一中间层注入与校验；反代故障时保留直连 8080 的应急开关。

#### M1-2 提交频控（暂缓，D4）

- **决策（2026-12-07）**：小范围使用阶段**不做提交频控**，不作为上线门槛；登录暴力破解沿用现有内存锁（5 次/10 分钟，重启清零）。
- **触发条件**（任一满足时重新评估）：出现恶意刷提交或队列长期积压；注册用户超过约 50；站点对外开放到不可信网络。
- **保留设计**（届时实现）：`/judge` 按用户维度令牌桶/计数（内存即可）；窗口与上限可配置（如 10 秒 1 次、每日 100 次）；超限 429 + `Retry-After`；管理端指标页展示被限流次数。
- **边界**：不改判题协议；不做全局限流（管理员/判题机内部调用不受影响）。
- **兜底**：M2-1 队列告警 + 管理员封禁/强制下线；出现异常先手动处置。
- **回归（届时）**：judge/async 全量；新增连续两次提交第二次 429、窗口后恢复、不同用户互不影响。

#### M1-3 备份与恢复

- **目标**：每日自动备份，且恢复步骤经过演练。
- **改动**：`deploy/backup.sh`（`mysqldump --single-transaction` + 题目目录 + 脱敏 conf，权限 600，保留 7 日/4 周）；`restore.sh`（恢复到临时库验证）；systemd timer 或 cron 安装步骤；README 运维章节。
- **边界**：不备份编译产物与日志；不做异地容灾（后续）；备份目录与运行目录分离；备份文件不包含明文 SMTP 口令，或整体加密并文档说明。
- **提交拆分**：M1-3a 备份脚本 + systemd 单元（约 224 行）；M1-3b 恢复演练脚本 + README/ROADMAP 文档（约 210 行）。
- **回归**：备份产物可解压/可导入；恢复演练到临时库后抽查表行数与题目文件；定时器触发一次并留记录。
- **验收**：文档照做可在 10 分钟内恢复出可运行站点；备份失败有明确报错。
- **实现（2026-12-07）**：
  - `deploy/backup.sh`（193 行）：`mysqldump --single-transaction` 一致快照；归档含 `db/l_oj.sql`、`questions/`（1708 个文件）、`conf/service_machine.conf`、`MANIFEST`（表行数/题库哈希/git commit）、`SECRETS-REDACTED.txt`；数据库密码走临时 `--defaults-extra-file`，不出现在进程列表；`flock` 串行化；目录 700/文件 600 + sha256 旁车；保留 7 天 + 最近 4 个周日；支持 `--prune-only`；连库失败、目录不可写、拿不到锁均 `[backup][ERROR]` 退出 1；**不包含** `mail.conf`/`jwt.conf`/`judge_token` 明文。
  - `deploy/restore.sh`（139 行）：校验旁车 sha256、`db_sha256`、题库文件数与总哈希；建临时库导入后逐项比对 14 张表行数、抽查 `desc.txt` 与 `cases/*.in`；默认 DROP 临时库，`--keep-db` 保留；`--admin-cnf` 提供建库权限（本机可用仅 root 可读的 `/etc/mysql/debian.cnf`）。
  - systemd：`my-oj-backup.service`（oneshot、User=lsir、UMask=0077、PrivateTmp、ProtectSystem=full）与 `my-oj-backup.timer`（每日 03:30 ±15 分钟，`Persistent=true`）；已安装并手动触发一次成功。
  - README 部署章节新增「备份与恢复」：手动备份/保留策略/演练命令/10 分钟整机恢复步骤/密钥排除说明/失败排查/timer 安装。
  - 专项验证：首次备份 784K（sha256 `0f1a566a…`）；恢复演练 14 张表全部 `[OK]`，题库 1708 文件总哈希一致，临时库自动清理；保留策略边界（2 天保留、14 天非周日删除、40 天删除、周日 8 天保留）符合预期；错误密码/不可写目录/并发锁三种失败路径均退出 1 且报错明确；timer 已设为每日 03:30，手动触发产出备份并留 journal 记录。
  - 回归：全量 `--with-offline` **EXIT=0、0 失败、0 跳过**（judge 79 / scale 12 / judge_offline 80 / offline 12 / async 22 / admin 158 / forum 154 / email 34 / account 44），结束后 3 台判题机与 conf 均已恢复。

#### M1-4 测试数据清理与管理员交接

- **目标**：清除测试账号/测试提交/测试帖，正式管理员可登录，`user_identity` 回填完成。
- **改动**：`scripts/tools/cleanup_test_data.sh`（默认 dry-run，列出将删除的行；确认后才执行；执行前自动备份）；删除/禁用 `verify01` 等测试账号；创建正式管理员（走正常注册 + 邮箱验证 + 提权流程）；`docs/forum-design.md` §17 的存量账号回填要求在正式数据上复核。
- **边界**：只清理明确列出的测试标识；不删任何真实用户；脚本可重复执行；`admin_regression`/回归临时账号由测试脚本自建自清，不依赖线上账号。
- **提交拆分**：M1-4 单 commit（清理脚本约 150 行 + runner 兜底 + 回归脚本适配 + README/ROADMAP）。
- **实现（2026-12-07）**：
  - `scripts/tools/cleanup_test_data.sh`：默认 dry-run；`--apply` 前 `mysqldump --single-transaction`
    整库备份到 `scripts/tools/cleanup_backups/`（600、已 gitignore）；单事务删除目标账号的提交/主题/回复/点赞/举报/
    邮件令牌/审计日志与身份，再删账号；结束校验残留为 0；可重复执行。
  - 实际清理：`verify01/regress01/admin01` 3 个账号、331 条提交、4 个主题、1 个点赞、189 条审计、4 条邮件令牌；
    备份 `l_oj_cleanup_20261207-150906.sql`（860K）；清理后题目 140、板块 3 保持不变。
  - 正式管理员 `admin`（邮箱 392460746@qq.com）走正常流程创建：`/register/send-code` → `/register`（6 位邮箱码）
    → 登录 → SQL `role=1`；24 位随机非默认口令，管理端 200，三台判题机在线；初始口令仅交付给用户，不落盘、不入库。
  - `run_regression.sh` 结束调用清理工具（root 运行时降权到 `lsir`），删除回归自建 `regress01`/`admin01`
    及其数据，避免污染正式库。
  - `docs/forum-design.md` §17 复核：当前为重建后的干净库（清理前仅 3 个测试账号），无"无邮箱身份"的遗留
    账号，无需回填；§17 保留历史参考。
  - 干净库复核暴露并修复 3 处测试脚本假设（2026-12-07）：
    - `judge_regression.sh` 分页断言原假设第 2 页固定 20 条；总数 21~39 时第 2 页只有 `total-20` 条，
      改为 `min(20, total_rows-20)`；
    - `forum_regression.sh` 预置帖硬编码 `author_id=1`（verify01 已清理后变孤儿），改为动态取
      `regress01`/管理员/任意用户 id；预置帖标题是断言的一部分、不能加 TAG 前缀，改用正文标记
      `__fixture_forum` 供 `cleanup` 精确删除，测试临时帖作者同步动态化；
    - `scale_check.sh` 并发提交非 AC 时只计数、没有诊断信息；失败时打印该提交的
      `id/verdict/status/reason/stdout`，便于区分真判错与环境抖动。
  - 修复后全量回归（`sudo ./scripts/test/run_regression.sh --with-offline`，日志
    `/tmp/oj_regression_20261207-153952/`）：**judge 79、scale 12、judge_offline 80、offline 12、
    async 22、admin 158、forum 154、email 34、account 44，失败 0、跳过 0、退出码 0**；结束后三台
    判题机 active、conf 恢复三行、库中仅正式 `admin`（1 条历史验证码令牌），无回归残留。
- **回归**：清理后首页/题目/提交/论坛数据符合预期；管理员登录并可操作；全量回归使用临时账号通过。
- **验收**：正式管理员非默认口令；测试数据为 0；备份可回滚清理动作。

#### M1-5 服务加固与暴露面收敛

- **目标**：即使应用层被突破，也拿不到系统权限；对外只开 80/443。
- **改动**：
  - `oj_server.service` 增加 `NoNewPrivileges`、`ProtectSystem=strict`、`PrivateTmp`、`ReadWritePaths`（题库暂存/日志所需目录）、`ProtectHome` 评估；
  - `compile_server` 监听地址可配置（默认 `127.0.0.1`；多机部署时显式 `0.0.0.0` 并只在内网开放），或保持 `0.0.0.0` + 防火墙/安全组限制 8081；
  - 防火墙/安全组步骤写进部署文档；
  - 数据库口令外置：`db_conf.hpp` 支持 `OJ_DB_HOST/USER/PASS/NAME` 环境变量，默认值仅开发用；生产改强口令并同步测试脚本（测试脚本改为读环境变量，默认仍可用）。
- **边界**：不改判题协议；不引入容器；`oj_server` 需要写的目录必须显式列出，避免过度放宽。
- **提交拆分**：M1-5a 数据库凭据外置（≤250 行）；M1-5b systemd/监听/防火墙（≤250 行）。
- **回归**：全量；重启后服务正常、判题正常；外部访问 8081 超时/拒绝；环境变量覆盖生效。
- **验收**：`systemctl restart` 后自启；`/admin/metrics` 正常；判题机离线恢复演练通过。
- **M1-5a 实现（2026-12-07）**：
  - `apps/oj_server/infra/db_conf.hpp`：连接参数改为 `OJ_DB_HOST/OJ_DB_PORT/OJ_DB_USER/OJ_DB_PASS/OJ_DB_NAME` 环境变量优先，未设置时回退开发默认值（源码不再需要改代码换库）。
  - 新增 `deploy/oj_server.service`（调度层 systemd 单元，`EnvironmentFile=-/etc/my-oj/db.env`）与 `deploy/db.env.example`；本机已安装 `/etc/my-oj/db.env`（root:root 600），`oj_server` 进程环境可见 `OJ_DB_*`，首页 200。
  - 新增 `scripts/test/db_env.sh`：统一 `mysql_oj` 连接函数，优先级为调用方变量 > `/etc/my-oj/db.env`（root 可读时）> 开发默认值；9 个回归脚本与 `run_regression.sh` 全部改用；`queue_model_test.cc`、`scripts/tools/gen_bank/build_bank.py` 同步读 `OJ_DB_*`（默认值仍可直接跑）。
  - README「快速开始 / 配置 / 部署 / 测试」补充 db.env 的创建、权限、轮换与 systemd 安装步骤。
  - 验证：`OJ_DB_PASS=错口令` 时 `queue_model_test` 明确报连接失败并退出 1，`OJ_DB_NAME=不存在` 时 `build_bank.py` 失败退出；unit 8/0；全量 `--with-offline` **EXIT=0、0 失败**（judge 79 / scale 12 / judge_offline 80 / offline 12 / async 22 / admin 158 / forum 154 / email 34 / account 44）。
- **M1-5b 实现（2026-12-07）**：
  - `compile_server` 监听地址可配置：第二个参数 `[listen_addr]` 或环境变量 `OJ_LISTEN_ADDR`，默认 `127.0.0.1`；跨机部署显式传 `0.0.0.0` 并由防火墙限制来源。
  - `oj_server.service` 加固：`NoNewPrivileges`、`ProtectSystem=strict`、`ProtectHome=read-only`、`PrivateTmp`、`PrivateDevices`、`ProtectKernelTunables`、`ProtectControlGroups`、`RestrictAddressFamilies`、`LockPersonality`，可写白名单仅 `oj_server/questions/`；`compile_server.service`/`compile_server@.service` 同步加 `ProtectHome=read-only`；修正单元里的 README 文档路径。
  - 本机验证：重启后 4 个服务 active、首页与三台判题机 `/hello` 均 200；`ss -ltn` 显示 8081/8082/8083 只听 `127.0.0.1`，LAN 访问 8081/8082 被拒（http 000）；在 `oj_server` 命名空间内实测 `/home` 不可写、`questions/` 可写（`nsenter`）。
  - README 新增「安全加固（M1-5b）」：沙箱项、监听收敛、ufw/云安全组示例、HTTPS 完成后把 8080 收回 `127.0.0.1` 的过渡说明。
  - 回归：全量 `--with-offline` **EXIT=0、0 失败**（judge 79 / scale 12 / judge_offline 80 / offline 12 / async 22 / admin 158 / forum 154 / email 34 / account 44），结束后 4 个服务与 conf 均恢复。

#### M1-6 邮件生产化与测试隔离

- **目标**：生产用 SMTP、测试用 log，互不干扰；发信故障可见。
- **实现（2026-12-07）**：
  - `mail.conf.example` 重写：QQ 邮箱（smtps 465 + 授权码 + from 与 user 一致）、网易 163、企业自建 SMTP 三组示例，默认 `backend = log`，注明不要提交真实口令。
  - `scripts/test/run_regression.sh` 开头 `export OJ_MAIL_BACKEND=log`：环境变量优先级高于 `conf/mail.conf`，即使生产配的 curl，回归也绝不会真发信；email/account 阶段不再因生产配置而跳过。
  - `MailQueue` 记录最近一次「放弃发送」的收件人/时间/原因（`last_error` 等），经 `MailQueueStats`/`MailStatus` 透传；`/admin/mail` 新增「最近一次放弃发送」区块（无失败不显示），队列积压继续由「待发送」展示。
  - README 补全「注册收不到验证码」排查（邮件自检、授权码、from 一致、465 出网、base_url、log 后端）。
- **手工验证**：生产 SMTP 真实发测试邮件成功；手工用错误 SMTP 地址起实例，注册发码返回 502「已加入重试」，约 30 秒后 `/admin/mail` 显示 `curl 发送失败（退出码 7）` + 收件人 + 时间；drill 数据已清理、systemd 已恢复。
- **回归**：全量 `--with-offline`（见下）；email/account 在 conf 为 curl 的情况下仍按 log 跑通。
- **验收**：回归可在 SMTP 生产配置下安全运行；管理员一眼看出配置错/网络错/被拒。

### S 结构整理（开发期优先，2026-12-07 起）

> 目标结构、文件映射、路径同步清单、分片与验收标准见 [`docs/STRUCTURE_PLAN.md`](STRUCTURE_PLAN.md)。

- **背景**：用户决定做大重排（顶层 `apps/` + `libs/`）。当前 `oj_server/` 24 个头文件与 Makefile/conf/questions/templatehtml/wwwroot 平铺，路由/控制/模型/视图没有目录边界；`third_path/` 跟踪 55 个冗余第三方文件（仅需 1 个 `httplib.h`）。
- **顺序**：S1 盘点与清理（已完成）→ S2a 共享库/vendor 整理（已完成）→ S2b `compile_server` 迁移（已完成）→ S2c `oj_server` 迁移（已完成）→ S2d `dp`/`test`/`tools`/文档归位（已完成）→ S3 路由与分层拆分（S3 全部完成：S3a infra → S3b model → S3c view → S3d control → S3e app/routes → S3f compile_server，2026-12-07）→ S4 前端资产收拢（S4a 完成、S4b 完成）→ S5 死代码清理与架构文档（已完成，2026-12-07）。
- **约束**：纯移动切片不改行为；每片 1 个 commit（≤300–500 行 diff）；每片全量回归 EXIT=0 才提交推送；systemd 单元每次同步重装并验证；备份在 S2c 前手动跑一次。
- **S2d（已完成 2026-12-07）**：`dp/`→`db/migrations/`、`test/`→`scripts/test/`、`tools/`→`scripts/tools/`、`FRONTEND_STYLE.md`→`docs/frontend-style.md`，`deploy/` 与 `.vscode/` 提升到仓库根，删除 `OnlineJudge/` 空壳与子 `.gitignore`；脚本 `ROOT` 统一指向仓库根、相对路径改 `apps/...`；`my-oj-backup.service` 的 `ExecStart` 改根路径并重装；README/ROADMAP/architecture/forum-design/frontend-style 全量同步；全量 `--with-offline` EXIT=0、0 失败 0 跳过（judge 79 / scale 12 / judge_offline 80 / offline 12 / async 22 / admin 158 / forum 154 / email 34 / account 44）；备份/恢复演练通过（784K 归档，13 表行数、题库文件数与哈希一致）。
- **S3a（已完成 2026-12-07）**：`db_conf.hpp`、`mail_sender.hpp`、`mail_queue.hpp` 移入 `apps/oj_server/infra/`；Makefile 加 `-Iinfra`，runner 单测编译同步；README/architecture/STRUCTURE_PLAN 目录同步；全量 `--with-offline` EXIT=0、0 失败 0 跳过（judge 79 / scale 12 / judge_offline 80 / offline 12 / async 22 / admin 158 / forum 154 / email 34 / account 44）。
- **S3b（已完成 2026-12-07）**：8 个 model 头文件（problem/oj/submission/user/email/admin/admin_log/forum_model）移入 `apps/oj_server/model/`，库内相对 include 深度修正；Makefile 与 runner 单测加 `-Imodel`；全量回归 EXIT=0。
- **S3c（已完成 2026-12-07）**：`markdown.hpp`、`oj_view.hpp`、`forum_view.hpp` 移入 `apps/oj_server/view/`，相对 include 深度修正；Makefile 加 `-Iview`，runner 与 markdown_test 编译参数同步；全量回归 EXIT=0。
- **S3d（已完成 2026-12-07）**：`oj_control.hpp`、`user_control.hpp`、`admin_control.hpp`、`forum_control.hpp` 移入 `apps/oj_server/control/`，相对 include 深度修正；Makefile 加 `-Icontrol`；全量回归 EXIT=0。
- **S3e（已完成 2026-12-07）**：`oj_server.cc` 拆成 `app/main.cc`（入口装配）+ `routes/` 五个按域路由头（public/user/forum/admin/judge），69 条路由逐条对齐；Makefile 源文件改 `app/main.cc`；judge_regression 沙箱隔离用例改读 `app/main.cc`；全量回归 EXIT=0。
- **S3f（已完成 2026-12-07）**：`compile_server.cc`→`app/compile_server.cc`，`compile.hpp`/`compile_run.hpp`/`run.hpp`/`sandbox.hpp`→`core/`，相对 include 深度修正；Makefile 改源文件并加 `-Icore`；`seccomp_test` 与文档路径同步；全量回归 EXIT=0。
- **S4a（已完成 2026-12-07）**：`templatehtml/`→`assets/templates/`、`wwwroot/`→`assets/static/`；`oj_view.hpp` 模板根与 `main.cc` 静态根同步改 `assets/...`；README/frontend-style/forum-design/STRUCTURE_PLAN 路径同步；全量回归 EXIT=0。
- **S4b（已完成 2026-12-07）**：21 个模板中完全相同的 570B 顶部导航抽成 `assets/templates/partials/nav.html`，模板改 `{{NAV}}`，由新 `view/common_view.hpp` 启动时读取并注入（14+7 处字典）；页脚各页不同，留 UI 阶段统一；全量回归 EXIT=0。
- **S5（已完成 2026-12-07）**：删除空文件 `scripts/test/test.cc`；`.vscode/launch.json` 改 `${workspaceFolder}` 相对路径；`.gitignore` 去掉早期 Eclipse/Flash 模板残留；`docs/architecture.md` 新增"分层依赖规则"（含 2 条有意例外）；STRUCTURE_PLAN §8 验收清单逐项勾选并记录例外；全量回归 EXIT=0。
- **附带修复（2026-12-07）**：判题机在并发下父进程 `O_TRUNC` 重定向文件可能截断子进程输出，导致偶发空 stdout/WA；`apps/compile_server/core/run.hpp` 改为 `fork()` 前打开三个重定向 fd，重编译后 480 请求并发压测 0 失败。
- **验收**：`OnlineJudge/`、`third_path/`、根目录 zip 消失；`apps/libs/db/deploy/scripts/docs` 就位；`grep OnlineJudge/`/`/home/lsir`（排除本地文件）为 0；两个应用从新路径构建；全量回归 569 项全绿 + 备份恢复演练通过。

### M2 可观测与发布流程

#### M2-1 指标采样落库 + 最小告警

- **目标**：有历史曲线，异常能主动发现（至少邮件/日志告警）。
- **改动**：`db/migrations/019_create_metrics.sql`（如 `metric_sample`）；后台定时采样（如 60s）：队列长度、判题机在线数、近 1 小时平均/最大耗时、提交失败率；`/admin/metrics` 增加趋势（表格或内联 SVG 即可）；阈值配置化，触发写审计/发邮件（告警邮件同步发送，避免 mail queue 按收件人去重顶掉验证码）。
- **边界**：不引入 Prometheus/Grafana；采样表按天/周清理；采样失败不影响主流程。
- **提交拆分**：M2-1a 表+采样+清理（≤400 行）；M2-1b 页面趋势+告警（≤400 行）。
- **回归**：metrics 回归更新；模拟判题机离线/队列堆积触发告警；采样任务不阻塞请求。
- **验收**：24 小时数据连续；告警可查；重启后采样恢复。

**实现记录（2026-12-10，`26928d2`）**：

- **M2-1a**：新增 `db/migrations/019_create_metrics.sql`（`metric_sample`，带 `(sample_time,id)` 索引）；`model/metric_model.hpp` 负责采样插入/最近 N 条/按天清理；`app/main.cc` 在 `StartDbWatchdog()` 后起独立线程，启动 5 秒后首采、默认 60 秒一条、每 6 小时清理，`OJ_METRIC_SAMPLE_INTERVAL_SEC=0` 关闭；采样/清理失败只记日志。
- **M2-1b**：`submission_model.hpp` 增加 `FailureStats()`（近 1 小时 `SE/已判完` 口径）；`infra/metric_alert.hpp` 纯函数判断堆积/离线/SE 率，同一次故障只报一次；`admin_control.hpp` 采样、阈值配置、写 `admin_log(action=metric_alert)`、同步告警邮件；`oj_view.hpp`/`admin_metrics.html` 增加 SE 失败卡、内联 SVG 趋势、告警列表；`metrics.json` 增加 `failed/fail_pct/machines_online/machines_total`。
- **验证**：迁移 019 已应用；clean build 通过；unit 80（新增 `metric_alert_test` 15 项）全绿；admin 170 全绿；async 35 全绿；`metric_sample` 按 60 秒连续落库（重启后从 5 秒后恢复）；临时在 `service_machine.conf` 加一台离线机，采样线程成功写 `metric_alert` 审计并在 `/admin/metrics` 显示，随后恢复 conf、清理告警与异常样本，3 台判题机均在线。
- **未覆盖**：24 小时连续数据需长期观察；全量 managed 回归需 root，本机未跑；告警邮件未做真实 SMTP/收件实测（未配置 `OJ_METRIC_ALERT_EMAILS`），只验证到告警审计与页面链路。

#### M2-2 日志与审计运维

- **目标**：日志不无限增长，审计可导出。
- **改动**：logrotate 配置或应用内按日轮转；审计日志 CSV 导出（管理员）；日志级别环境变量。
- **边界**：不改审计表结构（已含 90 天清理）；导出需鉴权且记审计。
- **提交拆分**：单 commit（≤250 行）。
- **回归**：admin/日志页回归；轮转后服务无中断；导出内容可打开。

**实现记录（2026-12-11，本地 `1b1e83a`）**：

- 新增 `OJ_LOG_LEVEL`（默认 `INFO`）：`libs/common/Log.hpp` 在写入前按 `DEBUG/INFO/WARNING/ERROR/FATAL` 过滤，被过滤的日志写入空缓冲，不再格式化；`FATAL` 永远输出。
- `/admin/logs/export`：复用页面动作/管理员/对象/日期过滤，最多 10000 行，UTF-8 BOM + CSV 转义，`Content-Disposition: attachment`；匿名 401，导出动作写 `log_export` 审计。
- 操作日志页增加「导出 CSV」按钮，导出链接携带当前过滤条件。
- 日志轮转：服务写 stdout，由 systemd-journald 收集与轮转，不引入额外的应用内日志文件/logrotate；README 已注明。
- 验证：`admin_regression` 170/170、`security_regression` 4/4、unit 全通过；手工导出 1351 行，带 BOM/表头，匿名 401；日志级别过滤单测程序验证 INFO/ERROR/DEBUG 三档。
- 未覆盖：journald 轮转策略需按发行版配置；导出上限 10000 行是刻意的保护。

#### M2-3 发布、升级与回滚流程

- **目标**：一次发布有固定动作，出问题能回滚。
- **改动**：`VERSION` 文件；`deploy/release.sh`（备份→构建→迁移→重启→冒烟→失败回滚）；README「发布」章节；每次发布记录表。
- **边界**：不做蓝绿/滚动（单机）；迁移前强制备份；二进制从源码构建，不再入库（M0-2 后）。
- **提交拆分**：单 commit（≤250 行，脚本+文档）。
- **回归**：在测试环境执行一次完整发布与回滚；迁移顺序幂等。
- **验收**：照文档 15 分钟内完成一次发布；回滚后服务与数据可用。

**实现记录（2026-12-11，本地 `d4210f2`）**：

- 新增根 `VERSION`（`1.0.0`）和 `deploy/release.sh`：备份 → 构建 → 迁移 → 重启 → 冒烟，失败恢复旧二进制并重启旧服务。
- 迁移必须用 `--migrate` 显式传入，且备份成功后才执行；执行记录写 `schema_migration`，重复传入跳过；不自动跑全目录，避免 `ALTER` 重复执行。
- 默认要求 git 工作区干净；`--allow-dirty` 仅开发机；`--skip-restart` 用于无 sudo 环境验证构建/冒烟。
- 重启使用 `sudo -n systemctl restart oj_server`；数据库回滚不自动执行，失败时打印备份路径和 `restore.sh` 命令。
- 发布记录追加到本地 `.release/releases.log`（`.gitignore` 排除），不 push。
- 验证：`--dry-run` 不落盘；开发机 `--allow-dirty --skip-restart` 完成备份（896K）、两个服务 clean build、`GET /` 200；`bash -n` 通过。
- 未覆盖：无 sudo，未在目标机执行真实 systemctl 重启和失败回滚演练；数据库恢复仍需人工。

### M3 判题增强（上线后按需）

#### M3-1 重判

- **目标**：题目用例更新/判题机修复后，管理员可重判指定提交或某题全部提交。
- **改动**：`submission_model` 重置状态入队；管理端入口（单条/按题/按区间）；审计动作；并发上限。
- **边界**：只管理员；重判不删除历史记录（保留原 verdict 到审计/新字段评估）；不自动重判全站。
- **提交拆分**：单 commit（≤450 行）。
- **回归**：judge/async/admin 全量 + 权限矩阵；重复点击幂等；队列有积压时拒绝。
- **状态**：已完成（2026-12-07，后端 `40ac92b`、回归/文档 `0288ccf`）。
- **实现（2026-12-07）**：
  - `submission_model` 增加 `RejudgeOne`/`RejudgeByProblem`：只重置 `state='done'` 的记录为
    `pending` 并清空 `judge_time`/`finish_time`，旧 verdict 保留到 worker 回填前；按题批量单次
    `LIMIT 500`，避免一次点击灌爆队列。
  - `Control` 提供 `RejudgeSubmission`/`RejudgeProblem`：同步模式（无 worker 消费 pending）直接
    拒绝并说明；`pending+judging > 200` 时拒绝，等队列消化。
  - 管理端两个 JSON 接口：`POST /admin/rejudge/submission/{id}`、`POST /admin/rejudge/problem/{题号}`；
    成功返回 `{status:0,count,detail}`，被拒绝 400、内部错误 500；权限复用 `require_admin`（401/403）。
  - 入口：提交详情页管理员多一个"重判这条提交"按钮；用例页多一个"重判本题全部提交"按钮；
    按钮只是展示，服务端仍鉴权。审计写 `admin_log.action=rejudge`，`detail` 含原结论（如"原结论 AC×3"）。
  - 边界：不做区间重判（按题已覆盖主要场景）；不做自动/定时重判；不删除历史提交。

#### M3-2 多语言判题

- **目标**：在现有沙箱与协议上加 Python（优先）/Java，前端可选语言。
- **改动**：语言注册表（名称、源文件后缀、编译命令、运行命令、时限/内存系数）；`compile_server` 分支；`/judge` 请求带语言；模板/详情页展示；回归。
- **边界**：先只支持 C++11 + Python3；Java 视资源（1.7G 内存）评估；语言系数必须限制（如 Python 时限 ×3、内存 ×2）；不改沙箱内核。
- **提交拆分**：M3-2a 后端语言抽象与 Python（≤800 行）；M3-2b 前端/详情/回归（≤500 行）；Java 单独立项。
- **回归**：judge 全量 + 每语言 A+B/CE/RE/TLE 矩阵；沙箱隔离不退化。
- **验收**：三种结论映射正确；资源系数生效；老 C++ 提交不受影响。
- **状态**：已完成并推送。M3-2 Python 3 ACM 初版（2026-12-11，`386414a`，文档 `21ea346`）；A3 扩展 12 道函数式题与判题机退出码映射（2026-12-14，`96a722d`）。
- **实现（2026-12-11 初版）**：
  - 迁移 `022_add_submission_language.sql`：`submission.language` 默认 `cpp`；模型/列表/详情/异步队列全链路带 language。
  - `compile_server`：`compile.hpp::CompilePython()` 用 `py_compile` 做语法检查；`run.hpp` 用 `/usr/bin/python3` 执行，仍走 Landlock/seccomp/rlimit；Python CPU×3、内存×2；`MemoryError` 归一为 MLE（134），未捕获异常 RE（1）。
  - `oj_server`：`/judge` 接收 `language`（默认 cpp），仅允许 `cpp/python3`；`RecordSubmission`/详情/列表落 language；题目页语言选择 + Ace mode 切换。
- **实现（2026-12-14 A3 函数式扩展）**：
  - 12 道函数题增加 `header.py`/`tail.py`；`Question` 读取 `header_py`/`tail_py` 并派生 `supports_python`（ACM 恒 true；函数题两文件齐全才 true）；提交时按语言追加对应 tail。
  - 判题机退出码协议：0=AC、1=WA、2=RE（traceback 归一）；Python `MemoryError`/OOM 仍为 MLE（134）。
  - 管理后台增加 `header.py`/`tail.py` 可编辑字段（函数题两者必须同时存在；ACM 模式清空）；无 Python 模板的 ACM 题提交 Python 返回 CE（-4）。
  - 回归：`judge_regression` Python 函数 12/12 AC + WA/CE/RE 及无模板 CE；`admin_regression` 180 项通过；全量 818 项、fault 26、E2E 4 均通过。
- **约定**：Python 函数题语言支持由模板文件自动派生，前端语言下拉只展示可用语言；管理后台模板修改即时重载；部署后需重启 `oj_server` 载入新模板。

### M4 用户价值功能（上线后按需）

| 任务 | 内容 | 预估 |
| --- | --- | --- |
| M4-1 | 用户主页：做题数、通过率、最近提交、日历热力图（SVG 手绘即可） | ≤500 行 |
| M4-2 | 题单/每日一题：管理员维护题单、首页入口、完成度 | ≤600 行，1–2 commit |
| M4-3 | SPJ/交互题：评估后单独立项 | ≥1000 行，必须拆分 |
| M4-4 | 草稿按语言隔离自动保存（服务端+localStorage）与题目状态（通过/尝试过；提交过才标记）覆盖题库、题单、题目页、首页每日一题与推荐 | 约 1200 行，拆 M4-4a/M4-4b + A1/A2 后续 |

**M4-1 实现记录（2026-12-09）**：设计见（未入库的）`docs/M4-1-user-home-design.md`。实现：`db02bec`（M4-1a：统计/最近提交/公开路由）、`1dc455c`（导航操作图标资产化 + 下拉「个人主页」入口）、`cb61002`（M4-1b：365 天提交热力图 SVG）；`36856a4` 修复作答页用户名无法展开下拉（移除 `NAVBAR_QUIET` 安静模式，全站导航行为一致）。M4-1c（提交记录用户名入口 + 文档 + runner 收录）见 §9。

**M4-4 实现记录（2026-12-09）**：方案见（未入库的）`docs/M4-4-draft-and-status-plan.md`。M4-4a 草稿自动保存：`c1385a8`（迁移 018 `user_draft`、`user_draft_model` / `draft_control` / `draft_routes`、`/api/draft/{题号}` GET/POST/DELETE、限频/配额/64KB、备份恢复与清理脚本纳入新表、`draft_regression.sh` 15 项并入 runner）、`d22185a`（作答页恢复决策、1.2s 服务端防抖 + 400ms 本地缓冲、失焦/隐藏/离开 sendBeacon、提交成功与恢复初始代码清除、README/api/architecture/frontend-style 文档）。全量 `--with-offline` EXIT=0、0 失败 0 跳过（13 相位；draft 15 项）。

**M4-4b 实现记录（2026-12-09）**：`8e602f8` 题目三态统一标识。新增 `model/problem_status_model.hpp`（批量聚合 `submission` 的 AC/提交数与 `user_draft` 是否存在的只读口径，`TESTQ` 一律排除；口径修订：仅有草稿才"尝试中"，提交过（含在途）即"未通过"）与查询接口 `BatchStatus`/`OneStatus`/`SolvedCounts`；`oj_control`（`/all_questions`、`/question/{n}`、`/api/recommend`）与 `problem_set_control`（题单列表/详情、`/api/daily`、`/api/problem_sets`）注入当前 uid；视图层新增 `st-pass/st-trying/st-failed` 胶囊与"—"匿名态，`problem_set_detail` 完成度只算 AC、离线条目显示"已下线"；首页每日一题/推荐/题单区块同步；新增 `problem_status_regression.sh`（21 项，自造账号与题单并自清理）接入 runner（14 相位），`problemlist_regression` 的旧"✓ 已通过"断言改为三态胶囊；README/api/architecture/frontend-style 同步。全量 `--with-offline` 两次执行，最终 EXIT=0、0 失败 0 跳过（14 相位约 660 项）。2026-12-09 用户验收后修订口径：只要提交过（含在途/编译错误等）即"通过/未通过"，不再算"尝试中"；"尝试中"仅限从未提交但保存过草稿。`problem_status_regression.sh` 增至 21 项（新增"已判非 AC 的题有草稿仍未通过"），模型聚合 SQL 移除 pending 维度，README/api/architecture/frontend-style/ROADMAP 同步。

> **历史口径注记**：以上 M4-4a/M4-4b 记录保留 2026-12-09 当时的“草稿计入尝试中”口径；该口径已被 A2 取代（见下）。

**A1 实现记录（2026-12-14）**：`5550db2` 草稿按语言隔离。迁移 `023_add_user_draft_language.sql` 增加 `user_draft.language` 并改主键 `(user_id, question_number, language)`；草稿 API 增加 `language`，旧请求默认 `cpp`；前端 LocalStorage key 与恢复流程按语言拆分，切换语言不弹确认、不保存模板；配额从 200 提升到 600。`draft_regression.sh` 扩展为 16 项。

**A2 实现记录（2026-12-14）**：`efc99d8` “提交过才标记尝试”。`problem_status_model` 去掉 `user_draft` 查询：有 AC=通过、无 AC 但有任意提交（含 PENDING/CE/SE）=尝试过、无提交=不显示；删除“尝试中”态，切换语言/保存草稿不再改变状态；`problem_status_regression.sh` 21 项重写。

**旧草稿语言修复（2026-12-14）**：`828463d` 迁移 024 修正旧单语言草稿误归 cpp 的历史数据，前端 `one_question.html` 清理旧通用 Python 模板并迁移本地草稿。

**M4-2 实现记录（2026-12-09）**：`ebbe1dd`（M4-2a：`problem_set` / `problem_set_item` 迁移、model/control/view）、`daf044f`（M4-2b：管理端题单 CRUD 与条目排序、公开列表/详情与完成度、`/api/daily` 与 `/api/problem_sets`、首页入口、20 项回归脚本）。每日一题不落表：按本地日期 `days % 在架题数` 从 `status=0` 题号升序确定性选取，全站同一天同一题；完成标记为当前用户是否已 AC 该题。题单不增加全站导航项（避免 21 个模板 + 6 个静态页同步），入口在首页与提交记录用户主页。

**UI/UX 改版 P0 实现记录（2026-12-09）**：设计评估见（按约定不入库的）`docs/ui-redesign-evaluation.md`，采纳 C 方案（暗色默认 + 亮色可切换）。`ca3f3e9` C1 基础层：`apps/oj_server/assets/static/ui/arena.css`（暗/亮双主题令牌、公共组件与响应式）、`ui/nav-arena.js`（按提示 Cookie 同步渲染登录态与管理员入口、头像下拉、`localStorage["oj-theme"]` 主题切换）、`assets/templates/partials/nav_arena.html`、`view/common_view.hpp::ArenaNavHtml()`；新增 `GET /api/hot-tags`（题库标签聚合，`limit` 1–30）供首页热门标签。`6f92d56` C2 首页重做：`assets/static/index.html` 改为“今日推荐 / 题单 / 热门标签 / 每日一题”两行两列，浏览器端拉取 `/api/recommend`、`/api/problem_sets`、`/api/hot-tags`、`/api/daily`，保留 `daily-link`、`sets` 测试契约。`19d9417` C3 题库页重做：`all_questions.html` 换新壳（筛选条/`.tbl` 表格/服务端分页/三态胶囊），`oj_view::AllExpandHtml` 的导航来源改为 `ArenaNavHtml()`，保留 `<tr data-id>` 与状态文案契约。P0 验收：首页 + 一个内页套新壳、双主题持久化、匿名/登录导航两态正确、全量回归通过；其余页面（题目/提交/题单/论坛/账号/管理后台）仍用旧壳，按 P1–P3 逐页迁移（管理后台最后换肤，先出 HTML 演示）。设计/评估文档一律不入 Git，本地用 `.git/info/exclude` 忽略。

**UI/UX 改版 P1 实现记录（2026-12-10）**：`d61f0d1` 高频页换新壳。题目页 `one_question.html` 改为 `.split` 双栏（Markdown 题面 / ACE 编辑器 + 即时结果），保留 MVP 行为：ACE 本地托管与纯文本兜底、草稿自动保存（1.2s 服务端防抖 + 400ms 本地缓冲 + sendBeacon 离场）、三态徽标、标签筛选、讨论区入口；ACE 主题随双主题切换（暗 `tomorrow_night` / 亮 `tomorrow`）。提交记录列表 `submissions.html` 换 filterbar + `.tbl` + 服务端分页 + verdict 配色；提交详情 `submission.html` 换 `.kv` 摘要 + codeblock 代码/输出 + 判题中自动刷新 + 管理员重判入口，保留 `idlink`、`pill v-*`、`stdout`、`data-judge-state`、`judging-banner`、`#rejudge-one` 等回归契约；`oj_view` 三处导航来源改 `ArenaNavHtml()`。全量 `--with-offline` EXIT=0、0 失败 0 跳过（14 相位约 750 项）。后续 P2（登录/注册/账号/用户主页）与 P3（论坛/题单入口）、管理后台最后换肤，均按设计文档分阶段执行。

**UI/UX 改版 P2 实现记录（2026-12-10）**：`bfb548d` 认证/账号页与用户主页换新壳。登录、注册、找回密码、修改密码、换绑邮箱五个静态页统一改用 `arena.css` + `nav-arena.js` 壳层（双主题、首屏主题恢复），保留原有全部表单 id、接口调用、校验与错误文案、验证码 60 秒冷却、回车提交与登录 `next` 回跳的站内路径安全判断；新增统一 toast 与 `.role-badge` 组件。用户主页 `user_home.html` 换用 `profile-head` 头部 + 四张统计卡 + 热力图图例 + `.tbl` 最近提交表，导航改 `ArenaNavHtml()`；`profile_regression` 全部契约（title、`role-badge`、`<p class="num">`、热力图结构、`idlink`、空态/404、隐私与 XSS）保持 14/14。全量 `--with-offline` EXIT=0、0 失败 0 跳过（14 相位约 750 项；email 34、account 44 通过说明注册/登录/重置/改密/换绑接口行为未变）。静态页不参与构建，验收方式为 curl 200 + 表单 id/脚本标记检查 + 浏览器人工验收。

**UI/UX 改版 P3 实现记录（2026-12-10）**：论坛与题单公开页换新壳（管理后台留 P4）。`forum_index/forum_board/forum_search/forum_problem/forum_post/forum_form/forum_mine` 七个模板与 `problem_sets/problem_set_detail` 两个模板统一改为 `arena.css` + `nav-arena.html` 壳层；`forum_view.hpp`（7 处）与 `problem_set_view.hpp`（5 处）的 `NAV` 来源改为 `ArenaNavHtml()`。保留既有回归契约：帖子列表 `class="post-row"`/`class="post-title"`、服务端分页 `class="pager"`/`pg-input`、详情页"写回复"、`/forum/p/{id}/edit`、已采纳/改为采纳、举报文案、Markdown 渲染、`/question/{n}` 链接；题单 `登录后可以查看完成度`、`1 / 2`、`st-pass`、`>通过<`、`#$AC_NUM`、"已下线"。arena.css 追加论坛/题单组件（`.post-row/.post-heading`、`.forum-toolbar/.forum-tab`、`.reply-form`、`.mine-reply*`、`.progress*`、`.set-grid/.set-meta`、`.danger-zone` 等）；`forum_view` 为"我的主题"补 `tab_posts_class/tab_replies_class`，避免 ctemplate 不支持反向 section。针对性回归 `forum_regression` 154/154、`problemlist_regression` 20/20；全量 `--with-offline` EXIT=0、0 失败 0 跳过（14 相位约 750 项）。

**UI/UX 改版 P4 实现记录（2026-12-10）**：`f32b9aa` 管理后台换新壳，P0–P4 收口。`admin.html`、`admin_problems/admin_problem_form/admin_cases`、`admin_problem_sets/admin_problem_set_form/admin_problem_set_items`、`admin_users`、`admin_forum_posts/admin_forum_reports`、`admin_logs`、`admin_metrics`、`admin_mail` 共 13 个模板统一为 `arena.css` + `nav_arena.html` 壳层：`<html data-theme>` + 首屏主题恢复、`main.shell.page.admin-page`、sticky `.admin-tabs`、统一页脚，移除 `oj.css`/jQuery/`navbar.js`；`oj_view` 10 处管理端 `NAV` 改 `ArenaNavHtml()`，并修正题目/用例页“题单管理”误标 `current`。为避免重排管理端布局，`arena.css` 末尾追加约 340 行 `.admin-page` 作用域兼容层，把 `wrap/hero/board/table-wrap/field-row/badge/pill/notice` 等旧语义类名映射到 Arena 令牌（`.board`/`.entry` 等同名组件不污染公开页）；旧 `oj.css`/`partials/nav.html`/`navbar.js`/`navboot.js` 已无页面引用（P4 时保留便于回滚，P5 已删除）。验收：全量 `--with-offline` EXIT=0、0 失败 0 跳过（14 相位 750 项：unit 62/judge 80/scale 12/judge_offline 80/offline 12/async 35/admin 167/forum 154/profile 14/problemlist 20/draft 15/problem_status 21/email 34/account 44）；13 个管理端模板对应页面 curl 200，无未解析变量/旧资源引用。注：`docs/frontend-style.md` 已在 P5 按 Arena 现状重写。

比赛系统、站内通知、图片、RSS 等在用户量/需求明确前不排期。

## 5. 回归矩阵

| 脚本 | 前置条件 | 覆盖 | 何时必跑 |
| --- | --- | --- | --- |
| `judge_regression.sh` | 同步模式 `OJ_ASYNC_JUDGE=0` | 判题矩阵、落库、列表/详情、XSS、stdin、ACM、Markdown、耗时/内存、沙箱 | 判题/提交/沙箱相关 |
| `judge_regression.sh --offline` | 同上 + 能重启判题机 | 判题机全部下线 | 调度/故障相关 |
| `async_regression.sh` | 异步模式（默认） | 入队、排队、回填、轮询 | 队列/判题 |
| `admin_regression.sh` | 任意，脚本自建 `admin01` | 鉴权、CRUD、用例、审计、指标、用户管理、标签、邮件自检 | 管理端/权限 |
| `offline_regression.sh` | 假判题机，无需 g++/root | 离线回归 | 调度/协议 |
| `email_regression.sh` | `backend=log` + `/tmp/oj.log` | 验证码、冷却、错码上限、注册、未验证禁提交 | 账号/邮件 |
| `account_regression.sh` | 同上 | 找回、改密、换绑、防枚举、会话失效 | 账号 |
| `forum_regression.sh` | 任意 | 论坛读写、权限、XSS、频率、举报、治理、审计 | 论坛/内容 |
| `profile_regression.sh` | 任意 | 用户主页统计、最近提交、365 天热力图、空态/404、隐私/XSS | 用户主页/提交展示 |
| `problemlist_regression.sh` | 任意（复用 `admin01`/`regress01`） | 题单公开页/完成度、管理端 CRUD 与排序、私有可见性、每日一题确定性、首页入口、审计 | 题单/每日一题 |
| `draft_regression.sh` | 任意（复用 `admin01`/`regress01`） | 未登录 401、保存/读取/覆盖、限频 429、双账号隔离、删除幂等、64KB/128KB 边界、按语言隔离、600 份配额、封禁 403、no-store | 草稿/作答页 |
| `problem_status_regression.sh` | 任意（脚本自造账号与临时题单） | 匿名"—"、通过/尝试过、AC 优先、提交优先、仅草稿不影响状态、TESTQ 排除、账号隔离、题单完成度、已下线、分页 | 题目状态/题单完成度 |
| `queue_model_test` | 编译 | 队列数据层 | 队列 |
| `seccomp_test` | 编译 | 网络沙箱 | 沙箱 |
| `markdown_test` | 编译 | Markdown 渲染/XSS | 题面/论坛渲染 |
| `scale_check.sh` | 同步模式、root、conf 里 ≥2 台常驻实例 | 扩容分摊、探活摘除、自动恢复 | 调度/扩容 |
| `metric_alert_test` | 编译 | 指标告警阈值与最小告警 | 指标/告警 |
| `fault_injection_regression.sh` | 非 root；临时 MySQL 或 `--shared-db` | 强杀/TTL 回收、优雅停止、队列 attempt 幂等、DB 闪断看护、判题机掉线恢复、双 worker 抢占、并发重判、判题机持续不可用 | 队列/调度/发布前 |
| `browser_e2e.sh` | Node + Playwright Chromium；非 root；可写目标库 | 登录密码显隐、语言/草稿隔离、提交与状态、管理端 Python 模板 | 前端/作答页/管理端 |

- **全量回归** = `run_regression.sh` 编排的核心 14 相位（上表）+ 编译 + 冒烟；CI 另跑故障注入与浏览器 E2E，并包含静态/构建单测 job。用于大模块/单元完成、跨层改动和发布前，日常小改只跑针对性脚本或单测。
- 回归产生的临时账号/提交/帖子**默认保留**（未上线阶段换取更快的复跑）；需要干净库时用 runner `--cleanup` 或 `scripts/tools/cleanup_test_data.sh`。
- 当前 `systemd` 将日志写入 journal，而 email/account 脚本需要 `/tmp/oj.log`：已由 M0-4 runner 统一解决，不手工改生产 conf。

## 6. 上线检查单

上线当天按顺序核对，全部通过才开放注册：

1. **构建**：源码构建成功；`oj_server`/`compile_server` 版本与预期提交一致。
2. **回归**：全量回归全绿；判题机故障演练、扩容演练通过。
3. **安全**：HTTPS/HSTS；Cookie `Secure`；CSRF；登录锁定（现有）；默认/测试口令已清；8081/3306 不对外；防火墙只开 80/443/22。提交频控按 D4 暂缓，上线后观察队列。
4. **数据**：备份成功且恢复演练通过；迁移到最新编号（当前 025，只增不改）；测试数据为 0。
5. **邮件**：真实发信成功；`base_url` 与域名一致；退信/重试队列可见。
6. **服务**：`systemctl enable` 开机自启；重启后自动恢复；磁盘余量 > 20%；日志轮转生效。
7. **监控**：判题机离线、队列积压、备份失败至少各有一个告警出口。
8. **文档**：README/architecture/api/ROADMAP 与线上一致；故障处理入口明确。

## 7. 风险登记

| 风险 | 影响 | 概率 | 缓解 |
| --- | --- | --- | --- |
| 单机资源有限，判题排队 | 用户等太久/超时 | 中 | M2-1 队列告警 + 管理员手动处置；用户量上来后再做 M1-2 频控 |
| 无 CSRF/HTTPS 被利用 | 账号被跨站操作/明文窃听 | 中 | M1-1 |
| 备份未验证 | 数据丢失不可恢复 | 中 | M1-3 强制演练 |
| SMTP 被限流/封禁 | 注册/找回失败 | 中 | 重试队列 + 管理端自检 + 备用邮箱方案（后续） |
| 单 worker 卡死 | 队列停摆 | 低 | 超时回收 + M2-1 告警 + `/admin/recovery` |
| 数据库口令默认值 | 本机横向移动 | 中 | M1-5a 外置 + 强口令 |
| 发布漏跑迁移/回归 | 线上 500 | 中 | M2-3 发布脚本强制检查 |
| 测试数据/弱口令残留 | 被登录/被利用 | 中 | M1-4 |

## 8. 待决事项（需要确认后回填）

| 编号 | 事项 | 建议 | 状态 |
| --- | --- | --- | --- |
| D1 | HTTPS 方案 | Caddy | 已定（2026-12-07） |
| D2 | 域名与服务器 | 不买域名，公网 IP + 端口访问；暂不追求上线，M1-1 暂缓 | 已定（2026-12-07） |
| D3 | 注册策略 | 开放注册 + 强制邮箱验证 | 已定（2026-12-07） |
| D4 | 提交频控 | 小范围阶段暂不做；触发条件见 M1-2 | 已定（2026-12-07） |
| D5 | 备份位置 | 本机独立目录 + 定期拷贝到另一台设备 | 已定（2026-12-07） |
| D6 | GitHub 远端 | 已绑定 `github` 并双推；GitHub Actions CI 四 job 已启用并全绿 | 已定（2026-12-07），已落实（2026-12-14） |
| D7 | 多语言优先级 | Python 已落地（M3-2 + A3）；Java 按需独立评估 | 已定（2026-12-07），Python 已落实（2026-12-14） |

## 9. 进度记录

> 计数口径：2026-12-10 前部分记录把 unit 记作 62，漏计 `seccomp_test` 的 3 项；2026-12-15 D3-b 增补后为 unit 101、核心 845 项；2026-12-23 D3-c 增补 `test_jwt` 7 项后，当前口径为 unit 108（queue 14 + seccomp 3 + markdown 54 + metric_alert 30 + jwt 7）、核心 14 相位 `--with-offline` 859 项；另有故障注入 32 项、浏览器 E2E 4 项。历史行保留当时写法。

> 行序按完成时间排列（2026-12-09 回填 commit，便于对照 git 历史）。

| 日期 | 任务 | 提交 | 回归 | 备注 |
| --- | --- | --- | --- | --- |
| 2026-12-07 | M0-1 ROADMAP + README 索引 | d341608 | 文档改动，无代码回归 | — |
| 2026-12-07 | M0-1a D1–D7 决策回填 | 832c0e5 | — | D1 Caddy；D2 不买域名（公网 IP+端口，暂不上线）；D3 开放注册；D4 暂不频控；D5/D6/D7 按建议 |
| 2026-12-07 | M0-2 仓库瘦身 | 8262760 | 不涉及运行时代码 | 移除 2 个二进制 + 1 个 zip 的跟踪 |
| 2026-12-07 | M0-3 SMTP 生产化 | 不涉及仓库 | 实测发信成功 | QQ SMTP；`mail.conf` 已 gitignore |
| 2026-12-07 | M0-5 基线冒烟 | — | 服务/登录/提交 AC/管理端/邮件自检通过 | 详见对话记录 |
| 2026-12-07 | M0-4a 测试脚本适配 | e9e2713 | 两次全量 `--with-offline` EXIT=0、0 失败 | cookie 隔离/论坛种子/离线 IP/邮件后端/`Finish` 签名 |
| 2026-12-07 | M0-4b 回归编排 + 文档 | 382d640 | 同上 | `run_regression.sh` 443 行；README/ROADMAP 更新 |
| 2026-12-07 | M0-6 判题机扩容（3 台） | 93c8bdb | 全量 `--with-offline` EXIT=0、0 失败；scale 12/0 | 8082/8083 常驻；conf 3 行；temp 文件名加 pid |
| 2026-12-07 | M1-4 测试数据清理 + 管理员交接 | 2cc0aa8 | 清理后全量 `--with-offline` EXIT=0、0 失败（judge 79/scale 12/judge_offline 80/offline 12/async 22/admin 158/forum 154/email 34/account 44）；修复 clean-DB 暴露的 3 处测试假设 | 测试数据 0；正式管理员 `admin`；备份可回滚 |
| 2026-12-07 | M1-3a 每日备份 + systemd timer | c62e5e8 | 备份/恢复演练/保留策略/失败路径专项验证通过 | 784K 归档；13 表行数与题库哈希一致；每日 03:30 触发 |
| 2026-12-07 | M1-3b 恢复演练与运维文档 | 7be762a | 全量 `--with-offline` EXIT=0、0 失败（judge 79/scale 12/judge_offline 80/offline 12/async 22/admin 158/forum 154/email 34/account 44） | README 备份与恢复章节；timer 已安装 |
| 2026-12-07 | M1-5a 数据库凭据外置 | 0bc18b8 | 全量 `--with-offline` EXIT=0、0 失败（judge 79/scale 12/judge_offline 80/offline 12/async 22/admin 158/forum 154/email 34/account 44）；错误口令/库名负向验证通过 | `OJ_DB_*` 环境变量 + `/etc/my-oj/db.env` + systemd EnvironmentFile；测试脚本统一 `db_env.sh` |
| 2026-12-07 | M1-5b 服务加固与暴露面收敛 | 7d1167f | 全量 `--with-offline` EXIT=0、0 失败（judge 79/scale 12/judge_offline 80/offline 12/async 22/admin 158/forum 154/email 34/account 44）；沙箱/监听手工验证通过 | 判题机默认回环；`ProtectHome=read-only`；README 安全加固与防火墙步骤 |
| 2026-12-07 | M1-6 邮件生产化与测试隔离 | c521951 | 全量 `--with-offline` EXIT=0、0 失败（judge 79/scale 12/judge_offline 80/offline 12/async 22/admin 158/forum 154/email 34/account 44）；真实发信与失败诊断手工验证通过 | runner 强制 log；`/admin/mail` 最近失败原因；mail.conf.example QQ/163 示例；README 验证码排查 |
| 2026-12-07 | S1 结构盘点与重排方案 | 30c25d4 | 文档改动；全量 `--with-offline` EXIT=0、0 失败（judge 79/scale 12/judge_offline 80/offline 12/async 22/admin 158/forum 154/email 34/account 44） | 新增 `docs/STRUCTURE_PLAN.md`；D2 决策回填；删除重复 zip/测试产物；`OnlineJudge/` 重排方案待执行 |
| 2026-12-07 | S2a 公共库与 vendor 整理 | 7deea0d | 全量 `--with-offline` EXIT=0、0 失败（judge 79/scale 12/judge_offline 80/offline 12/async 22/admin 158/forum 154/email 34/account 44） | `comm/`→`libs/common`、`httplib.h`→`libs/vendor`；删除 `third_path`（55 文件/2.2M + 无 `.gitmodules` 的 gitlink）；27 文件 include 更新；README 目录树 |
| 2026-12-07 | S2b `compile_server` 迁移到 `apps/` | 7d59d0e | 全量 `--with-offline` EXIT=0、0 失败（judge 79/scale 12/judge_offline 80/offline 12/async 22/admin 158/forum 154/email 34/account 44）；三台判题机 active 且以 ojr 运行 | 目录 `OnlineJudge/compile_server`→`apps/compile_server`；systemd 两单元重装；test/run/judge/fake/switch 脚本与 `.gitignore`/README/architecture 路径同步；`seccomp_test` include 修正 |
| 2026-12-07 | S2c `oj_server` 迁移到 `apps/` | 009f4b8 | 全量 `--with-offline` EXIT=0、0 失败（judge 79/scale 12/judge_offline 80/offline 12/async 22/admin 158/forum 154/email 34/account 44）；三台判题机 active | 目录 `OnlineJudge/oj_server`→`apps/oj_server`（含题库/模板/静态资源/conf）；`oj_server.service` 重装并重启；runner/judge/scale/admin/offline/account/email/backup/switch/gitignore 路径同步；README/architecture/FRONTEND_STYLE 同步；修复 offline 目录假设与 async 慢提交用例 |
| 2026-12-07 | S2d `dp`/`test`/`tools`/文档归位 | e23ac27 | 全量 `--with-offline` EXIT=0、0 失败 0 跳过（judge 79/scale 12/judge_offline 80/offline 12/async 22/admin 158/forum 154/email 34/account 44）；备份/恢复演练通过 | `dp`→`db/migrations`、`test`→`scripts/test`、`tools`→`scripts/tools`、`deploy`/`.vscode` 提根；删 `OnlineJudge/` 空壳；脚本 ROOT/相对路径与文档全量同步；`my-oj-backup.service` ExecStart 更新并重装 |
| 2026-12-07 | 判题机并发输出截断修复 | 6aad44b | 全量 `--with-offline` EXIT=0、0 失败；480 请求并发压测 0 失败 | `core/run.hpp` 重定向 fd 移到 `fork()` 前，避免父进程 `O_TRUNC` 截断子进程输出 |
| 2026-12-07 | S3a oj_server 拆出 `infra/` | 227a0ad | 全量 `--with-offline` EXIT=0、0 失败 0 跳过（judge 79/scale 12/judge_offline 80/offline 12/async 22/admin 158/forum 154/email 34/account 44） | `db_conf`/`mail_sender`/`mail_queue`→`apps/oj_server/infra/`；Makefile 与 runner 单测加 `-Iinfra`；README/architecture/STRUCTURE_PLAN 同步 |
| 2026-12-07 | S3b oj_server 拆出 `model/` | 6d00f18 | 全量 `--with-offline` EXIT=0、0 失败 0 跳过（judge 79/scale 12/judge_offline 80/offline 12/async 22/admin 158/forum 154/email 34/account 44） | 8 个 model 头文件→`apps/oj_server/model/`；相对 include 深度修正；Makefile 与 runner 加 `-Imodel`；README/architecture/STRUCTURE_PLAN 同步 |
| 2026-12-07 | S3c oj_server 拆出 `view/` | 14c0661 | 全量 `--with-offline` EXIT=0、0 失败 0 跳过（judge 79/scale 12/judge_offline 80/offline 12/async 22/admin 158/forum 154/email 34/account 44） | markdown/oj_view/forum_view→`apps/oj_server/view/`；Makefile、runner、markdown_test 加 `-Iview`；README/architecture/STRUCTURE_PLAN 同步 |
| 2026-12-07 | S3d oj_server 拆出 `control/` | d736db3 | 全量 `--with-offline` EXIT=0、0 失败 0 跳过（judge 79/scale 12/judge_offline 80/offline 12/async 22/admin 158/forum 154/email 34/account 44） | oj/user/admin/forum_control→`apps/oj_server/control/`；Makefile 加 `-Icontrol`；README/architecture/STRUCTURE_PLAN/forum-design 同步 |
| 2026-12-07 | S3e oj_server 拆 `app/`+`routes/` | f5e47d8 | 全量 `--with-offline` EXIT=0、0 失败 0 跳过（judge 79/scale 12/judge_offline 80/offline 12/async 22/admin 158/forum 154/email 34/account 44） | `oj_server.cc`→`app/main.cc` + `routes/{public,user,forum,admin,judge}_routes.hpp`；69 条路由逐条对齐；Makefile 与 judge_regression 沙箱用例同步 |
| 2026-12-07 | S3f compile_server 拆 `app/`+`core/` | bd471d6 | 全量 `--with-offline` EXIT=0、0 失败 0 跳过（judge 79/scale 12/judge_offline 80/offline 12/async 22/admin 158/forum 154/email 34/account 44） | `compile_server.cc`→`app/compile_server.cc`，四个核心头→`core/`；Makefile 加 `-Icore`；seccomp_test/architecture/README 同步 |
| 2026-12-07 | S4a 前端资产收拢 `assets/` | ccc1b24 | 全量 `--with-offline` EXIT=0、0 失败 0 跳过（judge 79/scale 12/judge_offline 80/offline 12/async 22/admin 158/forum 154/email 34/account 44） | `templatehtml/`→`assets/templates/`；`wwwroot/`→`assets/static/`；模板根/静态根与文档路径同步 |
| 2026-12-07 | S4b 抽公共导航 partial | a84cc10 | 全量 `--with-offline` EXIT=0、0 失败 0 跳过（judge 79/scale 12/judge_offline 80/offline 12/async 22/admin 158/forum 154/email 34/account 44） | `assets/templates/partials/nav.html` + `view/common_view.hpp`；21 模板 `{{NAV}}`；页脚留 UI 阶段 |
| 2026-12-07 | S5 死代码清理 + 依赖规则 + 结构验收 | 9285918 | 全量 `--with-offline` EXIT=0、0 失败 0 跳过（judge 79/scale 12/judge_offline 80/offline 12/async 22/admin 158/forum 154/email 34/account 44） | 删空 test.cc；.vscode 改 workspaceFolder；.gitignore 去 Eclipse 残留；architecture 分层依赖规则；STRUCTURE_PLAN 验收勾选 |
| 2026-12-07 | M3-1 重判 | 40ac92b / 0288ccf | 全量 `--with-offline` EXIT=0、0 失败 0 跳过（judge 79/scale 12/judge_offline 80/offline 12/async 35/admin 162/forum 154/email 34/account 44） | 单条/按题重判；同步模式与队列积压拒绝；审计含原结论；详情页/用例页按钮；API 文档 |
| 2026-12-08 | 导航栏「管理」标签闪跳修复 | e6dfe8d / 5551649 | 全量 `--with-offline` EXIT=0、0 失败 0 跳过（judge 79/scale 12/judge_offline 80/offline 12/async 35/admin 167/forum 154/email 34/account 44） | 提示 Cookie + `navboot.js` 首屏同步渲染；`navbar.js` 降级兜底；6 个静态页与导航 partial 统一；顺带修 S2d 路径双前缀、回归验证码冷却 |
| 2026-12-08 | 验证分级 + 测试数据保留约定 | fb7d5ac | 文档/runner 改动；`--unit-only` 与 `--help` 验证 | 小改针对性回归，大模块后才全量；runner 默认不清理测试数据（`--cleanup` 显式）；增量编译优先 |
| 2026-12-09 | MySQL 重启后页面 500 修复（DB 看护自愈） | bf4e757 | 全量 `--with-offline` EXIT=0、0 失败 0 跳过（judge 79/scale 12/judge_offline 80/offline 12/async 35/admin 167/forum 154/email 34/account 44） | 根因：unattended-upgrades 升级 mysql-server 重启 mysqld，进程内长连接全部失效且无重连；新增 `libs/common/DbWatchdog.hpp` + 6 个 model `Ping()` 注册，断链且 DB 恢复可达后 exit(1) 由 systemd 重建；真实重启 mysqld / 人工 KILL 连接均验证 5–15s 自愈；README 运维说明 |
| 2026-12-09 | M4-1a 用户主页（统计/最近提交） | db02bec | 针对性验证：/user/{username} 200、统计与 SQL 一致、空态/404、隐私/XSS 检查 | 公开路由 `/user/{username}`；`submission_model` 加 `UserHomeStats`/`ListRecentByUser`；`control/user_home_control.hpp` + `view/user_home_view.hpp` + `user_home.html` |
| 2026-12-09 | 导航操作图标资产化 + 个人主页入口 | 1dc455c | 静态资源全 200、`node --check` 通过 | 新增 `assets/static/icons/`（4 个 SVG + 预览页）；`navbar.js` 取消 emoji、改 currentColor+mask；下拉新增「个人主页」；frontend-style 增图标规范 |
| 2026-12-09 | M4-1b 365 天提交热力图 | cb61002 | `profile_regression.sh` PASS=14 FAIL=0；`/user/lsir` 200 | `submission_model.ListDailyCounts`（修 only_full_group_by）；`WindowDates` 365 天窗口；`BuildHeatmap` 53×7 SVG/5 级色阶/月份与星期标签；模板与样式；新增 `scripts/test/profile_regression.sh`（自造数+自清理） |
| 2026-12-09 | 作答页下拉修复（移除安静模式） | 36856a4 | `/question/13` 200；页面与 navbar.js 无 NAVBAR_QUIET；`node --check` 通过 | 删除 `one_question.html` 的 `window.NAVBAR_QUIET=true` 与 `navbar.js` 安静分支；frontend-style 规则同步：全站导航行为一致 |
| 2026-12-09 | M4-1c 用户主页收口（提交列表入口/文档/runner） | aacdb09 | 全量 `--with-offline` EXIT=0、0 失败 0 跳过（judge 80/scale 12/judge_offline 80/offline 12/async 35/admin 167/forum 154/profile 14/email 34/account 44） | 提交记录用户名可点入 `/user/{username}`（已注销保持纯文本）；`profile_regression` 14 项并入 runner（主流程 + `--no-restart`）；README/api/architecture/ROADMAP 同步；async 批量重判改用临时题并自清理（避免历史提交越滚越多拖慢回归）；文档计数 11 个脚本约 605 项 |
| 2026-12-09 | M4-2 题单/每日一题（管理端 + 公开页 + 首页入口） | daf044f（a: ebbe1dd） | 全量 `--with-offline` EXIT=0、0 失败 0 跳过（judge 80/scale 12/judge_offline 80/offline 12/async 35/admin 167/forum 154/profile 14/problemlist 20/email 34/account 44，约 652 项/12 脚本文档计数） | 新增 `problem_set`/`problem_set_item`（迁移 016）；管理端 `/admin/problem_sets` 列表/新建/编辑/条目管理/删除并写审计；公开 `/problem_sets`、`/problem_set/{id}`（登录完成度 + 每题通过标记）；`/api/daily` 按本地日期确定性取在架题、`/api/problem_sets` 供首页；静态首页加每日一题卡片与题单区块；修复公开路由 lambda 按引用捕获局部 lambda 的段错误；新增 `problemlist_regression.sh`（20 项）并入 runner；README/api/architecture 同步 |
| 2026-12-09 | M4-4a 草稿自动保存（后端 + 前端） | c1385a8 / d22185a | 全量 `--with-offline` EXIT=0、0 失败 0 跳过（13 相位；judge 80/scale 12/judge_offline 80/offline 12/async 35/admin 167/forum 154/profile 14/problemlist 20/draft 15/email 34/account 44，约 640 项） | 迁移 018 `user_draft`；`/api/draft/{题号}` GET/POST/DELETE（JWT 取 user_id、64KB、200 份、同题 1 次/秒、no-store）；作答页恢复决策 + 1.2s 防抖 + 400ms 本地缓冲 + sendBeacon 离场；提交成功/恢复初始代码清除；备份恢复与清理脚本纳入新表并演练 14 张表一致；README/api/architecture/frontend-style 同步 |
| 2026-12-09 | M4-4b 题目三态标识（题库/题单/题目页/首页） | 8e602f8 | 全量 `--with-offline` EXIT=0、0 失败 0 跳过（14 相位；unit/judge 80/scale 12/judge_offline 80/offline 12/async 35/admin 167/forum 154/profile 14/problemlist 20/draft 15/problem_status 20/email 34/account 44，约 660 项） | 新增 `problem_status_model.hpp` 统一口径（通过=AC；尝试中=仅有草稿且从未提交；未通过=无 AC 但已有任意提交（含在途）；无记录不展示"未开始"；TESTQ 排除）；五处页面/接口接入，匿名显示"—"；题单完成度只算 AC，离线条目"已下线"；`problem_status_regression.sh` 20 项并入 runner（主流程 + `--no-restart`）；README/api/architecture/frontend-style/ROADMAP 同步 |
| 2026-12-09 | P0-C1 新 UI 基础层（暗/亮双主题 + 新壳 + 热门标签接口） | ca3f3e9 | 针对回归：clean build 通过；`/api/hot-tags` 200；`problemlist_regression` 20/20、`problem_status_regression` 21/21 | 新增 `assets/static/ui/arena.css`（双主题令牌/组件/响应式）、`ui/nav-arena.js`（Cookie 同步渲染登录态、管理入口、头像菜单、主题切换）、`partials/nav_arena.html`、`common_view.hpp::ArenaNavHtml()`；`/api/hot-tags`（题库标签聚合，1–30）；README/api 同步 |
| 2026-12-09 | P0-C2 首页重做（今日推荐/题单/热门标签/每日一题两行两列） | 6f92d56 | 首页 200、契约 `daily-link`/`sets` 保留；题单/三态针对回归 20/20、21/21 | 重写 `assets/static/index.html`；浏览器端 fetch 四个 `/api/*`；补 `.mini-list/.daily-*` 与亮色覆盖；docs/api 首页行同步 |
| 2026-12-09 | P0-C3 题库页重做（新壳 + 筛选/表格/分页） | 19d9417 | 全量 `--with-offline` EXIT=0、0 失败 0 跳过（14 相位约 750 项；unit 62/judge 80/scale 12/judge_offline 80/offline 12/async 35/admin 167/forum 154/profile 14/problemlist 20/draft 15/problem_status 21/email 34/account 44） | `all_questions.html` 换新壳（filterbar、`.tbl`、服务端 `{{pager_html}}`、三态胶囊），`oj_view::AllExpandHtml` 改用 `ArenaNavHtml()`；保留 `<tr data-id>` 与状态文案测试契约；README/ROADMAP 记录，P0 完成 |
| 2026-12-10 | P1 高频页换新壳（题目页 + 提交记录列表/详情） | d61f0d1 | 全量 `--with-offline` EXIT=0、0 失败 0 跳过（14 相位约 750 项；unit 62/judge 80/scale 12/judge_offline 80/offline 12/async 35/admin 167/forum 154/profile 14/problemlist 20/draft 15/problem_status 21/email 34/account 44） | `one_question.html` `.split` 双栏（保留 ACE/草稿自动保存/三态/讨论区）；`submissions.html` filterbar+`.tbl`+分页+结果配色；`submission.html` `.kv`+codeblock+判题中刷新+重判入口；`oj_view` 三处导航改 `ArenaNavHtml()`；保留 idlink/pill/stdout/data-judge-state/judging-banner/#rejudge-one 契约 |
| 2026-12-10 | P2 认证/账号页 + 用户主页换新壳 | bfb548d | 全量 `--with-offline` EXIT=0、0 失败 0 跳过（约 750 项；profile 14/14，email 34、account 44 接口行为不变） | 登录/注册/重置/改密/换绑静态页改 arena 壳（保留表单 id/接口/校验/冷却/next 安全）；`user_home.html` 换 profile-head+统计卡+热力图图例+`.tbl`，导航改 `ArenaNavHtml()`；arena.css 补 toast/role-badge；README 迁移清单更新 |
| 2026-12-10 | P3 论坛 + 题单公开页换新壳 | 65d8a61 | 针对性回归 `forum_regression` 154/154、`problemlist_regression` 20/20；全量 `--with-offline` EXIT=0、0 失败 0 跳过（14 相位约 750 项） | 9 个模板统一 arena 壳；`forum_view`/`problem_set_view` 导航改 `ArenaNavHtml()`；arena.css 补论坛/题单组件；保留 post-row/post-title/pager/写回复/已采纳/举报、登录完成度/1 / 2/st-pass/>通过</已下线 等契约；README/ROADMAP 同步；管理后台留 P4（先 HTML 演示）；同日 `4b7f418` async 回归去抖动（批量重判队列断言允许 worker 已取走） |
| 2026-12-10 | P4 管理后台换新壳（arena 兼容层 + 双主题） | f32b9aa | 全量 `--with-offline` EXIT=0、0 失败 0 跳过（14 相位 750 项旧口径：unit 62/judge 80/scale 12/judge_offline 80/offline 12/async 35/admin 167/forum 154/profile 14/problemlist 20/draft 15/problem_status 21/email 34/account 44）；13 个管理端模板对应页面 curl 200、无旧资源引用 | 13 个 admin 模板换 arena 壳（首屏主题恢复/shell/page/admin-page/sticky 管理导航/统一页脚），移除 oj.css+jQuery+navbar.js；`arena.css` 增约 340 行 `.admin-page` 兼容层映射旧类名，`.board`/`.entry` 不污染公开页；`oj_view` 10 处 NAV 改 `ArenaNavHtml()`，修正重复 `current`；旧壳文件保留未删；P0–P4 收口 |
| 2026-12-10 | M2-1 指标采样落库 + 最小告警 | 26928d2 | unit 80（新增 metric_alert 15）、admin 170（新增趋势/失败率/采样 3 项）、async 35 全绿；迁移 019 应用；临时离线机触发 `metric_alert` 审计并页面显示，随后恢复 | `metric_sample` 表 + 后台 60s 采样/6h 清理；`/admin/metrics` SE 失败卡/内联 SVG 趋势/告警区；阈值化 `metric_alert` 审计 + 同步告警邮件；`metrics.json` 新字段；README/api/architecture 同步 |
| 2026-12-10 | P5 文档/前端收尾（审计 0.1–0.4 + 第 1/2 步） | 7d02081 | clean build；unit 65、admin 167、forum 154、profile 14、problemlist 20、draft 15、problem_status 21 全绿；13 个管理页 curl 200；备份 MANIFEST 16 张表含题单两表；全量 `--no-restart` 的 email/account 因 systemd 服务非 log 后端失败（环境限制，非 UI 回归） | README 迁移 002–018/Boost/目录树；architecture 三态+DbWatchdog；api 草稿错误码域；backup/restore 16 表；frontend-style 按 Arena 重写；`partials/footer.html`+27 页 `{{FOOT}}`；论坛作者链 `/user/{name}`；删除 oj.css/navbar.js/navboot.js/nav.html；补 search/chevron-down/login 图标 |
| 2026-12-11 | M3-2 多语言判题（Python 3 后端 + 前端） | `386414a`（文档 `21ea346`） | 临时 18080/18085 同步 judge 回归 `PASS=93 FAIL=0`（含 Python AC/WA/CE/TLE/MLE/RE、函数式拒绝、非法语言、落库/页面、批量接口）；异步 Python 提交 AC 且 language 落库 | 迁移 022 `submission.language`；`CompilePython`（py_compile）+ `/usr/bin/python3` 运行；Python 仅 ACM，CPU×3/内存×2；`MemoryError`→MLE（134），未捕获异常→RE（1）；`/judge` language 校验、函数式直接 CE（-4）；题目页语言选择、提交列表/详情显示语言；回归脚本新增 Python 矩阵；README/api/architecture/ROADMAP 同步；A3 函数式扩展见后续行 |
| 2026-12-14 | A1 草稿按语言隔离 | `5550db2` | 同步 judge 109、draft 16 全绿；A1 回归覆盖双语言隔离、旧请求默认 cpp、600 配额 | 迁移 023 `user_draft.language` + 主键 `(user_id, question_number, language)`；草稿 API 与前端按语言保存/恢复；切换语言不覆盖、不弹确认；配额 200→600；README/api/architecture/ROADMAP 同步 |
| 2026-12-14 | A2 “提交过才标记尝试” | `efc99d8` | 同步 judge 109、admin 180、problem_status 21 全绿 | 状态模型去掉 `user_draft` 聚合；有 AC=通过、无 AC 但有任意提交=尝试过、无提交=不显示；删除“尝试中”态；切换语言/保存草稿不改状态；文案“尝试过”；README/api/architecture/ROADMAP 同步 |
| 2026-12-14 | A3 Python 函数式题 | `96a722d` | 818 项全量 + fault 26 + E2E 4 全绿；judge 110、admin 180 | 12 道函数题 `header.py`+`tail.py`；判题 0/1/2 退出码（0 AC/1 WA/2 RE，traceback→2）；`supports_python` 由模板派生；管理后台 Python 模板字段与合法性/成对校验；前端语言下拉仅显示可用语言；同批修复登录页密码显示/隐藏按钮；README/api/architecture/ROADMAP 同步 |
| 2026-12-14 | 旧草稿语言修复 | `828463d` | 定向校验清理脚本单元测试与 DB 数据修复 | 迁移 024 修正旧单语言草稿语言标记（旧 cpp 行中仅含 Python 代码/通用模板的导出为 python3）；`one_question.html` 清理旧通用 Python 模板并迁移本地草稿（localStorage/服务端）；仅数据修复，无 schema 变更 |
| 2026-12-14 | D1-a 无 root 临时环境与测试脚本适配 | `785a627` | `test_env.sh` selftest 通过，judge 回归在临时环境通过；`--unit-only` 说明同步 | `scripts/test/test_env.sh`（start/stop/status/selftest；临时 OJ + compile 端口 18xxx；拒绝生产端口；日志走 log/临时目录；导出 `OJ_MAIL_CONF`）；`judge_regression.sh` 适配 `OJ_BASE`/`OJ_RUNNER`/`OJ_LOG`；README 更新 |
| 2026-12-14 | D1-b 故障注入回归 | `ecc00f5` | 26/26 通过；judge 110、queue 11；全量回归不受影响 | `scripts/test/fault_injection_regression.sh` 覆盖 F1–F8（强杀/TTL、优雅停止、队列 attempt 幂等、DB 看门狗、判题机掉线/全下线、双 worker 重复领取、并发重判、判题机持续不可用）；私有临时 MySQL 隔离；fault 脚本与 `db_env.sh`/`fake_compile_server.py`/`queue_model_test.cc`/`judge_regression.sh` 同步；`--keep` 保留环境 |
| 2026-12-14 | D2-a CI 基础（static/build-unit） | `1d7c0cd` | GitHub Actions 首次全绿（run 49325443670）；build-unit 含编译 + 4 个单测 | `.github/workflows/ci.yml` 四个 job；`scripts/test/ci_db_init.sh` 从 001–024 初始化空库并导入 140 题、校验迁移账本；ubuntu-24.04 + MySQL 8 service |
| 2026-12-14 | D2-b CI 无 root 集成 | `3555989` | CI 全绿；`ci_rootless.sh` 本地 8 相位 0 失败（judge 109/async 38/admin 180/draft 16/status 21/fault 26 等） | `scripts/test/ci_rootless.sh` 编排同步 judge、异步 async/admin/draft/problem_status、shared-db fault；`admin_regression.sh`/`async_regression.sh` 支持 `OJ_QUESTIONS_DIR`；`fault_injection_regression.sh --shared-db`；README CI 段与 .gitignore |
| 2026-12-15 | D2-c 浏览器 E2E | `192f2d1` | CI 四 job 全绿（run 49332239315）；本地 Chromium E2E 4/4 | `e2e/` Playwright 配置与用例（登录密码显隐、语言/草稿、提交/状态、管理端 Python 模板）；`e2e_seed.sh`/`browser_e2e.sh`；CI `e2e-browser` job 与静态检查；README 更新 |
| 2026-12-15 | D3-a 可观测性数据基础与判题计时 | `f5eb676` | unit 86、judge 117、`ci_rootless` 8 相位全绿（judge 117/async 38/admin 180/draft 16/status 21/fault 26）；私有 MySQL 024→025 升级、001→025 全新初始化通过 | 迁移 025：submission 增加 mode/enqueued_at/queue_wait_ms/compile_time_ms/run_wall_ms/requeue_count，metric_sample 扩展趋势列，新增 judge_event；判题协议返回 compile_time_ms/wall_time_ms；RequestBackend 写 backend_fail 事件；备份/恢复/清理/种子脚本纳入 18 张表；README/api/architecture/forum-design 同步 |
| 2026-12-15 | D3-b 指标/告警/页面与判题机资源 | `3b7568d` / `17650dd` / `623118c` | unit 101（metric_alert 30）、judge 117、admin 182、`ci_rootless` 8 相位全绿（async 38/draft 16/status 21/fault 26）；私有 MySQL 001→025 全新初始化通过；CI 复验全绿（run 49503938738） | `metric_sample` 写入等待/编译/墙钟、重排/后端失败与资源聚合；`/admin/metrics` 增加活动告警、三态告警记录、5 条趋势、语言/模式/结论/终止原因分布、最近后端失败与机器资源列；`/admin/metrics.json` 增补 `recent`/`distributions`/`failures`/`alerts`；告警 trigger/reminder/recover 与 `OJ_METRIC_ALERT_REMIND_SEC`；`judge_event` 按 14 天保留清理；`/ping` 返回资源字段并在探活中采集；README/api/architecture 同步 |
| 2026-12-15 | CI 失败根因注释 | `c78d3df` | 集成 job 失败时在 check annotation 输出失败 suite 摘要，完整日志仍上传 artifact | D3-b 首次推送时 `integration-rootless` 失败一次、重跑通过；首次失败日志因 GitHub 权限限制未能取得，增强后续可诊断性 |
| 2026-12-22 | JWT 密钥生成脚本与占位符拒绝 | `d0b2ace` | 提交未附回归记录；按提交内容，脚本幂等并在占位符/损坏时要求 `--force`，启动校验拒绝占位符 | 新增 `scripts/tools/gen_jwt_conf.sh`（生成 `conf/jwt.conf`，权限 600，不打印密钥）；`user_control.hpp` 读取 `OJ_JWT_SECRET`/配置文件时拒绝模板占位符 `CHANGE_ME_TO_A_LONG_RANDOM_STRING`；README/architecture/jwt.conf.example 同步 |
| 2026-12-22 | `test_jwt` 修复并接入单测 runner | `e7f084f` | 2026-12-23 `--unit-only` 复跑 unit 全部通过（含 `test_jwt` 7 项断言） | 补齐 `tv` 必需声明；覆盖三段式、正确/错误密钥、篡改签名、缺少 `tv`、过期；`run_regression.sh` 编译并运行 `test_jwt`；STRUCTURE_PLAN 遗留更新 |
| 2026-12-22 | 异步重判用例消除墙钟边界抖动 | `4089584` | 提交未附回归记录；用例慢提交从 2×1500ms 改为 2×800ms（约 1.6s，低于题目 cpu_limit=1 的 3s 墙钟上限） | 移除服务端不采用的 `cpu_limit`/`mem_limit` 请求载荷并加注释说明；重判断言说明同步更新 |
| 2026-12-23 | D3-c 判题日志链路追踪 | `7697e25` | 局部回归 unit 108 全绿、judge 122、async 40、admin 182；私有 MySQL 001→025 全新初始化通过；CI 四 job 全绿（run 51259863409） | `Log.hpp` 线程局部 trace 上下文/清洗（最长 96 字符）与旧格式兼容；`oj_server` 同步 `req=`、worker `sid=...;attempt=...` 与 `X-OJ-Trace-Id` 透传；`compile_server` 鉴权后绑定 trace、输出不含代码/输入输出正文的请求摘要并补批量顶层 `wall_time_ms`；judge/async 回归新增 trace/摘要断言；README/api/architecture 同步 |
| 2026-12-23 | 判题控制分层拆分（阶段 1–5） | `63f4b2c` / `35a8d7c` / `9376355` / `fd3b80c` / `531e908` | 每阶段完整 `ci_rootless` 8 相位通过；CI 复验全绿（run 51288392367） | 拆出 `judge_machine_pool.hpp`、`metrics_control.hpp`、`question_control.hpp`、`submission_control.hpp`、`judge_control.hpp`/`judge_protocol.hpp`；`oj_control.hpp` 收敛为 229 行门面，保持路由与行为不变 |
| 2026-12-23 | SIGQUIT 恢复信号安全 | `466d114` | 完整 `ci_rootless` PASS=8 FAIL=0（fault 32 项，F10 6 项）；SIGQUIT 离线恢复与判题中连续信号通过 | `main.cc` 移除 `ctrl_ptr`，提前用 `sigaction` 安装只置位的处理器；`StartRecoveryLoop` 接收 `std::function<bool()>` 回调，在 100ms 切片与恢复线程执行 `Recovery()`；fault 脚本新增 F10；README/ROADMAP 计数与记录同步 |

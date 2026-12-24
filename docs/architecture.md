# 架构设计

本文描述 OnlineJudge 的运行模型、判题链路、存储布局与关键一致性设计。
面向"要改代码/要部署/要排障"的读者；接口细节见 [`api.md`](api.md)。

## 1. 进程与端口

| 进程 | 默认端口 | 职责 | 启动方式 |
| --- | --- | --- | --- |
| `oj_server` | 8080（固定） | 页面、业务接口、数据库、异步队列、调度 | `cd apps/oj_server && ./oj_server` |
| `compile_server` | 参数指定（示例 8081/8082） | 编译与沙箱运行，不访问数据库 | `cd apps/compile_server && ./compile_server 8081` |
| MySQL | 3306 | 用户、提交、题目元数据、审计、验证码 | 系统服务 |

一次部署可以有多台 `compile_server`。`oj_server` 通过 `conf/service_machine.conf` 感知它们，
两侧用 `X-Judge-Token` 共享口令互相鉴权。`compile_server` 入口在 `app/compile_server.cc`，编译/沙箱核心在 `core/`（compile、compile_run、run、sandbox，S3f 已拆）。

## 2. 调度层（oj_server）

按职责拆成 model / control / view / infra 四层，全部 header-only；入口 `app/main.cc` 装配对象，`routes/` 下按域注册路由（public/user/forum/admin/judge_routes.hpp，S3e 已拆；题单路由在 public 与 admin 中）：

| 文件 | 职责 |
| --- | --- |
| `infra/db_conf.hpp` | 数据库连接参数（环境变量优先，默认值仅开发用） |
| `model/problem_model.hpp` | `problem` 表读写、题号分配、上下线 |
| `model/oj_model.hpp` | 题库组装：元数据查库 + 正文读文件；启动时 `Reload()`，支持热加载 |
| `model/submission_model.hpp` | 提交落库、列表/详情查询、异步队列（`ClaimPending` / `ResetStale`） |
| `model/user_model.hpp` / `control/user_control.hpp` | 用户、身份、注册登录、会话、改密、验证码 |
| `control/user_home_control.hpp` / `view/user_home_view.hpp` | 用户主页：统计/最近提交/365 天热力图数据编排与 SVG 渲染（公开页，Banned 返回 404） |
| `model/problem_set_model.hpp` / `control/problem_set_control.hpp` / `view/problem_set_view.hpp` | 题单：管理员维护的题目集合（公开/私有、条目排序）与每日一题；公开页含登录用户完成度 |
| `model/problem_status_model.hpp` | 题目状态（M4-4b / A2）只读查询：按用户批量聚合 `submission` 的 AC/提交数，计算 通过/尝试过；草稿不参与状态判断；题单完成数只算 AC，`TESTQ` 一律排除 |
| `model/email_model.hpp` / `infra/mail_sender.hpp` | 验证码令牌与发信 |
| `infra/mail_queue.hpp` | 发信失败的后台重试队列 |
| `model/admin_model.hpp` | 题库一致性自检、用例管理、题目写盘事务 |
| `model/admin_log_model.hpp` / `control/admin_control.hpp` | 审计日志、管理端页面编排与权限判断 |
| `control/oj_control.hpp` | 判题编排、判题机探活、负载均衡、异步 worker |
| `view/oj_view.hpp` | ctemplate 渲染与 HTML 转义；提交列表用户名输出个人主页链接 |
| `view/forum_view.hpp` | 论坛页面、发帖表单与互动控件渲染 |
| `view/markdown.hpp` | 题面 Markdown 渲染（header-only） |

### 分层依赖规则（S5 固化）

依赖方向只能由外向内：`app/routes → control → {model, view, infra} → libs`。

- `app/`、`routes/`：只做 HTTP 解析、鉴权与参数校验，然后调用 `control`；不直接访问数据库或文件。
- `control/`：业务编排、跨 model/view/infra 组合，不写 HTML、不直接执行 SQL。
- `model/`：只碰数据库与题库文件，不依赖 view/control，不产生 HTTP 响应。
- `view/`：只做模板渲染与转义。允许依赖 model 的数据结构（查询结果结构体）和 `markdown.hpp`，但不调用 control。
- `infra/`：数据库连接、发信、重试队列，不依赖业务层。
- `libs/common`：无业务依赖的通用工具（Log/Util/CryptoUtil/JwtUtil/JudgeToken）；`libs/vendor` 只放第三方单头文件。
- `compile_server`：`app → core → libs`，core 不访问数据库、不依赖 `oj_server` 的任何业务代码。

已知例外（有意保留，不视为违规）：`model/oj_model.hpp` 在 `Reload()` 时用 `view/markdown.hpp` 预渲染题面 HTML（纯函数、无模板/网络依赖，避免每次请求重复渲染）；`view/*.hpp` 依赖 model 的结果结构体做展示。

### 判题机管理

- **探活**：后台线程每 5 秒 `GET /hello`（配了口令时再 `GET /ping` 验证 token，并解析 temp 占用/磁盘空闲/运行并发等资源字段，旧版或失败时标记无资源）；
- **摘除**：连续 2 次失败才标记离线，避免一次抖动误杀；
- **恢复**：离线机器由同一线程锁外探测，连续成功即放回调度池；
- **选择**：`SmartChoice` 按"当前负载最少"选机器，负载并列时轮转，避免总是压第一台；
- **繁忙**：单机并发达到 `OJ_MAX_CONCURRENT`（默认 4）时返回 `status=-2`，
  调度层把这次判题标记为 `SE`，不会重试到别的机器。

## 3. 提交与判题状态机

`submission.state` 只有三个值：

```
       POST /judge
            │
            ▼
        ┌─────────┐   worker 认领    ┌──────────┐   判完回填   ┌────────┐
        │ pending │ ───────────────► │ judging  │ ───────────► │  done  │
        └─────────┘                  └──────────┘              └────────┘
             ▲                            │
             │      超过 120 秒未回填      │
             └────────── ResetStale ◄──────┘
```

- 异步模式下接口立刻返回提交 id，前端轮询 `GET /submission/{id}/status`；
- 同步模式（`OJ_ASYNC_JUDGE=0`）在请求线程里直接判完再返回，`state` 直接是 `done`；
- worker 每 500 ms 轮询一次，`ClaimPending` 用"先查再带 `state='pending'` 条件更新"保证同一行只会被认领一次；
- 每 4 分钟扫一次超过 120 秒仍处于 `judging` 的行，重置为 `pending`（进程崩溃/判题机失联的兜底）。

一次判题的调用顺序：

1. `/judge/{题号}` 校验登录、封禁、邮箱验证、代码长度（64 KB）；
2. 写 `submission`（`pending`），同步模式则直接进入下一步；
3. 取题目与用例，选出判题机，`POST /compile_and_run_batch`
   body 为 `{"code": "...", "inputs": ["...", ...]}`；
4. 判题机编译一次、逐组运行，返回 `{"status": 编译状态, "reason": "...", "results": [...]}`，
   每组结果含 `status / reason / stdout / stderr`，`status` 为 `-2` 表示判题机繁忙；
5. 调度层把"第一个非零状态"作为 verdict，同时保留失败组序号与原因（`reason`），
   落库时 stdout/stderr 各截到 16 KB，并在 `truncated` 标记是否发生过截断；
6. 前端在详情页展示代码、输出、耗时、内存、失败原因与截断提示。

## 4. 执行层（compile_server）

### 编译

- 用户代码写入 `temp/{随机目录}/main.cpp`，用 `g++ -D COMPILER_ONLINE -std=c++11` 编译；
- 编译有超时与输出上限，编译失败把 stderr 回传（前端截断展示）；
- 函数式题在调度层拼接 `header.cpp` + 用户代码 + `tail.cpp` 后再送编译；
  ACM 题直接编译用户代码。
- Python 3 写 `main.py`，用 `/usr/bin/python3 -m py_compile` 做语法检查（15s 上限），不生成可执行文件；
  函数式题要求题目目录同时有 `header.py` 与 `tail.py`，调度层组合成完整脚本后送判题机；缺少模板时直接 CE（status `-4`）。

### 运行

每组用例 fork 一个子进程：

- `setrlimit(RLIMIT_CPU)` 按题目时限设置（上限留 1 秒余量）、`RLIMIT_AS` 按内存限制、
  `RLIMIT_FSIZE` 限制写文件；
- 子进程关闭继承 fd、`umask(0077)`、`chdir` 到本次运行目录；Python 以 `/usr/bin/python3 main.py` 启动，仍走同一套 Landlock/seccomp/rlimit；
- `prctl(PR_SET_NO_NEW_PRIVS, 1)` 禁止提权；
- stdin/stdout/stderr 重定向到文件，运行结束由 `wait4` 取 `rusage`（CPU 时间、峰值内存）；
- stdout/stderr 单次回传上限 1 MB，超出标记 `truncated` 并按上限截断；
- Python 的 CPU 上限按题目 ×3、内存 ×2；`MemoryError`（RLIMIT_AS 触发、退出码 1）归一为 `MLE`（134）；
  退出码 1 且 stderr 含 `Traceback (most recent call last)` 的顶层未捕获异常归一为 `RE`（status `2`）。
- 退出状态映射：正常退出 0 → AC；非 0 → WA/RE；被信号杀死 → `128 + 信号值`。

### 结果映射

`status` 是整数协议，调度层统一翻译成 verdict：

| status | verdict | 来源 |
| --- | --- | --- |
| `0` | AC | 进程正常退出且输出匹配 |
| `1` | WA | 函数式 `tail.cpp` / `tail.py` 返回 1 |
| `-3` | CE | 编译失败 |
| `-4` | CE | 代码超过 64 KB，或函数式题没有 Python 模板（调度层直接拒绝） |
| `< 0`（其它） | SE | 请求错误、判题机不可用/繁忙 |
| `128 + 信号` | TLE / MLE / RE | SIGXCPU / SIGABRT / 其它信号 |

## 5. 沙箱分层

| 层 | 手段 | 作用 |
| --- | --- | --- |
| 身份 | systemd `User=ojrun` | 用户代码以低权限系统用户运行，不需要 root |
| 资源 | `RLIMIT_CPU / AS / FSIZE` | 限制 CPU、地址空间、可写文件大小 |
| 进程 | 关闭 fd、`umask`、`chdir`、`NO_NEW_PRIVS` | 减少信息泄漏与提权面 |
| 文件系统 | Landlock（Linux 5.13+） | 只读系统目录、只写本次 `temp/`，拒绝 `/proc`、`/tmp`、题库与口令文件 |
| 网络 | seccomp（BPF） | 拒绝 `socket/socketpair/connect/bind/listen/sendto/recvfrom/sendmsg/...`，返回 `EPERM` |
| 服务 | systemd 加固项 | `ProtectSystem=strict`、`PrivateTmp`、`PrivateDevices`、地址族限制 |

Landlock 通过 `syscall(444/445/446)` 使用，ABI 1；规则在 `apps/compile_server/core/sandbox.hpp`。
内核不支持或 `OJ_LANDLOCK=0` 时打 `[WARN]` 并退化为 uid + 目录权限隔离，判题功能不受影响。
网络层由同一文件里的 `RestrictNetwork()` 安装 seccomp 过滤器，默认启用；`OJ_SECCOMP=0` 可关闭。
它只拒绝网络系统调用（`EPERM`），不改变正常文件/内存操作，编译与运行两个子进程都会安装。

## 6. 存储布局

```
apps/oj_server/questions/
├── 1/                       函数式题
│   ├── desc.txt             题面（Markdown）
│   ├── header.cpp           初始模板
│   ├── tail.cpp             测试用例（服务端拼接）
│   ├── header.py            Python 初始模板（可选，与 tail.py 成对）
│   └── tail.py              Python 测试用例（可选，与 header.py 成对）
├── 13/                      ACM 题
│   ├── desc.txt
│   ├── header.cpp
│   └── cases/
│       ├── 1.in / 1.out
│       └── 2.in / 2.out
├── .staging/                管理端写题的暂存区
└── _deleted/                下线归档（N-时间戳/）
```

- 题目元数据在 `problem` 表，正文在磁盘，两边以题号关联；函数式题是否支持 Python 由 `header.py`/`tail.py` 是否成对存在派生（不新增数据库列）；
- 题面是 Markdown，`Reload()` 时由 `markdown.hpp` 渲染成 HTML 存进 `Question.desc_html`，
  页面直接输出；样例用 ```input / ```output 围栏，渲染成独立的输入/输出卡片；
  管理端编辑页的"预览"调用同一渲染器，所见即所得；
- 管理端新增/编辑走"暂存区 + 快照回滚"：先写 `.staging`，全部成功后再原子替换，
  中途失败按快照恢复，避免半道题；
- 下线不删数据，整体移动到 `_deleted/{题号}-{时间戳}/`，可从管理端恢复；
- `CleanOrphans` 能把"磁盘有目录、库里没有"的孤儿目录归档到 `_deleted/`。

## 7. 数据模型

| 表 | 关键字段 | 说明 |
| --- | --- | --- |
| `user` | `username`(唯一)、`password_hash`、`role`(0/1)、`status`(0/1)、`token_version` | 用户与权限；`token_version` 递增即让该用户所有 JWT 失效 |
| `user_identity` | `user_id`、`type`、`value`、`verified`、`is_primary`、`UNIQUE(type,value)` | 邮箱等身份；一个用户可挂多个身份 |
| `submission` | `user_id`、`question_number`、`language`、`mode`、`verdict`、`status`、`reason`、`time_ms`、`memory_kb`、`state`、`code`、`stdout`、`stderr`、`truncated`、`finish_time`、`enqueued_at`、`queue_wait_ms`、`compile_time_ms`、`run_wall_ms`、`requeue_count` | 提交与判题结果；`state` 驱动异步队列；`finish_time` 用于指标窗口；D3 起记录等待/编译/墙钟计时、模式快照与重排次数 |
| `problem` | `number`(唯一)、`title`、`star`(难度)、`time_limit`、`mem_limit`（MB）、`mode`(func/acm)、`status`、`tags` | 题目元数据；内存限制应用内统一按 MB 存储，判题协议仍按 KB 发送 |
| `admin_log` | `admin_id`、`admin_name`、`action`、`target`、`detail`、`ip`、`create_time` | 管理操作审计 |
| `email_token` | `email`、`token_hash`、`purpose`、`used`、`expires_at`、`attempts`、`ip` | 只存哈希；注册/重置/补验证三种用途 |
| `forum_board` | `slug`(唯一)、`name`、`min_role`、`sort_order`、`status` | 论坛版块；种子为公告/求助/闲聊 |
| `forum_post` | `board_id`(0 表示题目讨论)、`question_number`、`kind`(0 讨论/1 题解)、`title`、`body`、`author_id`、`status`、`reply_count`、`like_count`、`accepted_reply_id` | 主题与题解同表；计数冗余在行上 |
| `forum_reply` | `post_id`、`author_id`、`body`、`status`、`like_count` | 回复，按 `post_id` 分页 |
| `forum_like` | `user_id`、`target_type`、`target_id`、`UNIQUE(user_id,target_type,target_id)` | 点赞幂等 |
| `forum_report` | `target_type`、`target_id`、`reporter_id`、`reason`、`status`、`handler_id` | 举报与处理记录 |
| `revoked_token` | `jti`(主键)、`expire_at` | 登出/改密后的 token 黑名单；落库后重启与多实例仍生效 |
| `problem_set` | `title`、`description`、`is_public`、`created_by` | 管理员维护的题单；私有题单只出现在管理端 |
| `problem_set_item` | `set_id`、`problem_number`、`position`、`PRIMARY(set_id,problem_number)` | 题单条目与展示顺序；加题时校验题目在架 |
| `user_draft` | `(user_id, question_number, language)` 主键、`code`、`updated_at` | 登录用户每道题每种语言一份代码草稿；提交成功/恢复初始代码时删除当前语言，不保留历史版本 |
| `metric_sample` | `sample_time`、`pending/judging/done/total`、在线/总判题机、近 1 小时判完/失败/耗时，以及平均/最大等待、平均/最大编译、平均/最大运行墙钟、重排/后端失败计数、最小磁盘空闲与 temp 占用合计（D3-b） | M2-1/D3-b 运行指标采样；默认 60 秒一条，按保留天数清理 |
| `judge_event` | `submission_id`、`judge_attempt`、`event_type`、`machine`、`code`、`detail`、`create_time` | D3-a 判题机请求失败尝试（不记成功判题）；D3-b 起在采样线程同节拍按 `OJ_JUDGE_EVENT_RETENTION_DAYS`（默认 14 天）清理 |

升级脚本在 `db/migrations/` 下按编号排列，`001` 建库建账号，`002–026` 为增量。

D3-a 数据基础：`submission` 记录 `mode` 快照、排队等待（`enqueued_at`/`queue_wait_ms`）、
`compile_time_ms`、`run_wall_ms` 与 `requeue_count`；`judge_event` 记录判题机请求失败尝试
（`event_type=backend_fail`，失败不阻断判题主流程）。D3-b 起：`metric_sample` 写入等待/编译/墙钟/重排/后端失败/机器资源聚合；`/admin/metrics` 增加活动告警、三态告警记录、分布、最近后端失败与机器资源列；`/admin/metrics.json` 增补 `distributions`/`failures`/`alerts` 及 `recent` 新字段，`/ping` 返回判题机资源。告警按 trigger/reminder/recover 三态写入审计并支持持续提醒间隔；判题机探活采集资源字段。

D3-c 日志链路：`Log.hpp` 提供线程局部 trace 上下文（`ScopedContext`），带上下文的日志在时间后输出 `[trace <id>]`；trace 只保留字母/数字/`_.=;:-`，最长 96 字符。`oj_server` 在同步判题/异步入队入口生成 `req=<毫秒时间戳>-<序号>`，worker 认领提交后使用 `sid=<提交编号>;attempt=<尝试次数>`，并通过 `X-OJ-Trace-Id` 传给 `compile_server`；判题机在 token 校验通过后绑定该头，鉴权失败日志不绑定；请求摘要只记录路径、语言、代码字节数、状态、编译/墙钟耗时与结果数，不记录代码、输入输出正文。

论坛模块（F1/F2）：`forum_model.hpp` 提供版块、帖子列表（版块/题目/最新/最热）、帖子详情、
回复列表，以及发帖/回复/编辑/软删除与计数；`forum_control.hpp` 负责 slug/题号校验、页码夹取、
登录与邮箱门槛（登录 + 未封禁 + 已验证邮箱）、版块 `min_role`、题解 AC 校验、标题/正文长度与
发帖/回复频率限制；`view/forum_view.hpp` 复用 `view/markdown.hpp` 渲染正文与预览，并输出作者/管理员才可见的
编辑、删除与回复控件。发帖、回复与软删除在事务或单条语句中同步维护 `reply_count`、
`last_active_time` 与采纳状态。F3 增加帖子/回复点赞（`forum_like` 唯一键 + 事务内维护计数，允许自赞）
与楼主采纳（仅讨论帖、回复需属于该帖），以及 `/forum/mine` 的个人主题/回复列表。F4 增加标题/正文搜索（`LIKE` 通配符转义）、主题/回复举报（唯一键防重复、每日限额）与管理端治理：隐藏/恢复通过 `status` 软删除控制游客可见性，置顶/精华落在 `forum_post` 标志位，回复隐藏/恢复在事务中同步 `reply_count` 并清理被隐藏的采纳答案；所有治理动作写 `admin_log`。

M4-4a / A1 草稿自动保存：`user_draft_model.hpp` 以 `(user_id, question_number, language)` 存取单份草稿，
构造时注册 DB 连接看护；迁移 023 把 A1 之前没有语言维度的旧草稿统一回填为 cpp，迁移 024 再修复这批数据的错标
（删除通用 Python 占位模板，将明显是 Python 的旧 cpp 草稿移回 python3），作答页登录后也同步清理 localStorage 里的同类旧草稿；`draft_control.hpp` 负责 JWT 鉴权、语言白名单（缺省 cpp）、题号/64KB/600 份配额/
同题同语言 1 秒限频与 JSON 响应；`routes/draft_routes.hpp` 提供 `GET/POST/DELETE /api/draft/{题号}?language=`，
只从 HttpOnly Cookie 取 `user_id`，不接受客户端传用户；作答页 `one_question.html` 在恢复决策完成前暂停自动保存，
输入 1.2s 防抖保存、本地 `localStorage` 400ms 缓冲，key 带语言后缀；切换语言先落盘旧语言再加载新语言，
失焦/隐藏/离开用 `sendBeacon` 兜底，提交成功与"恢复初始代码"只清除当前语言草稿。

M4-4b / A2 题目状态：`problem_status_model.hpp` 集中口径（通过 = 有 AC；尝试过 = 无 AC 但已有任意提交，含 pending/judging/CE/SE/WA 等；无提交不展示状态，草稿不参与），由 `oj_control`/`problem_set_control` 注入题库、题目页、题单与首页 JSON；视图层只渲染 `st-pass/st-attempted` 胶囊，不重复判断业务条件。

M4-2 题单/每日一题：`problem_set_model.hpp` 维护 `problem_set` / `problem_set_item`，加题时校验题目存在且在架，条目用 `position` 排序（上移/下移交换相邻 position）；`problem_set_control.hpp` 负责管理员校验、公开页完成度（按当前用户 AC 的题号集合）与每日一题取模（本地日期 `days % 在架题数`）；`problem_set_view.hpp` 渲染公开列表/详情与管理端表单，题单页面只在模板内展示，不改全站导航；每日一题与题单入口通过 `/api/daily`、`/api/problem_sets` 注入静态首页。

## 8. 一致性与会话

- **题目写入**：暂存区 + 快照回滚 + 加锁分配题号（`MAX(number)+1`），失败不留半成品；
- **队列认领**：条件更新保证一行只被一个 worker 抢到；
- **验证码**：`email_token` 只存 `sha256(pepper|email|code)`，命中即置 `used=1`，错 5 次整条作废；
- **换绑邮箱**：新邮箱验证码（`purpose='bind'`）+ 当前密码；成功后 `user_identity` 主邮箱原地换值，
  旧地址不再能登录；被占用的邮箱在发码和提交时各检查一次；
- **审计留存**：`admin_log` 默认保留 90 天，启动时清理一次、之后每 24 小时一次，`OJ_LOG_RETENTION_DAYS=0` 关闭；
- **发信**：验证码先同步发一次，失败则进内存队列按 5 秒/20 秒退避重试（最多 3 次），同一收件人
  只保留最新一封；验证码不在发送失败时作废，用户可在 10 分钟内继续使用或重新获取；队列在进程
  重启后丢失，队列计数与最近发送结果可在 `/admin/mail` 查看；
- **会话失效**：`CheckToken` 每次请求现查库，比对 JWT 的 `tv` 与 `user.token_version`；
  改密、找回密码、管理员强制下线都通过递增版本让旧 token 立即失效；单次登出（以及改密时的当前
  token）另写入 `revoked_token`，按 `jti` 精确吊销，落库后重启或换实例都不会"复活"；
- **角色与封禁**：管理端权限与封禁状态同样"现查库"，不信 JWT 里的旧快照。

## 9. 安全模型

| 面 | 措施 |
| --- | --- |
| 密码 | PBKDF2-HMAC-SHA256，10 万次迭代，随机盐 |
| 会话 | JWT HS256，2 小时有效，`HttpOnly` + `SameSite=Lax` Cookie；`token_version` 支持全量失效，`revoked_token` 支持单 token 吊销；密钥来自 `conf/jwt.conf`（由 `scripts/tools/gen_jwt_conf.sh` 生成，权限 600；或 `OJ_JWT_SECRET`），缺失、过短或仍是模板占位符时拒绝启动 |
| 注册 | 邮箱 6 位验证码，10 分钟有效、5 次尝试、一次性；未验证不能提交代码 |
| 限流 | 登录：同一账号+IP 连错 5 次锁 10 分钟；发码：60 秒冷却、单邮箱 10 封/天、单 IP 20 封/时 |
| 枚举 | 找回密码对未注册邮箱返回与成功一致的话术，且不写库 |
| 判题机 | `X-Judge-Token` 共享口令；`/ping` 用于校验配置是否一致 |
| 输出 | 所有用户内容经 `HtmlEscape`；控制字符渲染为 `·`；详情页不输出 NUL |
| 沙箱 | 见第 5 节 |

## 10. 运行模式与取舍

| 模式 | 开关 | 适用 |
| --- | --- | --- |
| 异步判题（默认） | 不设或 `OJ_ASYNC_JUDGE=1` | 生产：提交立即返回，worker 串行认领，前端轮询 |
| 同步判题 | `OJ_ASYNC_JUDGE=0` | 排障、扩容自检、同步回归 |
| 单机开发 | 两侧 `judge_token` 为空 | 本机调试，不校验口令 |
| 关闭 Landlock | `OJ_LANDLOCK=0` | 内核不支持或定位沙箱问题时临时使用 |

设计取舍：

- **两个进程而不是线程池**：编译/运行是不可信代码，放在独立进程里可以用独立系统用户、
  独立资源限制与独立 systemd 加固，调度层崩了也不影响已编译产物；
- **HTTP 而不是自定义 RPC**：`httplib` header-only，跨机部署简单，调试时 curl 就能复现；
- **服务端渲染**：题库/提交页首屏快、SEO 友好，前端只保留少量 JS（编辑器、轮询、倒计时）；
- **MySQL 存队列**：提交量级不大时省一个中间件，`state` + 条件更新即可满足单 worker 认领与超时回收。

## 11. 故障与恢复

| 现象 | 机制 |
| --- | --- |
| 判题机进程挂掉 | 探活连续 2 次失败 → 摘除；提交返回 `SE(-2)` |
| 判题机恢复 | 每 5 秒探测，成功即放回调度池 |
| worker 判题中途崩溃 | 超过 120 秒的 `judging` 行被重置为 `pending`，重新认领 |
| 管理端写题中途失败 | 快照回滚，题库保持原状 |
| 数据库连接失败 | 接口返回 `5000`，日志记录 SQL 错误；`DbWatchdog` 在旧连接断开且 MySQL 恢复可达后 `exit(1)`，由 systemd 重启进程、重建连接池 |
| 模板缺失/加载失败 | 记录错误并返回 500，不会因空指针崩溃（`GetTemplate` 结果必须判空） |

## 12. 容量与扩展

- 单台判题机的并发上限由 `OJ_MAX_CONCURRENT` 控制（默认 4），扩容即增加判题机条目；
- 异步队列是单 worker 串行认领，判题吞吐由判题机并发决定；如需多 worker，
  可在 `submission_model.ClaimPending` 的条件更新基础上直接增加线程；
- 题库查询是"COUNT + 列表 + 标签"三条 SQL，题量到千级时建议加缓存或标签字典表；
- 指标采样由后台线程每 60 秒写一条 `metric_sample`（`019_create_metrics.sql`，D3-b 扩展列），保留 30 天（可配）；
  `/admin/metrics` 展示最近 60 个采样点趋势、等待/编译耗时、分布、后端失败与活动告警；阈值告警按
  trigger/reminder/recover 三态写 `admin_log(action=metric_alert)`，告警状态保存在服务器内存；
  需要长期观测/外部告警时采集 `/admin/metrics.json`，采样失败不影响判题链路。

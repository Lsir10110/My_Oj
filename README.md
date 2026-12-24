# OnlineJudge

一个用 **C++11 从零实现**的在线判题系统（Online Judge）；用户代码支持 C++11 与 Python 3（函数式题需题目提供 header.py/tail.py）。页面由服务端用 ctemplate 渲染，
样式与前端交互自行实现；调度服务与编译运行服务分离，通过 HTTP 通信，支持多台判题机负载均衡与异步判题。

系统内置 **140 道题**（12 道函数式题 + 128 道 ACM 题），提供完整的用户体系、提交记录、管理后台、
运行沙箱、离线回归测试与 systemd 部署方案。

- **调度层**：`apps/oj_server/` —— 题库、用户、提交、管理端、负载均衡、异步队列
- **执行层**：`apps/compile_server/` —— 编译用户代码、在受限子进程中运行、回传结果
- **公共层**：`libs/common/` —— 日志、工具、PBKDF2、JWT、判题机口令、数据库连接看护（`DbWatchdog`）；`libs/vendor/httplib.h` —— header-only HTTP 库

## 功能概览

| 模块 | 能力 |
| --- | --- |
| 题库 | 140 道题；题面用 Markdown（服务端渲染，输入/输出样例独立成卡片）；函数式（服务端拼接测试用例）与 ACM（标准输入输出、逐组比对）两种模式；按题号/标题/难度/标签筛选，服务端分页（页码可输入跳转，带首页/尾页） |
| 判题 | 用户代码支持 C++11 与 Python 3（Python 支持 ACM 与带模板的函数式题）；AC / WA / CE / TLE / MLE / RE / SE 七类结论；CPU 时间与峰值内存度量；单次提交多组用例一次编译、多次运行 |
| 用户 | 用户名 + 邮箱（6 位验证码）注册；用户名或邮箱登录；忘记密码；登录态改密；PBKDF2 密码哈希；JWT 会话，改密/重置/强制下线后旧会话立即失效 |
| 用户主页 | 公开可访问的 `/user/{用户名}`：做题数、已解决、通过率、最近提交与最近 365 天提交热力图（SVG，5 级色阶）；提交记录列表中的用户名可点入 |
| 题单 / 每日一题 | 公开题单列表与详情（登录后显示完成度进度与每题通过标记）；每日一题按本地日期确定性选取（全站同一题），已完成时首页显示通过状态；管理端维护题单（公开/私有、条目增删与上下移、审计） |
| 草稿 | 登录用户在作答页写的代码自动保存到服务端（停止输入约 1.2 秒 + 本地缓冲 400ms，刷新/关页/断电可恢复）；按用户+题号+语言隔离，C++/Python 各一份，切换语言不丢；提交成功或"恢复初始代码"只清当前语言；单份 ≤64KB、每人 ≤600 份、同题同语言 1 次/秒 |
| 做题状态 | 题库、题单详情、题目页与首页每日一题/推荐按登录用户展示状态：通过（绿，有 AC）/尝试过（琥珀，有任意提交但无 AC，含在途与 CE/SE/WA/TLE/MLE/RE）；无提交显示"—"（草稿不参与状态）；匿名显示"—"；状态只作展示，不增加新页面 |
| 提交 | 异步判题（默认）与同步判题可切换；列表页筛选分页；详情页展示代码、输出、耗时、内存、失败原因与截断提示 |
| 管理端 | 题库一致性自检、题目新增/编辑（题面 Markdown 预览、函数式 Python 模板成对编辑）/下线归档/恢复、ACM 用例逐组管理、用户角色与封禁、强制下线、操作审计日志、运行指标（三态告警/分布/后端失败/资源）、邮件自检与测试发信（失败原因可见）、判题机探活与恢复、重判（单条/按题，异步队列） |
| 论坛 | 版块（站务公告 / 提问求助 / 闲聊灌水）与每道题的讨论区；最新/最热排序、只看题解筛选、服务端分页、标题/正文搜索；登录后可发帖与回复（题解需该题 AC、公告版仅管理员），作者可编辑/软删除；帖子/回复点赞、楼主采纳最佳答案、我的主题与我的回复；举报（主题/回复，理由与日限）；管理员可隐藏/恢复、置顶、加精、处理举报，动作全部写入审计日志；Markdown 预览与渲染、频率限制、邮箱验证门槛 |
| 沙箱 | 独立系统用户身份、`RLIMIT_CPU/AS/FSIZE`、关闭继承 fd、`umask`、`NO_NEW_PRIVS`、Landlock 文件系统白名单、seccomp 禁网 |
| 运维 | 多判题机最小负载调度、故障摘除与自动恢复、共享 token 鉴权、systemd 加固单元、指标 JSON |

## 系统架构

```
                         ┌─────────────────────────────┐
   浏览器 ──HTTP :8080──►│ oj_server（调度层）          │
                         │  题库 / 用户 / 提交 / 管理端  │
                         │  异步队列 / 负载均衡          │
                         └───────┬─────────────┬───────┘
                                 │             │
                       HTTP :8081│             │HTTP :8082
                    X-Judge-Token│             │
                                 ▼             ▼
                    ┌──────────────────────────────────┐
                    │ compile_server（执行层，可多台）  │
                    │  g++ 编译 → 沙箱运行 → 回传结果   │
                    └──────────────────────────────────┘
                                     
        oj_server ──TCP :3306──► MySQL（l_oj 库）
```

一次提交的完整链路：

1. 浏览器 `POST /judge/{题号}` 携带代码（可选自定义输入）；
2. `oj_server` 校验登录、封禁、邮箱验证状态与代码长度，把提交写入 `submission` 表（`state=pending`）；
3. 异步 worker 认领任务，按最少负载选一台判题机，调用 `/compile_and_run_batch`；
4. `compile_server` 编译一次，在受限子进程中逐组运行，回传每组状态、stdout、耗时与内存；
5. `oj_server` 汇总成 verdict，落库（`state=done`），前端轮询 `/submission/{id}/status` 更新页面。

更细的进程模型、状态机、存储布局与一致性设计见 [`docs/architecture.md`](docs/architecture.md)。

## 目录结构

```
my-oj/
├── README.md                    本文件
├── VERSION                      版本号（发布/回滚脚本读取）
├── .github/workflows/ci.yml     GitHub Actions（静态检查、构建单测、无 root 集成、浏览器 E2E）
├── docs/
│   ├── ROADMAP.md               上线路线图：阶段任务、回归矩阵与上线检查单
│   ├── architecture.md          架构、判题链路、沙箱、数据模型
│   ├── api.md                   HTTP 接口与错误码
│   ├── forum-design.md          论坛设计：边界、数据模型、分阶段计划
│   ├── frontend-style.md        前端设计约定
│   └── STRUCTURE_PLAN.md        结构重排方案（S 阶段）
├── libs/
│   ├── common/                  公共模块（Log / Util / Crypto / Jwt / JudgeToken）
│   └── vendor/httplib.h         header-only HTTP 库
├── apps/
│   ├── compile_server/          编译运行服务
│   │   ├── app/compile_server.cc HTTP 入口
│   │   ├── core/                编译运行核心
│   │   │   ├── compile.hpp      编译
│   │   │   ├── compile_run.hpp  编排与结果 JSON
│   │   │   ├── run.hpp          沙箱运行
│   │   │   └── sandbox.hpp      Landlock + seccomp 封装
│   │   └── conf/judge_token     判题机共享口令
│   ├── oj_server/               调度服务
│   │   ├── app/main.cc          入口：装配对象、注册路由、启动 HTTP
│   │   ├── routes/              路由注册（按域）
│   │   │   ├── public_routes.hpp 题库 / 提交记录 / 推荐 / 题单与每日一题
│   │   │   ├── user_routes.hpp   注册 / 登录 / 账号 / 邮箱验证
│   │   │   ├── forum_routes.hpp  论坛读写
│   │   │   ├── draft_routes.hpp  用户草稿读写（/api/draft/{题号}?language=）
│   │   │   ├── admin_routes.hpp  管理端（含论坛治理）
│   │   │   └── judge_routes.hpp  提交判题与进度轮询
│   │   ├── model/               数据访问层
│   │   │   ├── problem_model.hpp    题目元数据
│   │   │   ├── oj_model.hpp         题库组装（Reload 时渲染 desc_html）
│   │   │   ├── submission_model.hpp 提交落库 / 队列 / 详情
│   │   │   ├── user_model.hpp       用户与身份
│   │   │   ├── email_model.hpp      邮箱验证码
│   │   │   ├── admin_model.hpp      题库一致性自检与用例管理
│   │   │   ├── admin_log_model.hpp  审计日志
│   │   │   ├── forum_model.hpp      论坛数据访问（版块/帖子/回复/写入与计数）
│   │   │   ├── problem_set_model.hpp 题单与每日一题取题
│   │   │   ├── user_draft_model.hpp 用户草稿（按用户+题号+语言存取）
│   │   │   └── problem_status_model.hpp 题目状态只读查询（提交聚合）
│   │   ├── infra/               配置与发信基础设施
│   │   │   ├── db_conf.hpp      数据库连接配置（环境变量优先）
│   │   │   ├── mail_sender.hpp  发信（log / curl）
│   │   │   └── mail_queue.hpp   发信失败的后台重试队列
│   │   ├── control/             控制层
│   │   │   ├── oj_control.hpp   判题编排 / 负载均衡 / 异步 worker
│   │   │   ├── user_control.hpp 注册 / 登录 / 改密 / 会话
│   │   │   ├── admin_control.hpp 管理端
│   │   │   ├── forum_control.hpp 论坛编排：只读分页、写作校验、权限与频控
│   │   │   ├── problem_set_control.hpp 题单管理 / 公开页 / 每日一题
│   │   │   └── draft_control.hpp 草稿鉴权 / 语言 / 配额 / 限频
│   │   ├── view/                渲染层
│   │   │   ├── oj_view.hpp      ctemplate 渲染
│   │   │   ├── forum_view.hpp   论坛页面、发帖表单与互动控件渲染
│   │   │   ├── markdown.hpp     题面 Markdown 渲染（header-only）
│   │   │   └── problem_set_view.hpp 题单列表/详情/管理端渲染
│   │   ├── questions/           题库（每题目录含 desc.txt / header.cpp / tail.cpp，函数式题可选 header.py / tail.py，ACM 题另有 cases/）
│   │   ├── assets/
│   │   │   ├── templates/       服务端模板（27 个页面）
│   │   │   │   └── partials/      nav_arena.html（{{NAV}}）、footer.html（{{FOOT}}）
│   │   │   └── static/          静态页、Arena 样式/导航脚本、图标与本地 ACE/jQuery
│   │   │       ├── ui/          arena.css、nav-arena.js
│   │   │       └── icons/       操作图标 SVG（24×24，currentColor）
│   │   └── conf/                判题机列表、口令、发信配置
├── db/migrations/               数据库脚本（建库与增量升级 001–026）
├── deploy/                      systemd 单元、备份/恢复与发布脚本
├── scripts/
│   ├── test/                    回归、CI 与浏览器 E2E 脚本、数据层单测
│   └── tools/                   测试数据清理与题库生成/校验工具
├── e2e/                         Playwright 浏览器 E2E（Node 依赖在 e2e/ 内，node_modules 不入库）
```

## 依赖

| 依赖 | 版本/说明 | 用途 |
| --- | --- | --- |
| g++ | 支持 C++11 | 编译项目与 C++ 用户代码 |
| python3 | 3.8+，路径 `/usr/bin/python3` | Python 判题与判题机 Python 语法检查（ACM 与函数式） |
| MySQL | 5.7+ / 8.x | 用户、提交、题目元数据、审计、验证码 |
| jsoncpp | `-ljsoncpp` | 请求/响应 JSON |
| ctemplate | `-lctemplate` | 服务端模板渲染 |
| libmysqlclient | `-lmysqlclient` | 数据库访问 |
| OpenSSL | `-lcrypto` | PBKDF2、HMAC-SHA256 |
| Boost | `libboost-dev`（仅头文件） | `Util.hpp` 的字符串处理 |
| curl | 命令行工具 | 可选，`curl` 发信后端 |
| systemd | 可选 | 以专用用户运行判题机 |

Ubuntu / Debian 安装示例：

```bash
sudo apt update
sudo apt install -y build-essential default-libmysqlclient-dev \
    libjsoncpp-dev libctemplate-dev libssl-dev libboost-dev mysql-server curl python3
```

## 快速开始

### 1. 初始化数据库

```bash
cd /path/to/my-oj

# 建库、建账号（需要 root；库名 l_oj，账号 oj/oj123456）
sudo mysql < db/migrations/001_create_l_oj.sql

# 其余升级脚本按编号顺序执行（002–026），全新库可整目录顺序执行
for f in db/migrations/00[2-9]_*.sql db/migrations/01[0-9]_*.sql db/migrations/02[0-9]_*.sql; do
    mysql -uoj -poj123456 -D l_oj < "$f"
done

# 题库元数据：#14–#140 由题库生成器落库（127 道 ACM 题；全新库必须导入）
mysql -uoj -poj123456 -D l_oj < scripts/tools/gen_bank/problems.sql
```

> `db/migrations/007` 是历史时区数据的修正脚本、`008` 是初始标签种子，全新库执行不影响结果。
> `scripts/tools/gen_bank/problems.sql` 可重复执行（按题号 `ON DUPLICATE KEY UPDATE` 幂等），题面与用例
> 文件已在仓库 `apps/oj_server/questions/`，导入后启动 `oj_server` 会自动加载。
> 连接参数由环境变量 `OJ_DB_*` 提供（默认 `127.0.0.1 / oj / oj123456 / l_oj`），生产写入
> `/etc/my-oj/db.env`，见「配置 / 4. 数据库凭据」。

### 2. 编译

```bash
cd apps/compile_server && make
cd ../oj_server && make
```

> `apps/oj_server/Makefile` 只把 `app/main.cc` 当源文件，改了任意 `.hpp` 必须 `make clean && make`，
> 否则链接到的还是旧实现。

### 3. 配置

1. **判题机列表**：`apps/oj_server/conf/service_machine.conf`，每行 `IP: 端口`：

   ```
   127.0.0.1: 8081
   127.0.0.1: 8082
   127.0.0.1: 8083
   ```

   文件属主保持运行 `oj_server` 的用户（本机 `lsir`）、权限 `644`。**`oj_server` 只在启动时加载一次该文件**：
   增删判题机后必须 `sudo systemctl restart oj_server`，否则 `/admin/machines` 里看不到变化。
   单机试跑时只保留 `127.0.0.1: 8081` 一行即可；默认三行对应「部署 / 多判题机」里的 8081/8082/8083。

2. **判题机口令**（多机部署必配）：把同一个随机串分别写入
   `apps/compile_server/conf/judge_token` 与 `apps/oj_server/conf/judge_token`，权限 `600`/`640`。
   两边都为空时表示单机开发模式、不校验口令。

3. **发信**（注册与找回密码需要）：复制模板并填写 SMTP 参数：

   ```bash
   cp apps/oj_server/conf/mail.conf.example apps/oj_server/conf/mail.conf
   chmod 600 apps/oj_server/conf/mail.conf
   ```

   本地开发可把 `backend` 设为 `log`，验证码会写进 `oj_server` 日志；生产使用 `curl` 后端。
   QQ / 网易邮箱需要在邮箱设置里开启 SMTP 并使用授权码。
   首次发送失败时系统会把邮件放进后台重试队列（5 秒、20 秒退避，最多 3 次），注册/找回密码
   的请求不会因为 SMTP 抖动而失败；管理端「邮件自检」页可以查看配置、队列计数、最近一次放弃发送的原因，
   并发送测试邮件。

   **注册/找回密码收不到验证码时，按顺序排查：**

   1. 管理员登录 →「邮件自检」：确认后端是 `curl`、SMTP 地址/发件人正确；看「待发送」是否积压、
      「最近一次放弃发送」的原因（如 `curl 退出码 7`=连不上 SMTP，`535`=账号/授权码错误）；
   2. QQ/网易必须开启 SMTP 并使用**授权码**（不是登录密码），`from` 必须与 `user` 一致，否则会被 553 拒绝；
   3. 在服务器上验证出网：`curl -sv --connect-timeout 5 smtps://smtp.qq.com:465`；
   4. `base_url` 要与实际访问的域名一致，否则邮件里的验证链接点不开；
   5. 本地没有 SMTP 时用 `backend = log`，验证码会写进 `oj_server` 日志（`grep 验证码`）。

4. **数据库凭据**（生产必做）：源码只保留开发默认值，生产把强口令放进 `/etc/my-oj/db.env`
   （root `600`，模板 `deploy/db.env.example`）：

   ```bash
   sudo install -d -m 700 /etc/my-oj
   sudo install -m 600 deploy/db.env.example /etc/my-oj/db.env
   sudoedit /etc/my-oj/db.env    # 改 OJ_DB_USER / OJ_DB_PASS
   ```

   `oj_server` 的 systemd 单元用 `EnvironmentFile=-/etc/my-oj/db.env` 注入；手工启动则先
   `set -a; . /etc/my-oj/db.env; set +a`。改库口令时同步执行
   `ALTER USER 'oj'@'localhost' IDENTIFIED BY '<新口令>';`，然后重启 `oj_server`。
   测试/备份/清理脚本同样读这些变量，root 跑全量回归时会自动加载该文件。

5. **JWT 密钥**：在仓库根目录用生成脚本创建独立密钥（不再硬编码在源码里）：

   ```bash
   ./scripts/tools/gen_jwt_conf.sh          # 生成 conf/jwt.conf，权限 600
   ./scripts/tools/gen_jwt_conf.sh --force  # 轮换密钥（所有已登录会话失效）
   ```

   脚本幂等：已存在有效密钥时不覆盖；文件已是模板占位符或损坏时会拒绝，需要显式
   `--force`。请在 `oj_server` 的运行用户下执行（默认 `lsir`），否则 600 权属可能导致
   服务读不到。也可以用环境变量 `OJ_JWT_SECRET` 覆盖。缺失、短于 32 字节或仍是模板
   占位符时 `oj_server` 会拒绝启动；轮换密钥会让所有已登录会话失效一次。

### 4. 启动

```bash
# 判题机（端口作为参数；多台常驻建议用 systemd 实例，见「部署 / 多判题机」）
cd apps/compile_server && ./compile_server 8081

# 调度服务（监听 8080）
cd ../oj_server && ./oj_server
```

多机部署时 `oj_server` 启动前要确保 conf 里的每台判题机都已监听，否则会被当作故障机。

打开 <http://127.0.0.1:8080> 即可使用。

### 5. 创建管理员

先通过页面注册一个账号，然后在数据库里提升为管理员：

```bash
mysql -uoj -poj123456 -D l_oj -e "UPDATE user SET role=1 WHERE username='你的用户名';"
```

重新登录后，导航栏会出现「管理」入口。

正式上线前先清理测试数据（见下一节），再用正常注册流程创建正式管理员，最后按上面 SQL 提权。

### 6. 清理测试数据（上线前）

测试与回归会在库里留下 `verify01`、`regress01`、`admin01`、`e2euser01`、`e2eadmin01` 及其提交/帖子/审计日志。上线前执行：

```bash
cd /path/to/my-oj
scripts/tools/cleanup_test_data.sh            # 默认 dry-run：只列清单，不动库
scripts/tools/cleanup_test_data.sh --apply    # 先 mysqldump 整库备份，再在单事务里删除
```

- 默认目标账号：`verify01 regress01 admin01 e2euser01 e2eadmin01`；清理其他测试账号用 `--user 用户名`（可重复）。
- 只按"明确列出的用户名"删除，不按角色/邮箱后缀猜；不碰题目、板块、站点配置与真实用户。
- 备份位置 `scripts/tools/cleanup_backups/`（权限 600、已 gitignore）；回滚：

  ```bash
  mysql -uoj -poj123456 -D l_oj < scripts/tools/cleanup_backups/l_oj_cleanup_<时间>.sql
  ```

- 脚本可重复执行，结束时自动校验目标数据为 0。回归 runner 结束时会用本工具清理它自建的
  `regress01`/`admin01`，不会动其它账号。浏览器 E2E 自建的 `e2euser01`/`e2eadmin01` 也在默认清单中；
  CI 使用一次性数据库，本地跑过 E2E 后可直接执行默认清理。

## 配置参考

| 配置 | 位置 | 说明 |
| --- | --- | --- |
| `OJ_ASYNC_JUDGE` | 环境变量 | 默认异步；设为 `0` 退回同步判题（排查链路时用） |
| `OJ_MAX_CONCURRENT` | 环境变量，默认 `4` | 单台判题机并发上限，超出返回「判题机繁忙」 |
| `OJ_JUDGE_TOKEN` | 环境变量 / `conf/judge_token` | 判题机共享口令，环境变量优先 |
| `OJ_LANDLOCK` | 环境变量 | 设为 `0` 临时关闭 Landlock（内核不支持时自动退化） |
| `OJ_SECCOMP` | 环境变量 | 设为 `0` 临时关闭判题子进程的网络 seccomp 过滤 |
| `OJ_JWT_SECRET` / `OJ_JWT_CONF` | 环境变量 | 覆盖 `conf/jwt.conf` 中的 JWT 密钥 / 配置路径 |
| `OJ_MAIL_BACKEND` / `OJ_SMTP_URL` / `OJ_SMTP_USER` / `OJ_SMTP_PASS` / `OJ_MAIL_FROM` / `OJ_BASE_URL` | 环境变量 | 覆盖 `apps/oj_server/conf/mail.conf` 中的同名配置 |
| `OJ_MAIL_ECHO` | 环境变量 | `1` 时 `curl` 后端把邮件正文也写进日志（调试用，默认关） |
| `OJ_METRIC_SAMPLE_INTERVAL_SEC` | 环境变量，默认 `60` | 指标采样间隔秒；`0` 关闭，`1–9` 会被夹到 10，避免误配写爆库 |
| `OJ_METRIC_RETENTION_DAYS` | 环境变量，默认 `30` | `metric_sample` 保留天数；`0` 不清理 |
| `OJ_JUDGE_EVENT_RETENTION_DAYS` | 环境变量，默认 `14` | `judge_event` 短期诊断记录保留天数；`0` 关闭后台清理，每次最多删 10000 条 |
| `OJ_EMAIL_TOKEN_RETENTION_DAYS` | 环境变量，默认 `7` | `email_token` 过期/已用记录保留天数；`0` 关闭后台清理 |
| `OJ_METRIC_PENDING_ALERT` / `OJ_METRIC_OFFLINE_ALERT` / `OJ_METRIC_FAIL_RATE_PCT` | 环境变量 | 待判题条数 / 离线判题机台数 / 近 1 小时 SE 率阈值；`0` 关闭对应告警 |
| `OJ_METRIC_FAIL_MIN_DONE` | 环境变量，默认 `5` | 计算 SE 率前至少需要多少条已判完样本，避免单条提交误报 |
| `OJ_METRIC_ALERT_REMIND_SEC` | 环境变量，默认 `21600` | 活动告警持续提醒间隔秒；`0` 关闭持续提醒（触发/恢复仍记录），正数最小 60 |
| `OJ_METRIC_ALERT_EMAILS` | 环境变量 | 告警收件人，逗号/分号分隔；空则不发电邮，只写审计和日志 |
| `OJ_LOG_LEVEL` | 环境变量，默认 `INFO` | 日志级别：`DEBUG/INFO/WARNING/ERROR/FATAL`；低于该级别的日志直接丢弃，`DEBUG` 默认关闭 |
| 数据库连接 | 环境变量 `OJ_DB_HOST/OJ_DB_PORT/OJ_DB_USER/OJ_DB_PASS/OJ_DB_NAME` | 默认本机 `oj@127.0.0.1/l_oj`；生产写 `/etc/my-oj/db.env`（root 600，模板 `deploy/db.env.example`） |
| 判题机列表 | `apps/oj_server/conf/service_machine.conf` | 每行 `IP: 端口` |
| 题目元数据 | MySQL `l_oj.problem` | 题号、标题、难度、时限、内存限制、模式、上下线、标签 |
| 题目正文 | `apps/oj_server/questions/{题号}/` | `desc.txt`、`header.cpp`、`tail.cpp`；函数式题可选 `header.py`、`tail.py`；ACM 题另有 `cases/N.in`、`cases/N.out` |

## 判题结果

| verdict | 含义 | status 约定 |
| --- | --- | --- |
| `AC` | 通过 | `0` |
| `WA` | 答案错误 | `1`（函数式题由 `tail.cpp` / `tail.py` 返回 1） |
| `CE` | 编译错误 | `-3`；代码超长 `-4` |
| `TLE` | 超时 | `152`（`128 + SIGXCPU`） |
| `MLE` | 内存超限 | `134`（`128 + SIGABRT`） |
| `RE` | 运行错误 | `2–127`（Python 顶层未捕获异常为 `2`）；被信号杀死为 `128 + 信号值` |
| `SE` | 系统错误 | `-1` 请求/题目问题；`-2` 判题机不可用或繁忙 |
| `PENDING` | 排队中（异步模式） | `0` |

单条提交的输入输出上限：代码 64 KB；判题机单次回传 stdout/stderr 各 1 MB；
落库保留前 16 KB（超出会在详情页提示"输出过长"）。

## 多语言判题

当前支持 C++11 与 Python 3（`language=cpp|python3`，默认 `cpp`）：

- **Python 支持 ACM 与函数式题**：ACM 题直接运行用户代码；函数式题要求题目目录同时提供 `header.py` 与 `tail.py`，调度层把 `header.py + 用户代码 + tail.py` 作为完整脚本送判题机执行。没有 Python 模板的函数题提交 Python 会直接返回 `CE`（status `-4`，reason“本题暂不支持 Python 提交”），不会进入判题机。
- 函数式 `tail.py` 自带断言：全部通过退出 0（AC）、断言失败退出 1（WA）、测试代码异常退出 2（RE）；判题机对 Python 退出 1 且 stderr 含 `Traceback (most recent call last)` 的顶层未捕获异常兜底为 RE（status `2`），`MemoryError` 归一为 `MLE`（status `134`）。
- 判题机用 `/usr/bin/python3 -m py_compile` 做语法检查（15 秒上限），运行阶段把解释器放进同一套 Landlock/seccomp/rlimit 沙箱；Python 的 CPU 上限按题目限制 ×3、内存上限 ×2 留出解释器启动开销。
- 提交记录与详情页显示“语言”；旧数据迁移 022 默认回填为 `cpp`。
- 迁移：`db/migrations/022_add_submission_language.sql`；前端在题目页提供语言选择，提交时带 `language` 字段；题目是否支持 Python 由文件派生，语言下拉只显示可用语言。管理后台可编辑 `header.py`/`tail.py`（必须成对，单份 ≤64KB），判题时自动加载。

## 运行沙箱

判题机不信任任何用户代码，运行时叠加多层约束：

1. **身份**：生产环境由 systemd 以专用用户 `ojrun` 启动，用户代码继承该低权限身份；
2. **资源**：`RLIMIT_CPU`（按题目时限加余量）、`RLIMIT_AS`、`RLIMIT_FSIZE`、输出 1 MB 上限；
3. **进程**：`fork` 后关闭继承 fd、`umask 0077`、切换到本次运行的临时目录、`PR_SET_NO_NEW_PRIVS`；
4. **文件系统**：Landlock 白名单——只读 `/usr /bin /sbin /lib /lib64 /etc`，只写本次 `temp/`，
   `/proc`、`/tmp`、题库源码与 `judge_token` 一律拒绝；
5. **网络**：seccomp 过滤器拒绝 `socket/socketpair/connect/bind/listen/sendto/...`，
   返回 `EPERM`（编译与运行两个子进程都启用）；用户程序想联网只会拿到失败的 syscall；
6. **systemd 兜底**：`NoNewPrivileges`、`ProtectSystem=strict`、`PrivateTmp`、`PrivateDevices`、
   仅开放 `temp/` 可写、限制地址族。

启动日志会打印 `[INFO] 文件系统沙箱: landlock(abi=1)` 与 `[INFO] 网络沙箱: seccomp(网络系统调用 EPERM)`；
内核不支持 Landlock 时打印 `[WARN]` 并退化为 uid + 目录权限隔离。排查问题时可临时用
`OJ_LANDLOCK=0` / `OJ_SECCOMP=0` 关闭对应层。

## 部署

### systemd（推荐）

```bash
sudo deploy/switch_to_ojrun.sh
```

脚本会创建/确认 `ojrun` 用户与目录权限，安装 `compile_server.service` 并启动，最后做一次健康检查。
单元文件已经带上 `NoNewPrivileges`、`ProtectSystem=strict`、`PrivateTmp`、`PrivateDevices` 等加固项。

调度层同样建议用 systemd 常驻（单元见 `deploy/oj_server.service`）：

```bash
# 首次部署：数据库凭据文件（可先用模板默认值，生产务必改强口令）
sudo install -d -m 700 /etc/my-oj
sudo install -m 600 deploy/db.env.example /etc/my-oj/db.env
sudoedit /etc/my-oj/db.env

sudo cp deploy/oj_server.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now oj_server
systemctl status oj_server --no-pager

# 改过 db.env / service_machine.conf 后
sudo systemctl restart oj_server
```

### 多判题机

以本机三台为例（8081 为 `compile_server.service`，8082/8083 用模板实例）：

```bash
# 1) 安装多实例模板（首次）
sudo cp deploy/compile_server@.service /etc/systemd/system/
sudo systemctl daemon-reload

# 2) 启动 8082/8083，并设为开机自启；实例名就是端口号
sudo systemctl enable --now compile_server@8082 compile_server@8083

# 3) 每台都要在 conf 里有一行；写完后必须重启调度层
#    （service_machine.conf 只在 oj_server 启动时加载一次）
sudo systemctl restart oj_server

# 4) 确认调度层看到三台
curl -s -b admin.cookie http://127.0.0.1:8080/admin/machines
```

`service_machine.conf` 由运行 `oj_server` 的用户（本机 `lsir`）持有，权限 `644`；不要用 root 写入后
留下不可读属主。调度按"当前负载最少"选择机器，单台并发由 `OJ_MAX_CONCURRENT` 控制；机器故障会被
摘除，恢复后由 5 秒一次的探活自动放回调度池。在线状态、负载与资源（磁盘空闲、temp 占用、运行/并发）以及队列积压可在 `/admin/machines`、
`/admin/metrics` 查看。

扩容自检：`sudo ./scripts/test/scale_check.sh`（要求同步模式 `OJ_ASYNC_JUDGE=0`，会停/起最后一台实例验证
探活摘除与自动恢复，结束后自动拉起）。

判题机默认只监听 `127.0.0.1`（本机多实例场景足够）。跨机部署时，在 `ExecStart` 里加第二个参数
`0.0.0.0`（或设置环境变量 `OJ_LISTEN_ADDR=0.0.0.0`），并只允许调度层主机访问该端口：

```ini
ExecStart=/path/to/my-oj/apps/compile_server/compile_server 8081 0.0.0.0
```

### 安全加固（M1-5b）

- **服务沙箱**：`oj_server.service` 带 `NoNewPrivileges`、`ProtectSystem=strict`、`ProtectHome=read-only`、
  `PrivateTmp`、`PrivateDevices`、`RestrictAddressFamilies`，只把 `apps/oj_server/questions/` 加进
  `ReadWritePaths`（题目暂存/下线归档需要）；`compile_server*` 单元同样加固，只有 `apps/compile_server/temp/` 可写。
- **监听收敛**：判题机默认只监听 `127.0.0.1`；跨机部署才显式放开 `0.0.0.0`，并限制来源为调度层主机。
  可用 `ss -ltnp | grep -E '8080|808[123]'` 核对。
- **防火墙**：仓库不自动开启防火墙（避免锁死 SSH）。在主机上按需执行：

  ```bash
  sudo ufw default deny incoming
  sudo ufw allow 22/tcp                 # 按实际 SSH 端口
  sudo ufw allow 80,443/tcp             # 上 HTTPS 后对外只开这两个
  # 未上 HTTPS 前，8080 只对可信网段开放（示例）：
  sudo ufw allow from 192.168.0.0/16 to any port 8080 proto tcp
  sudo ufw enable
  sudo ufw status verbose
  ```

  云主机安全组同理：22/80/443 放行，8080 只开给可信网段，8081–8083 不对外。
- **过渡期说明**：M1-1（HTTPS/Caddy）完成前，`oj_server` 仍监听 `0.0.0.0:8080`；上线 Caddy 后应把
  调度层监听改回 `127.0.0.1`，只由 Caddy 对外提供 80/443。

### 日志与审计导出

- 服务日志写 stdout，由 systemd-journald 收集和轮转，不需要额外 logrotate；用 `OJ_LOG_LEVEL` 控制输出级别。
- 判题日志链路（D3-c）：`oj_server` 生成最长 96 字符的 trace 标识，同步判题/异步入队为 `req=<毫秒时间戳>-<序号>`，worker 认领提交后为 `sid=<提交ID>;attempt=<尝试次数>`，并通过 `X-OJ-Trace-Id` 传给判题机；带上下文的日志在时间后追加 `[trace <标识>]`，无上下文时格式不变。`compile_server` 鉴权后绑定 trace，并记录不包含代码/输入输出正文的请求摘要（语言、代码字节数、状态、编译/墙钟耗时、结果数）。
- 管理端「操作日志」页支持按动作/管理员/对象/日期筛选，并可用「导出 CSV」下载当前筛选结果（最多 10000 行，UTF-8 BOM，Excel 可直接打开）；导出动作本身也会写一条 `log_export` 审计。
- 审计表保留 90 天，由 `OJ_LOG_RETENTION_DAYS` 控制；轮转不影响数据库审计。

### 运行指标

- `/admin/metrics`（D3-b）：
  - 活动告警区：展示当前仍未恢复的堆积/判题机离线/失败率告警、触发时间、上次通知时间与持续时长；采样关闭时明确提示活动状态不可用；
  - 队列与耗时卡：待判题/判题中、近 1 小时平均/最大排队等待、编译耗时、运行墙钟、后端失败与重排；
  - 5 条内联趋势（待判题、在线判题机、SE 率、平均等待、平均编译）、最近 60 个采样点；
  - 四类分布（语言、模式、结论、终止原因 Top 8 + 其他）、最近后端失败事件（含 submission_id/尝试次数/机器/错误码）；
  - 判题机在线状态、连续探活失败、磁盘空闲、temp 占用、运行/并发上限；
  - 最近 5 次告警审计记录与触发/持续/恢复阶段标记；
- `/admin/metrics.json`：同一份数据的 JSON 版本，包含 `queue`、扩展后的 `recent`（等待/编译/墙钟/重排/后端失败）、`distributions`、`failures`、`machines`（含资源字段）、`alerts.active` 与 `alerts.config`，便于接监控；
- **采样落库（M2-1/D3-b）**：服务启动 5 秒后写第一条 `metric_sample`，之后默认每 60 秒一条，写入等待/编译/墙钟均值与最大值、重排/后端失败计数、判题机资源聚合；启动时和每 6 小时按保留天数清理 `metric_sample`，并按 `OJ_JUDGE_EVENT_RETENTION_DAYS` 清理 `judge_event`（每批最多 10000 条）。采样/清理失败只记日志，不影响判题。
- **阈值告警（三态）**：待判题、判题机离线、近 1 小时 SE 率任一项越过阈值时发出 `trigger`；异常持续超过 `OJ_METRIC_ALERT_REMIND_SEC` 发出 `reminder`；恢复时发出 `recover` 并清空活动状态。所有阶段写 `metric_alert` 审计日志，配置 `OJ_METRIC_ALERT_EMAILS` 后同时同步发送告警邮件；告警记录详情/邮件主题带【触发】/【持续】/【恢复】标记。阈值设 0 关闭对应告警（活动中的告警按恢复处理），`OJ_METRIC_ALERT_REMIND_SEC=0` 只关闭持续提醒。
- **判题计时（D3-a）**：提交落库新增 `mode` 快照、排队等待（`enqueued_at`/`queue_wait_ms`）、
  `compile_time_ms`、`run_wall_ms` 与 `requeue_count`；判题返回新增 `compile_time_ms`/`wall_time_ms`，
  原 `time` 仍表示 CPU 时间。判题机请求失败尝试写入短期 `judge_event` 表（不记录成功判题）。
- `/admin/logs`：按动作、管理员、对象、日期筛选的操作审计。

`oj_server` 内置数据库连接看护：每 5s 探测各 model 的 MySQL 长连接，mysqld 重启
（例如系统自动升级）或连接超时断开后，会在数据库恢复可达时退出进程，由 systemd
自动拉起并重建连接（约 5–15s），无需人工重启。

### 备份与恢复（M1-3）

`backup.sh` 把 MySQL 逻辑导出、题库目录和判题机配置打成带 sha256 的归档，默认放在
`~/backups/my-oj/`（目录 700、文件 600），保留 7 天 + 最近 4 个周日：

```bash
# 手动备份（默认连本机 l_oj，可用 OJ_DB_* 覆盖）
deploy/backup.sh

# 只清理过期备份
deploy/backup.sh --prune-only

# 自定义保留策略/目录
OJ_BACKUP_DIR=/data/backups OJ_BACKUP_KEEP_DAYS=14 deploy/backup.sh
```

归档内容：`db/l_oj.sql`、`questions/`、`conf/service_machine.conf`、`MANIFEST`（表行数、文件哈希、
git commit，用于恢复校验）。**不包含** `mail.conf`、`jwt.conf`、两处 `judge_token` 的明文——灾备时
按 `conf/SECRETS-REDACTED.txt` 的清单单独保管或重建。

恢复演练（还原到临时库逐表核对，不影响 `l_oj`）：

```bash
sudo deploy/restore.sh ~/backups/my-oj/my-oj-*.tar.gz \
     --admin-cnf /etc/mysql/debian.cnf
```

`--admin-cnf` 需要建/删临时库的权限（本机可用仅 root 可读的 `debian.cnf`；业务账号 `oj` 只有
`l_oj.*` 权限）。`--keep-db` 保留临时库便于排查。演练通过即代表数据行数与题库文件完整。

整机灾备（服务器损坏后重建，目标 10 分钟内恢复可运行站点）：

1. 按「依赖 / 快速开始」装好 MySQL、编译工具链并拉取仓库、编译；
2. 恢复数据库：`mysql -uoj -p l_oj < db/l_oj.sql`（或 root 建 `l_oj` 后导入）；
3. 题库与判题机配置：
   `tar -xzf 备份.tar.gz questions -C apps/oj_server/`、
   `tar -xzf 备份.tar.gz conf/service_machine.conf -C apps/oj_server/conf/`；
4. 按 `conf/SECRETS-REDACTED.txt` 重建 `jwt.conf`、两处 `judge_token`、`mail.conf`；
5. 按「部署」安装 systemd、启动服务，并用管理员登录做一次提交/判题/论坛/邮件冒烟。

定时备份：仓库带 `deploy/my-oj-backup.{service,timer}`，默认每天 03:30（±15 分钟）执行，停机
错过会开机补跑：

```bash
sudo cp deploy/my-oj-backup.{service,timer} /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now my-oj-backup.timer
systemctl list-timers my-oj-backup.timer
```

排查：`systemctl status my-oj-backup` / `journalctl -u my-oj-backup`；脚本失败打印 `[backup][ERROR]`
并以非 0 退出；同一备份目录用 flock 串行化，手动备份与 timer 重叠时会提示"已有备份任务在运行"。

### 发布与回滚（M2-3）

版本号在仓库根 `VERSION`。发布脚本按固定顺序执行：**备份 → 构建 → 迁移 → 重启 → 冒烟**，任一步失败会恢复旧二进制并重启旧服务：

```bash
# 先看步骤，不产生任何修改
./deploy/release.sh --dry-run

# 正式发布；--migrate 只传本次新增迁移（备份成功后才会执行）
./deploy/release.sh --migrate db/migrations/024_repair_user_draft_language.sql

# 开发机只验证构建和冒烟，不重启 systemd
./deploy/release.sh --allow-dirty --skip-restart
```

- 默认要求 git 工作区干净；`--allow-dirty` 仅供开发机。
- 迁移文件必须显式传入，脚本不会自动跑 `db/migrations/` 全目录（`020`、`022`、`023` 等 `ALTER` 不幂等；`024` 是数据修复）。执行过的迁移写入 `schema_migration`，重复传入会跳过。
- 重启使用 `sudo -n systemctl restart oj_server`；没有无交互 sudo 会失败并回滚二进制。
- 数据库失败回滚不自动执行，脚本会打印备份路径和 `restore.sh` 命令，由人工确认后恢复。
- 发布记录追加到本地 `.release/releases.log`（不跟踪、不 push）；题库/配置密钥仍按备份章节单独保管。

**验证**：2026-12-11 在开发机执行 `--allow-dirty --skip-restart`，备份、两个服务构建、`GET /` 冒烟均通过；`--dry-run` 不落盘。无 sudo 环境尚未执行真实 `systemctl restart`，上线前需在目标机跑一次完整发布并验证回滚。

## UI/UX 改版（P0–P5）

2026-12-09 起按设计评估文档（`docs/ui-redesign-evaluation.md`，按约定**不入 Git**）实施新前端：
先做 P0 基础层，再按页面分批迁移。当前状态：

- **已迁移（P0–P4）**：首页（`/`）、题库列表（`/all_questions`）、题目页（`/question/{n}`）、提交记录列表（`/submissions`）、提交详情（`/submission/{id}`）、登录/注册/找回密码/修改密码/换绑邮箱（静态页）、用户主页（`/user/{username}`）、论坛（`/forum` 首页/版块/题目讨论/搜索/帖子详情/发帖编辑/我的主题）、题单（`/problem_sets`、`/problem_set/{id}`）、管理后台全部页面（`/admin/*`）均使用新壳 `assets/templates/partials/nav_arena.html` + `assets/static/ui/arena.css` + `assets/static/ui/nav-arena.js`。
- **管理后台样式隔离**：管理端沿用旧版语义类名，`arena.css` 末尾有 `.admin-page` 作用域兼容层，把旧组件映射到 Arena 设计令牌，不污染公开页同名组件（如 `.board`/`.entry`）；旧 `oj.css`、`partials/nav.html`、`navbar.js`、`navboot.js` 已于 2026-12-10 删除（需要回滚时从 git 历史取）。
- **公共片段**：27 个 ctemplate 页面统一写 `{{NAV}}` / `{{FOOT}}`，分别由 `partials/nav_arena.html`、`partials/footer.html` 注入；6 个静态页不经过 ctemplate，内联同构页脚，改页脚时两处都要同步。
- **前端路由约定**：公开静态页与模板页统一首屏主题恢复脚本 + `/ui/nav-arena.js` 渲染登录态与管理入口；管理端顶栏下增加 sticky 的 `.admin-tabs` 导航，当前项用 `aria-current="page"` / `.current` 标记。
- **双主题**：暗色为默认，顶栏日/月按钮切换亮色；偏好写 `localStorage["oj-theme"]`，页面 `<head>` 内联脚本在首屏前恢复，避免闪白。导航登录态由提示 Cookie（`oj_nav_user` / `oj_nav_admin`）同步渲染，不产生"先登录后用户名"的闪跳。
- **新增接口**：`GET /api/hot-tags?limit=`（题库标签聚合，首页热门标签用，见 `docs/api.md`）。
- **约定**：`docs/` 下的设计/评估文档不入 Git（本地用 `.git/info/exclude` 忽略，不写进仓库 `.gitignore`）。

页面迁移进度以 `docs/ROADMAP.md` 的 §9 进度日志为准。

## 持续集成（GitHub Actions）

仓库内置 `.github/workflows/ci.yml`，在 GitHub 上每次 push 到 `master`/`main`、PR 和手工触发时运行四个并行 job：

| job | 做什么 |
| --- | --- |
| `static` | 检查所有 shell 脚本的语法（`bash -n`）、Python 脚本语法、E2E JS 语法与关键文件是否存在 |
| `build-unit` | 在全新 MySQL 8.0 service container 中构建两个服务，执行 001–026 全量迁移、导入 140 题，并跑 `run_regression.sh --unit-only` |
| `integration-rootless` | 在另一台全新 MySQL 8.0 中执行同样的初始化，然后无 root 运行 `ci_rootless.sh`：sync judge → async/管理端/草稿/题目状态 → 故障注入（共享 CI 库模式） |
| `e2e-browser` | 在全新 MySQL 8.0 中构建服务、初始化题库，安装 Playwright Chromium，运行 `browser_e2e.sh`：登录/密码显示隐藏、多语言草稿、提交与做题状态、管理端 Python 模板编辑 |

CI 使用独立的临时 MySQL 容器、临时题库副本、随机端口和随机 token，不接触生产服务、不写仓库题库，也不会发真实邮件。集成 job 失败时会在检查注释中给出失败 suite 摘要，完整日志同时作为 artifact 上传。`.github/workflows/ci.yml` 是 GitHub Actions 的入口；Gitee 作为镜像同步提交，可在镜像侧另行接入流水线。

本地演练（普通用户 + 私有临时 MySQL）可直接复用入口：

```bash
# 1) 新库初始化（只在空库上执行；CI=true 可让脚本免除交互确认）
#    这里的 env 指向自己的临时 MySQL，不要把 OJ_DB_HOST/PORT 指到生产库
CI=true OJ_DB_ROOT_USER=root OJ_DB_ROOT_PASS=root \
  OJ_DB_HOST=127.0.0.1 OJ_DB_PORT=3306 OJ_DB_USER=oj OJ_DB_PASS=oj123456 OJ_DB_NAME=l_oj \
  ./scripts/test/ci_db_init.sh

# 2) 无 root 集成回归（--skip-fault 可跳过故障注入；日志写到指定目录）
#    请沿用上一步的 OJ_DB_* 与 OJ_DB_ROOT_*；OJ_CI_YES=1 用于免交互确认。
#    目标库必须独立、且不能有其他 oj_server 实例共用它（本机已有生产实例时可用
#    OJ_CI_ALLOW_EXISTING_OJ=1 仅在确认库隔离后绕过进程检查）。
OJ_CI_YES=1 OJ_DB_ROOT_USER=root OJ_DB_ROOT_PASS=root \
  OJ_DB_HOST=127.0.0.1 OJ_DB_PORT=3306 OJ_DB_USER=oj OJ_DB_PASS=oj123456 OJ_DB_NAME=l_oj \
  ./scripts/test/ci_rootless.sh --logdir /tmp/oj_ci_logs
```

**浏览器关键路径 E2E（D2-c）**：用 Playwright Chromium 在无头浏览器里走真实页面，默认在本机临时 `test_env`（async）运行，不修改仓库题库。先安装 Node 依赖与浏览器：

```bash
cd e2e
npm ci
npx playwright install chromium
cd ..
./scripts/test/browser_e2e.sh              # 交互确认后启动临时环境并跑 4 个关键路径
./scripts/test/browser_e2e.sh --logdir /tmp/oj_e2e_logs
```

- 脚本会启动临时 `test_env`、创建/重置 `e2euser01`（普通用户）与 `e2eadmin01`（管理员）、清理两者草稿和提交，然后运行登录/密码显示隐藏、多语言草稿隔离与刷新恢复、提交与状态流转、管理端 Python 模板编辑。
- 需要能写入目标 `OJ_DB_*` 库（不是生产库）；非交互环境需 `CI=true` 或 `OJ_E2E_YES=1`。`browser_e2e.sh` 会归档临时服务日志，失败时保留 `e2e/test-results/` 与 `e2e/playwright-report/`。CI 的 `e2e-browser` job 自动完成同样步骤并上传失败产物。
- 若启动 Chromium 时报缺少系统库，执行 `sudo npx playwright install-deps chromium`（或安装对应发行版依赖）；CI 使用 `npx playwright install --with-deps chromium`。

## 测试

服务端回归脚本都在 `scripts/test/` 下，从仓库根目录执行，无需额外框架；浏览器 E2E 使用 `e2e/` 下的 Playwright 与 Node（安装与运行见上节）。数据库连接统一由 `scripts/test/db_env.sh`
读取 `OJ_DB_*` 环境变量（默认本机开发账号）；以 root 执行时会自动加载 `/etc/my-oj/db.env`。

**验证分级（约定，2026-12-08）**：日常小改只跑针对性回归（受影响单测/脚本、接口冒烟）；
完成一个大的模块/单元修改、或改动跨服务/数据库/systemd 单元后，再跑下面的联合测试与全量回归。
全量回归是里程碑/合并前的验证，不是每次提交的必选项。

**无 root 临时环境**：不需要 systemd，在普通用户下启动一套隔离的 `compile_server` + `oj_server`
（默认 `127.0.0.1:18080/18081`，拒绝生产端口 8080/8081–8083），题库目录复制到临时目录、`conf`
在临时目录生成，数据库沿用 `db_env.sh` 解析出的本机库（启动时会打印目标库）：

```bash
cd /path/to/my-oj
./scripts/test/test_env.sh selftest
eval "$(./scripts/test/test_env.sh start --mode sync)"   # 判题回归需 sync；默认 async
./scripts/test/judge_regression.sh
./scripts/test/test_env.sh stop                          # 默认停止并清理；--keep 保留日志/题库副本
./scripts/test/test_env.sh status                        # 也可以不 source 直接查看
```

- `--workdir /tmp/...` 可指定临时目录（必须位于 `/tmp` 下）；`stop` 会核对 `/proc/<pid>/cwd`
  与命令行，不按进程名杀生产实例；`judge_regression.sh --offline` 在临时环境下会被拒绝（它会 `pkill` 全部判题机）。
- 临时环境不做迁移与数据清理；`admin_regression.sh`/`async_regression.sh` 通过 `OJ_QUESTIONS_DIR`/`OJ_MAIL_CONF` 使用临时题库与邮件配置，因此也能在 `test_env` 中跑；仍要保证目标库不被其他 OJ 实例共用队列。

**故障注入回归**（非 root，独立于 systemd）：

```bash
./scripts/test/fault_injection_regression.sh              # 结束后自动清理
./scripts/test/fault_injection_regression.sh --keep       # 保留 /tmp/oj_fault.* 现场和日志
CI=true ./scripts/test/fault_injection_regression.sh --shared-db  # CI：直接使用 OJ_DB_*（需要 OJ_DB_ROOT_*）
```

- 默认模式需要本机有 `mysqld`/`mysql`/`mysqldump`、`g++`、`curl`、`python3`；脚本会起一个私有临时 MySQL，
  从开发库只读制作快照后导入，测试只写私有库，不接触生产 8080/8081–8083，也不依赖 root。
  `--shared-db` 仅供 CI：使用现有 `OJ_DB_*` service container 库，不启动 MySQL，F4 需要 `OJ_DB_ROOT_*`。
- 覆盖真实 `kill -9`、`SIGTERM` 优雅停机、数据库连接闪断、两台判题机中途掉线与全离线、双 worker 并发认领、
  重判竞争、判题机繁忙重试上限等场景；候选端口自动分配（避开 8080–8083）。

需要全量/联合回归时（systemd 环境需要 root；脚本会自行切同步/异步、用 log 邮件后端，结束后恢复服务和 conf 原样）：

```bash
cd /path/to/my-oj
sudo ./scripts/test/run_regression.sh                 # 单测 + 同步阶段 + 异步阶段，失败不中断、最后汇总
sudo ./scripts/test/run_regression.sh --with-offline  # 额外覆盖 judge --offline（判题机真下线）
./scripts/test/run_regression.sh --unit-only          # 只跑四个单测（仍需可连接的 MySQL），不需要 root
sudo ./scripts/test/run_regression.sh --cleanup       # 跑完清理回归临时账号（默认保留测试数据）
```

日志默认写到 `/tmp/oj_regression_<时间戳>/`，每个脚本一份 `.log`；退出码 0 表示全部通过。
邮件后端由 `OJ_MAIL_BACKEND=log` 环境变量切换（优先级高于 `conf/mail.conf`），不改动生产配置。
项目未上线，runner **默认保留**它创建的 `regress01`/`admin01` 及测试提交/帖子（下次回归可直接复用账号、
少发验证码、少清理）；需要干净库时加 `--cleanup`，或手动执行 `scripts/tools/cleanup_test_data.sh`。
正式账号与其它数据始终不受影响。

| 脚本 | 项数 | 说明 |
| --- | --- | --- |
| `ci_db_init.sh` | - | CI/全新空库初始化：需要 root，建 `l_oj` 与遗留空表 `oj.user`，执行 001–026 迁移并导入 140 题；拒绝非空库与误连生产 |
| `ci_rootless.sh` | 3 阶段 | CI/无 root 集成入口：sync judge → async（async/admin/draft/problem_status）→ 故障注入共享库模式；日志可上传 |
| `browser_e2e.sh` | 4 | 浏览器关键路径 E2E（Playwright Chromium）：启动临时 `test_env`、准备 e2e 专用账号、跑页面用例并归档日志；需要 `e2e/node_modules` 与浏览器 |
| `e2e_seed.sh` | - | 浏览器 E2E 账号准备：创建/复用 `e2euser01`/`e2eadmin01`，清理两者草稿与提交；只能由 `browser_e2e.sh` 在临时环境调用 |
| `run_regression.sh` | 14 相位 | 一条命令按相位编排核心回归脚本（不含 `fault_injection_regression.sh`/`browser_e2e.sh`/CI 专用脚本；需 root 切换服务）；用法见本节开头 |
| `judge_regression.sh` | 122 | 同步判题矩阵：结论映射、落库、列表/详情、XSS、stdin、批量接口、ACM、Python 3（AC/WA/CE/TLE/MLE/RE/语言校验）、12 道函数题 Python AC 与 WA/CE/TLE/MLE/RE、题面 Markdown、耗时内存/编译与墙钟计时、`/ping` 资源字段、日志 trace/请求摘要、上限、沙箱；需以 `OJ_ASYNC_JUDGE=0` 启动 `oj_server` |
| `judge_regression.sh --offline` | + | 额外覆盖"判题机全部下线"与恢复；可用 `OJ_START_CMD` 指定重启判题机的方式 |
| `async_regression.sh` | 40 | 异步链路：入队、排队、回填、轮询、"判题中"页面、重判（幂等/审计/批量）、Python 3 异步入队/AC/语言落库、worker trace（`sid=...;attempt=...`） |
| `admin_regression.sh` | 182 | 管理端：鉴权矩阵（含重判接口）、题目 CRUD、Python 模板成对校验与兼容编辑、用例、审计、指标（D3-b 活动告警/耗时/分布/后端失败/资源与新 JSON 字段）、用户管理、强制下线、标签、题面 Markdown 预览、邮件自检；脚本自建 `admin01` |
| `offline_regression.sh` | 12 | 假判题机离线回归，不需要 g++/root/真实判题机 |
| `scale_check.sh` | 12 | 判题机扩容：conf 一致性、N×2 并发分摊、停一台探活摘除、重启自动回池；需要 root 与同步模式 |
| `email_regression.sh` | 34 | 注册验证码：发码、冷却、错码上限、注册、邮箱登录、未验证禁提交、补验证链接；需要 log 后端（`OJ_MAIL_BACKEND=log` 或 conf） |
| `account_regression.sh` | 44 | 找回密码、改密、换绑邮箱：防枚举、冷却、重置、旧会话失效、改密换发 Cookie、新邮箱登录/旧邮箱失效；需要 log 后端（`OJ_MAIL_BACKEND=log` 或 conf） |
| `profile_regression.sh` | 14 | 用户主页：统计口径（已解决/尝试/通过率）、最近提交、热力图 365 天窗口与 5 级分级、空态/404、隐私（不输出邮箱）与 XSS；脚本自造测试用户与提交并自清理 |
| `problemlist_regression.sh` | 20 | 题单 / 每日一题：公开列表与详情、匿名/登录完成度与通过标记、管理端 CRUD、条目排序、私有题单不可见、审计、每日一题确定性与取模口径、首页入口 |
| `draft_regression.sh` | 16 | 草稿接口：未登录 401、非法 JSON/题号/语言/超长正文、题目不存在 404、保存/读取/覆盖、缺省 cpp、双语言隔离、删除只清当前语言、限频按语言隔离、双账号隔离、64KB 与 128KB 边界、600 份配额、封禁 403、no-store |
| `problem_status_regression.sh` | 21 | 题目状态：匿名"—"、登录通过/尝试过、AC 优先、仅草稿不显示、保存/删除/切换语言草稿不改变状态、提交过（含在途/CE/SE/WA）即尝试过、TESTQ 排除、账号隔离、题单完成度只算 AC、已下线/已删除条目、题库分页与首页接口字段 |
| `forum_regression.sh` | 154 | 论坛：只读页面/空状态/筛选排序/分页夹取/XSS、写作门槛、发帖校验与 429、编辑/软删除、回复与计数、预览、点赞幂等、采纳权限与改选、我的主题/回复、搜索、举报校验与 409、管理端隐藏/恢复/置顶/精华/举报处理与审计 |
| `fault_injection_regression.sh` | 32 | 故障注入：默认私有 MySQL，`--shared-db` 可复用 CI MySQL；覆盖 worker 强杀、优雅停机、DB 闪断、判题机掉线/全离线恢复、SIGQUIT 强制恢复（信号安全，F10）、双 worker 并发认领、并发重判、繁忙重试上限；非 root，不碰生产端口 |
| `queue_model_test` | 14 | 提交队列数据层单测（含等待/编译/墙钟计时、模式快照、重排计数、`JudgeEventModel` 与旧 `judge_attempt` 回填拒绝），编译方式见脚本注释 |
| `seccomp_test` | 3 | 网络沙箱单测：`socket/socketpair` 返回 `EPERM`、普通文件访问不受影响；编译方式见脚本注释 |
| `markdown_test` | 54 | 题面 Markdown 渲染单测：段落/标题/列表/代码/样例块/引用/链接白名单/XSS 转义；编译方式见脚本注释 |
| `metric_alert_test` | 30 | 指标告警纯函数单测：堆积/离线/SE 率阈值、触发/持续提醒/恢复三态、持续时长、提醒间隔、now 未知、样本下限、阈值 0 关闭与活动告警转恢复 |
| `test_jwt` | 7 | JWT 单测：三段式、正确/错误密钥、payload、篡改签名、缺少 `tv`、过期；由 `run_regression.sh` 的 unit 相位编译运行 |

```bash
cd /path/to/my-oj
./scripts/test/async_regression.sh
./scripts/test/admin_regression.sh
./scripts/test/offline_regression.sh
```

扩容自检（需同步模式与 root；使用 conf 里已配置的 ≥2 台常驻实例，会停/起最后一台验证探活摘除与自动恢复）：

```bash
cd apps/oj_server && OJ_ASYNC_JUDGE=0 ./oj_server &
cd /path/to/my-oj && sudo ./scripts/test/scale_check.sh
```

题库维护工具：

```bash
python3 scripts/tools/gen_bank/check_batch.py scripts/tools/gen_bank/batch_XX.py   # 单批自检
python3 scripts/tools/gen_bank/desc_to_md.py                              # 旧题面转 Markdown（干跑，加 --write 落盘）
python3 scripts/tools/gen_bank/build_bank.py --write --sql --insert        # 生成并写入题库
python3 scripts/tools/gen_bank/bank_verify.py                              # 提交参考答案，要求全部 AC
```

## 文档

| 文档 | 内容 |
| --- | --- |
| [`docs/ROADMAP.md`](docs/ROADMAP.md) | 上线路线图：小范围真实用户目标、分阶段任务、回归矩阵、上线检查单 |
| [`docs/architecture.md`](docs/architecture.md) | 进程模型、判题状态机、存储布局、沙箱分层、一致性与故障恢复 |
| [`docs/api.md`](docs/api.md) | 页面与接口清单、请求/响应格式、业务错误码 |
| [`docs/forum-design.md`](docs/forum-design.md) | 论坛系统设计：目标与边界、数据模型、路由、权限、分阶段计划 |
| [`docs/STRUCTURE_PLAN.md`](docs/STRUCTURE_PLAN.md) | 结构重排方案（S 阶段）：目标目录、路径同步清单、分片与回归标准 |
| [`docs/frontend-style.md`](docs/frontend-style.md) | 前端设计系统：色板、组件、页面结构约定 |

## 常见问题

**页面改了但浏览器里没变化？** ctemplate 按文件名缓存已解析的模板，改完模板需要重启 `oj_server`。

**改了 `.hpp` 后行为没变？** `oj_server/Makefile` 不跟踪头文件依赖，执行 `make clean && make`。

**两个 `oj_server` 能同时监听 8080？** httplib 设置了 `SO_REUSEPORT`，同端口会被两个进程共同接连接，
表现为随机 500 或 `-2`。排查时确认只跑了一个实例。

**注册收不到验证码？** 本地把 `backend` 设为 `log` 并从 `oj_server` 日志里取 6 位码；生产确认
SMTP 地址、授权码与 `from` 一致，QQ/网易邮箱必须开启 SMTP 并使用授权码。

**判题一直"判题中"？** 检查 `compile_server` 是否在线、两侧 `judge_token` 是否一致、`service_machine.conf`
地址是否可达；`/admin/machines` 会显示每台机器的探活结果。

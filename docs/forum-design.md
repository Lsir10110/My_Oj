# 论坛系统设计（v1）

本文是论坛模块的设计文档，只描述"要做什么、为什么这样做、怎么分步做"，不含实现代码。
本轮（F0）只交付文档；F1 起按阶段落地，每个阶段单独提交、单独回归。

> 历史说明（2026-12-10）：本文件记录 F0–F4 的设计过程，不是当前实现说明。P0–P4 已把论坛页迁到
> Arena 壳；文中 `oj.css`、逐页复制导航等描述是当时状态，当前规范见 [`frontend-style.md`](frontend-style.md)。

---

## 1. 结论摘要

| 项 | 结论 |
| --- | --- |
| 形态 | 每道题一个讨论区 + 三个综合版块（站务公告 / 提问求助 / 闲聊灌水） |
| 内容 | Markdown（含代码块）、点赞、采纳最佳答案、举报；不做引用、@、图片、通知 |
| 题解 | 与讨论同表，`kind=1`；发题解必须在该题有 `AC` 提交 |
| 治理 | 管理员统管（隐藏/恢复/置顶/精华/处理举报），普通用户只能举报 |
| 存储 | MySQL 单库新增 5 张表，纯增量，不改既有表 |
| 渲染 | 服务端 ctemplate + 复用现有 `view/markdown.hpp`，不引入前端框架 |
| 导航 | 全站导航新增"论坛"，题目页新增"讨论区"入口 |
| 准入 | 写操作（发帖/回复/编辑/点赞/举报/采纳）要求至少一个已验证邮箱；浏览不受限 |
| 规模假设 | 单机、小规模；offset 分页，LIKE 搜索，不做缓存层与全文索引 |
| 交付方式 | F1 只读地基 → F2 写作 → F3 互动 → F4 治理与检索，四步独立提交 |

---

## 2. 目标与非目标

### 2.1 目标

1. 用户能在每道题下讨论思路、贴代码；通过该题的用户能单独发"题解"。
2. 有一个轻量的综合社区：公告、求助、闲聊。
3. 内容可被点赞、被楼主采纳、被举报，管理员能处理。
4. 与现有账号体系、导航、分页、Markdown 渲染、审计日志保持一致。
5. 不改变现有判题链路与页面结构；论坛故障不影响判题与提交。

### 2.2 非目标（v1 明确不做）

- 引用回复、楼层嵌套、@提醒、私信、关注。
- 图片/附件上传、富文本编辑器。
- 邮件/站内通知、订阅、未读计数。
- 版主、分区管理员、用户自治（举报只给管理员）。
- 全文检索（ngram/ES）、标签体系、热度时间衰减算法。
- 移动端 App / 前后端分离；继续服务端渲染 + 少量原生 JS。
- 帖子编辑历史、回复编辑（回复可删后重发）。

---

## 3. 现状与约束

### 3.1 已有可复用的东西

| 能力 | 位置 | 复用方式 |
| --- | --- | --- |
| 会话与用户 | `user_control.hpp` `CheckToken` / `GetUserById` | 页面与接口取当前用户 |
| 管理员判定 | `admin_control.hpp` `CheckAdmin` | 返回 0 / -1(401) / -2(403)，角色现查库 |
| 分页控件 | `view/oj_view.hpp` `View::PagerHtml(path, params, page, max_page)` | 列表统一翻页，单页自动不渲染 |
| Markdown | `view/markdown.hpp` `ns_markdown::Renderer::ToHtml` | 帖子正文渲染、编辑器预览 |
| 转义 | `view/oj_view.hpp` `HtmlEscape` | 标题、摘要、用户名、错误信息 |
| 审计 | `model/admin_log_model.hpp` + `control/admin_control.hpp` `Audit` | 管理操作写 `admin_log` |
| 样式 | `assets/static/oj.css` 的 `.board` / `.card` / `.btn` / `.field` / `.pager` | 不新增设计系统 |

### 3.2 结构性约束

- **没有模板 partial**：13 个页面各自复制了导航 HTML，新增导航项要逐页改，靠清单保证不漏。
- **模型层风格**：每个 model 持有自己的 `MYSQL*` 与 `std::mutex`，手写 SQL + `mysql_real_escape_string`，没有 ORM。
- **路由风格**：GET 渲染页面；表单 POST 成功后 302，失败原地重渲染并带错误文案；`/me`、`/admin/metrics.json` 这类返回 JSON。
- **判题链路独立**：论坛只读 `submission` 表做 AC 校验，不参与判题队列。
- **ctemplate 限制**：不支持 `{{^section}}`，模板按文件名缓存，改模板必须重启；条件块要在 C++ 里拼好 section 再传。

---

## 4. 方案选择

### 4.1 为什么不引入现成论坛

| 方案 | 结论 | 原因 |
| --- | --- | --- |
| Discourse / Flarum / NodeBB | 不采用 | 需要独立进程、独立账号体系或 SSO、独立数据库/缓存；与现有单机 ctemplate 架构、部署方式差异过大，违背"小步扩展、不改架构" |
| 嵌入第三方评论（Giscus 等） | 不采用 | 依赖外部服务与 GitHub 登录，题目讨论无法和站内 AC 状态、用户体系结合 |
| 自建轻量论坛（本方案） | 采用 | 5 张表、3 个新文件、7 个模板；复用会话/Markdown/分页/审计；故障隔离在独立路由内 |

### 4.2 设计原则

1. **纯增量**：只新增表、文件、路由，不改 `user` / `submission` / `problem` 结构。
2. **服务端渲染优先**：点赞、预览这两处需要无刷新体验的地方才用 `fetch`。
3. **先只读后写入**：F1 先把数据模型和浏览跑通，F2 才开写入口，降低一次性引入的面。
4. **软删除**：内容一律 `status` 标记，管理操作可恢复，审计可追溯。
5. **计数冗余**：`reply_count` / `like_count` / `view_count` 落在主表，列表页不聚合子查询。

---

## 5. 总体架构

```
浏览器
  │  GET 页面 / POST 表单 / fetch JSON
  ▼
oj_server (8080)
  ├── view/forum_view.hpp ctemplate 渲染、HTML 转义、分页参数
  ├── control/forum_control.hpp 权限、频率、长度、AC 校验、状态机
  ├── model/forum_model.hpp 5 张表的 SQL（独立连接 + mutex）
  └── 复用：CheckToken / CheckAdmin / PagerHtml / markdown.hpp / Audit
        │
        ▼
     MySQL l_oj
       forum_board / forum_post / forum_reply / forum_like / forum_report
       （只读 submission.verdict 做 AC 校验）
```

进程、端口、部署方式均不变；论坛挂了只影响 `/forum*` 路由，判题 worker 照常运行。

---

## 6. 信息架构

### 6.1 版块

| slug | 名称 | 发帖权限 | 说明 |
| --- | --- | --- | --- |
| `notice` | 站务公告 | 仅管理员 | 规则、维护通知 |
| `help` | 提问求助 | 登录用户 | 环境、使用、非题目问题 |
| `chat` | 闲聊灌水 | 登录用户 | 学习之外的闲聊 |

版块存表而不是写死常量，后续加版块只插一行；`min_role` 控制发帖门槛（0 所有人，1 仅管理员）。

### 6.2 题目讨论区

- 不建版块行，帖子用 `question_number` 关联题目。
- 列表页 `/forum/q/{number}`：顶部显示题号与题名、返回题目链接、"写讨论"/"写题解"按钮。
- 题解与讨论同表，用 `kind` 区分；列表提供"全部 / 只看题解"筛选。

### 6.3 页面清单

| 页面 | 路径 | 内容 |
| --- | --- | --- |
| 论坛首页 | `/forum` | 版块卡片 + 最新讨论 + 热门讨论 |
| 版块列表 | `/forum/b/{slug}` | 置顶/精华标记、标题、作者、回复/点赞、最后活跃；排序：最新/最热 |
| 题目讨论 | `/forum/q/{number}` | 同上，带题解筛选、题目信息 |
| 帖子详情 | `/forum/p/{id}` | 正文、点赞/举报/编辑/删除、采纳答案、回复列表、回复框 |
| 发帖/编辑 | `/forum/new`、`/forum/p/{id}/edit` | 标题、正文、Markdown 预览、版块或题目上下文 |
| 我的帖子 | `/forum/mine?tab=posts\|replies` | 我发的主题 / 我参与的回复 |
| 搜索结果 | `/forum/search?q=` | 标题+正文 LIKE，分页 |
| 管理后台 | `/admin/forum` | 主题列表 + 举报队列，隐藏/恢复/置顶/精华 |

### 6.4 导航

- `navbar.js` 的 `markCurrent()` 增加 `/forum` → "论坛"。
- 所有 `assets/templates/*.html` 的导航加 `<a href="/forum">论坛</a>`（逐页改，F1 用清单核对）。
- 题目页 `<div class="copy md">` 上方加"讨论区"入口，指向 `/forum/q/{number}`；不显示帖子数（避免题目页多一次查询，F3 之后再考虑）。
- 管理端二级导航加"论坛"标签（F4）。

---

## 7. 数据模型

迁移文件：`db/migrations/013_create_forum.sql`，可重复执行；同时把同样定义并入 `db/migrations/init.sql`（全新安装）。
全部 `ENGINE=InnoDB DEFAULT CHARSET=utf8mb4`，不使用外键（与现有表一致），由应用保证一致性。

### 7.1 `forum_board`

```sql
CREATE TABLE IF NOT EXISTS forum_board (
    id          BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    slug        VARCHAR(32)  NOT NULL,
    name        VARCHAR(32)  NOT NULL,
    description VARCHAR(200) NOT NULL DEFAULT '',
    min_role    TINYINT      NOT NULL DEFAULT 0,   -- 0 所有登录用户可发，1 仅管理员
    sort_order  INT          NOT NULL DEFAULT 0,
    status      TINYINT      NOT NULL DEFAULT 0,   -- 0 正常，1 停用
    create_time DATETIME     NOT NULL DEFAULT CURRENT_TIMESTAMP,
    UNIQUE KEY uk_slug (slug)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
```

初始数据（`INSERT IGNORE`）：

```sql
INSERT IGNORE INTO forum_board (slug, name, description, min_role, sort_order) VALUES
('notice', '站务公告', '站点公告、规则与维护通知', 1, 10),
('help',   '提问求助', '环境、使用与题目之外的疑问', 0, 20),
('chat',   '闲聊灌水', '学习之外的闲聊',           0, 30);
```

### 7.2 `forum_post`

```sql
CREATE TABLE IF NOT EXISTS forum_post (
    id               BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    board_id         BIGINT UNSIGNED NOT NULL DEFAULT 0,  -- 0 表示题目讨论
    question_number  VARCHAR(8)  NOT NULL DEFAULT '',     -- '' 表示综合版块
    kind             TINYINT     NOT NULL DEFAULT 0,      -- 0 讨论，1 题解
    title            VARCHAR(120) NOT NULL,
    body             MEDIUMTEXT  NOT NULL,                -- Markdown 原文
    author_id        BIGINT UNSIGNED NOT NULL,
    status           TINYINT     NOT NULL DEFAULT 0,      -- 0 正常，1 隐藏/删除
    is_pinned        TINYINT     NOT NULL DEFAULT 0,
    is_featured      TINYINT     NOT NULL DEFAULT 0,
    accepted_reply_id BIGINT UNSIGNED NOT NULL DEFAULT 0,
    reply_count      INT NOT NULL DEFAULT 0,
    like_count       INT NOT NULL DEFAULT 0,
    view_count       INT NOT NULL DEFAULT 0,
    last_active_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    create_time      DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    update_time      DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,  -- 只在编辑正文时更新
    KEY idx_board (board_id, status, is_pinned, last_active_time),
    KEY idx_question (question_number, status, kind, is_pinned, last_active_time),
    KEY idx_author (author_id, status, id),
    KEY idx_recent (status, last_active_time)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
```

约束（应用层校验，不靠数据库）：

- `board_id` 与 `question_number` 二选一，另一个必须为 0/空串。
- `kind=1` 必须 `question_number <> ''`，且发帖人已 AC。
- `accepted_reply_id` 必须属于该帖且 `status=0`；只允许讨论帖（`kind=0`）采纳。
- 标题按字符计 1–120；正文 1–20000 字节。

### 7.3 `forum_reply`

```sql
CREATE TABLE IF NOT EXISTS forum_reply (
    id          BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    post_id     BIGINT UNSIGNED NOT NULL,
    author_id   BIGINT UNSIGNED NOT NULL,
    body        TEXT NOT NULL,                 -- Markdown 原文，1–10000 字节
    status      TINYINT NOT NULL DEFAULT 0,    -- 0 正常，1 隐藏/删除
    like_count  INT NOT NULL DEFAULT 0,
    create_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    update_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    KEY idx_post (post_id, status, id),
    KEY idx_author (author_id, id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
```

### 7.4 `forum_like`

```sql
CREATE TABLE IF NOT EXISTS forum_like (
    id          BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    user_id     BIGINT UNSIGNED NOT NULL,
    target_type TINYINT NOT NULL,              -- 1 帖子，2 回复
    target_id   BIGINT UNSIGNED NOT NULL,
    create_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    UNIQUE KEY uk_user_target (user_id, target_type, target_id),
    KEY idx_target (target_type, target_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
```

### 7.5 `forum_report`

```sql
CREATE TABLE IF NOT EXISTS forum_report (
    id          BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    target_type TINYINT NOT NULL,              -- 1 帖子，2 回复
    target_id   BIGINT UNSIGNED NOT NULL,
    reporter_id BIGINT UNSIGNED NOT NULL,
    reason      VARCHAR(255) NOT NULL,
    status      TINYINT NOT NULL DEFAULT 0,    -- 0 待处理，1 已处理，2 驳回
    handler_id  BIGINT UNSIGNED NOT NULL DEFAULT 0,
    handle_note VARCHAR(255) NOT NULL DEFAULT '',
    handle_time DATETIME NULL,
    create_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
    UNIQUE KEY uk_reporter_target (reporter_id, target_type, target_id),
    KEY idx_status (status, id),
    KEY idx_target (target_type, target_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
```

### 7.6 计数一致性

- 发回复：`INSERT` + `UPDATE forum_post SET reply_count=reply_count+1, last_active_time=NOW()`，同一把模型锁内完成；失败则回滚。
- 点赞：先 `INSERT IGNORE forum_like`，受影响行数为 1 才 `like_count+1`；取消先 `DELETE`，删除成功才 `GREATEST(like_count-1,0)`。
- 隐藏/删除回复：`status=1` 且 `reply_count-1`；若该回复是被采纳答案，同时清空 `accepted_reply_id`。
- 提供手工修复 SQL（文档给出），不建自动对账任务。

---

## 8. 接口设计

### 8.1 页面与写接口

| 方法 | 路径 | 权限 | 说明 |
| --- | --- | --- | --- |
| GET | `/forum` | 公开 | 首页：版块 + 最新 10 条 + 热门 10 条 |
| GET | `/forum/b/{slug}` | 公开 | 版块列表，`p`、`sort=latest\|hot` |
| GET | `/forum/q/{number}` | 公开 | 题目讨论列表，`p`、`sort`、`kind=all\|solution` |
| GET | `/forum/p/{id}` | 公开 | 帖子详情，回复分页 `p` |
| GET | `/forum/new?board={slug}` 或 `?q={number}&kind=solution` | 登录 | 编辑页 |
| GET | `/forum/p/{id}/edit` | 作者/管理员 | 编辑页 |
| GET | `/forum/mine` | 登录 | `tab=posts\|replies` |
| GET | `/forum/search` | 公开 | `q`、`p` |
| POST | `/forum/posts` | 登录 | 发帖；成功 302 到详情 |
| POST | `/forum/p/{id}/edit` | 作者/管理员 | 保存标题/正文 |
| POST | `/forum/p/{id}/delete` | 作者/管理员 | 软删除 |
| POST | `/forum/p/{id}/replies` | 登录 | 回复 |
| POST | `/forum/r/{id}/delete` | 作者/管理员 | 软删除回复 |
| POST | `/forum/p/{id}/like` | 登录 | JSON，点赞/取消切换 |
| POST | `/forum/r/{id}/like` | 登录 | 同上 |
| POST | `/forum/p/{id}/accept` | 楼主 | 采纳 `reply_id` |
| POST | `/forum/p/{id}/report` | 登录 | 举报帖子 |
| POST | `/forum/r/{id}/report` | 登录 | 举报回复 |
| POST | `/forum/preview` | 登录 | JSON，Markdown 预览 |
| GET | `/admin/forum` | 管理员 | `tab=posts\|reports`、筛选、分页 |
| POST | `/admin/forum/p/{id}/hide\|restore\|pin\|unpin\|feature\|unfeature` | 管理员 | 管理动作 |
| POST | `/admin/forum/r/{id}/hide\|restore` | 管理员 | 回复管理 |
| POST | `/admin/forum/reports/{id}/resolve\|dismiss` | 管理员 | 举报处理 |

所有写接口（`POST /forum/*`）还要求"已验证邮箱"，见 §9；表格里的"登录"均隐含这一条。

### 8.2 返回约定

- 页面类：成功 302 → 详情；失败重新渲染表单，HTTP 400/403/404/429，页面内显示原因。
- JSON 类（点赞、预览）：
  - 成功 `{"status":0,"like_count":N,"liked":true|false}` / `{"status":0,"html":"..."}`
  - 失败 `{"status":-1,"reason":"..."}` + 对应 HTTP 状态码（401/403/404/409/429）。
- 不新增数字业务码，沿用 HTTP 语义 + 文案；与判题接口的 `status` 数字码区分开。

### 8.3 现状联动点

- `apps/oj_server/routes/forum_routes.hpp`：新增路由组；静态目录不变。
- `admin_log` 的动作枚举：`View::ActionOptions` 里补 `forum_post_hide/forum_post_restore/forum_post_pin/forum_post_unpin/forum_post_feature/forum_post_unfeature/forum_report_resolve/forum_report_dismiss`（否则日志筛选看不到新动作）。
- `navbar.js` + 13 个模板导航；`one_question.html` 加讨论区入口。
- `docs/api.md`、`docs/architecture.md`、`README.md` 在 F4 收尾更新。

---

## 9. 权限模型

| 操作 | 游客 | 登录用户 | 作者本人 | 管理员 | 被封禁用户 |
| --- | --- | --- | --- | --- | --- |
| 浏览列表/详情 | ✅ | ✅ | ✅ | ✅ | ✅ |
| 发帖/回复 | ❌ | ✅（已验证邮箱） | — | ✅（已验证邮箱） | ❌ 403 |
| 发题解 | ❌ | 仅该题 AC | — | ✅ | ❌ |
| 编辑帖子 | ❌ | ❌ | ✅ | ✅ | ❌ |
| 删除帖子/回复（软删） | ❌ | ❌ | ✅ | ✅ | ❌ |
| 点赞 | ❌ | ✅（含自己） | — | ✅ | ❌ |
| 采纳答案 | ❌ | ❌ | ✅（仅讨论帖） | ❌ | ❌ |
| 举报 | ❌ | ✅（不能举报自己） | — | ✅ | ❌ |
| 查看已隐藏内容 | ❌ | 仅自己的 | ✅ | ✅ | 仅自己的 |
| 置顶/精华/恢复 | ❌ | ❌ | ❌ | ✅ | ❌ |
| 处理举报 | ❌ | ❌ | ❌ | ✅ | ❌ |

补充规则：

- **写操作要求"登录 + `status=0` + 至少一个已验证邮箱"**：发帖、回复、编辑、点赞、举报、采纳都要过这道门槛；浏览不受影响。
- 判定方式：优先看 `User.verified`（`user_identity` 主邮箱），主邮箱未验证时再查一次"该用户是否存在任意 `verified=1` 的邮箱身份"；管理员不豁免，避免两套规则。
- 未验证邮箱的用户打开编辑页/点写操作 → 403，页面提示"请先验证邮箱"；已有未验证邮箱的账号可以走 `/resend-verify`，没有邮箱的遗留账号只能由管理员回填（见 §17）。
- 管理员发帖不做特殊标记；管理动作一律写审计。
- 作者删除后不可自行恢复；管理员可恢复并写审计。

---

## 10. 关键流程

### 10.1 发帖

```
取 Cookie → CheckToken → GetUserById
  ├─ 无用户 → 401 跳登录（带回跳地址）
  ├─ status=1 → 403
  ├─ 没有已验证邮箱 → 403「请先验证邮箱」
  ├─ 频率检查（60s 内已有主题 / 当日 ≥20 篇）→ 429
  ├─ board 或 question 二选一校验；board.min_role
  ├─ title 1..120 字符、body 1..20000 字节
  ├─ kind=1：HasAccepted(user, question) 为假 → 403「发题解需要先通过该题」
  └─ INSERT → 302 /forum/p/{id}
```

### 10.2 回复

校验登录/封禁/已验证邮箱/频率（20s 内已有回复、当日 ≥200 条）→ 帖子可见 → 长度 → 事务内插回复、`reply_count+1`、`last_active_time=NOW()` → 302 到详情末页。

### 10.3 点赞（JSON）

```
target 存在且可见；允许给自己点赞（§9）
INSERT IGNORE forum_like(user,target_type,target_id)
  affected=1 → UPDATE ... like_count+1, liked=true
  affected=0 → DELETE ...; affected=1 → like_count-1, liked=false
返回 {status:0, liked, like_count}
```

并发下同一用户只会成功一次；不同用户并发自增不会丢（`like_count = like_count + 1` 由 InnoDB 行锁保证）。

### 10.4 采纳

```
post.author_id == 当前用户；post.kind=0；reply.post_id == post.id；reply.status=0
UPDATE forum_post SET accepted_reply_id=? WHERE id=? AND author_id=?
302 回详情；重复采纳直接覆盖（可改选）
```

### 10.5 举报

登录 → 目标可见 → 不是自己的内容 → 理由 1..255 → `INSERT`；唯一键冲突返回 409「已经举报过」。
管理端按 `status=0` 倒序分页；处理后写 `handler_id/handle_time/handle_note` 与审计。

### 10.6 隐藏与恢复

- 隐藏帖子：`status=1`；列表/详情对普通用户 404（作者看到"已删除"提示，管理员看到内容 + 横幅）。
- 隐藏回复：`status=1`、`reply_count-1`、若是采纳答案则清空采纳。
- 恢复：`status=0`；回复恢复时 `reply_count+1`。
- 所有管理动作（隐藏/恢复/置顶/精华/举报处理）写 `admin_log`，`target` 形如 `post:123` / `reply:456` / `report:789`。

### 10.7 浏览量

详情页每次 GET `view_count+1`；不做去重（v1 接受虚高），不在列表页显示精确值之外的用途。

---

## 11. 安全与防滥用

| 风险 | 措施 |
| --- | --- |
| XSS | 正文经 `markdown.hpp` 先转义再渲染（原始 HTML 不生效）；标题/摘要/用户名/错误文案全部 `HtmlEscape`；链接只放行 http(s)、站内路径、`#` |
| SQL 注入 | 所有用户输入 `mysql_real_escape_string`；LIKE 查询同样转义；不拼接数字以外的未校验字段 |
| CSRF | Cookie `SameSite=Lax`（跨站 POST 不携带），所有写操作只接受 POST；v1 不引入 token，文档记录该取舍 |
| 越权 | 每次写操作在 control 层重新查库校验作者/角色，不信任表单里的 id；隐藏内容对非作者返回 404 |
| 刷屏 | 发帖 60s/篇、20 篇/日；回复 20s/条、200 条/日；举报 20 次/日；预览 120 次/时。阈值做成常量并允许 `OJ_FORUM_*` 环境变量覆盖，回归脚本用短窗口验证 429 |
| 超长内容 | 标题 120 字符、正文 20KB、回复 10KB、举报理由 255 字节；超限 400 并保留已填内容 |
| 垃圾账号 | 写操作强制"至少一个已验证邮箱"；注册流程本身已用验证码验证；频率限制对所有人生效；管理员可封禁（现有能力） |
| 举报滥用 | 同一用户对同一目标只能举报一次；举报不自动隐藏内容 |
| 枚举 | 帖子 id 连续可枚举，但只暴露公开内容；隐藏内容返回 404 |
| 资源耗尽 | 固定每页 20 条；预览输入上限 20KB；无文件上传 |

---

## 12. 边界与异常清单

页面与接口必须覆盖以下情况（测试逐条对应）：

1. 未登录访问写接口 → 401，登录页带回跳。
2. 被封禁用户发帖/回复/点赞 → 403，文案说明"账号已被封禁"。
3. 版块 slug 不存在 / `status=1` → 404。
4. 题目号不存在 → 404；题目存在但无帖子 → 空状态页 + "写第一篇讨论"。
5. 发题解但未 AC → 403，按钮在页面上提前置灰并提示。
6. 帖子 id 不存在 → 404。
7. 帖子已隐藏：游客/其他用户 404；作者看到"已删除"提示；管理员看到内容 + 管理横幅。
8. 回复已隐藏：详情页不渲染，计数一致；被采纳的回复被隐藏 → 采纳状态清空。
9. 采纳别人的回复 → 403；采纳不存在/不属于该帖的回复 → 400。
10. 给自己点赞 → 成功，计数 +1（允许自赞，接受少量虚高）。
11. 重复点赞/取消 → 幂等，计数不漂移。
12. 重复举报同一目标 → 409。
13. 举报自己被拒绝 → 400。
14. 标题只有空白 → 400；正文只有空白 → 400。
15. 超长标题/正文/回复 → 400，保留输入并提示上限。
16. 60 秒内连发两帖 → 429；20 秒内连发两条回复 → 429。
17. 分页 `p=0`、`p=-1`、`p=999`、非数字 → 夹到合法页，不报错。
18. 排序参数非法 → 回落 `latest`。
19. 搜索关键词为空 → 返回空结果页而不是全表。
20. 搜索词含 `%`/`_`/引号 → 不报错、不注入（通配符按字面处理为佳）。
21. 帖子标题含 `<script>` → 页面只显示文本。
22. 正文含 `javascript:` 链接 → 渲染为纯文本，不可点击。
23. 正文含未闭合代码围栏 → 按代码块收尾，不破坏版式。
24. 编辑时把 post id 改成别人的 → 服务端按路径 id 重新校验作者。
25. 管理员隐藏后作者刷新详情 → 看到"已删除"，不能继续回复。
26. 单页列表（0/1 页）→ 不渲染翻页控件（复用现有 PagerHtml 行为）。
27. 数据库写失败（如唯一键冲突）→ 返回可读错误，不 500 白屏。
28. 同一账号两个标签页同时点赞 → 最终状态一致，计数不为负。
29. 未验证邮箱的账号点发帖/回复/点赞/举报/采纳 → 403 并提示"请先验证邮箱"；管理员同样受限；补验证后无需重新登录即放行（每次写操作现查库）。

---

## 13. 分阶段落地计划

每个阶段：单独 commit、单独 DEVLOG 小节、跑完回归再进入下一阶段；任一阶段可独立回滚。

### F0 设计（本轮）

- 本文档；README 文档索引加一行。
- 验收：文档评审通过，口径无争议。

### F1 只读地基（数据 + 浏览）

- `db/migrations/013_create_forum.sql`、`db/migrations/init.sql` 同步；种子版块。
- `model/forum_model.hpp`：版块列表、帖子列表（版块/题目/最新/热门）、帖子详情、回复列表。
- `control/forum_control.hpp`：只读编排 + 可见性规则。
- `view/forum_view.hpp` + `forum_index.html`、`forum_board.html`、`forum_post.html`（先只读）。
- 导航：`navbar.js` + 13 个模板 + 题目页"讨论区"入口。
- 用 SQL 造 2 个测试用户、3 篇帖子、5 条回复做页面验收。
- 验收：`/forum`、`/forum/b/help`、`/forum/q/13`、`/forum/p/{id}` 均 200；空版块/空题目有空状态；分页与 404 正确；既有回归全绿。

### F2 写作

- 编辑页、发帖、回复、编辑、软删除；Markdown 渲染与 `/forum/preview`。
- 频率限制、长度校验、封禁拦截、登录回跳。
- 登录回跳：`/login.html?next=<站内路径>`，登录成功后只允许跳回站内路径（防开放重定向）。
- 邮箱门槛：写操作要求至少一个已验证邮箱；未验证时 403 并提示，验证后立即放行。
- 验收：发帖→详情→回复→编辑→删除闭环；XSS/超长/频率/回跳/邮箱门槛用例通过；新增回归 ≥20 条。

### F3 互动与题解

- 点赞（JSON）、采纳、题解 AC 门槛、最热排序、我的帖子/回复、浏览量。
- 验收：点赞幂等、采纳权限、未 AC 发题解 403；回归再 +18 条。

### F4 治理、检索与收尾

- 举报、`/admin/forum`、审计动作、搜索、导航管理标签。
- `docs/api.md`、`docs/architecture.md`、`README.md`、DEVLOG/ROADMAP 更新。
- 验收：举报→处理闭环、审计可查；`forum_regression.sh` 全绿；既有 judge/admin/async/account/email 全绿。

预计规模：模型 ~450 行、控制 ~350 行、视图 ~400 行、模板 ~700 行、回归 ~350 行；分四次提交，每次可独立评审。

---

## 14. 测试计划

新增 `scripts/test/forum_regression.sh`，约 60–70 条断言，覆盖：

1. **读写闭环**：发帖、回复、编辑、删除、采纳、点赞、举报。
2. **权限矩阵**：游客/普通用户/作者/管理员/被封禁用户逐项断言。
3. **题解门槛**：未 AC 403；提交 AC 后成功；他人题解互不影响。
4. **内容安全**：`<script>`、`javascript:`、`%`/`_` 搜索、超长、空白。
5. **频率限制**：连发触发 429（测试里用可配置的短窗口或直接断言第二次 429）。
6. **可见性**：隐藏后游客 404、作者提示、管理员可见；恢复后回来。
7. **分页/排序**：非法页码夹取、hot/latest 顺序。
8. **审计**：隐藏/恢复/置顶/举报处理各产生一条 `admin_log`。
9. **邮箱门槛**：未验证邮箱发帖/回复/点赞/举报/采纳均 403；补验证后放行；管理员同样受限。
10. **自赞**：作者给自己帖子/回复点赞成功，`liked=true`、计数 +1。

测试数据策略：为避免依赖发信后端，脚本用 SQL 建用户（`INSERT ... SELECT password_hash FROM user WHERE username='regress01'`），用户名统一 `forum_` 前缀，`trap` 清理帖子/回复/点赞/举报/用户；板子用种子数据。跑之前要求 `oj_server` 已重启加载新模板。

既有回归保持：judge 80、admin 151、async 22、account 32、email 34、markdown 54；论坛改动不应影响判题链路。

---

## 15. 已定取舍（可调整）

| 议题 | 选择 | 理由 | 若调整 |
| --- | --- | --- | --- |
| 发帖是否要求邮箱验证 | **强制** | 可一次性回填遗留账号的 `user_identity`；写入门槛统一，减少垃圾账号 | 改回只判登录即可 |
| 公告版块 | 仅管理员发帖 | 避免公告区被普通帖淹没 | 改 `min_role=0` |
| 回复编辑 | 不支持 | 减少一层编辑态与审计；可删后重发 | F3 之后加 `POST /forum/r/{id}/edit` |
| 给自己点赞 | 允许 | 自赞也是表达；接受计数虚高 | 加作者判断即可 |
| 题解采纳 | 不允许（只点赞） | 题解本身是完整答案，采纳语义不清；v1 只对讨论帖开放采纳 | 放开 `kind` 判断 |
| 图片 | 不做 | 需要存储、压缩、防盗链与审核 | 后续接对象存储或本地目录 |
| 通知 | 不做 | 需要站内信/邮件模板与未读模型 | 后续做 `forum_notify` 表 |
| 搜索 | LIKE | 数据量小；避免引入 ngram/ES | 数据上万后再评估 |

---

## 16. 风险与后续

| 风险 | 影响 | 缓解 |
| --- | --- | --- |
| 导航在 13 个模板里重复，漏改一页 | 某页没有论坛入口 | F1 用模板清单逐页核对，回归里加"每页都含 /forum 链接"断言 |
| 计数冗余与真实子表不一致 | 列表数字偏差 | 管理端提供/文档记录修复 SQL；写入放同一把锁 |
| 举报/管理操作工作量大 | 内容治理滞后 | 先只做管理员队列，按待处理数排序；后续可加批量操作 |
| 无 CSRF token | 极端场景跨站写 | SameSite=Lax + 仅 POST；后续如需再加 token |
| 浏览量虚高 | 数字失真 | v1 接受；后续按 session/日去重 |
| 论坛表增长 | 备份变慢 | 与主库同备份策略；后续按年归档 |

后续可做（不在 v1）：通知与订阅、引用回复、图片、标签、精华聚合页、用户主页、RSS。

---

## 17. 部署与遗留账号回填

强制邮箱验证上线前，必须给"没有邮箱身份"的账号补 `user_identity`，否则这些账号只能浏览、不能发帖/回复/点赞/举报。

> **2026-12-07 复核（M1-4）**：当前库是重建后的干净库（清理前仅有 `verify01/regress01/admin01` 三个测试账号，
> 已全部清理），不存在上表所列的遗留账号；正式管理员通过正常注册 + 邮箱验证创建，无需回填。本节保留历史参考。

本机当前情况（2026-11 核查）：

| 情况 | 账号 |
| --- | --- |
| 无邮箱身份（5） | `lsir`、`regress01`、`libcheck01`、`testdev`、`admin01` |
| 有邮箱未验证（2） | `emailuser1`、`testdev2` |
| 已验证（2） | `otp004858`、`baby` |

回填示例（值按实际替换；测试/运维账号用 `@oj.invalid` 保留域名，避免占用真实邮箱）：

```sql
-- 补一条已验证的主邮箱身份
INSERT INTO user_identity(user_id, type, value, verified, is_primary)
VALUES (4, 'email', 'regress01@oj.invalid', 1, 1);

-- 已有邮箱但未验证的，直接标记（仅限测试残留账号）
UPDATE user_identity SET verified=1 WHERE user_id IN (256, 275);
```

注意：

- `is_primary=1` 必须带上：`SelectById` 和用户列表都按 `type='email' AND is_primary=1` 左连接；
- 插入后该地址同时成为登录别名（含 `@` 的账号走邮箱登录），`value` 必须全局唯一；
- 这是**一次性运维动作**，不写进代码或迁移脚本，避免把真实邮箱带进仓库；
- `lsir` 建议用本人真实邮箱，`admin01` 等测试账号用 `.invalid`；
- 目前没有"老账号绑定新邮箱"的页面（只有换绑 backlog），漏回填只能管理员补 SQL；后续做绑定/改绑页时再开放给用户。

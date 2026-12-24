# 前端风格指南（Arena）

> 适用：`apps/oj_server` 的全部服务端渲染页面与静态认证页。更新：2026-12-10（P0–P4 收口后重写）。
> 样式唯一源：[`../apps/oj_server/assets/static/ui/arena.css`](../apps/oj_server/assets/static/ui/arena.css)；
> 顶栏/页脚唯一源：[`nav_arena.html`](../apps/oj_server/assets/templates/partials/nav_arena.html)、
> [`footer.html`](../apps/oj_server/assets/templates/partials/footer.html)。
> 本文替代旧 `oj.css` 时代的规则；旧文件已删除，不要从历史里恢复。

---

## 0. 不变量

1. **无构建工具**：不引入 npm、CSS 预处理器、Tailwind、React/Vue；浏览器直接加载 `arena.css` 与普通 JS。
2. **双主题**：暗色默认，亮色通过 `html[data-theme="light"]` 覆盖同一组 CSS 变量；页面不写死颜色。
3. **一套壳**：27 个 ctemplate 页面统一 `{{NAV}}` + `{{FOOT}}`；6 个静态页内联同构顶栏/页脚，不另做设计。
4. **管理端不另起炉灶**：管理页复用 `.admin-page` 作用域兼容层；公开页不得使用 `wrap/board/entry/table-wrap/field-row` 等旧管理类名。
5. **服务端优先**：列表筛选、分页、权限与状态判定都在服务端；JS 只做渐进增强（主题、下拉、分页输入夹取、编辑器、轮询）。
6. **可访问性**：每页有 skip link、单一 `main#main`、可见焦点、表单 label；颜色不是唯一信息载体。

## 1. 设计令牌

所有颜色/圆角/字体都取自 `arena.css` 的 `:root` 与 `html[data-theme="light"]`。**页面内联样式只允许版式尺寸，不写颜色。**

### 1.1 暗色（默认）

| 令牌 | 值 | 用途 |
| --- | --- | --- |
| `--bg` | `#0f1420` | 页面底色 |
| `--panel` | `#18212f` | 面板/卡片 |
| `--raised` | `#1f2a3b` | 抬升块、输入框底 |
| `--sunk` | `#0b1019` | 凹陷/代码底 |
| `--line` / `--line-soft` | `#2a3649` / `rgba(42,54,73,.6)` | 描边 |
| `--text` / `--muted` / `--muted-hi` | `#e6edf7` / `#94a3b8` / `#64748b` | 正文/次要/弱化 |
| `--accent` / `--accent-hi` / `--accent-ink` | `#f79009` / `#ff9d1f` / `#0f1420` | 强调/悬停/强调底上的文字 |
| `--topbar-bg` | `rgba(15,20,32,.94)` | sticky 顶栏 |
| `--hover` / `--hover-line` / `--hover-soft` / `--hover-row` | `#263347` / `#3d4d68` / `rgba(31,42,59,.6)` / `rgba(31,42,59,.62)` | 悬停 |
| `--v-ac` / `--v-wa` / `--v-warn` / `--v-pend` | `#12b76a` / `#f04438` / `#fec84b` / `#53b1fd` | 结论色 |

### 1.2 亮色

| 令牌 | 值 |
| --- | --- |
| `--bg` / `--panel` / `--raised` / `--sunk` | `#f7f8fc` / `#ffffff` / `#f7f8fc` / `#f0f2f8` |
| `--line` / `--line-soft` | `#e5e7f0` / `rgba(229,231,240,.75)` |
| `--text` / `--muted` / `--muted-hi` | `#171a31` / `#62667b` / `#8b90a3` |
| `--accent` / `--accent-hi` / `--accent-ink` | `#5741bd` / `#4a36a6` / `#ffffff` |
| `--v-ac` / `--v-wa` / `--v-warn` / `--v-pend` | `#0f9d58` / `#c0392b` / `#b8860b` / `#2f7fd1` |

### 1.3 固定参数

- 圆角：`--radius: 5px`（按钮/输入/面板统一；胶囊用 `999px` 时只用于状态/标签）。
- 正文字体：`--sans`（Segoe UI / PingFang SC / Microsoft YaHei）；代码：`--mono`。
- 版心：`.shell` 最大 `1320px`，左右 `20px`；页面纵向 `.page { padding-block: 20px 64px; }`。
- 断点：`1180 / 1080 / 900 / 760 / 520px`；窄屏顶栏、表格、双栏、管理导航分别降级。
- 语义色只用于结论/状态；不要拿 `--v-wa` 当品牌色做大面积背景。

## 2. 页面骨架

### 2.1 模板页（27 个）

顺序固定，除 `<title>`、页面自有 `<style>` 与末尾脚本外不要增删结构：

```html
<!DOCTYPE html>
<html lang="zh-CN" data-theme="dark">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>题库 · OnlineJudge</title>
    <!-- 必须早于样式表：首屏前恢复主题，避免闪白 -->
    <script>try{var t=localStorage.getItem('oj-theme');if(t==='light'||t==='dark')document.documentElement.dataset.theme=t;}catch(e){}</script>
    <link rel="stylesheet" href="/ui/arena.css">
    <style>/* 只写这一页独有的版式；不要覆盖全局组件颜色 */</style>
</head>
<body>
<a class="skip" href="#main">跳到主要内容</a>
{{NAV}}                 <!-- 含顶栏 + /ui/nav-arena.js -->
<main id="main" class="shell page">
    <div class="page-head">
        <div><h1 class="page-title">题库</h1><p class="page-sub">一句话说明。</p></div>
        <span class="spacer"></span>
    </div>
    <section class="panel">…</section>
</main>
{{FOOT}}
<script>/* 页面脚本；需要分页输入夹取时先引 /pager.js */</script>
</body>
</html>
```

- `{{NAV}}` 由 `view/common_view.hpp::ArenaNavHtml()` 在进程启动时读 `partials/nav_arena.html`；
  `{{FOOT}}` 由 `ArenaFootHtml()` 读 `partials/footer.html`。两者都在 27 个渲染函数的 `root` 字典里 `SetValue`。
- 模板按文件名缓存：**改模板或 partial 后必须重启 `oj_server`**，否则仍是旧页面。
- `pager_html` 由 C++ `View::PagerHtml()` 产出；需要页码输入夹取的页面（11 个）在末尾引 `/pager.js`。

### 2.2 静态页（6 个）

`index.html`、`login.html`、`register.html`、`reset.html`、`account_password.html`、`account_email.html`
不经 ctemplate，直接由 `main.cc` 静态服务。它们必须手工内联与 `nav_arena.html` / `footer.html` **同构**的
顶栏、页脚和 `<script src="/ui/nav-arena.js"></script>`，并保留 `<head>` 内联主题脚本。改公共顶栏/页脚时
两处一起改，验收时用 diff/curl 检查。

### 2.3 硬规则

- 每页只有一个 `<main id="main">`；顶栏是 `<header class="topbar">`；页脚是 `<footer class="foot">`。
- 顶栏/页脚不写页面级文案（旧版“题库/论坛/管理后台”分区标签已统一为站点页脚）。
- 不引用 `/oj.css`、`/navbar.js`、`/navboot.js`、`partials/nav.html`（均已删除）。
- 新页面不引 jQuery/CDN；唯一例外是既有作答页 `one_question.html` 的 ACE 编辑器链。
- 页面自有 CSS 建议 ≤60 行；重复出现的样式先加到 `arena.css` 的对应分区。

## 3. 顶栏、登录态与主题

### 3.1 结构

`nav_arena.html` 固定为：`.topbar > .shell.topbar-inner`，内含 `.brand`、`.mainnav#mainnav`
（首页/题库/论坛/提交记录，带 `data-nav`）、`.topbar-right`（`.theme-toggle` + `.nav-auth#nav-auth`）。
`.mainnav` 的管理入口由 JS 动态插入；`.nav-auth` 的登录/注册或头像菜单也由 `nav-arena.js` 渲染。

### 3.2 登录态

- 登录成功时服务端下发提示 Cookie：`oj_nav_user`（URL 编码的用户名）与 `oj_nav_admin`（`1`/空），
  `Path=/; SameSite=Lax; Max-Age=7200`；退出时清空。
- 这两个 Cookie **不是凭据**，只用于首屏渲染；`/admin/*` 仍每次现查库鉴权。手改最多多看到一个入口。
- `nav-arena.js` 读取 Cookie，直接生成用户名/管理入口/下拉菜单，避免“先登录后用户名”的闪跳；
  不要再用 `/me` 异步补入口，也不要写 `window.NAVBAR_QUIET`。
- `aria-current="page"` 由 `nav-arena.js` 按 `location.pathname` 设置；模板不手写当前项
  （管理端 `.admin-tabs` 例外：服务端渲染 `.current`）。

### 3.3 主题

- `<head>` 内联脚本读 `localStorage["oj-theme"]`，合法值 `light`/`dark`；缺省按暗色。
- `#theme-toggle` 切换 `html[data-theme]` 并回写 localStorage；按钮同步 `aria-label/title/aria-pressed`。
- 新增颜色一律走变量；需要 JS 读取颜色时用 `getComputedStyle(document.documentElement).getPropertyValue('--…')`，
  不要复制十六进制值。
- ACE 编辑器主题跟随页面：暗色 `tomorrow_night`，亮色 `tomorrow`；其他页面不因主题切换重建 DOM。

### 3.4 管理导航

管理页在 `{{NAV}}` 之后、`<main>` 之前放 `.admin-tabs > .admin-tabs-inner`，8 个入口固定顺序：
管理后台 / 题目管理 / 题单管理 / 用户管理 / 论坛管理 / 操作日志 / 运行指标 / 邮件自检。
当前项只加一个 `.current`（或 `aria-current="page"`），不要重复标记；管理页 `<main>` 必须带 `admin-page`。

## 4. 组件清单

只使用 `arena.css` 已定义的类；下表是常用面，不是全部。新增组件先加 CSS 分区，再写模板。

| 场景 | 类名 | 要点 |
| --- | --- | --- |
| 版心/页 | `.shell` `.page` `.page-head` `.page-title` `.page-sub` `.spacer` | 标题左、操作右 |
| 面板 | `.panel` `.panel-hd` `.panel-title` `.panel-body` `.panel-ft` `.panel--flat` `.panel--sunk` | 公开页主容器；不要用 `.card` |
| 栅格 | `.grid` `.grid-2/3/4` `.grid-split` `.grid-auto` `.stack` `.stack-sm` `.sec` `.sec-hd` | 窄屏自动降级 |
| 统计 | `.stat` `.stat-num` `.stat-label` `.stat-foot` `.stat--accent/ok/warn/info` `.meter` `.legend` | 只用于真实统计 |
| 按钮 | `.btn` `.btn-primary` `.btn-ghost` `.btn-sm` `.btn-lg` `.btn-block` `.btn-danger` | 危险动作加 `confirm()` |
| 表单 | `.field` `.label` `.input` `.select` `.textarea` `.hint` `.err` `.check` `.form-row` `.filterbar` | 错误放 `.err`，不弹 `alert()` |
| 表格 | `.tbl` `.table-wrap`（仅管理兼容） `.mono` `.num` | 公开页用 `.tbl`；数字右对齐/等宽 |
| 状态 | `.pill` + `.v-AC/.v-WA/...`；`.st-pass/.st-attempted`；`.badge` `.badge--accent/info/ok/mode` | 结论色 + 文字双编码 |
| 提示 | `.alert` `.alert--wa/ac/warn/info` `.notice` `.empty` | 空态：结论 + 下一步 |
| 分页 | `.pager` `.pg-*` `.pg-jump` `.pg-input` `.resultbar` | 后端 `PagerHtml` 产出；不要手写页码逻辑 |
| 题面 | `.md` `.md-code` `.md-sample` | 只由 `markdown.hpp` 产出 |
| 代码/输出 | `.codeblock` `pre.code` `pre.stdout` `pre.stderr` `.kv` | 长内容限高滚动 |
| 热力图 | `.heatmap-svg` `.hm-label` `.h-pad` `.h-l0..h-l4` | 后端 SVG；颜色用 `--v-ac` 梯度 |
| 论坛 | `.post-row` `.post-title` `.post-meta` `.post-sub` `.reply` `.reply-hd` `.author` `.likebtn` | 作者名统一链 `/user/{name}` |
| 个人主页 | `.profile-head` `.profile-avatar` `.profile-name` `.role-badge` `.profile-stats`（页面局部） | 统计卡 + 热力图 |
| 管理兼容 | `.admin-page` 作用域内的 `.wrap` `.hero` `.board` `.entry` `.table-wrap` `.field-row` 等 | 只在管理页用；公开页禁止 |
| 页脚 | `.foot` `.foot-inner` | 由 `{{FOOT}}` 注入 |

补充：

- `.author` 在论坛列表/详情中已统一为 `<a class="author" href="{{author_url}}">`；`author_url` 由
  `forum_view.hpp` 生成（用户名为 `[A-Za-z0-9_]{1,32}`，可直接拼路径）。
- `.admin-page` 兼容层是 P4 的过渡层，不是新公开 API；新管理页优先用 Arena 类，旧类只做映射。
- 分页、状态、热力图、Markdown 的类名是后端契约，改名会破坏回归脚本，先改测试再改样式。

## 5. ctemplate 约定

- 模板目录 `apps/oj_server/assets/templates/`，静态根 `apps/oj_server/assets/static/`；
  `view/common_view.hpp` 以相对路径 `./assets/templates/partials/...` 读取（工作目录必须是 `apps/oj_server`）。
- 所有页面字典都要设置 `NAV` 与 `FOOT`；新增渲染函数照抄现有 `root.SetValue(...)` 两行。
- **不支持 `{{^section}}`**：反向 section 会让 `GetTemplate` 返回 `nullptr`，直接 `Expand` 会段错误。
  空态用正向 section（C++ 里 `AddSectionDictionary("no_rows")`）。
- `{{VAR}}` 默认不转义：用户可控内容（用户名、标题、正文、代码、输出、URL 参数）必须在 C++ 侧
  `HtmlEscape()`；只有 `body_html` 这类已由 Markdown 渲染器产出并清洗的字段可用 `{{{body_html}}}`。
- 子字典用 `AddSectionDictionary`；循环内变量只在该子字典有效。
- 模板缓存：改模板/partial 后重启 `oj_server`；回归脚本会检查未解析的 `{{...}}`。

## 6. JavaScript 约定

- 新代码用原生 DOM；不要新增 jQuery 依赖。`one_question.html` 的 jQuery + ACE 是历史例外，改动时保持
  本地 vendor 路径、纯文本兜底与 `try/catch`。
- 渐进增强：无 JS 时表单仍可提交、分页链接仍可点、代码仍可读；JS 只做增强。
- `nav-arena.js`：全站唯一导航脚本，负责登录态、管理入口、当前项、主题切换；不要再写第二份。
- `pager.js`：只处理 `form.pg-jump` 的输入夹取与跳转；页面必须提供 `data-base` / `data-max`。
- 页面脚本放 `</body>` 前，IIFE + `'use strict'`；不要全局变量；事件用 `addEventListener`。
- 轮询（判题中）用 `setTimeout` 递归而非 `setInterval`，页面隐藏时暂停；错误要可见但不阻塞操作。
- 主题/登录态只读 Cookie 与 localStorage，不把 token 写进 JS 可读位置。

## 7. 页面版式

### 列表页

`page-head` → `panel`（`filterbar` + `.tbl` + 空态 + `.panel-ft` 分页）。筛选必须是 `<form method="GET">`，
翻页链接带全部筛选参数；服务端分页，不允许前端全量过滤会增长的列表。

### 详情页

`crumbs` → `page-head`（标题 + 状态/操作）→ 摘要 `.kv` 或 `.grid` → 正文 `.md` / `.codeblock`。
提交详情保留 `data-judge-state`、`judging-banner`、`#rejudge-one` 等契约。

### 作答页

`.split` 双栏：左题面 `.md`，右编辑器 + 结果；窄屏单列。ACE 容器固定高度，提供 `<textarea>` 兜底；
草稿状态用 `.draft-state`，冲突用 `.draft-choice`，不弹窗阻塞。

### 认证页

静态页居中 `.auth` 卡片；表单 id、接口、错误文案、验证码冷却、`next` 站内跳转校验保持不变。
页面脚本只做提交与 toast，不引入框架。

### 管理页

`.admin-tabs` → `.admin-page` 内 `hero/page-head` → `.board`/`.table-wrap` 列表 → 危险操作 `.danger-zone`。
写操作成功 302 回列表，失败 400 原地渲染错误；审计由后端写，不在前端伪造。

## 8. 图标与图片

- 图标库在 `apps/oj_server/assets/static/icons/`：90 个独立 SVG + `sprite.svg` + `icons.css` +
  `preview.html`；预览 `/icons/preview.html`。旧 `/icons/index.html` 已移除。
- 图标统一用 sprite 引用：`<svg class="ico ico--16" aria-hidden="true"><use href="#i-search"/></svg>`，
  symbol id 为 `i-<文件名>`。显示尺寸用 `ico--12/14/16/20/24`，按容器需要可加 `ico--gap`。
- 主题日/月、密码眼睛、用户菜单、点赞等需要随状态切换的图标也走同一套 sprite（`nav_arena.html` /
   `nav-arena.js` / `icons.css`），不要再用字符、emoji 或手写多份内联 path。
- 每个页面只内联一份 sprite：动态页由 `{{NAV}}`（`partials/nav_arena.html`）提供，6 个静态页在
  `<body>` 开头各自内联。新增静态页必须复制同一段 sprite，并确认页面中只出现一次。
- `icons.css` 必须在 `arena.css` 之后加载。结果/状态胶囊、徽章、导航、按钮等按类名挂图标的规则集中在
  `icons.css`，用 CSS mask + `currentColor`，不写死颜色；不覆盖现有 `.btn` / `.avatar` 的图标填充规则。
- 图标参数沿用 `24×24 viewBox`、`stroke="currentColor"`、`stroke-width="1.5"`、圆角端点；新增图标需
  同时提供独立 SVG、加入 `sprite.svg`（id `i-<name>`）、补 `preview.html` 卡片，并在本文登记。
- 生产环境不开放图标预览：`/icons/preview.html` 与 `/icons/index.html` 仅当 `OJ_ENABLE_ICON_PREVIEW=1`
  时可访问；不要把这些路径当作正式页面链接。
- 禁止用 emoji、全角符号（`＋`、`→`、`✓`）或纯字符充当功能图标；纯文案箭头（如步骤说明中的 `→`）
  可以保留，但按钮、导航、状态、提示一律使用图标库。

## 9. 文案与可访问性

- 标题用名词短语；说明一句话；不写阶段编号、开发进度、“模拟数据”。
- 空态：结论 + 建议（“没有找到匹配的题目” / “换个关键词，或清除筛选条件。”）。
- 管理欢迎语固定 `欢迎，<用户名>。`；危险操作写清对象与后果。
- 每页：skip link、`lang="zh-CN"`、唯一 `h1`、表单 label、按钮 `type`、图片 `alt`（装饰图标 `aria-hidden`）。
- 状态不只靠颜色：胶囊带文字；热力图有 `aria-label`/图例；焦点样式用 `:focus-visible` 的全局规则。
- 尊重 `prefers-reduced-motion`；不要新增无限循环动画。

## 10. 新增/修改页面检查清单

1. 骨架：`data-theme` + 首屏主题脚本 + `/ui/arena.css` + `{{NAV}}` + `main#main.shell.page` + `{{FOOT}}`；
2. 只使用本文/`arena.css` 已有类；页面自有 CSS ≤60 行；公开页没有 `.wrap/.board/.entry` 等管理类；
3. 空态/错误态/加载态齐全；列表服务端分页，翻页带筛选参数；
4. 用户可控内容在 C++ 侧转义；URL 参数用 `UrlEncode`/白名单；
5. 暗/亮两主题、760px 窄屏、键盘 Tab/焦点都过一遍；
6. 管理页有 `admin-page` + `.admin-tabs`，当前项唯一；
7. 改顶栏/页脚：同时改 27 个模板的注入与 6 个静态页，并 grep 确认无旧 `/oj.css`、`/navbar.js`、`/navboot.js`；
8. 改模板/partial 后重启服务；跑针对性回归（论坛/管理/题库/用户主页按影响面）与必要的全量回归；
9. 同步 README、`docs/ROADMAP.md`；接口/架构变化同步 `docs/api.md`、`docs/architecture.md`。

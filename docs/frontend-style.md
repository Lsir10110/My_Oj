# 前端风格指南（OnlineJudge）

> 本文件是**后续所有前端开发的统一约定**。新页面、新组件先对照这里，再动手写代码。
> 样式实现集中在一个文件：[`../apps/oj_server/assets/static/oj.css`](../apps/oj_server/assets/static/oj.css)；
> 页面模板里只保留"这一页独有的版式"，不重复定义公共组件。

---

## 1. 设计语言

| 项目 | 值 |
| --- | --- |
| 底色 | `--oj-paper: #f7f8fc` |
| 卡片/导航底色 | `--oj-surface: #fff` |
| 正文色 | `--oj-ink: #171a31` |
| 次要文字 | `--oj-muted: #62667b` |
| 描边 | `--oj-line: #e5e7f0` |
| 主色（强调/主按钮/当前页） | `--oj-accent: #5741bd` |
| 主色浅底 | `--oj-soft: #f0ecff` |
| 等宽字体 | `--oj-mono`（`ui-monospace, "Cascadia Code", Consolas`） |
| 正文字体 | `Inter, "Segoe UI", "PingFang SC", "Microsoft YaHei"` |
| 圆角 | 卡片 13–16px，按钮/输入框 8px，胶囊 6px |
| 页面宽度 | `min(1120px, 100% - 64px)`（见 `.wrap`） |

语义色：成功/通过 `#e8f7ee` + `#226442`；警告/中等 `#fff4db` + `#785013`；
错误/困难 `#fdecef` + `#9e324a`。**不要再引入新的品牌色**。

视觉基调：浅色、低饱和、留白充足；紫色只用于强调（主按钮、当前页、链接、徽标），
大面积色块只出现在 hero 渐变（`#faf8ff → #eee8ff`）和代码块（深色 `#0f172a`）。

### 图标规范（2026-12-09 起）

操作类图标统一放在 `apps/oj_server/assets/static/icons/`，预览页 `/icons/index.html`。
新图标必须沿用同一套参数，不再使用 emoji 或文字符号充当操作图标：

- 画布：`width="24" height="24" viewBox="0 0 24 24"`，显示尺寸 16px（菜单/按钮）/ 24px（页面大图标）；
- 线条：`fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"`；
- 颜色不写死，靠 `currentColor` 继承；前端用 CSS `mask`（见 `navbar.js` 的 `.user-menu a::before`）
  把 SVG 当形状、用 `background-color: currentColor` 填色，这样 hover/当前项变色时图标自动跟随；
- 新增图标直接加文件到 `icons/` 并补进预览页，不需要改构建脚本。

---

## 2. 页面骨架

每个页面都遵循同一套骨架，顺序不可颠倒：

```html
<head>
    <style>/* 只写本页独有版式 */</style>
    <!-- 必须是最后一个样式表，用来覆盖各页旧样式 -->
    <link rel="stylesheet" href="/oj.css">
</head>
<body>
    <header class="top">
        <div class="wrap topbar">
            <a class="brand" href="/"><span class="brand-mark" aria-hidden="true">&lt;/&gt;</span>OnlineJudge</a>
            <nav class="nav" aria-label="主导航">
                <a class="nav-btn" href="/">首页</a>
                <a class="nav-btn" href="/all_questions">题库</a>
                <a class="nav-btn" href="/submissions">提交记录</a>
            </nav>
            <!-- 登录态区由首屏脚本同步渲染，放在登录入口原位置；不要改成静态链接 -->
            <script src="/navboot.js"></script>
        </div>
    </header>

    <main class="wrap">…</main>

    <footer class="wrap foot">
        <span>OnlineJudge · …</span>
        <span>…</span>
    </footer>

    <script src="http://code.jquery.com/jquery-2.1.1.min.js"></script>
    <script src="/navbar.js"></script>
</body>
```

### 硬规则

1. **全站只有一条导航栏**。管理端不另做导航样式，也不在导航项里塞管理子菜单：
   管理分区用导航栏下方的一条 `.admin-tabs` 细栏（管理后台｜题目管理｜用户管理｜操作日志）。
   用户名/「管理」入口在各页面行为一致（都可点开下拉菜单），不再有“安静模式”，也不允许换一套导航样式。
2. 导航栏登录态区（`#login_entry` / `#admin_entry`）由**首屏脚本** `/navboot.js` 负责：
   登录成功时服务端下发 `oj_nav_user` / `oj_nav_admin` 两个提示 Cookie（非 HttpOnly，只用于渲染，
   不承载权限——`/admin/*` 仍每次现查库），`navboot.js` 在 HTML 解析阶段同步 `document.write` 出用户名和
   「管理」入口，浏览器首帧即最终态，切换页面/刷新时不会闪跳。`navbar.js` 只负责用户名下拉菜单、
   `/me` 兜底（老会话没有提示 Cookie 时才异步补入口），页面自己的脚本**不要**再改这两处。
3. `.current`：普通导航项由 `navbar.js` 按路径加；「管理」入口由 `navboot.js` 在渲染时带 `current`
   （路径以 `/admin` 开头），模板里不要手写。
4. 所有页面在 `</style>` 之后引入 `/oj.css`；需要覆盖旧样式时靠**后者优先**，不要用 `!important` 堆特异度。
5. 不引入构建工具、CSS 预处理器和前端框架；jQuery 只用于既有页面的 AJAX（新页面优先用原生 DOM）。

---

## 3. 组件清单（只用这些类）

| 组件 | 类名 | 说明 |
| --- | --- | --- |
| 页面容器 | `.wrap` | 统一宽度和左右留白 |
| 主视觉 | `.hero` `.eyebrow` `.kicker` `.actions` `.desc` `.intro` | 渐变底 + 右侧网格纹理由 `.hero::before` 提供 |
| 按钮 | `.btn` `.btn.primary` `.btn.danger` | 高度 38px，图标与文字间距 6px |
| 文本链接 | `.text-link` `.link` `.link.danger` | 链接用主色，不加下划线，hover 才加 |
| 卡片 | `.card` `.card-head` `.card-top` `.card-body` | 表格型页面用 `.board` |
| 区块标题 | `.section-head` / `.sectionhead` + `.count` | 标题在左，计数胶囊在右 |
| 工具条 | `.toolbar` `.search` `.filters` `.filter` `.shortcut` `.toolbar-actions` | 搜索框 + 分段筛选 + 排序；表单里"筛选/重置"用 `.toolbar-actions` 包一组 `.btn`，不要用 `.filter` |
| 标签 | `.tag` `.tags` | 椭圆标签，`inline-flex` + 固定高度 + `line-height:1`，保证文字落在几何中心 |
| 表格 | `.table-wrap table` `.mono` | 行高 49px，hover 变 `#faf9ff` |
| 空状态 | `.empty` | `<strong>` 一句结论 + `<p>` 一句建议 + 可选清除按钮 |
| 底栏 | `.board-foot` `.pager` `.reset` | 左侧统计，右侧翻页/重置 |
| 状态胶囊 | `.pill` + `.easy/.medium/.hard/.good/.warn/.bad/.soft/.plain` + `.v-AC/.v-WA/...` | 结论色沿用判题枚举 |
| 题目三态 | `.pill.st-pass` / `.st-trying` / `.st-failed` | 通过绿 / 尝试中黄 / 未通过红；仅有草稿且从未提交才是"尝试中"，提交过（含在途）即"通过/未通过"；未尝试显示"—"，不得写"未开始" |
| 草稿状态 | `.draft-state` + `.ok/.saving/.error` | 作答页编辑器操作区右侧，只显示"保存中/已保存 HH:MM:SS/失败"，不阻塞编辑 |
| 草稿选择条 | `.draft-choice` | 本地缓冲与服务端草稿冲突时出现，两个按钮：恢复本地内容 / 使用服务端草稿；默认 `hidden` |
| 表单 | `.fields` `.field-row` `.hint` `.err` `.notice` | 出错时在按钮上方给 `.err`，不要用 `alert()` |
| 元信息 | `.meta` + `<dl><dt><dd>` | 详情页摘要区 |
| 代码/输出 | `.code` `.stdout` `.stderr` `.lang` | 代码块深色、输出浅色，最大高度内滚动 |
| 面包屑 | `.crumb` `.back` | 详情页返回上一层 |
| 管理分区 | `.admin-tabs` `.admin-tabs-inner` | 管理端专属细栏，当前项 `.current` |
| 管理概览 | `.page-head` `.metrics` `.metric` `.columns` `.panel-head` `.list` `.entry` `.activity` | 后台首页与列表页 |
| 登录/注册 | `.auth` `.auth-body` `.scene` `.steps-list` | 左表单右场景说明 |

### 草稿交互（M4-4a）

- 登录用户在作答页输入即自动保存，状态文字只做提示，**不弹窗、不阻塞**；
- 恢复完成前禁止自动保存，避免初始代码覆盖草稿；恢复后标记为 clean，刷新不应重复弹冲突条；
- 未登录不写服务端草稿，也不读写 `localStorage`，页面明确提示"登录后自动保存草稿"；
- 提交受理成功、点击"恢复初始代码"（需确认）后删除草稿；退出登录清理本浏览器兜底副本。

### 状态与语义映射（判题结果）

| 判题值 | 胶囊类 | 展示文字 |
| --- | --- | --- |
| `AC` | `.v-AC` | 答案正确 |
| `WA` | `.v-WA` | 答案错误 |
| `CE` | `.v-CE` | 编译错误 |
| `TLE` | `.v-TLE` | 超出时间限制 |
| `MLE` | `.v-MLE` | 超出内存限制 |
| `RE` | `.v-RE` | 运行错误 |
| `SE` | `.v-SE` | 系统错误 |
| `PENDING` | `.v-PENDING` | 判题中 |

难度：`简单 → .easy`、`中等 → .medium`、`困难 → .hard`。

---

## 4. ctemplate 模板约定

- 模板文件在 `../apps/oj_server/assets/templates/`，静态页在 `../apps/oj_server/assets/static/`。

顶部导航在 21 个模板里原本逐页复制，S4b 起统一放在 `../apps/oj_server/assets/templates/partials/nav.html`：模板写 `{{NAV}}`，由 `../apps/oj_server/view/common_view.hpp` 在启动时读取并以字典变量注入。改导航只改这一处；页脚各页布局不同，暂不抽公共片段。
- **ctemplate 不支持 `{{^section}}`**（反向 section 会报 `Illegal name in template`，
  并且 `GetTemplate` 返回 `nullptr` 后若直接 `Expand` 会让整个进程段错误）。
  空状态一律在 C++ 侧挂正向 section：`root.AddSectionDictionary("no_rows")`。
- `{{VAR}}` **默认不转义**：凡是用户可控内容（用户名、代码、输出、标题）必须在 C++ 侧
  用 `HtmlEscape()` 处理后再 `SetValue`。
- `{{#list}} … {{/list}}` 里用 `GetTemplate` 判空后再 `Expand`。
- 模板按文件名缓存：**改完模板必须重启 `oj_server`**，否则看到的还是旧页面。

---

## 5. 常用页面版式

**列表页**（题库、提交记录、日志、用户）
`hero（标题 + 一句话说明）` → `section-head（标题 + 计数）` → `board（toolbar + table + empty + board-foot）`。
**所有列表一律服务端分页 + 服务端筛选**（提交记录、日志、用户，以及 N5 之后的题库）：
筛选控件写成 `<form method="GET">`，翻页链接必须带上 `q`/`star`/`tag`/`verdict`/`status` 等
过滤参数（`query_suffix`），空态按"有筛选条件"和"一条都没有"分开写。
前端筛选只允许用于**数据已经全部在页面上、且不会增长**的小区块（例如首页推荐三张卡），
不要再用在题库这种会变长的列表上。

**作答页编辑器**
宽高都固定（480px，窄屏 380px、手机 320px），**不提供拖动改尺寸**；主题统一
`ace/theme/tomorrow`（浅色）。ACE 与 jQuery 一律本地托管在 `assets/static/vendor/`，不走 CDN，
也不写 SRI（同源文件不需要，写错了反而整段拒载）。
编辑器初始化必须 `try/catch` 并有纯 `<textarea>` 兜底，提交/恢复按钮用 `addEventListener`
绑定——不要让页面功能挂在第三方脚本是否加载成功上。只监听 `window.resize` 调 `editor.resize()`。

**详情页**（题目、提交详情）
`crumb/back` → `hero（编号 + 标题 + 胶囊）` → `card（摘要 .meta）` → 内容卡片（代码/输出并排）。

**管理页**
`.admin-tabs` → `.page-head（标题 + 主操作）` → `.card`/`.board` 列表 → 分区（如"已下线"）。
操作列统一 `.ops`，危险操作用 `.link.danger` 并带 `confirm()`。

**工具条里的按钮**
搜索框左侧、筛选下拉居中、动作按钮靠右（`.toolbar-actions { margin-left: auto; }`）。
"筛选"是 `.btn.primary`，"重置"是 `<a class="btn" href="...">`——**不要用 `.filter`**：
`.filter` 是为无边框的分段筛选（全部/简单/中等/困难）设计的，用在提交按钮上会没有按钮外观，
而 `<a>` 是行内元素、不吃 `min-height`，和旁边的 `select` 对不齐。

**表单页**
`.page-head` → `.card` 内 `.fields`（每项 `.field-row`），底部 `.btn.primary` 提交 + `.btn` 返回；
服务端校验失败时用 `.err` 回填，不丢用户已填内容。

---

## 6. 文案约定

- 标题只写名词短语（"题库"、"提交记录"、"题目管理"），不加感叹号和营销词。
- 说明文字一句话讲清"这页能做什么"，不写开发进度、阶段编号、内部术语。
- 管理后台欢迎语固定 `欢迎，<用户名>。`
- 空状态：结论 + 下一步建议（"没有找到匹配的题目" / "换个关键词，或清除筛选条件。"）。
- 旧设计稿里的"离线原型""静态预览""模拟数据"等字样**不得**进入正式页面。

---

## 7. 新增页面检查清单

1. 骨架四件套（导航栏 / main / 页脚 / `oj.css` 加载顺序）齐全；
2. 只使用第 3 节的类，页面自有 CSS 不超过 60 行；
3. 有加载态/空态/错误态；
4. 用户可控内容在 C++ 侧转义；
5. 管理页面路由第一行就做 `CheckAdmin()` 守卫，401/403 分开返回；
6. 更新 README / 测试说明 / `docs/ROADMAP.md` 进度记录，跑针对性回归与全量回归。

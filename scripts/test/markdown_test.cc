// K1：题面 Markdown 渲染器单元测试（不依赖 MySQL / HTTP / 模板）
//
// 编译（在 oj_server/ 目录下）：
//   g++ -std=c++11 -I. -Iview -o ../test/markdown_test ../test/markdown_test.cc
// 运行：
//   ./test/markdown_test
#include "markdown.hpp"

#include <cstdio>
#include <string>

static int g_pass = 0, g_fail = 0;

static void ok(const std::string &name) { printf("  [PASS] %s\n", name.c_str()); ++g_pass; }
static void bad(const std::string &name, const std::string &got)
{
    printf("  [FAIL] %s\n         实际输出: %s\n", name.c_str(), got.c_str());
    ++g_fail;
}

static void Contains(const std::string &name, const std::string &md, const std::string &needle)
{
    const std::string html = ns_markdown::Renderer::ToHtml(md);
    if (html.find(needle) != std::string::npos)
        ok(name);
    else
        bad(name + "（缺少 " + needle + "）", html);
}

static void NotContains(const std::string &name, const std::string &md, const std::string &needle)
{
    const std::string html = ns_markdown::Renderer::ToHtml(md);
    if (html.find(needle) == std::string::npos)
        ok(name);
    else
        bad(name + "（不该出现 " + needle + "）", html);
}

static void Equal(const std::string &name, const std::string &md, const std::string &want)
{
    const std::string html = ns_markdown::Renderer::ToHtml(md);
    if (html == want)
        ok(name);
    else
        bad(name + "（期望 " + want + "）", html);
}

int main()
{
    printf("== markdown_test ==\n");

    // 段落与换行
    Equal("单行段落", "hello", "<p>hello</p>\n");
    Equal("空输入", "", "");
    Equal("纯空行", "\n\n\n", "");
    Contains("段内单换行转 <br>", "第一行\n第二行", "<p>第一行<br>\n第二行</p>");
    Contains("空行分段", "第一段\n\n第二段", "<p>第一段</p>\n<p>第二段</p>");
    Contains("段内尖括号被转义", "a < b 且 c > d", "a &lt; b 且 c > d");

    // 标题
    Contains("一级标题", "# 标题", "<h1>标题</h1>");
    Contains("三级标题", "### 输入格式", "<h3>输入格式</h3>");
    Contains("标题收尾井号", "## 样例 ##", "<h2>样例</h2>");
    Contains("标题内行内代码", "## 样例 `a+b`", "<h2>样例 <code>a+b</code></h2>");
    NotContains("没有空格的井号不是标题", "#标题", "<h1>");

    // 行内
    Contains("加粗", "**重点**", "<strong>重点</strong>");
    Contains("斜体", "*强调*", "<em>强调</em>");
    Contains("行内代码", "用 `int` 定义", "<code>int</code>");
    NotContains("行内代码里的星号不解析", "`a*b*c`", "<em>");
    Contains("加粗里套斜体", "**a *b* c**", "<strong>a <em>b</em> c</strong>");
    Contains("行内代码转义", "`<script>`", "<code>&lt;script></code>");
    Contains("落单的星号原样保留", "2 * 3 * 4", "2 * 3 * 4");

    // 链接
    Contains("http 链接", "[示例](http://example.com)", "<a href=\"http://example.com\" rel=\"noopener\">示例</a>");
    Contains("站内相对链接", "[题库](/all_questions?tag=dp)", "<a href=\"/all_questions?tag=dp\"");
    Contains("未知协议链接被降级", "[点我](javascript:alert(1))", "javascript:alert(1)");
    NotContains("未知协议不生成 a 标签", "[点我](javascript:alert(1))", "<a ");
    NotContains("协议相对链接被拒绝", "[x](//evil.com/a)", "<a ");
    Contains("链接文字可加粗", "[**注意**](/x)", "<strong>注意</strong>");

    // 列表
    Contains("无序列表", "- 第一项\n- 第二项", "<ul>\n<li>第一项</li>\n<li>第二项</li>\n</ul>");
    Contains("有序列表", "1. 第一步\n2. 第二步", "<ol>\n<li>第一步</li>\n<li>第二步</li>\n</ol>");
    Contains("列表项内加粗", "- **注意** 边界", "<li><strong>注意</strong> 边界</li>");
    Contains("列表项续行", "- 第一项\n  继续说明", "第一项<br>\n继续说明");
    Contains("列表后接段落", "- 项\n\n正文", "</ul>\n<p>正文</p>");
    Contains("列表后接标题", "- 项\n## 提示", "</ul>\n<h2>提示</h2>");

    // 代码块
    Contains("普通代码块", "```cpp\nint main(){}\n```",
             "<pre class=\"md-code\"><code class=\"language-cpp\">int main(){}</code></pre>");
    Contains("无语言代码块", "```\nplain\n```", "<pre class=\"md-code\"><code>plain</code></pre>");
    Contains("代码块内容被转义", "```\n<script>\n```", "&lt;script>");
    Contains("未闭合围栏仍按代码块处理", "```cpp\nint x;", "<pre class=\"md-code\">");

    // 样例块
    Contains("输入样例卡片", "```input\n3 4\n```", "md-sample-input");
    Contains("输出样例卡片", "```output\n7\n```", "md-sample-output");
    Contains("样例卡片有中文标签", "```input\n1 2\n```", "<div class=\"md-sample-label\">输入</div>");
    Contains("输出样例标签", "```output\n7\n```", "<div class=\"md-sample-label\">输出</div>");
    Contains("样例内容保留换行", "```input\n1 2\n3 4\n```", "<pre class=\"md-sample-body\">1 2\n3 4</pre>");
    Contains("样例内容被转义", "```output\n<b>\n```", "&lt;b>");
    Contains("大小写不敏感的语言名", "```INPUT\n1\n```", "md-sample-input");

    // 引用与分隔线
    Contains("引用", "> 提示内容", "<blockquote>\n<p>提示内容</p>\n</blockquote>");
    Contains("多行引用", "> 第一行\n> 第二行", "<blockquote>");
    Contains("引用内加粗", "> **注意**", "<blockquote>\n<p><strong>注意</strong></p>");
    Contains("分隔线", "---", "<hr>");
    NotContains("分隔线不是段落", "---", "<p>");

    // 安全
    Contains("裸 script 被转义", "<script>alert(1)</script>", "&lt;script>alert(1)&lt;/script>");
    NotContains("裸 script 不生成标签", "<script>alert(1)</script>", "<script>");
    Contains("裸 img 被转义", "<img src=x onerror=alert(1)>", "&lt;img");
    Contains("& 被转义一次", "a & b", "a &amp; b");

    // 兼容性
    Contains("CRLF 换行", "第一行\r\n第二行", "<p>第一行<br>\n第二行</p>");
    Contains("BOM 被忽略", "\xEF\xBB\xBF# 标题", "<h1>标题</h1>");
    Contains("旧式纯文本段落", "输入格式:\n一行两个整数\n\n示例:\n3 4",
             "<p>输入格式:<br>\n一行两个整数</p>");
    Contains("表格写法暂按段落输出", "| a | b |\n| - | - |", "<p>| a | b |");

    printf("== 小结：PASS=%d FAIL=%d ==\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}

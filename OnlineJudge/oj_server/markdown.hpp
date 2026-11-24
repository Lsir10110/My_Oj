#pragma once
#include <string>
#include <vector>

// 题面 Markdown 渲染器（K1）
//
// 设计目标：
//   1. 只实现题面需要的子集：标题、段落（段内换行转 <br>）、列表、围栏代码块、
//      引用、分隔线、行内代码/加粗/斜体/链接；
//   2. 安全优先：先把整段文本做 HTML 转义，再识别 Markdown 标记，生成 HTML。
//      因此用户/管理员写进来的裸 HTML 一律按纯文本展示，不存在透传；
//   3. 样例块：围栏代码块的语言写成 input / output 时，渲染成带「输入」「输出」
//      标签的卡片，和正文、普通代码块在视觉上区分开；
//   4. 无第三方依赖，纯 C++11，可在加载题库时一次性渲染并缓存。
//
// 用法：
//   std::string html = ns_markdown::Renderer::ToHtml(desc);
namespace ns_markdown
{
    class Renderer
    {
    public:
        static std::string ToHtml(const std::string &text)
        {
            std::string src = Normalize(text);
            std::vector<std::string> lines;
            SplitLines(src, &lines);
            std::string out;
            RenderBlocks(lines, 0, lines.size(), &out);
            return out;
        }

    private:
        // ---------------- 基础工具 ----------------

        static std::string Escape(const std::string &s)
        {
            std::string out;
            out.reserve(s.size() + 16);
            for (size_t i = 0; i < s.size(); ++i)
            {
                const char c = s[i];
                switch (c)
                {
                case '&':
                    out += "&amp;";
                    break;
                case '<':
                    out += "&lt;";
                    break;
                case '"':
                    out += "&quot;";
                    break;
                default:
                    out += c;
                }
            }
            return out;
        }

        // 统一换行、去掉 BOM、把制表符展开成 4 个空格，并整体转义。
        // 注意：转义必须在解析之前完成，后续所有标记识别都基于转义后的文本。
        static std::string Normalize(const std::string &in)
        {
            std::string s = in;
            if (s.size() >= 3 && (unsigned char)s[0] == 0xEF &&
                (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF)
                s.erase(0, 3);

            std::string crlf;
            crlf.reserve(s.size());
            for (size_t i = 0; i < s.size(); ++i)
            {
                if (s[i] == '\r')
                {
                    if (i + 1 < s.size() && s[i + 1] == '\n')
                        continue;
                    crlf += '\n';
                }
                else if (s[i] == '\t')
                {
                    crlf += "    ";
                }
                else
                {
                    crlf += s[i];
                }
            }
            return Escape(crlf);
        }

        static void SplitLines(const std::string &s, std::vector<std::string> *lines)
        {
            std::string cur;
            for (size_t i = 0; i < s.size(); ++i)
            {
                if (s[i] == '\n')
                {
                    lines->push_back(cur);
                    cur.clear();
                }
                else
                {
                    cur += s[i];
                }
            }
            lines->push_back(cur);
        }

        static bool IsBlank(const std::string &s)
        {
            for (size_t i = 0; i < s.size(); ++i)
                if (s[i] != ' ' && s[i] != '\n')
                    return false;
            return true;
        }

        static std::string TrimLeft(const std::string &s)
        {
            size_t i = 0;
            while (i < s.size() && (s[i] == ' ' || s[i] == '\t'))
                ++i;
            return s.substr(i);
        }

        static std::string TrimRight(const std::string &s)
        {
            size_t n = s.size();
            while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\n'))
                --n;
            return s.substr(0, n);
        }

        static std::string Trim(const std::string &s)
        {
            return TrimRight(TrimLeft(s));
        }

        static std::string Lower(const std::string &s)
        {
            std::string out = s;
            for (size_t i = 0; i < out.size(); ++i)
                if (out[i] >= 'A' && out[i] <= 'Z')
                    out[i] = (char)(out[i] - 'A' + 'a');
            return out;
        }

        // ---------------- 块级解析 ----------------

        static bool IsFence(const std::string &line, std::string *info)
        {
            std::string t = TrimLeft(line);
            if (t.size() < 3 || t[0] != '`' || t[1] != '`' || t[2] != '`')
                return false;
            // 四个及以上反引号也接受，按 3 个处理
            size_t i = 3;
            while (i < t.size() && t[i] == '`')
                ++i;
            if (info != NULL)
                *info = Trim(t.substr(i));
            return true;
        }

        static bool IsHeading(const std::string &line, int *level, std::string *text)
        {
            size_t i = 0;
            while (i < line.size() && line[i] == '#')
                ++i;
            if (i == 0 || i > 6)
                return false;
            if (i >= line.size() || (line[i] != ' ' && line[i] != '\t'))
                return false;
            *level = (int)i;
            std::string t = Trim(line.substr(i));
            // 允许 "## 标题 ##" 这种收尾写法
            size_t n = t.size();
            while (n > 0 && t[n - 1] == '#')
                --n;
            if (n != t.size() && (n == 0 || t[n - 1] == ' '))
                t = TrimRight(t.substr(0, n));
            *text = t;
            return true;
        }

        static bool IsHr(const std::string &line)
        {
            std::string t = Trim(line);
            if (t.size() < 3)
                return false;
            const char c = t[0];
            if (c != '-' && c != '*' && c != '_')
                return false;
            for (size_t i = 0; i < t.size(); ++i)
                if (t[i] != c)
                    return false;
            return true;
        }

        static bool IsQuote(const std::string &line)
        {
            std::string t = TrimLeft(line);
            return !t.empty() && t[0] == '>';
        }

        static bool IsUnorderedItem(const std::string &line, std::string *text)
        {
            std::string t = TrimLeft(line);
            if (t.size() >= 2 && (t[0] == '-' || t[0] == '*' || t[0] == '+') &&
                (t[1] == ' ' || t[1] == '\t'))
            {
                *text = Trim(t.substr(1));
                return true;
            }
            return false;
        }

        static bool IsOrderedItem(const std::string &line, std::string *text)
        {
            std::string t = TrimLeft(line);
            size_t i = 0;
            while (i < t.size() && t[i] >= '0' && t[i] <= '9')
                ++i;
            if (i == 0 || i + 1 >= t.size() || t[i] != '.')
                return false;
            if (t[i + 1] != ' ' && t[i + 1] != '\t')
                return false;
            *text = Trim(t.substr(i + 1));
            return true;
        }

        // 一段连续文本里的块级起点（段落收集时用来断句）
        static bool IsBlockStart(const std::string &line)
        {
            std::string info;
            int level = 0;
            std::string text;
            return IsFence(line, &info) || IsHeading(line, &level, &text) ||
                   IsHr(line) || IsQuote(line) ||
                   IsUnorderedItem(line, &text) || IsOrderedItem(line, &text);
        }

        static void RenderBlocks(const std::vector<std::string> &lines, size_t begin,
                                 size_t end, std::string *out)
        {
            size_t i = begin;
            while (i < end)
            {
                const std::string &line = lines[i];
                if (IsBlank(line))
                {
                    ++i;
                    continue;
                }

                std::string info;
                if (IsFence(line, &info))
                {
                    i = RenderFence(lines, i, end, info, out);
                    continue;
                }

                int level = 0;
                std::string text;
                if (IsHeading(line, &level, &text))
                {
                    *out += "<h" + std::to_string(level) + ">" + Inline(text, 0) +
                            "</h" + std::to_string(level) + ">\n";
                    ++i;
                    continue;
                }

                if (IsHr(line))
                {
                    *out += "<hr>\n";
                    ++i;
                    continue;
                }

                if (IsQuote(line))
                {
                    std::vector<std::string> inner;
                    while (i < end && IsQuote(lines[i]))
                    {
                        std::string t = TrimLeft(lines[i]);
                        t = t.substr(1); // 去掉 '>'
                        if (!t.empty() && t[0] == ' ')
                            t = t.substr(1);
                        inner.push_back(t);
                        ++i;
                    }
                    *out += "<blockquote>\n";
                    RenderBlocks(inner, 0, inner.size(), out);
                    *out += "</blockquote>\n";
                    continue;
                }

                if (IsUnorderedItem(line, &text))
                {
                    i = RenderList(lines, i, end, false, out);
                    continue;
                }
                if (IsOrderedItem(line, &text))
                {
                    i = RenderList(lines, i, end, true, out);
                    continue;
                }

                // 段落：连续收集，遇到空行或块级起点为止
                size_t j = i;
                std::string para;
                while (j < end && !IsBlank(lines[j]))
                {
                    if (j != i && IsBlockStart(lines[j]))
                        break;
                    if (!para.empty())
                        para += "\n";
                    para += TrimRight(lines[j]);
                    ++j;
                }
                *out += "<p>" + Inline(para, 0) + "</p>\n";
                i = j;
            }
        }

        static size_t RenderFence(const std::vector<std::string> &lines, size_t start,
                                  size_t end, const std::string &info, std::string *out)
        {
            std::string body;
            size_t i = start + 1;
            while (i < end && !IsFence(lines[i], NULL))
            {
                if (!body.empty())
                    body += "\n";
                body += lines[i];
                ++i;
            }
            if (i < end)
                ++i; // 跳过结束围栏（未闭合时 i == end）

            const std::string lang = Lower(info);
            if (lang == "input" || lang == "output")
            {
                const bool is_input = (lang == "input");
                *out += "<div class=\"md-sample ";
                *out += is_input ? "md-sample-input" : "md-sample-output";
                *out += "\">\n<div class=\"md-sample-label\">";
                *out += is_input ? "输入" : "输出";
                *out += "</div>\n<pre class=\"md-sample-body\">" + body + "</pre>\n</div>\n";
                return i;
            }

            *out += "<pre class=\"md-code\"><code";
            if (!lang.empty() && IsSafeLang(lang))
                *out += " class=\"language-" + lang + "\"";
            *out += ">" + body + "</code></pre>\n";
            return i;
        }

        static bool IsSafeLang(const std::string &lang)
        {
            for (size_t i = 0; i < lang.size(); ++i)
            {
                const char c = lang[i];
                if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                      c == '+' || c == '#' || c == '-' || c == '_'))
                    return false;
            }
            return true;
        }

        static size_t RenderList(const std::vector<std::string> &lines, size_t start,
                                 size_t end, bool ordered, std::string *out)
        {
            *out += ordered ? "<ol>\n" : "<ul>\n";
            size_t i = start;
            while (i < end)
            {
                std::string text;
                const bool match = ordered ? IsOrderedItem(lines[i], &text)
                                           : IsUnorderedItem(lines[i], &text);
                if (!match)
                    break;

                // 缩进续行并进同一项（题面里偶尔会有换行写长的说明）
                size_t j = i + 1;
                while (j < end && !IsBlank(lines[j]))
                {
                    std::string ntext;
                    if ((ordered && IsOrderedItem(lines[j], &ntext)) ||
                        (!ordered && IsUnorderedItem(lines[j], &ntext)))
                        break;
                    if (IsBlockStart(lines[j]))
                        break;
                    std::string cont = Trim(lines[j]);
                    if (!cont.empty())
                        text += "\n" + cont;
                    ++j;
                }
                *out += "<li>" + Inline(text, 0) + "</li>\n";
                i = j;
            }
            *out += ordered ? "</ol>\n" : "</ul>\n";
            return i;
        }

        // ---------------- 行内解析 ----------------

        static bool SafeUrl(const std::string &url, std::string *out)
        {
            if (url.empty())
                return false;
            if (url.find(' ') != std::string::npos)
                return false;

            // 协议白名单：http(s)、站内绝对路径（单个斜杠）、锚点、无协议的相对路径
            if (url.compare(0, 7, "http://") == 0 || url.compare(0, 8, "https://") == 0 ||
                url[0] == '#' || (url[0] == '/' && (url.size() < 2 || url[1] != '/')))
            {
                *out = url;
                return true;
            }
            if (url[0] == '/')
                return false;
            // 相对路径里出现 ':'（例如 javascript:alert(1)）一律拒绝
            if (url.find(':') != std::string::npos)
                return false;
            *out = url;
            return true;
        }

        static std::string Inline(const std::string &s, int depth)
        {
            if (depth > 8)
                return s;

            std::string out;
            out.reserve(s.size() + 16);
            size_t i = 0;
            while (i < s.size())
            {
                const char c = s[i];

                if (c == '\n')
                {
                    out += "<br>\n";
                    ++i;
                    continue;
                }

                if (c == '`')
                {
                    size_t close = s.find('`', i + 1);
                    if (close != std::string::npos)
                    {
                        out += "<code>" + s.substr(i + 1, close - i - 1) + "</code>";
                        i = close + 1;
                        continue;
                    }
                }

                if (c == '*' && i + 1 < s.size() && s[i + 1] == '*')
                {
                    // 开标记后面必须紧跟非空白，否则 "2 * 3 * 4" 会被误判成强调
                    size_t close = std::string::npos;
                    if (i + 2 < s.size() && s[i + 2] != ' ' && s[i + 2] != '\n')
                        close = s.find("**", i + 2);
                    if (close != std::string::npos && s[close - 1] != ' ')
                    {
                        out += "<strong>" + Inline(s.substr(i + 2, close - i - 2), depth + 1) +
                               "</strong>";
                        i = close + 2;
                        continue;
                    }
                }

                if (c == '*')
                {
                    size_t close = std::string::npos;
                    if (i + 1 < s.size() && s[i + 1] != ' ' && s[i + 1] != '\n')
                        close = s.find('*', i + 1);
                    if (close != std::string::npos && close > i + 1 && s[close - 1] != ' ')
                    {
                        out += "<em>" + Inline(s.substr(i + 1, close - i - 1), depth + 1) +
                               "</em>";
                        i = close + 1;
                        continue;
                    }
                }

                if (c == '[')
                {
                    size_t mid = s.find("](", i + 1);
                    if (mid != std::string::npos)
                    {
                        size_t close = s.find(')', mid + 2);
                        if (close != std::string::npos)
                        {
                            const std::string text = s.substr(i + 1, mid - i - 1);
                            const std::string url = s.substr(mid + 2, close - mid - 2);
                            std::string safe;
                            if (!text.empty() && SafeUrl(url, &safe))
                            {
                                out += "<a href=\"" + safe + "\" rel=\"noopener\">" +
                                       Inline(text, depth + 1) + "</a>";
                                i = close + 1;
                                continue;
                            }
                        }
                    }
                }

                out += c;
                ++i;
            }
            return out;
        }
    };
}

#pragma once
// 全站公共片段：27 个模板的顶栏与页脚完全相同，启动时各读一次，
// 渲染时以 {{NAV}} / {{FOOT}} 注入。读取失败返回空串（页面缺片段但不崩）。
#include <fstream>
#include <sstream>
#include <string>

namespace ns_view
{
    inline const std::string &ArenaNavHtml()
    {
        static const std::string html = []() {
            std::ifstream in("./assets/templates/partials/nav_arena.html");
            std::ostringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }();
        return html;
    }

    // 页脚只保留一套公开链接。静态认证页不经过 ctemplate，内联同构页脚。
    inline const std::string &ArenaFootHtml()
    {
        static const std::string html = []() {
            std::ifstream in("./assets/templates/partials/footer.html");
            std::ostringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }();
        return html;
    }

    inline std::string ErrorEscape(const std::string &s)
    {
        std::string out;
        out.reserve(s.size());
        for (char c : s)
        {
            switch (c)
            {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&#39;"; break;
            default: out += c; break;
            }
        }
        return out;
    }

    // 统一的 4xx/5xx 错误页。错误响应没有经过 ctemplate 的页面模板，
    // 这里直接复用全站设计系统（顶栏、页脚、卡片、按钮），不再输出裸 HTML。
    // 调用方负责设置正确的 HTTP 状态码。
    inline std::string ErrorPageHtml(int status, const std::string &title,
                                     const std::string &message,
                                     const std::string &back_href = "/all_questions",
                                     const std::string &back_label = "返回题库")
    {
        std::string code = std::to_string(status);
        std::string out;
        out.reserve(4096);
        out += "<!DOCTYPE html>\n<html lang=\"zh-CN\" data-theme=\"dark\">\n<head>\n";
        out += "<meta charset=\"UTF-8\">\n";
        out += "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1.0\">\n";
        out += "<title>" + ErrorEscape(title) + " · OnlineJudge</title>\n";
        out += "<script>try{var t=localStorage.getItem('oj-theme');if(t==='light'||t==='dark')document.documentElement.dataset.theme=t;}catch(e){}</script>\n";
        out += "<link rel=\"stylesheet\" href=\"/ui/arena.css\">\n";
        out += "<link rel=\"stylesheet\" href=\"/icons/icons.css\">\n";
        out += "<link rel=\"icon\" href=\"/favicon.svg\" type=\"image/svg+xml\">\n";
        out += "</head>\n<body>\n";
        out += "<a class=\"skip\" href=\"#main\">跳到主要内容</a>\n";
        out += ArenaNavHtml();
        out += "\n<main id=\"main\" class=\"shell page error-page\">\n";
        out += "<section class=\"panel error-panel\">\n<div class=\"panel-body\">\n";
        const char *icon = (status >= 500) ? "alert-triangle" : "compass";
        out += std::string("<svg class=\"ico ico--48 error-icon\" aria-hidden=\"true\"><use href=\"#i-") + icon + "\"/></svg>\n";
        out += "<p class=\"error-code\" aria-hidden=\"true\">" + code + "</p>\n";
        out += "<h1 class=\"error-title\">" + ErrorEscape(title) + "</h1>\n";
        out += "<p class=\"error-msg\">" + ErrorEscape(message) + "</p>\n";
        out += "<div class=\"error-actions\"><a class=\"btn btn-primary\" href=\"" +
               ErrorEscape(back_href) + "\">" + ErrorEscape(back_label) + "</a>";
        out += "<a class=\"btn\" href=\"/\">回到首页</a></div>\n";
        out += "</div>\n</section>\n</main>\n";
        out += ArenaFootHtml();
        out += "\n</body>\n</html>\n";
        return out;
    }
}

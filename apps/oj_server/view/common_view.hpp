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
}

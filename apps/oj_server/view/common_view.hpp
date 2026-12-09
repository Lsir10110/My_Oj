#pragma once
// S4b：页面公共片段。21 个模板的顶部导航完全相同，原来逐页复制；
// 这里统一读取 assets/templates/partials/nav.html，渲染时以 {{NAV}} 注入。
// 读取失败返回空串（页面会缺导航但不会崩），全量回归会兜底检查首页/论坛等页面。
#include <fstream>
#include <sstream>
#include <string>

namespace ns_view
{
    inline const std::string &NavHtml()
    {
        static const std::string html = []() {
            std::ifstream in("./assets/templates/partials/nav.html");
            std::ostringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }();
        return html;
    }

    // P0：新 UI 的顶栏壳层。home/题库/论坛等换新壳的页面用 {{ARENA_NAV}} 注入；
    // 老页面继续用 NavHtml()，两套模板互不影响。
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
}

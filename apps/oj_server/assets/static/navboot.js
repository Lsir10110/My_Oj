// 导航栏登录态"首屏渲染"：
//   登录成功时服务端写入 oj_nav_user / oj_nav_admin 两个提示 Cookie
//   （见 routes/route_common.hpp 的 SetNavHintCookies），本脚本在 HTML 解析阶段
//   同步 document.write 出用户名和"管理"入口，浏览器第一帧就是最终样子；
//   navbar.js 不再异步插入"管理"，切换页面/刷新时导航不会闪跳。
//   提示 Cookie 不承载权限：/admin/* 仍由服务端每次现查库鉴权，伪造 Cookie 只能
//   让自己多看到一个入口（点进去照样 401/403）。
(function () {
    function cookie(name) {
        var m = document.cookie.match(new RegExp('(?:^|;\\s*)' + name + '=([^;]*)'));
        return m ? decodeURIComponent(m[1]) : '';
    }
    function esc(s) {
        return String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;')
            .replace(/>/g, '&gt;').replace(/"/g, '&quot;');
    }
    var user = cookie('oj_nav_user');
    if (!user) {
        document.write('<a class="login" id="login_entry" href="/login.html">登录</a>');
        return;
    }
    var full = esc(user);
    var short = user.length > 6 ? esc(user.slice(0, 6)) + '…' : full;
    if (cookie('oj_nav_admin') === '1') {
        var cur = location.pathname.indexOf('/admin') === 0 ? ' current' : '';
        document.write('<a href="/admin" id="admin_entry" class="nav-btn nav-admin' + cur + '">管理</a>');
    }
    document.write('<a class="login" id="login_entry" href="javascript:void(0)"' +
                   ' title="当前用户：' + full + '" data-full="' + full + '">' + short + '</a>');
})();

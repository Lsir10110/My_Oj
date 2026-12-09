// wwwroot/navbar.js
// 全站导航栏登录态的辅助脚本（首屏渲染由 /navboot.js 完成，这里只做菜单和兜底）：
//   普通模式（首页/题库页）：点击用户名 → 下方弹出下拉菜单（个人主页/改密/换绑/退出）
// 用法（放在 </body> 前，jQuery 之后）：
//   <script src="/navbar.js"></script>
(function () {
    // 注入下拉菜单样式（避免改动各页面 CSS）
    var css = '' +
        '.user-menu{position:fixed;z-index:1001;min-width:150px;background:#fff;' +
        'border:1px solid #e5e7f0;border-radius:10px;box-shadow:0 12px 30px rgba(23,26,49,.14);' +
        'padding:6px;animation:umFade .18s ease-out;}' +
        '.user-menu .um-head{padding:8px 14px;border-bottom:1px solid #e5e7f0;margin-bottom:6px;' +
        'font-size:12px;color:#62667b;word-break:break-all;}' +
        '.user-menu a{display:flex;align-items:center;gap:10px;height:40px;padding:0 14px;' +
        'border-radius:7px;color:#171a31!important;font-size:14px;font-weight:500;' +
        'text-decoration:none;}' +
        '.user-menu a:hover{background:#f0ecff;color:#5741bd!important;}' +
        // 操作图标统一在 /icons/ 下（24×24 / stroke 1.5 / currentColor）：
        // 用 CSS mask 把 SVG 当作形状、用 currentColor 填色，图标才会跟随文字变主色。
        '.user-menu a::before{content:"";flex:0 0 16px;width:16px;height:16px;' +
        'background-color:currentColor;' +
        '-webkit-mask:var(--um-icon) center/contain no-repeat;' +
        'mask:var(--um-icon) center/contain no-repeat;}' +
        '.user-menu a.um-profile{--um-icon:url(/icons/profile.svg);}' +
        '.user-menu a.um-password{--um-icon:url(/icons/change-password.svg);}' +
        '.user-menu a.um-email{--um-icon:url(/icons/change-email.svg);}' +
        '.user-menu a.um-quit{--um-icon:url(/icons/logout.svg);}' +
        '.verify-bar{position:fixed;right:18px;bottom:18px;z-index:1000;max-width:340px;' +
        'background:#fff;border:1px solid #e5e7f0;border-left:3px solid #b45309;border-radius:10px;' +
        'box-shadow:0 12px 30px rgba(23,26,49,.14);padding:12px 14px;font-size:13px;' +
        'color:#171a31;line-height:1.6;}' +
        '.verify-bar a{color:#5741bd;font-weight:600;margin-left:6px;}' +
        '@keyframes umFade{from{opacity:0;transform:translateY(-6px)}to{opacity:1;transform:none}}';
    var style = document.createElement('style');
    style.textContent = css;
    document.head.appendChild(style);

    var menu = null;

    // 导航提示 Cookie（与首屏脚本 /navboot.js、服务端 SetNavHintCookies 对应）：
    // 只用于首屏渲染，不承载权限——/admin/* 每次仍现查库。
    var NAV_HINT_MAX_AGE = 7200; // 与登录 token 有效期一致
    function setNavCookie(name, value, maxAge) {
        document.cookie = name + '=' + encodeURIComponent(value) +
                          '; Path=/; SameSite=Lax; Max-Age=' + maxAge;
    }
    function syncNavHints(username, isAdmin) {
        setNavCookie('oj_nav_user', username || '', NAV_HINT_MAX_AGE);
        setNavCookie('oj_nav_admin', isAdmin ? '1' : '', NAV_HINT_MAX_AGE);
    }
    function clearNavHints() {
        setNavCookie('oj_nav_user', '', 0);
        setNavCookie('oj_nav_admin', '', 0);
    }

    // M4-4a：退出登录/登录态失效时清掉本浏览器的草稿兜底副本。
    // 服务端草稿是权威数据，退出登录不删除，下次登录仍可恢复；这里只清本地未同步副本，
    // 避免同浏览器换账号时把上一个账号的代码带到新账号里。
    function clearDraftLocalBuffers() {
        try {
            var keys = [];
            for (var i = 0; i < localStorage.length; i++) {
                var k = localStorage.key(i);
                if (k && k.indexOf('oj_draft_v1:') === 0) keys.push(k);
            }
            for (var j = 0; j < keys.length; j++) localStorage.removeItem(keys[j]);
        } catch (e) { /* 隐私模式 / localStorage 不可用：忽略 */ }
    }

    function closeMenu() {
        if (menu) {
            menu.remove();
            menu = null;
            $(document).off('click.um keydown.um');
        }
    }

    function openMenu($entry, fullName) {
        closeMenu();
        var r = $entry[0].getBoundingClientRect();
        menu = $('<div class="user-menu">' +
                 '<div class="um-head">当前用户：' + fullName + '</div>' +
                 '<a class="um-profile" href="/user/' + encodeURIComponent(fullName) + '">个人主页</a>' +
                 '<a class="um-password" href="/account_password.html">修改密码</a>' +
                 '<a class="um-email" href="/account_email.html">换绑邮箱</a>' +
                 '<a class="um-quit" href="/logout">退出登录</a>' +
                 '</div>');
        $('body').append(menu);
        menu.find('a.um-quit').on('click', clearDraftLocalBuffers);
        // 菜单贴在按钮正下方、右对齐（导航栏是 fixed 的，按钮位置固定，这样算一次即可）
        menu.css({
            top: r.bottom + 8,
            right: window.innerWidth - r.right
        });
        // 点击空白处 / 按 Esc 关闭（下一帧再绑，避免本次点击立即触发关闭）
        setTimeout(function () {
            $(document).on('click.um keydown.um', function (e) {
                if (e.type === 'click' || e.key === 'Escape') closeMenu();
            });
        }, 0);
    }

    // 当前页高亮：所有页面共用同一条导航，靠路径判断"我在哪一页"
    function markCurrent() {
        var path = location.pathname;
        var label = null;
        if (path === '/' || path === '/index.html') label = '首页';
        else if (path.indexOf('/all_questions') === 0 || path.indexOf('/question/') === 0) label = '题库';
        else if (path.indexOf('/forum') === 0) label = '论坛';
        else if (path.indexOf('/submission') === 0) label = '提交记录';
        else if (path.indexOf('/admin') === 0) label = '管理';
        if (!label) return;
        $('.nav a').each(function () {
            $(this).toggleClass('current', $(this).text().trim() === label);
        });
    }

    $(function () {
        markCurrent();
        $.get('/me').done(function (data) {
            if (data.code !== 0) {
                // Cookie 里的登录态已失效（过期/被踢/注销）：清掉导航提示 Cookie 与本地草稿兜底，
                // 下一页会回到"登录"按钮。本页不重绘，避免打扰。
                clearNavHints();
                clearDraftLocalBuffers();
                return;
            }
            var fullName = data.data.username;
            var shortName = fullName.length > 6 ? fullName.slice(0, 6) + '…' : fullName;
            var $entry = $('#login_entry');
            if ($entry.length === 0) return;

            // 导航栏的用户名/“管理”入口已由首屏脚本 /navboot.js 按提示 Cookie 同步渲染，
            // 首帧即最终态；这里只刷新提示 Cookie，并为老会话（没有提示 Cookie）兜底改文案。
            var isAdmin = Number(data.data.role) === 1;
            syncNavHints(fullName, isAdmin);
            if (!$entry.data('full')) {
                $entry.text(shortName).attr('title', '当前用户：' + fullName)
                      .attr('href', 'javascript:void(0)');
            }
            if (isAdmin && $('#admin_entry').length === 0) {
                $entry.before('<a href="/admin" id="admin_entry" class="nav-btn nav-admin">管理</a>');
            } else if (!isAdmin) {
                $('#admin_entry').remove();
            }
            if (isAdmin && location.pathname.indexOf('/admin') === 0) {
                $('#admin_entry').addClass('current');
            }

            // 已登录但邮箱未验证：右下角提示条 + 重发按钮（后端 60 秒冷却）
            if (Number(data.data.verified) === 0 && (data.data.email || '').length > 0) {
                var $bar = $('<div class="verify-bar">邮箱未验证，暂时不能提交代码和发帖。' +
                             '<a href="javascript:void(0)" class="vb-resend">重发验证邮件</a></div>');
                $('body').append($bar);
                $bar.find('.vb-resend').on('click', function (e) {
                    e.preventDefault();
                    $.post('/resend-verify').done(function (r) {
                        alert(r.msg || '已发送');
                    }).fail(function (xhr) {
                        var msg = (xhr.responseJSON && xhr.responseJSON.msg) || '发送失败，请稍后再试';
                        alert(msg);
                    });
                });
            }

            // 普通页：点击弹出/收起下拉菜单
            $entry.on('click', function (e) {
                e.preventDefault();
                e.stopPropagation();
                menu ? closeMenu() : openMenu($entry, fullName);
            });
        });
    });
})();
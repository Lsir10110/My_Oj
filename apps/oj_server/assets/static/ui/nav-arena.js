/* ==========================================================================
   nav-arena.js —— Arena 导航壳层（新设计页面专用）
   职责：
     1) 同步渲染登录态（登录/注册 或 头像下拉菜单），不产生"先登录后用户名"的闪跳；
     2) 管理员在"提交记录"后插入"管理"入口；
     3) 按 location.pathname 标记当前导航项；
     4) 明暗主题切换（localStorage: oj-theme）。
   依赖：页面 <head> 中的内联主题初始化脚本（避免首屏闪白/闪黑）。
   ========================================================================== */
(function () {
    'use strict';

    var html = document.documentElement;

    function cookie(name) {
        var parts = document.cookie ? document.cookie.split('; ') : [];
        for (var i = 0; i < parts.length; i++) {
            var idx = parts[i].indexOf('=');
            if (idx < 0) continue;
            if (parts[i].slice(0, idx) === name) return parts[i].slice(idx + 1);
        }
        return '';
    }

    function decode(s) {
        try { return decodeURIComponent(s); } catch (e) { return s; }
    }

    function svg(paths, cls) {
        return '<svg class="' + (cls || 'mi') + '" viewBox="0 0 24 24" aria-hidden="true">' + paths + '</svg>';
    }

    /* ---------- 1) 当前导航项 + 管理员入口 ---------- */
    var path = location.pathname;
    var nav = document.getElementById('mainnav');
    if (nav) {
        var links = nav.querySelectorAll('a[data-nav]');
        for (var i = 0; i < links.length; i++) {
            var key = links[i].getAttribute('data-nav');
            var hit = false;
            if (key === 'home') hit = (path === '/' || path === '/index.html');
            else if (key === 'problems') hit = (path.indexOf('/all_questions') === 0 || path.indexOf('/question/') === 0);
            else if (key === 'forum') hit = (path.indexOf('/forum') === 0);
            else if (key === 'submissions') hit = (path.indexOf('/submissions') === 0 || path.indexOf('/submission/') === 0 || path.indexOf('/user/') === 0);
            if (hit) links[i].setAttribute('aria-current', 'page');
        }
        if (cookie('oj_nav_admin') === '1') {
            var admin = document.createElement('a');
            admin.href = '/admin';
            admin.textContent = '管理';
            if (path.indexOf('/admin') === 0) admin.setAttribute('aria-current', 'page');
            nav.appendChild(admin);
        }
    }

    /* ---------- 2) 登录态同步渲染 ---------- */
    var auth = document.getElementById('nav-auth');
    var user = cookie('oj_nav_user');
    if (auth && user) {
        var name = decode(user);
        var wrap = document.createElement('div');
        wrap.className = 'usermenu-wrap';

        var chip = document.createElement('button');
        chip.type = 'button';
        chip.className = 'userchip';
        chip.id = 'userchip';
        chip.setAttribute('aria-haspopup', 'true');
        chip.setAttribute('aria-expanded', 'false');
        chip.innerHTML = '<span class="avatar" aria-hidden="true">' +
            '<svg viewBox="0 0 16 16"><path d="M8 8a3 3 0 1 0 0-6 3 3 0 0 0 0 6Zm0 1.5c-2.7 0-5 1.5-5 3.2V15h10v-2.3c0-1.7-2.3-3.2-5-3.2Z"/></svg></span>' +
            '<span class="userchip-name"></span>' +
            '<svg class="chev" viewBox="0 0 24 24" aria-hidden="true"><path d="M6 9l6 6 6-6"/></svg>';
        chip.querySelector('.userchip-name').textContent = name;

        var menu = document.createElement('div');
        menu.className = 'usermenu';
        menu.id = 'usermenu';
        menu.hidden = true;

        var head = document.createElement('div');
        head.className = 'usermenu-head';
        head.textContent = '当前用户 · ' + name;
        menu.appendChild(head);

        function addLink(href, text, icon) {
            var a = document.createElement('a');
            a.href = href;
            a.innerHTML = svg(icon) + '<span></span>';
            a.querySelector('span').textContent = text;
            menu.appendChild(a);
        }
        addLink('/user/' + encodeURIComponent(name), '我的主页',
            '<circle cx="12" cy="7.5" r="3.5"/><path d="M4.5 21a7.5 7.5 0 0 1 15 0"/>');
        addLink('/account_password.html', '修改密码',
            '<rect x="4.5" y="10.5" width="15" height="9.5" rx="2"/><path d="M8 10.5V7a4 4 0 0 1 8 0v3.5"/>');
        addLink('/account_email.html', '换绑邮箱',
            '<rect x="3" y="5.5" width="18" height="13" rx="2"/><path d="m3.5 7 8.5 6 8.5-6"/>');
        if (cookie('oj_nav_admin') === '1') {
            addLink('/admin', '管理后台',
                '<path d="M12 3l7 3v5.5c0 4-3 7.7-7 9.5-4-1.8-7-5.5-7-9.5V6l7-3Z"/><path d="m9 12 2 2 4-4"/>');
        }
        var quit = document.createElement('a');
        quit.href = '/logout';
        quit.className = 'usermenu-quit';
        quit.innerHTML = svg('<path d="M14 4h4a2 2 0 0 1 2 2v12a2 2 0 0 1-2 2h-4"/><path d="M10 17l-5-5 5-5"/><path d="M5 12h11"/>') + '<span></span>';
        quit.querySelector('span').textContent = '退出登录';
        menu.appendChild(quit);

        wrap.appendChild(chip);
        wrap.appendChild(menu);
        auth.innerHTML = '';
        auth.appendChild(wrap);

        chip.addEventListener('click', function (e) {
            e.stopPropagation();
            var open = menu.hidden;
            menu.hidden = !open;
            chip.setAttribute('aria-expanded', open ? 'true' : 'false');
        });
        document.addEventListener('click', function () {
            if (!menu.hidden) {
                menu.hidden = true;
                chip.setAttribute('aria-expanded', 'false');
            }
        });
        document.addEventListener('keydown', function (e) {
            if (e.key === 'Escape' && !menu.hidden) {
                menu.hidden = true;
                chip.setAttribute('aria-expanded', 'false');
                chip.focus();
            }
        });
    }

    /* ---------- 3) 明暗主题切换 ---------- */
    var toggle = document.getElementById('theme-toggle');
    if (toggle) {
        var updateLabel = function () {
            var dark = html.getAttribute('data-theme') !== 'light';
            toggle.setAttribute('aria-label', dark ? '切换到亮色主题' : '切换到暗色主题');
            toggle.setAttribute('title', dark ? '切换到亮色主题' : '切换到暗色主题');
            toggle.setAttribute('aria-pressed', dark ? 'false' : 'true');
        };
        toggle.addEventListener('click', function () {
            var dark = html.getAttribute('data-theme') !== 'light';
            var next = dark ? 'light' : 'dark';
            html.setAttribute('data-theme', next);
            try { localStorage.setItem('oj-theme', next); } catch (e) { /* 隐私模式忽略 */ }
            updateLabel();
        });
        updateLabel();
    }
})();

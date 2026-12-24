/* 分页页码输入：把输入值夹到 [1, max]，再跳到 data-base + "page=N"。
   服务端 PagerHtml 已经把越界页码夹过一次，这里只是让输入框不产生无效地址。 */
(function () {
    'use strict';

    var forms = document.querySelectorAll('form.pg-jump');
    Array.prototype.forEach.call(forms, function (form) {
        var input = form.querySelector('.pg-input');
        var max = parseInt(form.getAttribute('data-max'), 10) || 1;
        var base = form.getAttribute('data-base') || '';
        if (!input || !base) return;

        function clamp() {
            var value = parseInt(input.value, 10);
            if (isNaN(value)) value = 1;
            if (value < 1) value = 1;
            if (value > max) value = max;
            input.value = value;
            return value;
        }

        input.addEventListener('blur', clamp);
        input.addEventListener('change', clamp);
        form.addEventListener('submit', function (event) {
            event.preventDefault();
            window.location.href = base + 'page=' + clamp();
        });
    });
})();

(function (root) {
    'use strict';

    var native = root.WereadVoyageNative;
    var status = root.document.getElementById('status');
    var exit = root.document.getElementById('exit');
    var menu = root.document.getElementById('back-menu');

    function report(message) {
        status.textContent = message;
    }

    exit.addEventListener('click', function () {
        report(native.exit(root.kindle) ? '正在退出…' : '8 秒内短按电源键 3 次退出');
    }, false);

    if (menu) {
        menu.addEventListener('click', function () {
            if (!native.displayContent(root.kindle, false)) {
                report('请使用网页工具栏');
            }
        }, false);
    }
}(this));

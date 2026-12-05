(function (root) {
    'use strict';

    var native = root.WereadVoyageNative;
    var status = root.document.getElementById('status');
    var exit = root.document.getElementById('exit');
    var menu = root.document.getElementById('back-menu');

    function report(message) {
        status.textContent = message;
    }

    var exitAction = native.createExitAction(root, report);

    exit.addEventListener('click', function () {
        exitAction.request();
    }, false);

    root.addEventListener('unload', exitAction.cancel, false);
    root.addEventListener('pagehide', exitAction.cancel, false);

    if (menu) {
        menu.addEventListener('click', function () {
            if (!native.displayContent(root.kindle, false)) {
                report('请使用网页工具栏');
            }
        }, false);
    }
}(this));

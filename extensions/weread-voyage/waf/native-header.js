(function (root) {
    'use strict';

    var native = root.WereadVoyageNative;
    var status = root.document.getElementById('status');
    var exit = root.document.getElementById('exit');
    var menu = root.document.getElementById('back-menu');
    var usbHelp = root.document.getElementById('usb-help');

    function report(message, showHelp) {
        status.textContent = message;
        if (usbHelp && typeof showHelp === 'boolean') {
            if (showHelp) {
                usbHelp.removeAttribute('hidden');
            } else {
                usbHelp.setAttribute('hidden', 'hidden');
            }
        }
    }

    var exitAction = native.createExitAction(root, report);

    if (usbHelp && !native.canExit(root.kindle)) {
        usbHelp.removeAttribute('hidden');
    }

    exit.addEventListener('click', function () {
        exitAction.request();
    }, false);

    root.addEventListener('unload', exitAction.cancel, false);
    root.addEventListener('pagehide', exitAction.cancel, false);

    if (menu) {
        menu.addEventListener('click', function () {
            if (!native.displayContent(root.kindle, false)) {
                report('菜单不可用，请使用网页工具栏。');
            }
        }, false);
    }
}(this));

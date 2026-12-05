(function (root) {
    'use strict';

    // Only these fixed requests are sent from our local WAF documents.
    var APP_ID = 'com.github.wereadvoyage.reader';
    var EXIT_HELP = '请使用系统主页，或通过 USB 建立 exit.request 文件退出。';

    function exit(kindled) {
        var messaging = kindled && kindled.messaging;
        if (!messaging || typeof messaging.sendStringMessage !== 'function') {
            return false;
        }
        try {
            return messaging.sendStringMessage('com.lab126.appmgrd', 'stop', APP_ID) !== false;
        } catch (error) {
            return false;
        }
    }

    // The normal WAF navigation API is the second exit route. It returns to
    // the previous application; the supervisor closes this app and restores
    // the home screen when the window is unloaded.
    function back(kindled) {
        var appmgr = kindled && kindled.appmgr;
        if (!appmgr || typeof appmgr.back !== 'function') {
            return false;
        }
        try {
            return appmgr.back() !== false;
        } catch (error) {
            return false;
        }
    }

    function displayContent(kindled, foreground) {
        var chrome = kindled && kindled.chrome;
        if (!chrome || typeof chrome.setContentWinDisplay !== 'function') {
            return false;
        }
        try {
            return chrome.setContentWinDisplay(foreground ? 'foreground' : 'background') !== false;
        } catch (error) {
            return false;
        }
    }

    function createExitAction(window, report) {
        var timer = null;

        function cancel() {
            if (timer !== null) {
                window.clearTimeout(timer);
                timer = null;
            }
        }

        function navigateBack() {
            timer = null;
            if (back(window.kindle)) {
                report('正在返回系统…');
                timer = window.setTimeout(function () {
                    timer = null;
                    report(EXIT_HELP);
                }, 2500);
            } else {
                report(EXIT_HELP);
            }
        }

        function request() {
            // If the user presses Exit again while waiting, try Back now.
            if (timer !== null) {
                cancel();
                navigateBack();
                return;
            }
            if (exit(window.kindle)) {
                report('正在请求退出…');
                // Mesquite may accept a message without closing the window.
                // If the local app is still active, try ordinary system Back.
                timer = window.setTimeout(navigateBack, 1500);
            } else {
                navigateBack();
            }
        }

        return { request: request, cancel: cancel };
    }

    var controls = {
        exit: exit, back: back, displayContent: displayContent, createExitAction: createExitAction
    };
    if (typeof module === 'object' && module.exports) {
        module.exports = controls;
    } else {
        root.WereadVoyageNative = controls;
    }
}(this));

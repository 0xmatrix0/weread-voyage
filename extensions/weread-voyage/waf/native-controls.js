(function (root) {
    'use strict';

    // Only these fixed requests are sent from our local WAF documents.
    var APP_ID = 'com.github.wereadvoyage.reader';
    var EXIT_HELP = '请尝试系统主页或 USB exit.request 退出。';

    function viewportWidth(window) {
        var documentElement = window.document && window.document.documentElement;
        return window.innerWidth || (documentElement && documentElement.clientWidth) || 1080;
    }

    function applyViewportScale(window) {
        if (window.document && window.document.documentElement) {
            window.document.documentElement.style.fontSize = (viewportWidth(window) / 108) + 'px';
        }
    }

    function headerHeight(window, button) {
        var scale = viewportWidth(window) / 1080;
        var height = Math.max(48 + Math.ceil(2 * scale), Math.ceil(96 * scale));
        // The exit label has 160s of inner width. Allow two lines when the
        // four characters no longer fit at the system's enlarged font size.
        if (button && typeof window.getComputedStyle === 'function') {
            var style = window.getComputedStyle(button, null);
            var textHeight = parseFloat(style.lineHeight);
            var fontSize = parseFloat(style.fontSize);
            var lines = fontSize * 4 > 160 * scale ? 2 : 1;
            if (isFinite(textHeight)) {
                height = Math.max(height, Math.ceil(textHeight * lines + 34 * scale));
            }
        }
        return height;
    }

    function canExit(kindled) {
        return !!(kindled && (
            (kindled.messaging && typeof kindled.messaging.sendStringMessage === 'function') ||
            (kindled.appmgr && typeof kindled.appmgr.back === 'function')
        ));
    }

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
                report('正在返回系统…', false);
                timer = window.setTimeout(function () {
                    timer = null;
                    report(EXIT_HELP, true);
                }, 2500);
            } else {
                report(EXIT_HELP, true);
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
                report('正在退出阅读…', false);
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
        exit: exit, back: back, displayContent: displayContent, createExitAction: createExitAction,
        headerHeight: headerHeight, applyViewportScale: applyViewportScale, canExit: canExit
    };
    if (typeof module === 'object' && module.exports) {
        module.exports = controls;
    } else {
        root.WereadVoyageNative = controls;
        applyViewportScale(root);
        if (typeof root.addEventListener === 'function') {
            root.addEventListener('resize', function () { applyViewportScale(root); }, false);
        }
    }
}(this));

(function (root) {
    'use strict';

    // Only these fixed requests are sent from our local WAF documents.
    var APP_ID = 'com.github.wereadvoyage.reader';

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

    var controls = { exit: exit, displayContent: displayContent };
    if (typeof module === 'object' && module.exports) {
        module.exports = controls;
    } else {
        root.WereadVoyageNative = controls;
    }
}(this));

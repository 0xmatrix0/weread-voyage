(function (root) {
    'use strict';

    var URL = 'https://ink.weread.qq.com/';
    var LOAD_TIMEOUT_MS = 60000;
    var APPEARANCE_DELAY_MS = 3000;

    function createShell(window, document, native) {
        var status = document.getElementById('status');
        var note = document.getElementById('mode-note');
        var resume = document.getElementById('resume');
        var retry = document.getElementById('retry');
        var exit = document.getElementById('exit');
        var usbHelp = document.getElementById('usb-help');
        var dismiss = document.body;
        var created = false;
        var creating = false;
        var completedLoad = false;
        var active = false;
        var pendingGo = null;
        var loadWatchdog = null;
        var exitNeedsHelp = false;

        function kindle() {
            return window.kindle;
        }

        function chrome() {
            return kindle() && kindle().chrome;
        }

        function syncExitHelp() {
            if (usbHelp) {
                if (exitNeedsHelp || !native.canExit(kindle())) {
                    usbHelp.removeAttribute('hidden');
                } else {
                    usbHelp.setAttribute('hidden', 'hidden');
                }
            }
        }

        function report(message, showHelp) {
            status.textContent = message;
            if (typeof showHelp === 'boolean') {
                exitNeedsHelp = showHelp;
            }
            syncExitHelp();
        }

        var exitAction = native.createExitAction(window, report);

        function showRetry(visible) {
            // Explicit attributes also work in WebKit builds predating the
            // reflected HTMLElement.hidden property.
            if (visible) {
                retry.removeAttribute('hidden');
            } else {
                retry.setAttribute('hidden', 'hidden');
            }
        }

        function clearWatchdog() {
            if (loadWatchdog !== null) {
                window.clearTimeout(loadWatchdog);
                loadWatchdog = null;
            }
        }

        function requestExit() {
            clearWatchdog();
            exitAction.request();
        }

        function observeInitialLoad() {
            clearWatchdog();
            if (!completedLoad && active) {
                // Start timing only once the platform explicitly reports a load.
                // Firmware lacking callbacks can still show working web content.
                loadWatchdog = window.setTimeout(function () {
                    if (active && !completedLoad) {
                        report('微信读书加载超时。');
                        requestExit();
                    }
                }, LOAD_TIMEOUT_MS);
            }
        }

        function setLoadCallbacks(api) {
            try {
                api.onContentStart = function () {
                    observeInitialLoad();
                };
                api.onContentProgress = function (progress) {
                    if (progress === 1) {
                        completedLoad = true;
                        clearWatchdog();
                    } else if (typeof progress === 'number' && progress > 0 && progress < 1) {
                        observeInitialLoad();
                    }
                };
            } catch (error) {
                // Callback registration is optional on older firmware.
            }
        }

        function revealContent() {
            if (native.displayContent(kindle(), true)) {
                report('兼容阅读 · 使用网页原有工具栏');
                return true;
            }
            report('无法切换阅读窗口，请退出后重新打开。');
            return false;
        }

        function createHeader(api) {
            if (typeof api.createHeader !== 'function') {
                return;
            }
            // The URI is always local to the WAF. Never derive it from a website.
            var uri = 'header.html';
            if (window.location.protocol === 'file:') {
                uri = window.location.href.replace(/[^/]*$/, 'header.html');
            }
            try {
                api.createHeader(uri, native.headerHeight(window, exit), true);
            } catch (error) {
                // Header support differs across firmware versions. System chrome
                // remains in place, and the supervisor has an independent exit.
            }
        }

        function open() {
            if (!active || created || creating) {
                return;
            }
            var api = chrome();
            if (!api || typeof api.createContentWindow !== 'function') {
                report('无法打开兼容阅读窗口。');
                showRetry(true);
                resume.disabled = true;
                return;
            }

            creating = true;
            showRetry(false);
            retry.disabled = true;
            resume.disabled = true;
            report('正在打开微信读书…');
            try {
                setLoadCallbacks(api);
                // Mesquite owns both the renderer and the app-specific cookie jar.
                // The official site stays in its ordinary, isolated content window.
                if (api.createContentWindow(URL) === false) {
                    throw new Error('Content window creation failed');
                }
                created = true;
                createHeader(api);
                if (typeof api.setTitleBar === 'function') {
                    try {
                        api.setTitleBar('', '页航 · 兼容');
                    } catch (error) {
                        // Retain normal system chrome when title control is absent.
                    }
                }
                resume.disabled = typeof api.setContentWinDisplay !== 'function';
                if (!resume.disabled) {
                    resume.removeAttribute('hidden');
                }
                report('兼容阅读 · 使用网页原有工具栏');
            } catch (error) {
                clearWatchdog();
                report('无法打开微信读书，请检查网络后重试。');
                showRetry(!created);
                retry.disabled = created;
            } finally {
                creating = false;
            }
        }

        function go() {
            if (pendingGo !== null) {
                window.clearTimeout(pendingGo);
                pendingGo = null;
            }
            active = true;
            syncExitHelp();
            if (!created && !creating) {
                var api = chrome();
                if (!api || typeof api.createContentWindow !== 'function') {
                    report('无法打开兼容阅读窗口。');
                    retry.disabled = true;
                } else {
                    report('兼容阅读窗口已就绪');
                    retry.disabled = false;
                }
                showRetry(true);
            }
        }

        function pause() {
            active = false;
            clearWatchdog();
            exitAction.cancel();
        }

        function unload() {
            pause();
            if (pendingGo !== null) {
                window.clearTimeout(pendingGo);
                pendingGo = null;
            }
        }

        function bind() {
            var config = window.WereadVoyageConfig || {};
            note.textContent = config.pagePressMode === 'mapped' ?
                '保留网页原有工具栏；映射翻页已暂停，请使用触屏。' :
                '保留网页原有工具栏，压感键由系统传递。';

            resume.addEventListener('click', revealContent, false);
            retry.addEventListener('click', open, false);
            exit.addEventListener('click', requestExit, false);
            dismiss.addEventListener('click', function (event) {
                var target = event.target;
                while (target && target !== dismiss) {
                    if (target.tagName && target.tagName.toLowerCase() === 'button') {
                        return;
                    }
                    target = target.parentNode;
                }
                if (created) {
                    event.preventDefault();
                    event.stopPropagation();
                    revealContent();
                }
            }, false);

            window.addEventListener('unload', unload, false);
            if (window.Kindle && typeof window.Kindle.use === 'function') {
                try {
                    window.Kindle.use(function (services) {
                        var manager = services && services.applicationManager;
                        if (manager && typeof manager.addEventListener === 'function') {
                            manager.addEventListener('go', go);
                            manager.addEventListener('pause', pause);
                            manager.addEventListener('unload', unload);
                        } else {
                            go();
                        }
                    });
                } catch (error) {
                    go();
                }
                // Some firmware delivers go before the listener becomes ready. An
                // idempotent local retry also handles direct WAF startup.
                if (!created) {
                    pendingGo = window.setTimeout(go, APPEARANCE_DELAY_MS);
                }
            } else {
                go();
            }
        }

        return { bind: bind, go: go, pause: pause, unload: unload };
    }

    if (typeof module === 'object' && module.exports) {
        module.exports = { createShell: createShell };
    } else {
        createShell(root, root.document, root.WereadVoyageNative).bind();
    }
}(this));

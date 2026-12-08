'use strict';

const assert = require('node:assert/strict');
const test = require('node:test');
const path = require('node:path');
const fs = require('node:fs');
const vm = require('node:vm');

const waf = path.join(__dirname, '..', 'extensions', 'weread-voyage', 'waf');
const native = require(path.join(waf, 'native-controls.js'));
const { createShell } = require(path.join(waf, 'shell.js'));

function element() {
    return {
        hidden: false,
        disabled: false,
        listeners: {},
        textContent: '',
        setAttribute(name) { if (name === 'hidden') this.hidden = true; },
        removeAttribute(name) { if (name === 'hidden') this.hidden = false; },
        addEventListener(name, listener) { this.listeners[name] = listener; },
        click() { if (!this.disabled) this.listeners.click(); }
    };
}

function session(options = {}) {
    const elements = {};
    for (const id of ['status', 'mode-note', 'resume', 'retry', 'exit', 'menu-dismiss', 'usb-help']) {
        elements[id] = element();
    }
    elements['usb-help'].hidden = true;
    const calls = [];
    const events = {};
    const timers = new Map();
    let nextTimer = 1;
    const chrome = {
        createContentWindow(url) {
            calls.push(['content', url]);
            if (options.contentFails) return false;
            if (options.loadCallbacks) this.onContentStart();
        },
        createHeader(uri, height, tiled) { calls.push(['header', uri, height, tiled]); },
        setTitleBar(center, left) { calls.push(['title', center, left]); },
        setContentWinDisplay(state) { calls.push(['display', state]); }
    };
    const window = {
        kindle: {
            chrome,
            messaging: { sendStringMessage(...args) { calls.push(['message', ...args]); } },
            appmgr: { back() { calls.push(['back']); } }
        },
        Kindle: { use(callback) {
            callback({ applicationManager: {
                addEventListener(name, handler) { events[name] = handler; }
            } });
        } },
        WereadVoyageConfig: { pagePressMode: options.mapped ? 'mapped' : 'native' },
        location: { protocol: 'file:', href: 'file:///opt/var/local/mesquite/weread/index.html' },
        setTimeout(callback, ms) {
            const id = nextTimer++;
            timers.set(id, { callback, ms });
            return id;
        },
        clearTimeout(id) { timers.delete(id); },
        addEventListener() {}
    };
    const document = { body: elements['menu-dismiss'], getElementById: id => elements[id] };
    const shell = createShell(window, document, native);
    shell.bind();
    const runTimers = () => {
        for (const [id, timer] of timers) {
            timers.delete(id);
            timer.callback();
        }
    };
    return { elements, events, calls, chrome, window, timers, runTimers };
}

test('WAF launch creates one native content window for both input modes', () => {
    const s = session({ mapped: true });
    s.events.go();
    assert.equal(s.calls.filter(c => c[0] === 'content').length, 0,
        'compatibility landing page must be visible before opening remote content');
    assert.equal(s.elements.retry.disabled, false);
    assert.equal(s.elements['usb-help'].hidden, true);
    s.elements.retry.click();
    s.events.pause();
    s.events.go();
    s.runTimers();
    assert.deepEqual(s.calls.filter(c => c[0] === 'content'), [
        ['content', 'https://ink.weread.qq.com/']
    ]);
    assert.deepEqual(s.calls.find(c => c[0] === 'header'), [
        'header', 'file:///opt/var/local/mesquite/weread/header.html', 96, true
    ]);
    assert.match(s.elements['mode-note'].textContent, /映射翻页已暂停/);
    assert.equal(s.elements.resume.disabled, false);
    assert.equal(s.elements['usb-help'].hidden, true);
    s.elements.resume.click();
    assert.deepEqual(s.calls.at(-1), ['display', 'foreground']);
    let consumed = false;
    s.elements['menu-dismiss'].listeners.click({
        target: { tagName: 'DIV' },
        preventDefault() { consumed = true; },
        stopPropagation() {}
    });
    assert.equal(consumed, true);
    assert.deepEqual(s.calls.at(-1), ['display', 'foreground']);
    s.elements.exit.click();
    assert.deepEqual(s.calls.at(-1), [
        'message', 'com.lab126.appmgrd', 'stop', 'com.github.wereadvoyage.reader'
    ]);
});

test('native controls use fixed messages and tolerate missing methods', () => {
    assert.equal(native.exit(null), false);
    assert.equal(native.canExit(null), false);
    assert.equal(native.canExit({ messaging: { sendStringMessage() {} } }), true);
    assert.equal(native.canExit({ appmgr: { back() {} } }), true);
    assert.equal(native.exit({ messaging: { sendStringMessage() { throw new Error(); } } }), false);
    assert.equal(native.back(null), false);
    assert.equal(native.back({ appmgr: { back() { throw new Error(); } } }), false);
    assert.equal(native.displayContent(undefined, false), false);
    assert.equal(native.displayContent({ chrome: { setContentWinDisplay(v) {
        assert.equal(v, 'background');
        return true;
    } } }, false), true);
});

test('local viewport scaling follows screen width and allows enlarged header text', () => {
    const document = { documentElement: { clientWidth: 800, style: {} } };
    native.applyViewportScale({ document });
    assert.equal(document.documentElement.style.fontSize, `${800 / 108}px`);
    assert.equal(native.headerHeight({ innerWidth: 1080 }), 96);
    assert.equal(native.headerHeight({ innerWidth: 800 }), 72);
    assert.equal(native.headerHeight({ innerWidth: 600 }), 54);
    assert.equal(native.headerHeight({ innerWidth: 1080, getComputedStyle() {
        return { lineHeight: '100px' };
    } }, {}), 134);
    assert.equal(native.headerHeight({ innerWidth: 600, getComputedStyle() {
        return { lineHeight: '26.39px', fontSize: '21.11px' };
    } }, {}), 54);
    assert.equal(native.headerHeight({ innerWidth: 1080, getComputedStyle() {
        return { lineHeight: '76px', fontSize: '60.8px' };
    } }, {}), 186);
});

test('initial load callback schedules a watchdog that is cancelled on completion or pause', () => {
    const s = session({ loadCallbacks: true });
    s.events.go();
    s.elements.retry.click();
    assert.equal(s.timers.size, 1);
    s.chrome.onContentProgress(1);
    assert.equal(s.timers.size, 0);
    s.chrome.onContentStart();
    assert.equal(s.timers.size, 0);

    const paused = session({ loadCallbacks: true });
    paused.events.go();
    paused.elements.retry.click();
    paused.events.pause();
    paused.runTimers();
    assert.equal(paused.calls.filter(c => c[0] === 'message').length, 0);

    const hung = session({ loadCallbacks: true });
    hung.events.go();
    hung.elements.retry.click();
    hung.runTimers();
    assert.deepEqual(hung.calls.find(c => c[0] === 'message'), [
        'message', 'com.lab126.appmgrd', 'stop', 'com.github.wereadvoyage.reader'
    ]);
});

test('unsupported and rejected native calls retain the local retry and exit controls', () => {
    const failed = session({ contentFails: true });
    failed.events.go();
    failed.elements.retry.click();
    assert.equal(failed.elements.retry.hidden, false);
    assert.equal(failed.elements.resume.disabled, true);
    assert.equal(failed.elements['usb-help'].hidden, true);
    failed.chrome.createContentWindow = () => {};
    failed.elements.retry.click();
    assert.equal(failed.elements.retry.hidden, true);

    const missing = session();
    delete missing.window.kindle.chrome;
    missing.events.go();
    assert.equal(missing.elements.retry.hidden, false);
    assert.equal(missing.elements.retry.disabled, true);
    missing.elements.exit.click();
    assert.equal(missing.calls.at(-1)[2], 'stop');

    const unavailableExit = session();
    delete unavailableExit.window.kindle.messaging;
    delete unavailableExit.window.kindle.appmgr;
    unavailableExit.events.go();
    assert.equal(unavailableExit.elements['usb-help'].hidden, false);
    unavailableExit.elements.retry.click();
    assert.equal(unavailableExit.elements['usb-help'].hidden, false);
    unavailableExit.window.kindle.appmgr = { back() {} };
    unavailableExit.events.go();
    assert.equal(unavailableExit.elements['usb-help'].hidden, true);
});

test('exit falls back to ordinary navigation if stop fails or fails to close', () => {
    const missingMessaging = session();
    delete missingMessaging.window.kindle.messaging;
    missingMessaging.events.go();
    missingMessaging.elements.exit.click();
    assert.deepEqual(missingMessaging.calls.at(-1), ['back']);
    missingMessaging.runTimers();
    assert.match(missingMessaging.elements.status.textContent, /系统主页/);
    assert.equal(missingMessaging.elements['usb-help'].hidden, false);

    const notClosed = session();
    notClosed.events.go();
    notClosed.elements.exit.click();
    assert.equal(notClosed.calls.at(-1)[0], 'message');
    notClosed.runTimers();
    assert.deepEqual(notClosed.calls.at(-1), ['back']);

    const paused = session();
    paused.events.go();
    paused.elements.exit.click();
    paused.events.pause();
    paused.runTimers();
    assert.equal(paused.calls.filter(c => c[0] === 'back').length, 0);
});

test('native header exposes its own menu and exit without the parent window', () => {
    const header = fs.readFileSync(path.join(waf, 'header.html'), 'utf8');
    assert.match(header, /<button id="exit"[^>]*aria-label="退出阅读"/);
    assert.match(header, /<span class="header-exit-label"><span class="header-exit-word">退出<\/span><span class="header-exit-word">阅读<\/span><\/span>/);
    const calls = [];
    const controls = { status: element(), exit: element(), 'back-menu': element() };
    const localWindow = {
        document: { getElementById: id => controls[id] },
        kindle: {
            chrome: { setContentWinDisplay(state) { calls.push(['content', state]); } },
            messaging: { sendStringMessage(...args) { calls.push(['message', ...args]); } }
        },
        setTimeout() { return 1; },
        clearTimeout() {},
        addEventListener() {}
    };
    vm.runInNewContext(fs.readFileSync(path.join(waf, 'native-controls.js'), 'utf8'), localWindow);
    vm.runInNewContext(fs.readFileSync(path.join(waf, 'native-header.js'), 'utf8'), localWindow);
    controls['back-menu'].click();
    controls.exit.click();
    assert.deepEqual(calls, [
        ['content', 'background'],
        ['message', 'com.lab126.appmgrd', 'stop', 'com.github.wereadvoyage.reader']
    ]);
});

test('visible compatibility and error pages explain the USB recovery route', () => {
    for (const file of ['index.html', 'error.html']) {
        const markup = fs.readFileSync(path.join(waf, file), 'utf8');
        assert.match(markup, /extensions\/weread-voyage\//);
        assert.match(markup, /exit\.request/);
        assert.match(markup, /安全弹出/);
        assert.match(markup, /系统主页/);
        assert.match(markup, /id="usb-help"[^>]*hidden/);
    }
});

test('independent error page reveals USB help when local exit is unavailable', () => {
    const controls = { status: element(), exit: element(), 'usb-help': element() };
    controls['usb-help'].hidden = true;
    const localWindow = {
        document: { getElementById: id => controls[id] },
        kindle: { messaging: { sendStringMessage() { return false; } } },
        setTimeout() { return 1; },
        clearTimeout() {},
        addEventListener() {}
    };
    vm.runInNewContext(fs.readFileSync(path.join(waf, 'native-controls.js'), 'utf8'), localWindow);
    vm.runInNewContext(fs.readFileSync(path.join(waf, 'native-header.js'), 'utf8'), localWindow);
    assert.equal(controls['usb-help'].hidden, true);
    controls.exit.click();
    assert.equal(controls['usb-help'].hidden, false);
    assert.match(controls.status.textContent, /系统主页/);
});

test('WAF manifest requests private persistent app cookies without Amazon tokens', () => {
    const config = fs.readFileSync(path.join(waf, 'config.xml'), 'utf8');
    assert.match(config, /<widget id="com\.github\.wereadvoyage\.reader"/);
    assert.match(config, /key="persistent" value="true"/);
    assert.match(config, /key="useDeviceCookies" value="false"/);
    assert.match(config, /key="useAccessToken" value="false"/);
    assert.match(config, /key="usePrivateCookies" value="false"/);
    assert.doesNotMatch(config, /<kindle:permission /);
});

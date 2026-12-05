'use strict';

const assert = require('node:assert/strict');
const test = require('node:test');
const path = require('node:path');
const fs = require('node:fs');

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
    for (const id of ['status', 'mode-note', 'more', 'resume', 'retry', 'exit', 'menu-dismiss']) {
        elements[id] = element();
    }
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
            messaging: { sendStringMessage(...args) { calls.push(['message', ...args]); } }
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
    s.events.pause();
    s.events.go();
    s.runTimers();
    assert.deepEqual(s.calls.filter(c => c[0] === 'content'), [
        ['content', 'https://ink.weread.qq.com/']
    ]);
    assert.deepEqual(s.calls.find(c => c[0] === 'header'), [
        'header', 'file:///opt/var/local/mesquite/weread/header.html', 40, true
    ]);
    assert.match(s.elements['mode-note'].textContent, /映射翻页已暂停/);
    assert.equal(s.elements.more.disabled, false);
    s.elements.more.click();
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
    assert.equal(native.exit({ messaging: { sendStringMessage() { throw new Error(); } } }), false);
    assert.equal(native.displayContent(undefined, false), false);
    assert.equal(native.displayContent({ chrome: { setContentWinDisplay(v) {
        assert.equal(v, 'background');
        return true;
    } } }, false), true);
});

test('initial load callback schedules a watchdog that is cancelled on completion or pause', () => {
    const s = session({ loadCallbacks: true });
    s.events.go();
    assert.equal(s.timers.size, 1);
    s.chrome.onContentProgress(1);
    assert.equal(s.timers.size, 0);
    s.chrome.onContentStart();
    assert.equal(s.timers.size, 0);

    const paused = session({ loadCallbacks: true });
    paused.events.go();
    paused.events.pause();
    paused.runTimers();
    assert.equal(paused.calls.filter(c => c[0] === 'message').length, 0);

    const hung = session({ loadCallbacks: true });
    hung.events.go();
    hung.runTimers();
    assert.deepEqual(hung.calls.at(-1), [
        'message', 'com.lab126.appmgrd', 'stop', 'com.github.wereadvoyage.reader'
    ]);
});

test('unsupported and rejected native calls retain the local retry and exit controls', () => {
    const failed = session({ contentFails: true });
    failed.events.go();
    assert.equal(failed.elements.retry.hidden, false);
    assert.equal(failed.elements.resume.disabled, true);
    failed.chrome.createContentWindow = () => {};
    failed.elements.retry.click();
    assert.equal(failed.elements.retry.hidden, true);

    const missing = session();
    delete missing.window.kindle.chrome;
    missing.events.go();
    assert.equal(missing.elements.retry.hidden, false);
    missing.elements.exit.click();
    assert.equal(missing.calls.at(-1)[2], 'stop');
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

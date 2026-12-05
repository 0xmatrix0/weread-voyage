/*
 * Run with node --test tests/test_adapter.js. The fixture models only the
 * old-WebKit DOM operations used by the adapter, including dynamic CSS bounds.
 */
"use strict";

const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const test = require("node:test");
const vm = require("node:vm");

const waf = path.join(__dirname, "..", "extensions", "weread-voyage", "waf");

function load(script, clock) {
    const context = {window: {}, Date: {now: clock || Date.now}};
    vm.runInNewContext(fs.readFileSync(path.join(waf, script), "utf8"), context);
    return context.window;
}

class Style {
    constructor() {
        this.values = {};
        this.priorities = {};
    }

    getPropertyValue(property) {
        return this.values[property] || "";
    }

    getPropertyPriority(property) {
        return this.priorities[property] || "";
    }

    setProperty(property, value, priority) {
        this.values[property] = value;
        this.priorities[property] = priority || "";
    }

    removeProperty(property) {
        delete this.values[property];
        delete this.priorities[property];
    }
}

class Element {
    constructor(document, name, attributes, bounds, computed) {
        this.ownerDocument = document;
        this.tagName = name.toUpperCase();
        this.nodeType = 1;
        this.attributes = attributes || {};
        this.style = new Style();
        this.baseStyle = computed || {};
        this.bounds = bounds || [0, 0, 768, 1024];
        this.children = [];
        this.parentNode = null;
        this.textContent = "";
        this.clicks = 0;
    }

    getAttribute(name) {
        return this.hasAttribute(name) ? this.attributes[name] : null;
    }

    hasAttribute(name) {
        return Object.hasOwn(this.attributes, name);
    }

    append(element) {
        element.parentNode = this;
        this.children.push(element);
        return element;
    }

    remove(element) {
        this.children.splice(this.children.indexOf(element), 1);
        element.parentNode = null;
    }

    contains(element) {
        return element === this || this.children.some(child => child.contains(element));
    }

    getElementsByTagName(tag) {
        return this.children.flatMap(child => [
            ...(tag === "*" || child.tagName.toLowerCase() === tag ? [child] : []),
            ...child.getElementsByTagName(tag)
        ]);
    }

    getBoundingClientRect() {
        let node = this;
        while (node) {
            if (node.style.getPropertyValue("display") === "none" || node.baseStyle.display === "none") {
                return {left: 0, top: 0, right: 0, bottom: 0};
            }
            node = node.parentNode;
        }
        const [left, top, right, bottom] = typeof this.bounds === "function" ?
            this.bounds() : this.bounds;
        return {left, top, right, bottom};
    }

    click() {
        this.ownerDocument.emit("click", {target: this});
        this.clicks += 1;
        if (this.onclick) {
            this.onclick();
        }
    }
}

class EventTarget {
    constructor() {
        this.listeners = {};
    }

    addEventListener(type, listener) {
        (this.listeners[type] ||= []).push(listener);
    }

    removeEventListener(type, listener) {
        this.listeners[type] = (this.listeners[type] || []).filter(callback => callback !== listener);
    }

    emit(type, event) {
        for (const listener of this.listeners[type] || []) {
            listener(event);
        }
    }
}

function matches(element, selector) {
    if (!selector.startsWith("[")) {
        return element.tagName.toLowerCase() === selector;
    }
    const [, attribute, operator, value] = /^\[([\w-]+)(\*?=)'([^']*)'\]$/.exec(selector);
    const actual = element.getAttribute(attribute) || "";
    return operator === "*=" ? actual.includes(value) : actual === value;
}

function fixture(layoutMode = "anchored", generic = false) {
    const document = new EventTarget();
    document.location = {href: "https://ink.weread.qq.com/reader/test-a"};
    document.selection = {rangeCount: 0};
    document.getSelection = () => document.selection;
    document.createEvent = () => ({initUIEvent() {}});
    document.defaultView = {
        innerWidth: 768,
        innerHeight: 1024,
        dispatchEvent() {},
        getComputedStyle(element) {
            const css = property => element.style.getPropertyValue(property) ||
                element.baseStyle[property] || "";
            return {
                display: css("display") || "block",
                visibility: css("visibility") || "visible",
                cursor: css("cursor") || "auto",
                position: css("position") || "static",
                paddingBottom: css("padding-bottom") || "0px",
                bottom: css("bottom") || "auto"
            };
        }
    };
    document.documentElement = new Element(document, "html");
    document.body = document.documentElement.append(new Element(document, "body"));
    document.activeElement = document.body;
    document.queries = 0;
    document.querySelectorAll = selectors => {
        document.queries += 1;
        return document.documentElement.getElementsByTagName("*")
            .filter(element => selectors.split(",").some(selector => matches(element, selector)));
    };

    const region = document.body.append(new Element(document, generic ? "div" : "main",
        generic ? {} : {class: "readerContent"},
        () => [0, 0, 768, layoutMode === "anchored" ?
            1024 - Number.parseFloat(document.defaultView.getComputedStyle(region).bottom) :
            (layoutMode === "overlaid" ? 1024 : 974)], {position: "absolute"}));
    region.style.setProperty("bottom", "50px", "important");
    const toolbar = document.body.append(new Element(document, generic ? "div" : "footer",
        generic ? {} : {class: "readerToolbar"},
        [0, 974, 768, 1024], {position: "fixed"}));
    const controls = {};
    [
        ["bookshelf", "书架"],
        ["contents", "目录"],
        ["previous", "上一页"],
        ["next", "下一页"],
        ["font", "字体"]
    ].forEach(([action, label], index) => {
        const bounds = [index * 100, 974, index * 100 + 100, 1024];
        if (generic) {
            const wrapper = toolbar.append(new Element(document, "div", {}, bounds));
            controls[action] = wrapper.append(new Element(document, "span", {}, bounds));
            controls[action].textContent = label;
        } else {
            controls[action] = toolbar.append(new Element(document, "button", {"aria-label": label}, bounds));
        }
    });
    if (generic) {
        document.elementFromPoint = (x, y) => document.body.getElementsByTagName("*").reverse()
            .find(element => {
                const box = element.getBoundingClientRect();
                return x >= box.left && x < box.right && y >= box.top && y < box.bottom;
            }) || document.body;
    }

    let time = 0;
    const statuses = [];
    const adapter = load("reader-adapter.js", () => time).WereadReader.create(document, {
        onStatus: status => statuses.push(status)
    });
    return {document, region, toolbar, controls, adapter, statuses,
        advance(ms) { time += ms; }};
}

test("recognizes the reading tools and releases their reserved area; More is temporary", () => {
    const item = fixture();
    const {adapter, region, toolbar, controls, document} = item;
    assert.equal(adapter.refresh().reason, "toolbar-folded");
    assert.equal(adapter.isReading(), true);
    assert.equal(toolbar.style.getPropertyValue("display"), "none");
    assert.equal(region.style.getPropertyValue("bottom"), "0px");
    assert.equal(adapter.turnPage("next"), true);
    assert.equal(controls.next.clicks, 1);
    assert.equal(adapter.bookshelf(), true);
    assert.equal(adapter.contents(), true);
    assert.equal(controls.bookshelf.clicks, 1);
    assert.equal(controls.contents.clicks, 1);

    assert.equal(adapter.showToolbar(), true);
    assert.equal(adapter.isToolbarShown(), true);
    assert.equal(adapter.refresh().canPageTurn, false);
    assert.equal(adapter.canTurnPage(), false);
    assert.equal(adapter.turnPage("next"), false);
    assert.equal(toolbar.style.getPropertyValue("display"), "");
    assert.equal(region.style.getPropertyValue("bottom"), "50px");
    const popup = document.body.append(new Element(document, "div", {role: "dialog"}, [0, 100, 700, 800]));
    controls.font.click();
    item.advance(500);
    assert.equal(adapter.refresh().toolbarVisible, true);
    assert.equal(adapter.turnPage("next"), false);
    document.body.remove(popup);
    assert.equal(adapter.refresh().reason, "toolbar-folded");
    assert.equal(adapter.isToolbarShown(), false);
    assert.equal(adapter.canTurnPage(), true);

    adapter.dispose();
    assert.equal(region.style.getPropertyValue("bottom"), "50px");
    assert.equal(region.style.getPropertyPriority("bottom"), "important");
    assert.equal(toolbar.style.getPropertyValue("display"), "");
    assert.equal(adapter.turnPage("next"), false);
});

test("keeps the official toolbar when layout cannot be reclaimed", () => {
    const {adapter, toolbar, region, controls, statuses} = fixture("static");
    const first = adapter.refresh();
    assert.equal(first.recognized, true);
    assert.equal(first.reason, "layout-unconfirmed");
    assert.equal(first.toolbarVisible, true);
    assert.equal(toolbar.style.getPropertyValue("display"), "");
    assert.equal(region.style.getPropertyValue("bottom"), "50px");
    adapter.refresh();
    assert.equal(statuses.length, 1);
    assert.equal(adapter.turnPage("previous"), true);
    assert.equal(controls.previous.clicks, 1);
});

test("can fold a floating toolbar when the reading region already covers the screen", () => {
    const {adapter, toolbar, region} = fixture("overlaid");
    assert.equal(adapter.refresh().reason, "toolbar-folded");
    assert.equal(toolbar.style.getPropertyValue("display"), "none");
    assert.equal(region.style.getPropertyValue("bottom"), "50px");
});

test("keeps partial controls independent and preserves the official toolbar", () => {
    for (const missing of ["missing", "hidden", "ambiguous"]) {
        const {adapter, toolbar, controls, document} = fixture();
        if (missing === "missing") {
            toolbar.remove(controls.contents);
        } else if (missing === "hidden") {
            controls.contents.style.setProperty("display", "none");
        } else {
            toolbar.append(new Element(document, "button", {"title": "目录"}, [600, 974, 710, 1024]));
        }
        const state = adapter.refresh();
        assert.equal(state.recognized, true);
        assert.equal(state.reason, "controls-incomplete");
        assert.equal(state.canBookshelf, true);
        assert.equal(state.canContents, false);
        assert.equal(state.canPageTurn, true);
        assert.equal(toolbar.style.getPropertyValue("display"), "");
        assert.equal(adapter.bookshelf(), true);
        assert.equal(adapter.contents(), false);
        assert.equal(adapter.turnPage("next"), true);
        assert.equal(controls.next.clicks, 1);
    }
});

test("recognizes plain nested div/span labels in a bottom group with no role or class", () => {
    const {adapter, toolbar, region, controls} = fixture("anchored", true);
    const state = adapter.refresh();
    assert.equal(state.recognition, "geometry");
    assert.equal(state.matchedControls, 5);
    assert.equal(state.reason, "toolbar-folded");
    assert.equal(toolbar.style.getPropertyValue("display"), "none");
    assert.equal(region.style.getPropertyValue("bottom"), "0px");
    assert.equal(adapter.bookshelf(), true);
    assert.equal(adapter.contents(), true);
    assert.equal(adapter.turnPage("next"), true);
    assert.equal(adapter.turnPage("previous"), true);
    assert.equal(controls.next.clicks, 1);
    assert.equal(controls.previous.clicks, 1);
    assert.equal(adapter.showToolbar(), true);
    assert.equal(adapter.hideToolbar(), true);
});

test("maps confirmed generic controls with unreclaimable or absent layout and rejects disabled targets", () => {
    const {adapter, toolbar, controls, region, document} = fixture("static", true);
    assert.equal(adapter.refresh().reason, "layout-unconfirmed");
    assert.equal(adapter.canTurnPage(), true);
    assert.equal(toolbar.style.getPropertyValue("display"), "");
    controls.next.parentNode.attributes.class = "nextDisabled";
    assert.equal(adapter.turnPage("next"), false);
    assert.equal(adapter.turnPage("previous"), true);
    document.body.remove(region);
    assert.equal(adapter.turnPage("previous"), true);
    assert.equal(adapter.contents(), true);
});

test("a missing direction or bookshelf leaves other identified controls available", () => {
    const {adapter, toolbar, controls} = fixture();
    toolbar.remove(controls.bookshelf);
    toolbar.remove(controls.next);
    const state = adapter.refresh();
    assert.equal(state.recognized, true);
    assert.equal(state.canBookshelf, false);
    assert.equal(state.canContents, true);
    assert.equal(state.canPageTurn, true);
    assert.equal(adapter.bookshelf(), false);
    assert.equal(adapter.contents(), true);
    assert.equal(adapter.turnPage("next"), false);
    assert.equal(adapter.turnPage("previous"), true);
});

test("shelf pagination and a login route cannot be mistaken for a reading group", () => {
    const {adapter, toolbar, controls, document} = fixture();
    toolbar.remove(controls.contents);
    toolbar.remove(controls.font);
    assert.equal(adapter.refresh().recognized, false);
    assert.equal(adapter.turnPage("next"), false);
    toolbar.append(controls.contents);
    toolbar.append(controls.font);
    document.location.href = "https://weread.qq.com/wrwebsimplenjlogic/login";
    assert.equal(adapter.refresh(true).recognized, false);
    assert.equal(adapter.turnPage("next"), false);
});

test("retains original styles when the page changes and rediscovers the replaced toolbar", () => {
    const {adapter, toolbar, region, document, controls} = fixture();
    adapter.refresh();
    toolbar.style.setProperty("display", "none"); // Site's own newly applied style.
    adapter.refresh();
    assert.equal(adapter.isReading(), false);
    assert.equal(toolbar.style.getPropertyPriority("display"), "");
    assert.equal(region.style.getPropertyValue("bottom"), "50px");

    document.body.remove(toolbar);
    document.location.href = "https://ink.weread.qq.com/home";
    assert.equal(adapter.refresh().recognized, false);
    assert.equal(adapter.turnPage("next"), false);
    assert.equal(controls.next.clicks, 0);

    document.location.href = "https://ink.weread.qq.com/reader/test-b";
    const replacement = document.body.append(new Element(document, "footer", {class: "readerToolbar"},
        [0, 974, 768, 1024], {position: "fixed"}));
    ["书架", "目录", "上一页", "下一页"].forEach((name, index) => {
        const button = replacement.append(new Element(document, "button", {}, [index * 120, 974, index * 120 + 100, 1024]));
        button.textContent = name;
    });
    assert.equal(adapter.refresh().reason, "toolbar-folded");
    assert.equal(adapter.turnPage("next"), true);
    assert.equal(replacement.children[3].clicks, 1);
    assert.equal(controls.next.clicks, 0);
});

test("protects disabled navigation, editing, selected text and modal interactions", () => {
    const {document, controls, adapter, toolbar} = fixture();
    controls.next.disabled = true;
    assert.equal(adapter.refresh().recognized, true);
    assert.equal(adapter.turnPage("next"), false);
    assert.equal(adapter.turnPage("previous"), true);
    const editor = document.body.append(new Element(document, "textarea"));
    document.activeElement = editor;
    assert.equal(adapter.hasOverlay(), true);
    assert.equal(adapter.turnPage("previous"), false);
    assert.equal(adapter.showToolbar(), false);

    document.activeElement = document.body;
    document.selection = {rangeCount: 1, isCollapsed: false};
    assert.equal(adapter.hasOverlay(), true);
    assert.equal(adapter.turnPage("previous"), false);

    document.selection = {rangeCount: 0};
    const modal = document.body.append(new Element(document, "div", {class: "readerModal"}));
    assert.equal(adapter.turnPage("previous"), false);
    modal.style.setProperty("display", "none");
    assert.equal(adapter.turnPage("previous"), true);
    assert.equal(controls.previous.clicks, 2);
    assert.equal(toolbar.style.getPropertyValue("display"), "none");
});

test("withdraws the fold independently of confirmed actions when layout changes", () => {
    const {document, region, toolbar, adapter} = fixture();
    assert.equal(adapter.refresh().reason, "toolbar-folded");
    document.body.remove(region);
    const state = adapter.refresh();
    assert.equal(state.reason, "layout-unconfirmed");
    assert.equal(state.toolbarVisible, true);
    assert.equal(state.canPageTurn, true);
    assert.equal(adapter.turnPage("next"), true);
    assert.equal(toolbar.style.getPropertyValue("display"), "");
});

test("polling reuses validated nodes and periodically checks for replaced or ambiguous controls", () => {
    const {document, toolbar, adapter, advance} = fixture();
    adapter.refresh();
    const queries = document.queries;
    for (let i = 0; i < 3; i += 1) {
        advance(200);
        adapter.refresh();
    }
    assert.equal(document.queries, queries);
    toolbar.append(new Element(document, "button", {title: "目录"}, [600, 974, 700, 1024]));
    advance(1000);
    const state = adapter.refresh();
    assert.equal(state.recognized, true);
    assert.equal(state.canContents, false);
    assert.equal(state.reason, "controls-incomplete");
    assert.equal(toolbar.style.getPropertyValue("display"), "");
});

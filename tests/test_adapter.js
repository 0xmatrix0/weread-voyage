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

    setAttribute(name, value) {
        this.attributes[name] = value;
    }

    removeAttribute(name) {
        delete this.attributes[name];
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

function fixture(layoutMode = "anchored", generic = false, options = {}) {
    const document = new EventTarget();
    document.location = {href: "https://ink.weread.qq.com/reader/test-a"};
    document.selection = {rangeCount: 0};
    document.resizeEvents = 0;
    document.getSelection = () => document.selection;
    document.createEvent = () => ({initUIEvent() {}});
    document.defaultView = {
        innerWidth: 768,
        innerHeight: 1024,
        dispatchEvent() { document.resizeEvents += 1; },
        getComputedStyle(element) {
            const css = property => element.style.getPropertyValue(property) ||
                element.baseStyle[property] || "";
            let visibility = "";
            let ancestor = element;
            while (ancestor && !visibility) {
                visibility = ancestor.style.getPropertyValue("visibility") || ancestor.baseStyle.visibility || "";
                ancestor = ancestor.parentNode;
            }
            return {
                display: css("display") || "block",
                visibility: visibility || "visible",
                cursor: css("cursor") || "auto",
                position: css("position") || "static",
                backgroundImage: css("background-image") || "none",
                paddingBottom: css("padding-bottom") || "0px",
                bottom: css("bottom") || "auto"
            };
        }
    };
    document.documentElement = new Element(document, "html");
    document.body = document.documentElement.append(new Element(document, "body"));
    document.activeElement = document.body;
    document.queries = 0;
    document.discoveryQueries = 0;
    document.querySelectorAll = selectors => {
        document.queries += 1;
        if (selectors.includes("footer")) document.discoveryQueries += 1;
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
                return document.defaultView.getComputedStyle(element).visibility === "visible" &&
                    x >= box.left && x < box.right && y >= box.top && y < box.bottom;
            }) || document.body;
    }

    let time = 0;
    const statuses = [];
    const adapter = load("reader-adapter.js", () => time).WereadReader.create(document, {
        onStatus: status => statuses.push(status),
        ...options
    });
    return {document, region, toolbar, controls, adapter, statuses,
        advance(ms) { time += ms; }};
}

function visibility(element) {
    return element.ownerDocument.defaultView.getComputedStyle(element).visibility;
}

function assertControls(controlMap, value) {
    for (const control of Object.values(controlMap)) {
        assert.equal(visibility(control), value);
    }
}

test("keeps official controls by default and hides only verified tools after explicit request", () => {
    const {adapter, region, toolbar, controls, document} = fixture();
    const bounds = region.getBoundingClientRect();
    const barBounds = toolbar.getBoundingClientRect();
    const originalStyle = {...region.style.values};
    assert.equal(adapter.refresh().reason, "toolbar-shown");
    assert.equal(adapter.isOriginalLayout(), true);
    assertControls(controls, "visible");
    assert.equal(adapter.turnPage("next"), true);
    assert.equal(adapter.hideToolbar(), true);
    assert.equal(adapter.isReading(), true);
    assert.equal(adapter.isToolbarShown(), false);
    assertControls(controls, "hidden");
    assert.deepEqual(region.getBoundingClientRect(), bounds);
    assert.deepEqual(toolbar.getBoundingClientRect(), barBounds);
    assert.deepEqual(region.style.values, originalStyle);
    assert.deepEqual(toolbar.style.values, {});
    assert.equal(document.resizeEvents, 0);
    assert.equal(adapter.turnPage("next"), true);
    assert.equal(adapter.bookshelf(), true);
    assert.equal(adapter.contents(), true);
    assert.equal(controls.next.clicks, 2);
    assert.equal(controls.bookshelf.clicks, 1);
    assert.equal(controls.contents.clicks, 1);
    adapter.dispose();
    assertControls(controls, "visible");
    assert.deepEqual(region.getBoundingClientRect(), bounds);
    assert.equal(document.resizeEvents, 0);
    assert.equal(adapter.turnPage("next"), false);
});

test("explicit restoration keeps the original layout while PagePress continues to turn pages", () => {
    const {adapter, region, controls, document, advance} = fixture();
    adapter.refresh();
    assert.equal(adapter.hideToolbar(), true);
    assert.equal(adapter.showToolbar(), true);
    assert.equal(adapter.isOriginalLayout(), true);
    assert.equal(adapter.isToolbarShown(), true);
    assertControls(controls, "visible");
    assert.equal(adapter.refresh().canPageTurn, true);
    assert.equal(adapter.canTurnPage(), true);
    assert.equal(adapter.turnPage("next"), true);
    assert.equal(controls.next.clicks, 1);
    controls.font.click();
    advance(1000);
    assert.equal(adapter.refresh().reason, "toolbar-shown");
    assertControls(controls, "visible");
    assert.equal(adapter.hideToolbar(), true);
    assert.equal(adapter.isOriginalLayout(), false);
    assertControls(controls, "hidden");
    assert.equal(adapter.turnPage("next"), true);
    assert.equal(controls.next.clicks, 2);
    assert.equal(region.style.getPropertyValue("bottom"), "50px");
    assert.equal(document.resizeEvents, 0);
});

test("preserves the entire official toolbar when a matched group mixes a drawing layer", () => {
    const {adapter, toolbar, region, controls, document} = fixture("static", true);
    const canvas = controls.next.parentNode.append(new Element(document, "canvas", {}, [310, 978, 390, 1010]));
    const line = toolbar.append(new Element(document, "div", {}, [0, 975, 160, 998]));
    line.textContent = "合成文档中的一行文字";
    const first = adapter.refresh();
    assert.equal(first.recognized, true);
    assert.equal(first.reason, "toolbar-shown");
    assert.equal(first.toolbarVisible, true);
    assert.equal(first.canPageTurn, true);
    assert.equal(adapter.hideToolbar(), false);
    assert.equal(adapter.isOriginalLayout(), true);
    assertControls(controls, "visible");
    assert.equal(visibility(canvas), "visible");
    assert.equal(visibility(line), "visible");
    assert.equal(toolbar.style.getPropertyValue("display"), "");
    assert.equal(region.style.getPropertyValue("bottom"), "50px");
    assert.equal(adapter.turnPage("previous"), true);
    assert.equal(controls.previous.clicks, 1);
    assert.equal(document.resizeEvents, 0);
});

test("hides only complete anonymous control slots and preserves their hit-test geometry", () => {
    const {adapter, toolbar, region, controls, document} = fixture("anchored", true);
    const bounds = toolbar.getBoundingClientRect();
    const state = adapter.refresh();
    assert.equal(state.recognition, "geometry");
    assert.equal(state.matchedControls, 5);
    assert.equal(state.reason, "toolbar-shown");
    assert.equal(adapter.hideToolbar(), true);
    assertControls(controls, "hidden");
    for (const control of Object.values(controls)) {
        assert.equal(control.parentNode.style.getPropertyValue("visibility"), "hidden");
    }
    assert.deepEqual(toolbar.getBoundingClientRect(), bounds);
    assert.equal(region.style.getPropertyValue("bottom"), "50px");
    assert.equal(toolbar.style.getPropertyValue("visibility"), "");
    const hit = document.elementFromPoint(305, 985);
    assert.equal(controls.next.parentNode.contains(hit), false);
    assert.equal(adapter.bookshelf(), true);
    assert.equal(adapter.contents(), true);
    assert.equal(adapter.turnPage("next"), true);
    assert.equal(adapter.turnPage("previous"), true);
    assert.equal(controls.next.clicks, 1);
    assert.equal(controls.previous.clicks, 1);
    assert.equal(adapter.showToolbar(), true);
    assertControls(controls, "visible");
    assert.equal(adapter.hideToolbar(), true);
    assertControls(controls, "hidden");
});

test("visibility overrides in tool descendants make visual hiding unsafe", () => {
    const {adapter, controls} = fixture("static", true);
    controls.next.style.setProperty("visibility", "visible", "important");
    assert.equal(adapter.refresh().reason, "toolbar-shown");
    assert.equal(adapter.hideToolbar(), false);
    assert.equal(adapter.isOriginalLayout(), true);
    assertControls(controls, "visible");
    assert.equal(adapter.canTurnPage(), true);
    assert.equal(adapter.turnPage("next"), true);
});

test("keeps partial controls independent and preserves the official toolbar", () => {
    for (const missing of ["missing", "hidden", "ambiguous"]) {
        const {adapter, toolbar, controls, document} = fixture();
        if (missing === "missing") {
            toolbar.remove(controls.contents);
        } else if (missing === "hidden") {
            controls.contents.style.setProperty("display", "none");
        } else {
            toolbar.append(new Element(document, "button", {title: "目录"}, [600, 974, 710, 1024]));
        }
        const state = adapter.refresh();
        assert.equal(state.recognized, true);
        assert.equal(state.reason, "controls-incomplete");
        assert.equal(state.canBookshelf, true);
        assert.equal(state.canContents, false);
        assert.equal(state.canPageTurn, true);
        assert.equal(visibility(controls.next), "visible");
        assert.equal(adapter.bookshelf(), true);
        assert.equal(adapter.contents(), false);
        assert.equal(adapter.turnPage("next"), true);
        assert.equal(controls.next.clicks, 1);
    }
});

test("disabled or absent navigation leaves other identified actions available", () => {
    const {adapter, toolbar, controls} = fixture();
    toolbar.remove(controls.bookshelf);
    controls.next.disabled = true;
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
    assert.equal(adapter.restoreOriginalLayout(), true);
    assert.equal(adapter.isOriginalLayout(), true);
});

test("original-layout preference survives replaced controls and routes", () => {
    const {adapter, toolbar, controls, document} = fixture();
    controls.previous.style.setProperty("visibility", "visible", "important");
    adapter.refresh();
    assert.equal(adapter.hideToolbar(), true);
    assert.equal(visibility(controls.previous), "hidden");
    assert.equal(adapter.restoreOriginalLayout(), true);
    assert.equal(controls.previous.style.getPropertyValue("visibility"), "visible");
    assert.equal(controls.previous.style.getPropertyPriority("visibility"), "important");
    document.body.remove(toolbar);
    document.location.href = "https://ink.weread.qq.com/home";
    assert.equal(adapter.refresh().recognized, false);
    assert.equal(adapter.isOriginalLayout(), true);
    document.location.href = "https://ink.weread.qq.com/reader/test-b";
    document.body.append(toolbar);
    assert.equal(adapter.refresh().reason, "toolbar-shown");
    assertControls(controls, "visible");
    assert.equal(adapter.turnPage("next"), true);
    assert.equal(adapter.isOriginalLayout(), true);
    assert.equal(adapter.setOriginalLayout(false), true);
    assertControls(controls, "hidden");
});

test("official layout can be selected at initialization and restored over active dialogs", () => {
    const {adapter, controls, document} = fixture("anchored", false, {originalLayout: true});
    assert.equal(adapter.refresh().reason, "toolbar-shown");
    assertControls(controls, "visible");
    assert.equal(adapter.turnPage("next"), true);
    assert.equal(adapter.hideToolbar(), true);
    assertControls(controls, "hidden");
    const modal = document.body.append(new Element(document, "div", {role: "dialog"}));
    adapter.refresh();
    assert.equal(adapter.isOriginalLayout(), true);
    assert.equal(adapter.restoreOriginalLayout(), true);
    assertControls(controls, "visible");
    assert.equal(adapter.hasOverlay(), true);
    assert.equal(adapter.turnPage("next"), false);
    document.body.remove(modal);
    assert.equal(adapter.turnPage("next"), true);
    assertControls(controls, "visible");
});

test("protects disabled navigation, editing, selection and modal interactions in either mode", () => {
    const {document, controls, adapter} = fixture();
    controls.next.disabled = true;
    assert.equal(adapter.refresh().recognized, true);
    assert.equal(adapter.turnPage("next"), false);
    assert.equal(adapter.turnPage("previous"), true);
    for (const original of [false, true]) {
        adapter.setOriginalLayout(original);
        const editor = document.body.append(new Element(document, "textarea"));
        document.activeElement = editor;
        assert.equal(adapter.hasOverlay(), true);
        assert.equal(adapter.canTurnPage(), false);
        assert.equal(adapter.turnPage("previous"), false);
        document.activeElement = document.body;
        document.selection = {rangeCount: 1, isCollapsed: false};
        assert.equal(adapter.hasOverlay(), true);
        assert.equal(adapter.turnPage("previous"), false);
        document.selection = {rangeCount: 0};
        const modal = document.body.append(new Element(document, "div", {class: "readerModal"}));
        assert.equal(adapter.turnPage("previous"), false);
        modal.style.setProperty("display", "none");
        assert.equal(adapter.turnPage("previous"), true);
        document.body.remove(modal);
        document.body.remove(editor);
    }
    assert.equal(controls.previous.clicks, 3);
});

test("restores former hidden control styles when the website changes its subtree", () => {
    const {adapter, toolbar, controls, document} = fixture("anchored", true);
    assert.equal(adapter.refresh().reason, "toolbar-shown");
    assert.equal(adapter.hideToolbar(), true);
    const draw = controls.next.parentNode.append(new Element(document, "canvas", {}, [305, 975, 380, 1012]));
    const state = adapter.refresh();
    assert.equal(state.reason, "toolbar-shown");
    assert.equal(adapter.isOriginalLayout(), true);
    assertControls(controls, "visible");
    assert.equal(visibility(draw), "visible");
    assert.equal(adapter.turnPage("next"), true);
    assert.equal(toolbar.style.getPropertyValue("visibility"), "");
});

test("website-hidden controls stay hidden and later reappear only when the site chooses", () => {
    const {adapter, toolbar, controls, document, advance} = fixture();
    assert.equal(adapter.refresh().reason, "toolbar-shown");
    toolbar.style.setProperty("display", "none");
    assert.equal(adapter.refresh().recognized, false);
    assert.equal(adapter.restoreOriginalLayout(), true);
    assert.equal(toolbar.style.getPropertyValue("display"), "none");
    assert.equal(adapter.hideToolbar(), false);
    advance(2000);
    adapter.refresh();
    assert.equal(toolbar.style.getPropertyValue("display"), "none");
    assert.equal(adapter.turnPage("next"), false);
    toolbar.style.removeProperty("display");
    advance(2000);
    assert.equal(adapter.refresh().reason, "toolbar-shown");
    assertControls(controls, "visible");
    assert.equal(adapter.turnPage("next"), true);
    assert.equal(document.resizeEvents, 0);
});

test("explicit visual hide is not replayed after a route change or a panel", () => {
    const {adapter, toolbar, controls, document, advance} = fixture("anchored", true);
    assert.equal(adapter.hideToolbar(), true);
    assertControls(controls, "hidden");
    const panel = document.body.append(new Element(document, "div", {role: "dialog"}));
    adapter.refresh();
    assert.equal(adapter.isOriginalLayout(), true);
    assertControls(controls, "visible");
    document.body.remove(panel);
    advance(2000);
    assert.equal(adapter.refresh().reason, "toolbar-shown");
    assert.equal(adapter.turnPage("previous"), true);
    assertControls(controls, "visible");
    assert.equal(adapter.hideToolbar(), true);
    document.location.href = "https://weread.qq.com/reader/test-b";
    assert.equal(adapter.refresh().reason, "toolbar-shown");
    assert.equal(adapter.isOriginalLayout(), true);
    assertControls(controls, "visible");
    assert.equal(toolbar.style.getPropertyValue("visibility"), "");
});

test("polling reuses discovered toolbar nodes and checks for new ambiguous controls", () => {
    const {document, toolbar, adapter, advance} = fixture();
    adapter.refresh();
    const queries = document.discoveryQueries;
    for (let i = 0; i < 3; i += 1) {
        advance(200);
        adapter.refresh();
    }
    assert.equal(adapter.turnPage("next"), true);
    advance(2000);
    adapter.refresh();
    assert.equal(document.discoveryQueries, queries);
    toolbar.append(new Element(document, "button", {title: "目录"}, [600, 974, 700, 1024]));
    advance(1600);
    const state = adapter.refresh();
    assert.equal(state.recognized, true);
    assert.equal(state.canContents, false);
    assert.equal(state.reason, "controls-incomplete");
    assert.equal(toolbar.style.getPropertyValue("visibility"), "");
});

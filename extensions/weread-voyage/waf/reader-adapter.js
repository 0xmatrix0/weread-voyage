/* Conservative adapter for the site's own reading controls (ES5 / WebKit). */
(function (root) {
    "use strict";

    var toolbarSelectors = [
        "footer", "nav", "[role='toolbar']",
        "[class*='toolbar']", "[class*='toolBar']", "[class*='Toolbar']",
        "[class*='footer']", "[class*='Footer']",
        "[class*='bottomBar']", "[class*='BottomBar']",
        "[class*='readerBar']", "[class*='ReaderBar']",
        "[id*='toolbar']", "[id*='Toolbar']", "[id*='footer']", "[id*='Footer']",
        "[id*='bottomBar']", "[id*='readerBar']"
    ].join(",");
    var overlaySelectors = [
        "dialog", "[role='dialog']", "[role='alertdialog']", "[aria-modal='true']",
        "[role='menu']", "[role='listbox']",
        "[class*='modal']", "[class*='Modal']", "[class*='dialog']", "[class*='Dialog']",
        "[class*='popup']", "[class*='Popup']", "[class*='popover']", "[class*='Popover']",
        "[class*='contextMenu']", "[class*='context-menu']", "[class*='selectionMenu']",
        "[class*='drawer']", "[class*='Drawer']"
    ].join(",");
    var labels = {
        bookshelf: ["书架", "書架", "返回书架", "返回書架", "回到书架", "我的书架", "bookshelf", "back to bookshelf", "library"],
        contents: ["目录", "目錄", "章节", "章節", "章节目录", "目录列表", "table of contents", "contents"],
        previous: ["上一页", "上一頁", "上页", "上頁", "前一页", "previous page", "prev page"],
        next: ["下一页", "下一頁", "下页", "下頁", "后一页", "next page"],
        font: ["字体", "字體", "字号", "字体设置", "font", "font size"],
        notes: ["笔记", "筆記", "notes"],
        highlights: ["划线", "劃線", "highlights"]
    };
    var actions = ["bookshelf", "contents", "previous", "next", "font", "notes", "highlights"];
    var discoveryInterval = 1500;
    var fullDiscoveryInterval = 10000;
    var visualMarker = "data-weread-voyage-visual";
    var adapterSequence = 0;

    function attr(element, name) {
        return element.getAttribute(name) || "";
    }

    function tag(element) {
        return (element.tagName || "").toLowerCase();
    }

    function computed(element) {
        var document = element.ownerDocument;
        return document.defaultView.getComputedStyle(element, null);
    }

    function rect(element) {
        var bounds = element.getBoundingClientRect();
        return {
            top: bounds.top,
            bottom: bounds.bottom,
            left: bounds.left,
            right: bounds.right,
            width: bounds.right - bounds.left,
            height: bounds.bottom - bounds.top
        };
    }

    function viewport(document) {
        var view = document.defaultView;
        return {
            width: view.innerWidth || document.documentElement.clientWidth,
            height: view.innerHeight || document.documentElement.clientHeight
        };
    }

    function isInDocument(document, element) {
        return element && document.documentElement.contains(element);
    }

    function covered(element, hidden) {
        var i;
        for (i = 0; hidden && i < hidden.length; i += 1) {
            if (hidden[i].element.contains(element)) {
                return true;
            }
        }
        return false;
    }

    function displayed(element, hidden) {
        while (element && element.nodeType === 1) {
            var style = computed(element);
            if (attr(element, "aria-hidden") === "true" || element.hasAttribute("hidden") ||
                    style.display === "none" ||
                    ((style.visibility === "hidden" || style.visibility === "collapse") &&
                    !covered(element, hidden))) {
                return false;
            }
            element = element.parentNode;
        }
        return true;
    }

    function visible(element, hidden) {
        if (!displayed(element, hidden)) {
            return false;
        }
        var bounds = rect(element);
        return bounds.width > 0 && bounds.height > 0;
    }

    function clickable(element) {
        var name = tag(element);
        return name === "button" || name === "a" ||
            (name === "input" && /^(button|submit)$/.test((element.type || "").toLowerCase())) ||
            attr(element, "role") === "button" || typeof element.onclick === "function" ||
            element.hasAttribute("onclick") || element.hasAttribute("tabindex") ||
            computed(element).cursor === "pointer";
    }

    function disabled(element) {
        if (!element) {
            return true;
        }
        while (element && element.nodeType === 1) {
            if (element.disabled || attr(element, "aria-disabled") === "true" ||
                    /(?:^|[\s_-])disabled?(?:$|[\s_-])|Disabled?(?:$|[\s_-])/.test(attr(element, "class"))) {
                return true;
            }
            element = element.parentNode;
        }
        return false;
    }

    function actionName(label) {
        var text = String(label || "").replace(/^\s+|\s+$/g, "").replace(/\s+/g, " ").toLowerCase();
        if (/[\u3400-\u9fff]/.test(text)) {
            text = text.replace(/\s/g, "");
        }
        var i;
        var j;
        for (i = 0; i < actions.length; i += 1) {
            for (j = 0; j < labels[actions[i]].length; j += 1) {
                if (labels[actions[i]][j] === text) {
                    return actions[i];
                }
            }
        }
        return null;
    }

    function controlLabel(element) {
        var name = actionName(attr(element, "aria-label")) ||
            actionName(attr(element, "title")) || actionName(attr(element, "alt"));
        if (name) {
            return name;
        }
        var type = tag(element);
        if (type === "input" && /^(button|submit)$/.test((element.type || "").toLowerCase())) {
            return actionName(element.value);
        }
        // Only inspect small labels in a bounded, geometrically selected toolbar.
        // Generic div/span controls may use delegated click listeners and no ARIA.
        if (/^(button|a|div|span|td|li|label|b|strong|p|em|i|font)$/.test(type)) {
            var text = "";
            var children = element.childNodes;
            if (children) {
                var i;
                for (i = 0; i < children.length; i += 1) {
                    if (children[i].nodeType === 3) {
                        var value = children[i].nodeValue || "";
                        if (value.length > 48 - text.length) {
                            return null;
                        }
                        text += value;
                    }
                }
            } else if (!element.children.length) {
                text = element.textContent || "";
            }
            if (!text && (type === "button" || type === "a")) {
                text = element.textContent || "";
            }
            if (text.length <= 48) {
                return actionName(text);
            }
        }
        return null;
    }

    function controlCount(controls) {
        var count = 0;
        var i;
        for (i = 0; i < actions.length; i += 1) {
            if (controls[actions[i]]) {
                count += 1;
            }
        }
        return count;
    }

    function readingGroup(observed) {
        var page = observed.previous || observed.next;
        // Shelf pagination itself also has previous/next buttons. Require a
        // reading-specific group before enabling any of its controls.
        return (observed.contents && (observed.bookshelf || observed.font ||
            observed.notes || observed.highlights || page)) ||
            (observed.font && (observed.bookshelf || page)) ||
            (observed.notes && observed.highlights && (observed.bookshelf || page));
    }

    function completeControls(controls) {
        return !disabled(controls.bookshelf) && !disabled(controls.contents) &&
            !!controls.previous && !!controls.next;
    }

    function findControls(bar, hidden) {
        var controls = {};
        var ambiguous = {};
        var elements = bar.getElementsByTagName("*");
        // Avoid traversing a document-sized subtree if a site uses a misleading class.
        if (elements.length > 160) {
            return null;
        }
        var matches = [];
        var i;
        for (i = 0; i < elements.length; i += 1) {
            var element = elements[i];
            var name = controlLabel(element);
            if (!name || !visible(element, hidden)) {
                continue;
            }
            // Prefer the actual actionable ancestor, but a label with delegated
            // events is also a valid click target (the event bubbles).
            var target = element;
            var parent = element;
            while (parent !== bar && !clickable(parent)) {
                parent = parent.parentNode;
            }
            if (parent !== bar) {
                target = parent;
            }
            matches.push({name: name, label: element, target: target});
        }
        for (i = 0; i < matches.length; i += 1) {
            var match = matches[i];
            var control = match.target;
            name = match.name;
            var j;
            for (j = 0; j < matches.length; j += 1) {
                if (matches[j].name !== name && control.contains(matches[j].label)) {
                    // A shared delegated click parent is not an individual action.
                    control = match.label;
                    break;
                }
            }
            if (controls[name] && controls[name] !== control) {
                if (controls[name].contains(control)) {
                    control = controls[name];
                } else if (!control.contains(controls[name])) {
                    ambiguous[name] = true;
                }
            }
            // Never route a click to a node representing two distinct actions.
            for (j = 0; j < actions.length; j += 1) {
                if (actions[j] !== name && controls[actions[j]] === control) {
                    ambiguous[actions[j]] = true;
                    ambiguous[name] = true;
                }
            }
            controls[name] = control;
        }
        for (i = 0; i < actions.length; i += 1) {
            if (ambiguous[actions[i]]) {
                delete controls[actions[i]];
            }
        }
        return controls;
    }

    function bottomBounds(document, bar) {
        var bounds = rect(bar);
        var size = viewport(document);
        var tolerance = Math.max(5, bounds.height / 5);
        if (!size.height || !size.width || bounds.height <= 0 || bounds.width < size.width / 2 ||
                bounds.height > size.height / 4 || bounds.width < bounds.height * 2 ||
                bounds.top < size.height * 2 / 3 || bounds.bottom > size.height + tolerance ||
                size.height - bounds.bottom > Math.max(tolerance, size.height / 10) || !displayed(bar)) {
            return null;
        }
        return bounds;
    }

    function toolbarNodes(document, hiddenBar) {
        var named = document.querySelectorAll(toolbarSelectors);
        var nodes = [];
        function add(element, source) {
            var i;
            for (i = 0; i < nodes.length; i += 1) {
                if (nodes[i].bar === element) {
                    return;
                }
            }
            if (element && element !== document.body && element !== document.documentElement) {
                var bounds = bottomBounds(document, element);
                if (bounds) {
                    nodes.push({bar: element, bounds: bounds, source: source});
                }
            }
        }
        var i;
        for (i = 0; i < named.length; i += 1) {
            add(named[i], "semantic");
        }
        if (hiddenBar) {
            add(hiddenBar, "geometry");
        }
        // Probe only the bottom of the viewport. Ascending from those hits
        // discovers plain div/span/table toolbars without walking the book DOM.
        if (document.elementFromPoint) {
            var size = viewport(document);
            var offsets = [2, 12, size.height / 24, size.height / 12, size.height / 7];
            var positions = [0.05, 0.25, 0.5, 0.75, 0.95];
            var checked = [];
            for (i = 0; i < offsets.length; i += 1) {
                var j;
                for (j = 0; j < positions.length; j += 1) {
                    var element = document.elementFromPoint(Math.floor(size.width * positions[j]),
                        Math.max(0, Math.floor(size.height - offsets[i])));
                    while (element && element !== document.body && element !== document.documentElement) {
                        if (checked.indexOf(element) !== -1) {
                            break;
                        }
                        checked.push(element);
                        add(element, "geometry");
                        element = element.parentNode;
                    }
                }
            }
        }
        return nodes;
    }

    function wrapsOnly(parent, child) {
        while (parent !== child && parent.children.length === 1) {
            parent = parent.children[0];
        }
        return parent === child;
    }

    function findToolbar(document, hiddenBar, hidden, summary) {
        summary.candidateGroups = 0;
        summary.matchedControls = 0;
        var path = document.location && (document.location.pathname || document.location.href);
        if (path && /\/(login|bookshelf|shelf|home)(?:\/|\?|#|$)/.test(path)) {
            return null;
        }
        var nodes = toolbarNodes(document, hiddenBar);
        summary.candidateGroups = Math.min(99, nodes.length);
        var found = null;
        var candidates = [];
        var i;
        for (i = 0; i < nodes.length; i += 1) {
            var element = nodes[i].bar;
            var bounds = nodes[i].bounds;
            if (!bounds) {
                continue;
            }
            var controls = findControls(element, hidden);
            if (!controls) {
                continue;
            }
            var count = controlCount(controls);
            summary.matchedControls = Math.max(summary.matchedControls, count);
            if (count < 2 || !readingGroup(controls)) {
                continue;
            }
            var candidate = {bar: element, bounds: bounds, controls: controls,
                source: nodes[i].source, count: count};
            candidates.push(candidate);
            if (!found || candidate.count > found.count ||
                    (candidate.count === found.count &&
                    ((found.bar.contains(element) && !wrapsOnly(found.bar, element)) ||
                    (element.contains(found.bar) && wrapsOnly(element, found.bar))))) {
                found = candidate;
            }
        }
        for (i = 0; found && i < candidates.length; i += 1) {
            if (!found.bar.contains(candidates[i].bar) && !candidates[i].bar.contains(found.bar)) {
                return null;
            }
        }
        return found;
    }

    function directLabel(element) {
        var text = "";
        var children = element.childNodes;
        if (children) {
            var i;
            for (i = 0; i < children.length; i += 1) {
                if (children[i].nodeType === 3) {
                    var value = children[i].nodeValue || "";
                    if (/\S/.test(value)) {
                        if (value.length > 48 - text.length) {
                            return null;
                        }
                        text += value;
                    }
                }
            }
        } else if (!element.children.length) {
            text = element.textContent || "";
        }
        if (!/\S/.test(text)) {
            return "";
        }
        return text.length <= 48 ? actionName(text) : null;
    }

    function simpleVisualNode(element) {
        var style = computed(element);
        var role = attr(element, "role");
        return (!style.backgroundImage || style.backgroundImage === "none") &&
            !/^(dialog|alertdialog|menu|listbox)$/.test(role) &&
            attr(element, "aria-modal") !== "true" &&
            !element.isContentEditable && !element.hasAttribute("contenteditable");
    }

    function inside(bounds, outer, tolerance) {
        return bounds.left >= outer.left - tolerance && bounds.right <= outer.right + tolerance &&
            bounds.top >= outer.top - tolerance && bounds.bottom <= outer.bottom + tolerance;
    }

    function sameGeometry(first, second) {
        return Math.abs(first.top - second.top) <= 0.5 && Math.abs(first.bottom - second.bottom) <= 0.5 &&
            Math.abs(first.left - second.left) <= 0.5 && Math.abs(first.right - second.right) <= 0.5;
    }

    function isolatedControl(element, action, barBounds) {
        var bounds = rect(element);
        if (bounds.width <= 0 || bounds.height <= 0 || bounds.width > barBounds.width / 2 ||
                !inside(bounds, barBounds, 6)) {
            return false;
        }
        var descendants = element.getElementsByTagName("*");
        if (descendants.length > 24) {
            return false;
        }
        var i;
        for (i = -1; i < descendants.length; i += 1) {
            var node = i === -1 ? element : descendants[i];
            var kind = tag(node);
            // Drawing layers, images, frames and any non-control subtree are
            // never eligible for a visual modification.
            if (!/^(button|a|input|div|span|td|li|label|b|strong|p|em|i|font|br)$/.test(kind) ||
                    (kind === "input" && !/^(button|submit)$/.test((node.type || "").toLowerCase())) ||
                    !simpleVisualNode(node)) {
                return false;
            }
            var label = directLabel(node);
            var identified = controlLabel(node);
            if ((label !== "" && label !== action) || (identified && identified !== action)) {
                return false;
            }
            var nodeBounds = rect(node);
            if (nodeBounds.width > 0 && nodeBounds.height > 0 && !inside(nodeBounds, bounds, 6)) {
                return false;
            }
        }
        return true;
    }

    function pureToolbar(bar, targets) {
        var descendants = bar.getElementsByTagName("*");
        if (descendants.length > 160) {
            return false;
        }
        var i;
        for (i = -1; i < descendants.length; i += 1) {
            var element = i === -1 ? bar : descendants[i];
            if (covered(element, targets)) {
                continue;
            }
            // Outside individual tool slots, allow only empty grouping elements.
            // A canvas or actual content anywhere in the group preserves the
            // entire official toolbar, even though its controls can be invoked.
            if (!/^(footer|nav|div|span|section|table|tbody|thead|tfoot|tr|td|ul|ol|li)$/.test(tag(element)) ||
                    directLabel(element) !== "" || !simpleVisualNode(element)) {
                return false;
            }
        }
        return true;
    }

    function visualTargets(bar, controls) {
        var bounds = rect(bar);
        var targets = [];
        var i;
        for (i = 0; i < actions.length; i += 1) {
            var action = actions[i];
            var element = controls[action];
            if (!element) {
                continue;
            }
            if (element === bar || !isolatedControl(element, action, bounds)) {
                return null;
            }
            // Hide the complete isolated hit target rather than just its label.
            // This also prevents an invisible div/span button being tapped.
            while (element.parentNode && element.parentNode !== bar &&
                    bar.contains(element.parentNode) && isolatedControl(element.parentNode, action, bounds)) {
                element = element.parentNode;
            }
            var j;
            for (j = 0; j < targets.length; j += 1) {
                if (targets[j].element.contains(element) || element.contains(targets[j].element)) {
                    return null;
                }
            }
            targets.push({element: element, action: action});
        }
        return pureToolbar(bar, targets) ? targets : null;
    }

    function editable(element) {
        while (element && element.nodeType === 1) {
            var name = tag(element);
            if (name === "textarea" || name === "select" ||
                    (name === "input" && !/^(button|submit|reset|checkbox|radio)$/.test(element.type || "")) ||
                    element.isContentEditable || (element.hasAttribute("contenteditable") &&
                    attr(element, "contenteditable") !== "false")) {
                return true;
            }
            element = element.parentNode;
        }
        return false;
    }

    function hasOverlay(document, toolbar) {
        if (editable(document.activeElement)) {
            return true;
        }
        var selection = document.getSelection ? document.getSelection() :
            (document.defaultView.getSelection ? document.defaultView.getSelection() : null);
        if (selection && selection.rangeCount && (selection.isCollapsed === false ||
                selection.anchorNode !== selection.focusNode || selection.anchorOffset !== selection.focusOffset)) {
            return true;
        }
        var nodes = document.querySelectorAll(overlaySelectors);
        var size = viewport(document);
        var barBounds = toolbar && visible(toolbar) ? rect(toolbar) : null;
        var i;
        for (i = 0; i < nodes.length; i += 1) {
            if (nodes[i] !== toolbar && visible(nodes[i])) {
                var bounds = rect(nodes[i]);
                var style = computed(nodes[i]);
                if (style.pointerEvents === "none" && style.opacity === "0") {
                    continue;
                }
                var role = attr(nodes[i], "role");
                var explicit = tag(nodes[i]) === "dialog" || /^(dialog|alertdialog|menu|listbox)$/.test(role) ||
                    attr(nodes[i], "aria-modal") === "true";
                // Tool buttons may themselves have names like "fontPopupButton".
                // A real open tool panel protrudes from the toolbar.
                if (!explicit && barBounds && toolbar.contains(nodes[i]) &&
                        bounds.top >= barBounds.top && bounds.bottom <= barBounds.bottom) {
                    continue;
                }
                if (bounds.right > 0 && bounds.left < size.width &&
                        bounds.bottom > 0 && bounds.top < size.height) {
                    return true;
                }
            }
        }
        return false;
    }

    function create(document, options) {
        options = options || {};
        var toolbar = null;
        var controls = null;
        var recognition = "none";
        var scanSummary = {candidateGroups: 0, matchedControls: 0};
        var hiddenBar = null;
        var route = "";
        var patches = [];
        var markerPrefix = String(Date.now()) + "-" + (++adapterSequence) + "-";
        var markerRevision = 0;
        var lastDiscovery = null;
        var lastFullDiscovery = null;
        var reason = "unrecognized-toolbar";
        var priorStatus = "";
        var refreshing = false;
        var disposed = false;

        function localRoute() {
            return document.location ? document.location.href : "";
        }

        function restoreControl(entry, element) {
            var style = element.style;
            // Preserve a new style set by the website while we were hiding
            // this control. Never change layout or another CSS property.
            if (style.getPropertyValue("visibility") === "hidden" &&
                    style.getPropertyPriority("visibility") === "important") {
                if (entry.value) {
                    style.setProperty("visibility", entry.value, entry.priority);
                } else {
                    style.removeProperty("visibility");
                }
            }
            if (attr(element, visualMarker) === entry.marker) {
                element.removeAttribute(visualMarker);
            }
        }

        function restore() {
            while (patches.length) {
                var entry = patches.pop();
                // A site's replacement toolbar can be cloned from its old DOM,
                // including our inline visibility. Restore those copies too.
                var copies = document.querySelectorAll("[" + visualMarker + "='" + entry.marker + "']");
                var i;
                for (i = 0; i < copies.length; i += 1) {
                    if (copies[i] !== entry.element) {
                        restoreControl(entry, copies[i]);
                    }
                }
                restoreControl(entry, entry.element);
            }
            hiddenBar = null;
        }

        function hiddenVisually(element) {
            if (computed(element).visibility !== "hidden") {
                return false;
            }
            var nodes = element.getElementsByTagName("*");
            var i;
            for (i = 0; i < nodes.length; i += 1) {
                // CSS permits a descendant to override inherited visibility,
                // even if its ancestor is hidden or carries aria-hidden.
                if (computed(nodes[i]).visibility === "visible") {
                    var bounds = rect(nodes[i]);
                    if (bounds.width > 0 && bounds.height > 0) {
                        return false;
                    }
                }
            }
            return true;
        }

        function stillHidden() {
            if (!hiddenBar || !isInDocument(document, hiddenBar) ||
                    !bottomBounds(document, hiddenBar) || !controls) {
                return false;
            }
            var targets = visualTargets(hiddenBar, controls);
            if (!targets || targets.length !== patches.length) {
                return false;
            }
            var i;
            for (i = 0; i < patches.length; i += 1) {
                var entry = patches[i];
                if (targets[i].element !== entry.element || !isInDocument(document, entry.element) ||
                        entry.element.style.getPropertyValue("visibility") !== "hidden" ||
                        entry.element.style.getPropertyPriority("visibility") !== "important" ||
                        attr(entry.element, visualMarker) !== entry.marker ||
                        !hiddenVisually(entry.element)) {
                    return false;
                }
            }
            return true;
        }

        function hideControls(bar) {
            var targets = visualTargets(bar, controls);
            if (!targets) {
                return false;
            }
            var before = rect(bar);
            var i;
            for (i = 0; i < targets.length; i += 1) {
                if (targets[i].element.hasAttribute(visualMarker)) {
                    return false;
                }
            }
            markerRevision += 1;
            for (i = 0; i < targets.length; i += 1) {
                var target = targets[i];
                var style = target.element.style;
                var marker = markerPrefix + markerRevision + "-" + i;
                patches.push({
                    element: target.element,
                    value: style.getPropertyValue("visibility"),
                    priority: style.getPropertyPriority("visibility"),
                    bounds: rect(target.element),
                    marker: marker
                });
                // visibility:hidden retains the site's layout and excludes
                // the control from pointer hit-testing; DOM click still works.
                target.element.setAttribute(visualMarker, marker);
                style.setProperty("visibility", "hidden", "important");
            }
            for (i = 0; i < patches.length; i += 1) {
                if (!hiddenVisually(patches[i].element) ||
                        !sameGeometry(patches[i].bounds, rect(patches[i].element))) {
                    restore();
                    return false;
                }
            }
            if (!sameGeometry(before, rect(bar))) {
                restore();
                return false;
            }
            hiddenBar = bar;
            return true;
        }

        function status() {
            var state = {
                recognized: !!toolbar,
                toolbarVisible: !!toolbar && !hiddenBar && visible(toolbar),
                originalLayout: !hiddenBar,
                reason: reason,
                recognition: recognition,
                matchedControls: controls ? controlCount(controls) : scanSummary.matchedControls,
                candidateGroups: scanSummary.candidateGroups,
                canBookshelf: !!controls && !disabled(controls.bookshelf),
                canContents: !!controls && !disabled(controls.contents),
                canPageTurn: !!controls && (!disabled(controls.previous) || !disabled(controls.next))
            };
            var key = [state.recognized, state.toolbarVisible, state.originalLayout, state.reason,
                state.recognition, state.matchedControls, state.candidateGroups, state.canBookshelf,
                state.canContents, state.canPageTurn].join(":");
            if (key !== priorStatus) {
                priorStatus = key;
                if (typeof options.onStatus === "function") {
                    try {
                        options.onStatus(state);
                    } catch (ignored) {
                        // Diagnostics must not affect the reader's controls.
                    }
                }
            }
            return state;
        }

        function cachedToolbar() {
            if (!toolbar || !controls || !isInDocument(document, toolbar)) {
                return null;
            }
            var bounds = bottomBounds(document, toolbar);
            if (!bounds) {
                return null;
            }
            var i;
            for (i = 0; i < actions.length; i += 1) {
                var element = controls[actions[i]];
                if (element && (!toolbar.contains(element) || !visible(element, patches))) {
                    return null;
                }
            }
            return {bar: toolbar, bounds: bounds, controls: controls, source: recognition};
        }

        function refresh(force, checkControls) {
            if (disposed || refreshing) {
                return status();
            }
            refreshing = true;
            try {
                var currentRoute = localRoute();
                if (route !== currentRoute) {
                    restore();
                    toolbar = null;
                    controls = null;
                    recognition = "none";
                    lastDiscovery = null;
                    lastFullDiscovery = null;
                    route = currentRoute;
                } else if (hiddenBar && !stillHidden()) {
                    restore();
                    force = true;
                }
                var now = Date.now();
                var candidate = cachedToolbar();
                var due = lastDiscovery === null || now - lastDiscovery >= discoveryInterval;
                var discovering = force === true || lastFullDiscovery === null ||
                    now - lastFullDiscovery >= fullDiscoveryInterval ||
                    (!!toolbar && !candidate) || (!candidate && due);
                // Normally the site's own toolbar stays in place. Validate its
                // small control group instead of probing the page every turn.
                if (!discovering && candidate && (due || checkControls === true)) {
                    lastDiscovery = now;
                    var verified = findControls(candidate.bar, patches);
                    if (verified && controlCount(verified) >= 2 && readingGroup(verified)) {
                        candidate.controls = verified;
                    } else {
                        discovering = true;
                    }
                }
                if (discovering) {
                    lastDiscovery = now;
                    lastFullDiscovery = now;
                    candidate = findToolbar(document, hiddenBar, patches, scanSummary);
                }
                if (hiddenBar && (!candidate || hiddenBar !== candidate.bar)) {
                    restore();
                    candidate = findToolbar(document, null, patches, scanSummary);
                }
                if (!candidate) {
                    restore();
                    toolbar = null;
                    controls = null;
                    recognition = "none";
                    reason = "unrecognized-toolbar";
                    return status();
                }
                toolbar = candidate.bar;
                controls = candidate.controls;
                recognition = candidate.source;
                if (hiddenBar && (discovering || checkControls === true || due) && !stillHidden()) {
                    restore();
                }

                // No polling or page action initiates visual hiding. If the site
                // changes its controls or opens a panel, restore our own styles
                // and let its original UI continue until a new explicit request.
                if (!completeControls(controls)) {
                    restore();
                    reason = "controls-incomplete";
                } else if (hiddenBar && hasOverlay(document, toolbar)) {
                    restore();
                    reason = "page-interaction";
                } else if (hiddenBar) {
                    reason = "toolbar-folded";
                } else {
                    reason = "toolbar-shown";
                }
                return status();
            } catch (ignored) {
                restore();
                toolbar = null;
                controls = null;
                recognition = "none";
                reason = "adapter-unavailable";
                return status();
            } finally {
                refreshing = false;
            }
        }

        function invoke(name) {
            try {
                if (toolbar && hasOverlay(document, toolbar)) {
                    return false;
                }
                refresh(false, true);
                if (!controls || hasOverlay(document, toolbar)) {
                    return false;
                }
                var element = controls[name];
                if (!element || !isInDocument(document, element) || disabled(element) ||
                        !visible(element, patches)) {
                    return false;
                }
                if (typeof element.click === "function") {
                    element.click();
                } else {
                    var event = document.createEvent("MouseEvents");
                    event.initMouseEvent("click", true, true, document.defaultView, 1,
                        0, 0, 0, 0, false, false, false, false, 0, null);
                    element.dispatchEvent(event);
                }
                // A control may synchronously open a panel or replace its
                // subtree. Revalidate owned visibility immediately.
                refresh();
                return true;
            } catch (ignored) {
                return false;
            }
        }

        function restoreOriginalLayout() {
            restore();
            if (!disposed) {
                refresh();
            }
            return true;
        }

        function hideToolbar() {
            if (disposed) {
                return false;
            }
            refresh(true);
            if (hiddenBar) {
                return true;
            }
            if (!toolbar || !controls || !completeControls(controls) || hasOverlay(document, toolbar)) {
                return false;
            }
            try {
                if (hideControls(toolbar)) {
                    reason = "toolbar-folded";
                    status();
                    return true;
                }
            } catch (ignored) {
                restore();
            }
            reason = "layout-unconfirmed";
            status();
            return false;
        }

        return {
            refresh: refresh,
            isReading: function () { return !disposed && !!toolbar; },
            isToolbarShown: function () { return !!toolbar && !hiddenBar && visible(toolbar); },
            isOriginalLayout: function () { return !hiddenBar; },
            restoreOriginalLayout: restoreOriginalLayout,
            setOriginalLayout: function (enabled) {
                return enabled ? restoreOriginalLayout() : hideToolbar();
            },
            hasOverlay: function () {
                try {
                    return disposed || hasOverlay(document, toolbar);
                } catch (ignored) {
                    return true;
                }
            },
            canTurnPage: function () {
                try {
                    if (toolbar && hasOverlay(document, toolbar)) {
                        return false;
                    }
                    refresh();
                    return !disposed && !!controls && !hasOverlay(document, toolbar) &&
                        (!disabled(controls.previous) || !disabled(controls.next));
                } catch (ignored) {
                    return false;
                }
            },
            bookshelf: function () { return invoke("bookshelf"); },
            contents: function () { return invoke("contents"); },
            showToolbar: restoreOriginalLayout,
            hideToolbar: hideToolbar,
            turnPage: function (direction) {
                return (direction === "next" || direction === "previous") && invoke(direction);
            },
            dispose: function () {
                if (!disposed) {
                    restore();
                    toolbar = null;
                    controls = null;
                    recognition = "none";
                    disposed = true;
                }
            }
        };
    }

    root.WereadReader = {create: create};
}(typeof window !== "undefined" ? window : this));

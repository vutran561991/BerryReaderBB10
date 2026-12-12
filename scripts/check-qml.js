#!/usr/bin/env node
/*
 * Static QML guard: checks the QML files against the BB10 SDK type information
 * (plugins.qmltypes of bb.cascades and bb.system). Catches the failures that make
 * QML load fail on the device ("Cannot assign to non-existent property").
 *
 *   node scripts/check-qml.js <sdk-qt4-imports-bb-dir> [qml files or dirs...]
 *
 * Checks: object type names; property bindings and signal handlers on each object
 * (inheritance followed); one level of group properties (textStyle.base); attached
 * properties (ActionBar.placement, Menu.definition); enum members (ChromeVisibility.Hidden);
 * Application / OrientationSupport / SystemDefaults / ListItem members; the import
 * version (type and property revisions); that every imported module exists in the SDK at the
 * imported version (same major, minor not above the highest exported), aliased imports included;
 * duplicate ids within one component scope; an unqualified `ListItem.x` below the root object of a
 * ListItemComponent (Cascades gives the attached object to the root only); padding on a Label
 * (device-confirmed, UNSUPPORTED below). QtQuick types (Connections, Timer, the Component
 * attached object; SDK builtins.qmltypes) are valid only through an aliased import
 * (`import QtQuick 1.0 as QtQuick`, then `QtQuick.Connections`): Cascades has no implicit
 * QtQuick import (device log 2026-11-30: "Component.onDestruction" gave "Non-existent attached
 * object"), and an unaliased import clashes with the Cascades ListView. Limits are listed in
 * tests/README.md.
 * Exit code 1 when a problem is found. Plain Node, no packages.
 */
"use strict";
var fs = require("fs");
var path = require("path");

var root = path.resolve(__dirname, "..");
var sdkDir = process.argv[2];
if (!sdkDir || !fs.existsSync(path.join(sdkDir, "cascades", "plugins.qmltypes"))) {
    console.error("check-qml: SDK type information not found at '" + sdkDir + "'");
    process.exit(2);
}

// ---------------------------------------------------------------- SDK type info

/** Maps a module name to its plugins.qmltypes directory. */
var MODULE_DIRS = { "bb.cascades": "cascades", "bb.system": "system.1",
                    "bb.cascades.pickers": "cascades/pickers.1" };
var components = {};   // C++ name -> component
var exported = {};     // "module/QmlName" -> [{comp, major, minor, rev}]

function parseQmlTypes(file) {
    var text = fs.readFileSync(file, "utf8");
    text.split(/\n    Component \{\n/).slice(1).forEach(function (block) {
        var c = { props: {}, signals: {}, methods: {}, enums: {}, exports: [] };
        var m = /name: "([^"]+)"/.exec(block);
        c.name = m[1];
        m = /prototype: "([^"]+)"/.exec(block);
        c.proto = m ? m[1] : null;
        m = /attachedType: "([^"]+)"/.exec(block);
        c.attached = m ? m[1] : null;
        var ex = /exports: \[([^\]]*)\]/.exec(block);
        var revs = /exportMetaObjectRevisions: \[([^\]]*)\]/.exec(block);
        var revList = revs ? revs[1].split(",").map(function (s) { return parseInt(s, 10) || 0; }) : [];
        if (ex) {
            ex[1].split(",").forEach(function (s, i) {
                var e = /"([\w.]+)\/(\w+) (\d+)\.(\d+)"/.exec(s);
                if (e) {
                    var entry = { comp: c, major: +e[3], minor: +e[4], rev: revList[i] || 0 };
                    c.exports.push(entry);
                    (exported[e[1] + "/" + e[2]] = exported[e[1] + "/" + e[2]] || []).push(entry);
                }
            });
        }
        var re = /Property \{([^}]*)\}/g;
        while ((m = re.exec(block))) {
            var n = /name: "(\w+)"/.exec(m[1]);
            var r = /revision: (\d+)/.exec(m[1]);
            var t = /type: "([^"]+)"/.exec(m[1]);
            c.props[n[1]] = { rev: r ? +r[1] : 0, type: t ? t[1] : "" };
        }
        re = /Signal \{\s*name: "(\w+)"/g;
        while ((m = re.exec(block))) { c.signals[m[1]] = true; }
        re = /Method \{\s*name: "(\w+)"/g;
        while ((m = re.exec(block))) { c.methods[m[1]] = true; }
        re = /Enum \{\s*name: "(\w+)"\s*values: \{([^}]*)\}/g;
        while ((m = re.exec(block))) {
            var members = {};
            m[2].replace(/"(\w+)":/g, function (_, k) { members[k] = true; return ""; });
            c.enums[m[1]] = members;
        }
        components[c.name] = c;
    });
}
Object.keys(MODULE_DIRS).forEach(function (mod) {
    // bb.cascades also lives at the top of cascades/, bb.system in system.1/.
    parseQmlTypes(path.join(sdkDir, MODULE_DIRS[mod], "plugins.qmltypes"));
});
// The QtDeclarative builtins ("QtQuick/Connections 1.0", "QtQuick/Timer 1.0", ...) one level up.
var BUILTINS_FILE = path.join(sdkDir, "..", "builtins.qmltypes");
if (!fs.existsSync(BUILTINS_FILE)) {
    console.error("check-qml: SDK builtins.qmltypes not found at '" + BUILTINS_FILE + "'");
    process.exit(2);
}
parseQmlTypes(BUILTINS_FILE);
/** Modules that must be imported with an alias (their type names clash with bb.cascades). */
var ALIAS_ONLY = { "QtQuick": 1, "Qt": 1 };

/** Chain from a component up through its prototypes. */
function chain(c) {
    var out = [];
    while (c && out.indexOf(c) < 0) { out.push(c); c = components[c.proto]; }
    return out;
}
/** Revision allowed for one component under an import (null = component not exported). */
function allowedRevision(c, imp) {
    var best = null;
    c.exports.forEach(function (e) {
        if (e.major === imp.major && e.minor <= imp.minor && (!best || e.minor > best.minor)) { best = e; }
    });
    return best ? best.rev : null;
}
/** Property lookup through inheritance; reports a revision problem separately. */
function findProp(c, name, imp) {
    var list = chain(c);
    for (var i = 0; i < list.length; i++) {
        var p = list[i].props[name];
        if (p) {
            var allowed = allowedRevision(list[i], imp);
            return { prop: p, tooNew: allowed !== null && p.rev > allowed, owner: list[i] };
        }
    }
    return null;
}
function hasSignal(c, name) {
    return chain(c).some(function (x) { return x.signals[name]; });
}
function hasMember(c, name) {
    return chain(c).some(function (x) { return x.props[name] || x.signals[name] || x.methods[name]; });
}
/**
 * Properties the SDK type information lists (inherited from Control) but the 10.3 runtime refuses
 * on that type, as seen in a device log: `Label` padding gave "Padding is not supported for this
 * control" (device run 2026-12-01, FontsPage.qml). Keyed by the C++ type name; only
 * device-confirmed entries belong here.
 */
var UNSUPPORTED = {
    "bb::cascades::Label": { leftPadding: true, rightPadding: true, topPadding: true, bottomPadding: true }
};
/** QObject members every object has. */
var QOBJECT = { objectName: true, objectNameChanged: true, destroyed: true, deleteLater: true };

// ---------------------------------------------------------------- QML source

/** Replaces comments and string contents by spaces (newlines kept) so braces and colons in text do not matter. */
function clean(src) {
    var out = "", i = 0, n = src.length;
    while (i < n) {
        var ch = src[i], nx = src[i + 1];
        if (ch === "/" && nx === "/") {
            while (i < n && src[i] !== "\n") { out += " "; i++; }
        } else if (ch === "/" && nx === "*") {
            while (i < n && !(src[i] === "*" && src[i + 1] === "/")) { out += src[i] === "\n" ? "\n" : " "; i++; }
            out += "  "; i += 2;
        } else if (ch === '"' || ch === "'") {
            out += ch; i++;
            while (i < n && src[i] !== ch) {
                if (src[i] === "\\") { out += "  "; i += 2; continue; }
                out += src[i] === "\n" ? "\n" : " "; i++;
            }
            out += ch; i++;
        } else { out += ch; i++; }
    }
    return out;
}

var problems = [];
var checkedCount = { objects: 0, bindings: 0, handlers: 0, jsRefs: 0, ctxRefs: 0 };
function report(file, text, pos, msg) {
    var line = text.slice(0, pos).split("\n").length;
    problems.push(path.relative(root, file).replace(/\\/g, "/") + ":" + line + ": " + msg);
}

/** Context objects the C++ side publishes under these names (see src/main.cpp). */
var registered = {};
/** Module -> { major: highest minor } for every module a file may import (SDK exports and C++ registrations). */
var moduleVersions = {};
function addModuleVersion(mod, major, minor) {
    var m = moduleVersions[mod] = moduleVersions[mod] || {};
    if (m[major] === undefined || minor > m[major]) { m[major] = minor; }
}
Object.keys(exported).forEach(function (key) {
    var mod = key.slice(0, key.lastIndexOf("/"));
    exported[key].forEach(function (e) { addModuleVersion(mod, e.major, e.minor); });
});
(function readRegistered() {
    var f = path.join(root, "src", "main.cpp");
    if (!fs.existsSync(f)) { return; }
    fs.readFileSync(f, "utf8").replace(/qmlRegisterType<\w+>\("([\w.]+)",\s*(\d+),\s*(\d+),\s*"(\w+)"\)/g,
        function (_, mod, major, minor, name) { registered[name] = mod; addModuleVersion(mod, +major, +minor); return ""; });
})();
/** "" when `mod major.minor` can be imported, else the reason (the device stops loading the file: "module ... is not installed"). */
function importProblem(mod, major, minor) {
    var m = moduleVersions[mod];
    if (!m) { return "module '" + mod + "' is not installed in the SDK"; }
    if (m[major] === undefined || minor > m[major]) {
        var have = Object.keys(m).map(function (k) { return k + "." + m[k]; }).join(", ");
        return "module '" + mod + "' version " + major + "." + minor + " is not installed in the SDK (highest: " + have + ")";
    }
    return "";
}

/**
 * Members of the C++ context objects (setContextProperty in src/appshell.cpp): QML name -> the
 * Q_PROPERTY, Q_INVOKABLE, slot and signal names found in the class header. Used to check
 * "object.member" references and the signal handlers of "Connections { target: object }".
 * The header is read as text (no C++ parser), so only members declared with those macros are known.
 */
var contextMembers = {};   // QML name -> { members: {name:1}, signals: {name:1} }
(function readContextObjects() {
    var shell = path.join(root, "src", "appshell.cpp"), shellH = path.join(root, "src", "appshell.h");
    if (!fs.existsSync(shell) || !fs.existsSync(shellH)) { return; }
    var memberType = {};
    fs.readFileSync(shellH, "utf8").replace(/\b(\w+)\s*\*\s*m_(\w+)\s*;/g, function (_, cls, m) { memberType[m] = cls; return ""; });
    function findHeader(dir, base) {
        var found = null;
        fs.readdirSync(dir).forEach(function (f) {
            var full = path.join(dir, f);
            if (found) { return; }
            if (fs.statSync(full).isDirectory()) { found = findHeader(full, base); }
            else if (f.toLowerCase() === base + ".h") { found = full; }
        });
        return found;
    }
    fs.readFileSync(shell, "utf8").replace(/setContextProperty\("(\w+)",\s*m_(\w+)\)/g, function (_, name, member) {
        var cls = memberType[member];
        var header = cls && findHeader(path.join(root, "src"), cls.toLowerCase());
        if (!header) { return ""; }
        var text = fs.readFileSync(header, "utf8").replace(/\/\*[\s\S]*?\*\//g, "").replace(/\/\/[^\n]*/g, "");
        var info = { members: {}, signals: {} };
        var m;
        var re = /Q_PROPERTY\(([^)]*)\)/g;
        while ((m = re.exec(text))) {
            var pm = /^\s*[\w:<>]+\s+(\w+)/.exec(m[1]);
            if (pm) { info.members[pm[1]] = 1; }
            var nm = /NOTIFY\s+(\w+)/.exec(m[1]);
            if (nm) { info.members[nm[1]] = 1; info.signals[nm[1]] = 1; }
        }
        re = /Q_INVOKABLE\s+[^;{]*?(\w+)\s*\(/g;
        while ((m = re.exec(text))) { info.members[m[1]] = 1; }
        // Q_SIGNALS lists signals; Q_SLOTS (public or private) lists slots.
        var section = "";
        text.split("\n").forEach(function (line) {
            if (/^\s*(public\s+)?Q_SIGNALS\s*:/.test(line)) { section = "sig"; return; }
            if (/^\s*(public|private|protected)\s+Q_SLOTS\s*:/.test(line)) { section = "slot"; return; }
            if (/^\s*(public|private|protected)\s*:/.test(line)) { section = ""; return; }
            var fm = /^\s*(?:virtual\s+)?[\w:<>&*\s]+?\b(\w+)\s*\(/.exec(line);
            if (fm && section === "sig") { info.members[fm[1]] = 1; info.signals[fm[1]] = 1; }
            else if (fm && section === "slot") { info.members[fm[1]] = 1; }
        });
        if (/public\s+bb::cascades::DataModel/.test(text)) {
            // Q_INVOKABLE members and signals of the SDK base class (databinding/datamodel.h).
            ["data", "childCount", "hasChildren", "itemType"].forEach(function (n) { info.members[n] = 1; });
            ["itemAdded", "itemUpdated", "itemRemoved", "itemsChanged"].forEach(function (n) { info.members[n] = 1; info.signals[n] = 1; });
        }
        contextMembers[name] = info;
        return "";
    });
})();
var CONTEXT_BUILTIN = { objectName: 1, destroyed: 1, deleteLater: 1, objectNameChanged: 1 };

function skipSpace(t, i) { while (i < t.length && /\s/.test(t[i])) { i++; } return i; }
/** Index after the bracket group that opens at t[i]. */
function skipGroup(t, i) {
    var depth = 0;
    for (; i < t.length; i++) {
        if ("({[".indexOf(t[i]) >= 0) { depth++; }
        else if (")}]".indexOf(t[i]) >= 0) { depth--; if (depth === 0) { return i + 1; } }
    }
    return i;
}
/** End of a binding value that starts at i: newline or ';' at depth 0, unless the next line continues it. */
function valueEnd(t, i) {
    var depth = 0;
    for (; i < t.length; i++) {
        var ch = t[i];
        if ("({[".indexOf(ch) >= 0) { depth++; }
        else if (")}]".indexOf(ch) >= 0) { if (depth === 0) { return i; } depth--; }
        else if (depth === 0 && ch === ";") { return i; }
        else if (depth === 0 && ch === "\n") {
            var j = skipSpace(t, i);
            var prev = t.slice(0, i).replace(/\s+$/, "").slice(-1);
            if (!/^[+\-*\/?:.&|,=<>]/.test(t.slice(j, j + 2)) && !/[+\-*\/?:.&|,=<>(]/.test(prev)) { return i; }
        }
    }
    return i;
}

/**
 * Parses one QML file. Imports give module versions; each object is checked when its
 * type is known. Nested objects reached through property values are parsed recursively.
 */
function checkFile(file) {
    var src = fs.readFileSync(file, "utf8");
    var t = clean(src);
    var imports = {};     // unqualified imports: module -> {major, minor}
    var qualified = {};   // aliased imports: alias -> {mod, major, minor}
    var importRe = /^[ \t]*import[ \t]+([\w.]+)[ \t]+(\d+)\.(\d+)(?:[ \t]+as[ \t]+(\w+))?/gm, im;
    while ((im = importRe.exec(t))) {
        var bad = importProblem(im[1], +im[2], +im[3]);
        if (bad) { report(file, t, im.index, bad); }
        if (im[4]) {
            qualified[im[4]] = { mod: im[1], major: +im[2], minor: +im[3] };
        } else {
            imports[im[1]] = { major: +im[2], minor: +im[3] };
            if (ALIAS_ONLY[im[1]]) {
                report(file, t, im.index, "'import " + im[1] + "' without an alias: its types (ListView...) clash with " +
                    "bb.cascades; use 'import " + im[1] + " " + im[2] + "." + im[3] + " as QtQuick' and 'QtQuick.<Type>'");
            }
        }
    }
    /** Hint for a name that only QtQuick exports (it needs the aliased import), else "". */
    function quickHint(name) {
        return exported["QtQuick/" + name] ? " ('" + name + "' is a QtQuick type: it needs " +
            "'import QtQuick 1.0 as QtQuick' and 'QtQuick." + name + "')" : "";
    }
    /** Best export of `name` in module `mod` at version `ver`, or {tooNew, mod}, or null. */
    function findExport(mod, ver, name) {
        var list = exported[mod + "/" + name], found = null;
        if (!list) { return null; }
        list.forEach(function (e) {
            if (e.major === ver.major && e.minor <= ver.minor && (!found || e.minor > found.e.minor)) {
                found = { comp: e.comp, imp: { major: ver.major, minor: ver.minor }, e: e };
            }
        });
        return found || { tooNew: list[0].minor, mod: mod };
    }

    /** Resolves a QML type name (`Type` or `Alias.Type`) to {comp, imp} or a marker string. */
    function resolveType(name) {
        var dot = name.indexOf(".");
        if (dot > 0) {
            var q = qualified[name.slice(0, dot)];
            return q ? findExport(q.mod, q, name.slice(dot + 1)) : null;
        }
        if (registered[name] && imports[registered[name]]) { return "external"; }
        // A component of this project: a QML file of the same name next to this one (its members are
        // not checked here; the file itself is checked on its own).
        if (/^[A-Z]\w*$/.test(name) && fs.existsSync(path.join(path.dirname(file), name + ".qml"))) { return "external"; }
        var found = null;
        Object.keys(imports).forEach(function (mod) {
            var list = exported[mod + "/" + name];
            if (!list) { return; }
            list.forEach(function (e) {
                if (e.major === imports[mod].major && e.minor <= imports[mod].minor &&
                    (!found || e.minor > found.e.minor)) { found = { comp: e.comp, imp: imports[mod], e: e }; }
            });
            if (!found) { found = { tooNew: list[0].minor, mod: mod }; }
        });
        return found;
    }
    /** Checks one binding/handler name against an object type. */
    function checkMember(info, typeName, name, pos, localProps) {
        var comp = info.comp, imp = info.imp;
        var segs = name.split(".");
        var first = segs[0];
        // Attached objects: ActionBar.placement, Menu.definition, QtQuick.Component.onDestruction.
        if (/^[A-Z]/.test(first)) {
            var found = null, attName = first, member = segs[1];
            if (qualified[first]) {
                // Alias.Type.member: the type comes from the aliased module, at the aliased version.
                attName = first + "." + segs[1];
                member = segs[2];
                found = findExport(qualified[first].mod, qualified[first], segs[1]);
            } else {
                Object.keys(imports).forEach(function (m) {
                    var f = findExport(m, imports[m], first);
                    if (f && (!found || found.tooNew !== undefined)) { found = f; }
                });
            }
            if (found && found.tooNew !== undefined) {
                report(file, t, pos, "attached '" + attName + "' needs " + found.mod + " >= 1." + found.tooNew);
                return;
            }
            var ac = found && components[found.comp.attached];
            if (!ac) {
                report(file, t, pos, "'" + attName + "' is not an attached object in the imported modules" +
                    (qualified[first] ? "" : quickHint(first)));
                return;
            }
            if (member && !hasMember(ac, member.replace(/^on(\w)/, function (_, c) { return c.toLowerCase(); }))) {
                report(file, t, pos, "attached '" + attName + "' has no member '" + member + "'");
            }
            return;
        }
        // Signal handler.
        var h = /^on([A-Z]\w*)$/.exec(first);
        if (h && segs.length === 1) {
            checkedCount.handlers++;
            var sig = h[1][0].toLowerCase() + h[1].slice(1);
            var ok = hasSignal(comp, sig) || QOBJECT[sig] || (/Changed$/.test(sig) && findProp(comp, sig.replace(/Changed$/, ""), imp)) ||
                (localProps && (localProps[sig] || localProps[sig.replace(/Changed$/, "")]));
            if (!ok) { report(file, t, pos, typeName + " has no signal '" + sig + "' (handler " + first + ")"); }
            return;
        }
        checkedCount.bindings++;
        if (first === "id") { return; }
        if (localProps && localProps[first]) { return; }
        if (QOBJECT[first]) { return; }
        var f = findProp(comp, first, imp);
        if (!f) { report(file, t, pos, typeName + " has no property '" + first + "'"); return; }
        if (f.tooNew) {
            report(file, t, pos, typeName + "." + first + " needs a newer import than " + JSON.stringify(imp));
        }
        if (UNSUPPORTED[comp.name] && UNSUPPORTED[comp.name][first]) {
            report(file, t, pos, typeName + "." + first + " is not supported on the device (wrap it in a Container with the padding)");
        }
        // One level of group property: textStyle.base, settings.javaScriptEnabled.
        if (segs.length > 1) {
            var tc = components[f.prop.type.replace(/^.*::/, "bb::cascades::")] || components[f.prop.type];
            // A handler of the group object: `input.onSubmitted` names the signal `submitted`.
            var gh = /^on([A-Z]\w*)$/.exec(segs[1]);
            var gMember = gh ? gh[1][0].toLowerCase() + gh[1].slice(1) : segs[1];
            if (tc && !hasMember(tc, gMember) && !QOBJECT[gMember]) {
                report(file, t, pos, "'" + first + "' (" + tc.name + ") has no member '" + segs[1] + "'");
            }
        }
    }

    // Object depth inside each enclosing ListItemComponent (1 = the list item's root). Cascades
    // gives the ListItem attached object to the root only: on a child node `ListItem.data` is
    // undefined ("Accessing ListItem.data on a node that is not the root node", device log
    // 2026-12-01); children must write `<rootId>.ListItem.data`.
    var itemDepth = [];

    // Ids must be unique within a component scope: the file, or the inline body of a
    // ListItemComponent / ComponentDefinition / Component (each instance has its own ids).
    var idScopes = [{}];
    function checkId(value, pos) {
        var scope = idScopes[idScopes.length - 1];
        var name = value.trim();
        if (!/^[a-z_]\w*$/.test(name)) { return; }
        if (scope[name] !== undefined) {
            report(file, t, pos, "duplicate id '" + name + "' (first at line " + t.slice(0, scope[name]).split("\n").length + ")");
        } else {
            scope[name] = pos;
        }
    }

    /** Parses an object body starting after '{' at i; returns the index after the closing '}'. */
    function parseBody(i, info, typeName) {
        var localProps = {};
        // `Alias.Connections` (QtQuick, resolved): its handlers name signals of the target.
        var isConn = info !== null && /(^|\.)Connections$/.test(typeName);
        var connTarget = null;
        while (i < t.length) {
            i = skipSpace(t, i);
            if (t[i] === "}") { return i + 1; }
            if (i >= t.length) { return i; }
            if (t[i] === ";" || t[i] === ",") { i++; continue; }
            var rest = t.slice(i);
            var m;
            if ((m = /^property\s+(?:alias\s+)?[\w.<>]+\s+(\w+)/.exec(rest))) {
                localProps[m[1]] = true;
                var e0 = valueEnd(t, i + m[0].length);
                i = parseValue(i + m[0].length, e0, false);
                continue;
            }
            if ((m = /^signal\s+(\w+)/.exec(rest))) {
                localProps[m[1]] = true; i = valueEnd(t, i + m[0].length); continue;
            }
            if ((m = /^function\s+\w+\s*\(/.exec(rest))) {
                var close = skipGroup(t, i + m[0].length - 1);
                var b = t.indexOf("{", close);
                var fe = skipGroup(t, b);
                jsScan(t.slice(b, fe), b);
                i = fe; continue;
            }
            if ((m = /^([A-Za-z_]\w*(?:\.[A-Za-z_]\w*)*)\s*:/.exec(rest))) {
                var name = m[1], vs = i + m[0].length, pos = i;
                var isHandler = /^on[A-Z]/.test(name.split(".").pop()) || /^Component\.on/.test(name);
                // Inside Connections only a plain `onX` names a signal of the target; a dotted name
                // (`QtQuick.Component.onDestruction`) is an attached member and is checked as one.
                var connHandler = isConn && /^on[A-Z]\w*$/.test(name);
                if (info && !connHandler) {
                    checkMember(info, typeName, name, pos, localProps);
                }
                var ve = valueEnd(t, vs);
                if (name === "id") { checkId(t.slice(vs, ve), pos); }
                if (isConn && name === "target") { connTarget = t.slice(vs, ve).trim(); }
                if (connHandler && connTarget && contextMembers[connTarget]) {
                    // A Connections handler must name a signal of its C++ target.
                    checkedCount.handlers++;
                    var hs = /^on([A-Z]\w*)$/.exec(name);
                    var sigName = hs ? hs[1][0].toLowerCase() + hs[1].slice(1) : "";
                    if (!hs || !contextMembers[connTarget].signals[sigName]) {
                        report(file, t, pos, "context object '" + connTarget + "' has no signal '" + sigName + "' (handler " + name + ")");
                    }
                }
                i = parseValue(vs, ve, isHandler);
                continue;
            }
            if ((m = /^([A-Z]\w*(?:\.[A-Z]\w*)?)\s*\{/.exec(rest))) {
                // Child object (default property).
                i = parseObject(i, m[1], m[0].length);
                continue;
            }
            report(file, t, i, "cannot parse near: " + rest.slice(0, 30).replace(/\n/g, " "));
            return skipGroup(t, t.lastIndexOf("{", i));
        }
        return i;
    }
    /** Handles a binding value in t[vs, ve): finds nested objects, scans JS for member refs. */
    function parseValue(vs, ve, isHandler) {
        if (isHandler) { jsScan(t.slice(vs, ve), vs); return ve; }
        var seg = t.slice(vs, ve);
        // A value that is `Type {` or a list of such objects.
        var re = /(^|[\[,\s])([A-Z]\w*(?:\.[A-Z]\w*)?)\s*\{/g, m;
        var pos = 0;
        while ((m = re.exec(seg))) {
            var typePos = vs + m.index + m[1].length;
            // JS part before the object.
            jsScan(seg.slice(pos, m.index + m[1].length), vs + pos);
            var end = parseObject(typePos, m[2], m[0].length - m[1].length);
            pos = end - vs;
            re.lastIndex = pos;
            if (end > ve) { return end; }
        }
        jsScan(seg.slice(pos), vs + pos);
        return Math.max(ve, vs + pos);
    }
    /** Parses `Type { ... }` where `Type` starts at i and the header (name + brace) is len chars. */
    function parseObject(i, typeName, len) {
        var r = resolveType(typeName);
        var info = null;
        if (r === null) {
            report(file, t, i, "unknown type '" + typeName + "' (not in imported SDK modules)" + quickHint(typeName));
        } else if (r.tooNew !== undefined) {
            report(file, t, i, "type '" + typeName + "' needs " + r.mod + " >= 1." + r.tooNew);
        } else if (r !== "external") {
            info = r;
            checkedCount.objects++;
        }
        var newScope = /(^|\.)(ListItemComponent|ComponentDefinition|Component)$/.test(typeName);
        var isItemComponent = /(^|\.)ListItemComponent$/.test(typeName);
        if (newScope) { idScopes.push({}); }
        if (isItemComponent) { itemDepth.push(0); } else if (itemDepth.length) { itemDepth[itemDepth.length - 1]++; }
        var end = parseBody(i + len, info, typeName);
        if (isItemComponent) { itemDepth.pop(); } else if (itemDepth.length) { itemDepth[itemDepth.length - 1]--; }
        if (newScope) { idScopes.pop(); }
        return end;
    }

    /** Checks member references in JS code: enums, Application, OrientationSupport, SystemDefaults, ListItem. */
    function jsScan(code, base) {
        var re = /(^|[^\w.$])([A-Z]\w*)\.(\w+)(?:\.(\w+))?/g, m;
        while ((m = re.exec(code))) {
            var obj = m[2], mem = m[3], pos = base + m.index + m[1].length;
            var enumComp = null;
            Object.keys(imports).forEach(function (mod) {
                var l = exported[mod + "/" + obj];
                if (l && Object.keys(l[0].comp.enums).length) { enumComp = l[0].comp; }
            });
            if (enumComp) {
                checkedCount.jsRefs++;
                var found = Object.keys(enumComp.enums).some(function (k) { return enumComp.enums[k][mem]; });
                if (!found) { report(file, t, pos, "enum " + obj + " has no member '" + mem + "'"); }
                continue;
            }
            var ctx = { Application: "bb::cascades::Application", OrientationSupport: "bb::cascades::OrientationSupport",
                        SystemDefaults: "bb::cascades::QmlSystemDefaults" }[obj];
            if (ctx && imports["bb.cascades"]) {
                checkedCount.jsRefs++;
                var cc = components[ctx];
                if (!hasMember(cc, mem) && !QOBJECT[mem]) { report(file, t, pos, obj + " has no member '" + mem + "'"); }
                else if (obj === "SystemDefaults" && m[4]) {
                    var sub = components[cc.props[mem].type];
                    if (sub && !sub.props[m[4]]) { report(file, t, pos, "SystemDefaults." + mem + " has no member '" + m[4] + "'"); }
                }
                continue;
            }
            if (obj === "ListItem" && imports["bb.cascades"]) {
                checkedCount.jsRefs++;
                if (itemDepth.length && itemDepth[itemDepth.length - 1] > 1) {
                    report(file, t, pos, "ListItem." + mem + " used below the list item's root (use <rootId>.ListItem." + mem + ")");
                }
                if (!hasMember(components["bb::cascades::QmlListViewAttached"], mem)) {
                    report(file, t, pos, "ListItem has no member '" + mem + "'");
                }
            }
        }
    }

    // Root object: the first `Type {` after the imports.
    var m0 = /(?:^|\n)(\s*)([A-Z]\w*(?:\.[A-Z]\w*)?)\s*\{/.exec(t.replace(/^\s*import[^\n]*/gm, function (s) { return s.replace(/\S/g, " "); }));
    if (!m0) { report(file, t, 0, "no root object found"); return; }
    var typePos = m0.index + (m0[0].length - m0[0].replace(/^\n?\s*/, "").length);
    parseObject(typePos, m0[2], t.slice(typePos).match(/^[A-Z]\w*(?:\.[A-Z]\w*)?\s*\{/)[0].length);

    // "contextObject.member" references against the class header.
    Object.keys(contextMembers).forEach(function (name) {
        var re = new RegExp("(^|[^\\w.$])" + name + "\\.(\\w+)", "g"), m;
        while ((m = re.exec(t))) {
            checkedCount.ctxRefs++;
            if (!contextMembers[name].members[m[2]] && !CONTEXT_BUILTIN[m[2]]) {
                report(file, t, m.index + m[1].length, "context object '" + name + "' has no member '" + m[2] + "'");
            }
        }
    });
}

// ---------------------------------------------------------------- main

function collect(p, out) {
    var st = fs.statSync(p);
    if (st.isDirectory()) {
        fs.readdirSync(p).forEach(function (f) { collect(path.join(p, f), out); });
    } else if (/\.qml$/.test(p)) { out.push(p); }
    return out;
}
var targets = process.argv.slice(3);
if (!targets.length) { targets = [path.join(root, "assets"), path.join(root, "devtools")]; }
var files = [];
targets.forEach(function (p) { if (fs.existsSync(p)) { collect(p, files); } });
files.forEach(checkFile);

if (problems.length) {
    problems.forEach(function (p) { console.error("QML problem: " + p); });
    console.error("check-qml: FAILED, " + problems.length + " problem(s) in " + files.length + " file(s)");
    process.exit(1);
}
console.log("check-qml: OK, " + files.length + " file(s), " + checkedCount.objects + " objects, " +
    checkedCount.bindings + " bindings, " + checkedCount.handlers + " handlers, " +
    checkedCount.jsRefs + " JS member references checked against the SDK type information; " +
    checkedCount.ctxRefs + " context-object member references checked against the C++ headers (" +
    Object.keys(contextMembers).length + " objects).");

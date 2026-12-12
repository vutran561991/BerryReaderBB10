#!/usr/bin/env node
// Static guard for developer-only QML/JS.
//
// A release build has no self-test, perf probe or developer actions, so the context properties
// `selfTest` and `perfProbe` do not exist there. Every use must therefore sit behind
// `devToolsEnabled`. This is a textual check, not a parser (it fails closed: an unusual guard
// style is refused and the fixtures in tests/qml/devonly document the accepted forms):
//   - `selfTest.` / `perfProbe.` (CALL_IDS) and `addAction(<id>)` for ADD_IDS must have the text
//     `devToolsEnabled` earlier on the same line (`visible: devToolsEnabled` bindings), or
//     inside a brace block opened right after `if (devToolsEnabled)`, or after
//     `if (!devToolsEnabled)` appeared earlier in an enclosing block (early return).
//
//   node scripts/check-devonly.js [file ...]     (default: assets/*.qml and assets/*.js)
//
// Exit 0 when clean, 1 with one `file:line: ...` message per violation.
"use strict";
var fs = require("fs");
var path = require("path");

// The only place to edit when a new developer-only name appears.
var CALL_IDS = ["selfTest", "perfProbe"];
var ADD_IDS = ["openSampleAction", "screenshotAction", "devToolsAction"];
var GUARD = "devToolsEnabled";

/** Blanks comments and string contents, keeping newlines so line numbers stay right. */
function blank(src) {
    var out = "";
    var i = 0;
    while (i < src.length) {
        var c = src[i];
        var n = src[i + 1];
        if (c === "/" && n === "/") {
            while (i < src.length && src[i] !== "\n") { i++; }
        } else if (c === "/" && n === "*") {
            i += 2;
            while (i < src.length && !(src[i] === "*" && src[i + 1] === "/")) {
                out += src[i] === "\n" ? "\n" : " ";
                i++;
            }
            i += 2;
        } else if (c === "\"" || c === "'") {
            out += c;
            i++;
            while (i < src.length && src[i] !== c && src[i] !== "\n") { i += src[i] === "\\" ? 2 : 1; out += " "; }
            out += c;
            i++;
        } else {
            out += c;
            i++;
        }
    }
    return out;
}

/** Returns the violations of one file as "file:line: message" strings. */
function checkText(file, src) {
    var problems = [];
    var lines = blank(src).split("\n");
    var guarded = [false]; // one flag per open brace block; index 0 is the file level
    var pending = false;   // `devToolsEnabled` seen, the next `{` opens its guarded block
    var callRe = new RegExp("\\b(" + CALL_IDS.join("|") + ")\\s*\\.", "g");
    var addRe = new RegExp("\\baddAction\\(\\s*(" + ADD_IDS.join("|") + ")\\b", "g");
    lines.forEach(function (line, idx) {
        var guardAt = line.indexOf(GUARD);
        var cuts = [];
        var m;
        callRe.lastIndex = 0;
        while ((m = callRe.exec(line)) !== null) { cuts.push({ id: m[1], pos: m.index }); }
        addRe.lastIndex = 0;
        while ((m = addRe.exec(line)) !== null) { cuts.push({ id: m[1], pos: m.index }); }
        var sawGuard = false;
        for (var p = 0; p < line.length; p++) {
            if (guardAt >= 0 && p === guardAt) {
                sawGuard = true;
                if (line.slice(0, p).replace(/\s+$/, "").slice(-1) === "!") {
                    guarded[guarded.length - 1] = true; // early return: the rest of the block
                } else {
                    pending = true;
                }
                guardAt = line.indexOf(GUARD, p + 1);
            }
            cuts.forEach(function (u) {
                if (u.pos === p && !sawGuard && !guarded.some(Boolean)) {
                    problems.push(file + ":" + (idx + 1) + ": dev-only identifier '" + u.id
                        + "' used outside a " + GUARD + " guard");
                }
            });
            var ch = line[p];
            if (ch === "{") { guarded.push(pending); pending = false; }
            else if (ch === "}") { if (guarded.length > 1) { guarded.pop(); } pending = false; }
            else if (ch === ";") { pending = false; }
        }
    });
    return problems;
}

function defaultFiles() {
    var dir = path.join(__dirname, "..", "assets");
    return fs.readdirSync(dir).filter(function (f) { return /\.(qml|js)$/.test(f); })
        .map(function (f) { return path.join("assets", f); });
}

var files = process.argv.length > 2 ? process.argv.slice(2) : defaultFiles();
var all = [];
files.forEach(function (f) {
    all = all.concat(checkText(f.replace(/\\/g, "/"), fs.readFileSync(f, "utf8")));
});
if (all.length) {
    console.error(all.join("\n"));
    process.exit(1);
}
console.log("check-devonly: OK, " + files.length + " file(s)");

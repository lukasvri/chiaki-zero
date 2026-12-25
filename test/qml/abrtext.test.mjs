// Tests for gui/src/qml/ui/AbrText.js (what the app says about adaptive bitrate), run with plain Node:
//   node test/qml/abrtext.test.mjs
// The file is a QML JavaScript library; qsTranslate, Qt and String.prototype.arg are stubbed like QML has them.
import { readFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import { dirname, join } from "node:path";
import assert from "node:assert/strict";

const here = dirname(fileURLToPath(import.meta.url));
const read = (path) => readFileSync(join(here, "../..", path), "utf8");
const src = read("gui/src/qml/ui/AbrText.js").replace(/^\.pragma library\s*$/m, "");

if (!String.prototype.arg) {
    // QML: replaces the lowest-numbered %N marker.
    String.prototype.arg = function (v) {
        const nums = [...this.matchAll(/%(\d+)/g)].map((m) => Number(m[1]));
        if (!nums.length) return String(this);
        const low = Math.min(...nums);
        return this.split("%" + low).join(String(v));
    };
}
const Qt = { formatDate: (d) => d.toISOString().slice(0, 10) };
const A = new Function("qsTranslate", "Qt", src + "\nreturn { status, shortStatus, hasStored, startKbps, forgetText };")((_ctx, s) => s, Qt);

let failed = 0;
function test(name, fn) {
    try { fn(); console.log("ok   " + name); }
    catch (e) { failed++; console.log("FAIL " + name + "\n     " + e.message); }
}

const clean = { decision: "raised", seconds: 300, episodes: 0, lossPct: 0, reason: "clean stream", peakMbps: 15 };
function away(state, last, cap = 50000) {
    return {
        autoBitrateRemote: true, bitrateRemotePS5: cap, codecRemotePS5: 1, fpsRemotePS5: 60,
        abrStateRemote: state ? { cap: 50000, codec: 1, fps: 60, time: new Date().toISOString(), reason: "", ...state } : {},
        abrLastRemote: last || {}
    };
}
const home = { autoBitrateLocal: true, bitrateLocalPS5: 120000, codecLocalPS5: 1, fpsLocalPS5: 60, abrStateLocal: {}, abrLastLocal: {} };

test("the start value is the one of the app", () => {
    const cpp = read("gui/src/adaptivebitrate.cpp").match(/kAwayStartKbps = (\d+)/);
    assert.equal(A.startKbps("away", 1000000), Number(cpp[1]));
    assert.equal(A.startKbps("away", 8000), 8000);
    assert.equal(A.startKbps("home", 120000), 120000);
});
test("Away with nothing stored says 35, not the maximum", () => {
    for (const last of [undefined, clean, { decision: "unchanged", seconds: 30, reason: "too short" }]) {
        assert.match(A.status(away(null, last), "away"), /starts at 35 Mbps/);
        assert.equal(A.shortStatus(away(null, last), "away"), "Next stream (Away): asks for 35 of 50 Mbps");
    }
    assert.equal(A.hasStored(away(null), "away"), false);
});
test("on the way up it does not say lowered", () => {
    const s = away({ kbps: 26000, reason: "raised after a clean stream" }, clean);
    assert.match(A.status(s, "away"), /asks for 26 Mbps/);
    assert.doesNotMatch(A.status(s, "away") + A.shortStatus(s, "away"), /[Ll]owered/);
    assert.equal(A.hasStored(s, "away"), true);
});
test("a lowered value says so", () => {
    const s = away({ kbps: 15000, reason: "heavy loss in a short stream" }, { decision: "lowered", seconds: 12 });
    assert.match(A.status(s, "away"), /Lowered to 15 Mbps .*heavy loss in a short stream/);
    assert.match(A.shortStatus(s, "away"), /asks for 15 of 50 Mbps \(lowered/);
});
test("a line that can take the maximum asks for it, with nothing to forget", () => {
    const s = away({ kbps: 50000, reason: "clean stream" }, { ...clean, decision: "cleared" });
    assert.match(A.status(s, "away"), /asks for the maximum 50 Mbps/);
    assert.equal(A.shortStatus(s, "away"), "Next stream (Away): asks for the maximum 50 Mbps");
    assert.equal(A.hasStored(s, "away"), false);
});
test("a value that no longer counts starts over", () => {
    const old = new Date(Date.now() - 8 * 86400000).toISOString();
    for (const s of [away({ kbps: 50000, time: old }), away({ kbps: 26000, time: old }), away({ kbps: 50000 }, clean, 80000)]) {
        assert.match(A.status(s, "away"), /35 Mbps/);
        assert.match(A.shortStatus(s, "away"), /asks for 35 of/);
    }
});
test("the button that forgets the value says where the next stream starts", () => {
    assert.equal(A.forgetText(away({ kbps: 45500, reason: "raised after a clean stream" }), "away"), "Start over at 35 Mbps");
    assert.equal(A.forgetText(home, "home"), "Start over at 120 Mbps");
});
test("Home starts at the maximum", () => {
    assert.match(A.status(home, "home"), /asks for the maximum 120 Mbps/);
    assert.equal(A.shortStatus(home, "home"), "Next stream (Home): asks for the maximum 120 Mbps");
});
test("the line in the stream panel is about the next stream", () => {
    // It stands below what the running stream asks for
    const states = [home, { ...home, autoBitrateLocal: false }, { ...home, bitrateLocalPS5: 0 }];
    for (const s of states)
        assert.match(A.shortStatus(s, "home"), /^Next stream \(Home\): /);
    for (const s of [away(null), away({ kbps: 26000 }), away({ kbps: 15000, reason: "loss" }), away({ kbps: 50000 })])
        assert.match(A.shortStatus(s, "away"), /^Next stream \(Away\): /);
});

process.exit(failed ? 1 : 0);

// Tests for gui/src/qml/ui/SystemAdvice.js (per-PC recommendations), run with plain Node:
//   node test/qml/systemadvice.test.mjs
// The file is a QML JavaScript library; qsTranslate and String.prototype.arg are stubbed like QML has them.
import { readdirSync, readFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import { dirname, join } from "node:path";
import assert from "node:assert/strict";

const here = dirname(fileURLToPath(import.meta.url));
const src = readFileSync(join(here, "../../gui/src/qml/ui/SystemAdvice.js"), "utf8")
    .replace(/^\.pragma library\s*$/m, "");

if (!String.prototype.arg) {
    // QML: replaces the lowest-numbered %N marker.
    String.prototype.arg = function (v) {
        const nums = [...this.matchAll(/%(\d+)/g)].map((m) => Number(m[1]));
        if (!nums.length) return String(this);
        const low = Math.min(...nums);
        return this.split("%" + low).join(String(v));
    };
}
const qsTranslate = (_ctx, s) => s;
const exportsList = [...src.matchAll(/^function\s+(\w+)/gm)].map((m) => m[1]);
const A = new Function("qsTranslate", src + "\nreturn {" + exportsList.join(",") + "};")(qsTranslate);

let failed = 0;
function test(name, fn) {
    try { fn(); console.log("ok   " + name); }
    catch (e) { failed++; console.log("FAIL " + name + "\n     " + e.message); }
}

// Intel laptop from the logs of 2026-12-21: 2560x1440 at 120 Hz, Wi-Fi, Windows.
const laptop = { os: "windows", steamDeck: false, gpuVendor: "intel", gpuName: "Intel(R) Arc(TM) Graphics",
                 displayWidth: 2560, displayHeight: 1440, displayHz: 120, link: "wifi" };
const desktop = { os: "windows", steamDeck: false, gpuVendor: "nvidia", gpuName: "NVIDIA GeForce RTX 4070",
                  displayWidth: 3840, displayHeight: 2160, displayHz: 144, link: "wired" };
const deck = { os: "linux", steamDeck: true, gpuVendor: "amd", gpuName: "AMD Custom GPU 0405",
               displayWidth: 1280, displayHeight: 800, displayHz: 60, link: "wifi" };

test("Home profile: Weak connection on Wi-Fi, Recommended when wired", () => {
    assert.equal(A.streamProfile(laptop, "home").value, "stable");
    assert.match(A.streamProfile(laptop, "home").reason, /Wi-Fi/);
    assert.equal(A.streamProfile(desktop, "home").value, "recommended");
    assert.equal(A.streamProfile(laptop, "away").value, "recommended");
});

test("Match refresh: explains the display rate", () => {
    assert.equal(A.matchRefresh(laptop).value, true);
    assert.match(A.matchRefresh(laptop).reason, /120 Hz/);
    assert.match(A.matchRefresh(desktop).reason, /144 Hz/);
    // Same rule as displayrefresh.cpp: highest multiple of 60 not above the current rate.
    assert.match(A.matchRefresh(desktop).reason, /120 Hz/);
    assert.match(A.matchRefresh({ ...laptop, displayHz: 75 }).reason, /60 Hz/);
    assert.doesNotMatch(A.matchRefresh({ ...laptop, displayHz: 75 }).reason, /120/);
    assert.match(A.matchRefresh({ ...laptop, displayHz: 100 }).reason, /60 Hz/);
    assert.match(A.matchRefresh({ ...laptop, displayHz: 50 }).reason, /below 60/);
    // Windows reports 239.76, 119.88 and 59.94 Hz as 239, 119 and 59: these fit too
    for (const hz of [239, 119, 59])
        assert.match(A.matchRefresh({ ...laptop, displayHz: hz }).reason, new RegExp(`^${hz} Hz already shows`));
    assert.match(A.matchRefresh({ ...laptop, displayHz: 143 }).reason, /switches to 120 Hz/);
    assert.equal(A.matchRefresh(deck), null); // the switch exists on Windows only
});

test("Renderer and zero copy", () => {
    assert.equal(A.renderer(laptop).value, 0);
    assert.equal(A.zeroCopy(laptop).value, true);
    assert.equal(A.zeroCopy(deck), null); // the reason is about Direct3D 11, which is Windows only
});

test("Summary names GPU, display and link", () => {
    const s = A.summary(laptop);
    assert.match(s, /Intel/);
    assert.match(s, /2560×1440/);
    assert.match(s, /120 Hz/);
    assert.match(s, /Wi-Fi/);
});

test("Nothing known: safe defaults, no exceptions", () => {
    for (const sys of [{}, null, undefined]) {
        assert.equal(A.streamProfile(sys, "home").value, "recommended");
        assert.equal(A.zeroCopy(sys), null);
        assert.equal(typeof A.summary(sys), "string");
        assert.deepEqual(A.plan(sys, {}), []);
    }
});

test("Plan lists only what differs on the laptop", () => {
    const current = { pictureFilters: true, rendererBackend: 0, decoder: "auto", useZeroCopy: true,
                      matchRefresh: true, homeProfile: "recommended", awayProfile: "recommended" };
    const keys = A.plan(laptop, current).map((c) => c.key).sort();
    assert.deepEqual(keys, ["homeProfile"]);
});

test("Plan keeps a deliberately chosen 30 fps profile", () => {
    const current = { pictureFilters: true, rendererBackend: 0, decoder: "auto", useZeroCopy: true,
                      matchRefresh: true, homeProfile: "fps30", awayProfile: "fps30" };
    assert.deepEqual(A.plan(laptop, current), []);
});

test("Plan never switches the renderer, the decoder or hand-tuned profiles", () => {
    // OpenGL may be the app's own fallback after a Vulkan crash; a chosen decoder and custom values are deliberate.
    const current = { pictureFilters: true, rendererBackend: 1, decoder: "d3d11va", useZeroCopy: false,
                      matchRefresh: false, homeProfile: "custom", awayProfile: "custom" };
    const keys = A.plan(laptop, current).map((c) => c.key).sort();
    assert.deepEqual(keys, ["matchRefresh", "useZeroCopy"]);
});

test("Plan never turns the picture filters back on", () => {
    const current = { pictureFilters: false, rendererBackend: 0, decoder: "auto", useZeroCopy: false,
                      matchRefresh: false, homeProfile: "recommended", awayProfile: "stable" };
    for (const sys of [laptop, desktop, deck]) {
        const keys = A.plan(sys, current).map((c) => c.key);
        assert.ok(!keys.includes("pictureFilters") && !keys.includes("videoPreset"), keys.join());
        assert.ok(keys.length > 0);
    }
});

test("Plan touches only settings that still exist", () => {
    const header = readFileSync(join(here, "../../gui/include/qmlsettings.h"), "utf8");
    const exists = (key) => new RegExp(`Q_PROPERTY\\(\\w+ ${key} READ \\w+ WRITE`).test(header);
    assert.ok(exists("matchRefresh") && !exists("videoPreset")); // the check itself works
    // Every value as far from the advice as an old store can have it
    const current = { pictureFilters: false, videoPreset: 0, rendererBackend: 1, decoder: "d3d11va", useZeroCopy: false,
                      matchRefresh: false, d3d11VkBridge: false, vulkanDecodeMode: 1, smoothFrames: true, framePacing: false, intelVsrMode: 2,
                      fps: 30, wifiDroppedNotif: 40, audioLowLatency: false, homeProfile: "recommended", awayProfile: "stable" };
    for (const sys of [laptop, desktop, deck]) {
        for (const c of A.plan(sys, current))
            assert.ok(c.key === "homeProfile" || c.key === "awayProfile" || exists(c.key), c.key);
    }
});

test("An import or another settings set refreshes every setting on the pages", () => {
    const header = readFileSync(join(here, "../../gui/include/qmlsettings.h"), "utf8");
    const cpp = readFileSync(join(here, "../../gui/src/qmlsettings.cpp"), "utf8");
    const body = (name) => cpp.match(new RegExp(`\\nvoid QmlSettings::${name}\\(\\)\\r?\\n\\{([\\s\\S]*?)\\n\\}`))[1];
    const emitted = new Set([...(body("refreshAllKeys") + body("emitUiOverhaulKeys")).matchAll(/emit (\w+)\(\)/g)].map((m) => m[1]));
    const signals = [...header.matchAll(/Q_PROPERTY\(.* NOTIFY (\w+)\)/g)].map((m) => m[1]);
    assert.ok(signals.length > 50);
    // The overrides come from chiaki_exp.txt, not from the settings store
    const missing = signals.filter((s) => !emitted.has(s) && s !== "experimentOverridesChanged");
    assert.deepEqual(missing, []);
});

test("Plan is empty when everything already matches", () => {
    const current = { pictureFilters: true, rendererBackend: 0, decoder: "auto", useZeroCopy: true,
                      matchRefresh: true, homeProfile: "recommended", awayProfile: "recommended" };
    assert.deepEqual(A.plan(desktop, current), []);
});

// The package only gets the QML modules that gui/src/qml imports. One too many in --check-start makes every update
// fail its start check, and one too few lets a broken package through.
test("The start check asks for exactly the modules that the pages import", () => {
    const qmlDir = join(here, "../../gui/src/qml");
    const own = "org.streetpea.chiaking"; // registered by the app itself
    const modules = (text) => new Set([...text.matchAll(/^\s*import +([A-Za-z][\w.]*)/gm)].map((m) => m[1]));
    const used = new Set(readdirSync(qmlDir, { recursive: true }).filter((f) => f.endsWith(".qml"))
        .flatMap((f) => [...modules(readFileSync(join(qmlDir, f), "utf8"))]).filter((m) => m !== own));
    const main = readFileSync(join(here, "../../gui/src/main.cpp"), "utf8");
    const check = main.match(/component\.setData\(([\s\S]*?), QUrl\(\)\)/)[1].replace(/"\s*"/g, "").replaceAll("\\n", "\n")
        .replace(/^"/, "");
    assert.ok(used.size > 3);
    assert.deepEqual([...modules(check)].sort(), [...used].sort());
});

if (failed) {
    console.log(failed + " test(s) failed");
    process.exit(1);
}
console.log("all SystemAdvice tests passed");

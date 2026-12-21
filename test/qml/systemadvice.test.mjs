// Tests for gui/src/qml/ui/SystemAdvice.js (per-PC recommendations), run with plain Node:
//   node test/qml/systemadvice.test.mjs
// The file is a QML JavaScript library; qsTranslate and String.prototype.arg are stubbed like QML has them.
import { readFileSync } from "node:fs";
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

test("Intel on Windows: Automatic (Direct3D 11 decode), with a reason", () => {
    const r = A.vulkanDecode(laptop);
    assert.equal(r.value, 0);
    assert.match(r.reason, /Intel/);
});

test("Vulkan decoding advice only exists for Intel on Windows", () => {
    assert.equal(A.vulkanDecode(desktop), null);
    assert.equal(A.vulkanDecode(deck), null);
});

test("Upscaling follows display and GPU", () => {
    assert.equal(A.upscaling(laptop).value, 3);   // Balanced for 1440p
    assert.equal(A.upscaling(desktop).value, 4);  // Best for 4K on a dedicated GPU
    assert.equal(A.upscaling(deck).value, 0);     // Fast on Steam Deck
    assert.equal(A.upscaling({ ...deck, displayWidth: 3840, displayHeight: 2160 }).value, 4); // docked to a 4K TV
    assert.equal(A.upscaling({ ...laptop, displayWidth: 3840, displayHeight: 2160 }).value, 3); // 4K on Intel stays Balanced
    assert.match(A.upscaling(laptop).reason, /2560/);
});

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

test("Renderer and bridge", () => {
    assert.equal(A.renderer(laptop).value, 0);
    assert.equal(A.bridge(laptop).value, true);
    assert.equal(A.bridge(deck), null); // Direct3D 11 is Windows only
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
        assert.equal(A.upscaling(sys).value, 3);
        assert.equal(A.streamProfile(sys, "home").value, "recommended");
        assert.equal(A.vulkanDecode(sys), null);
        assert.equal(typeof A.summary(sys), "string");
        assert.deepEqual(A.plan(sys, {}), []);
    }
});

test("Plan lists only what differs on the laptop", () => {
    const current = { videoPreset: 3, rendererBackend: 0, decoder: "auto", d3d11VkBridge: true,
                      vulkanDecodeMode: 0, matchRefresh: true, homeProfile: "recommended", awayProfile: "recommended" };
    const keys = A.plan(laptop, current).map((c) => c.key).sort();
    assert.deepEqual(keys, ["homeProfile"]);
});

test("Plan moves Intel off forced Vulkan decoding, but leaves Never alone", () => {
    const base = { videoPreset: 3, rendererBackend: 0, decoder: "auto", d3d11VkBridge: true,
                   matchRefresh: true, homeProfile: "stable", awayProfile: "recommended" };
    const forced = A.plan(laptop, { ...base, vulkanDecodeMode: 1 });
    assert.deepEqual(forced.map((c) => [c.key, c.value]), [["vulkanDecodeMode", 0]]);
    assert.ok(forced[0].label.length > 0);
    assert.deepEqual(A.plan(laptop, { ...base, vulkanDecodeMode: 2 }), []);
});

test("Plan keeps a deliberately chosen 30 fps profile", () => {
    const current = { videoPreset: 3, rendererBackend: 0, decoder: "auto", d3d11VkBridge: true,
                      vulkanDecodeMode: 2, matchRefresh: true, homeProfile: "fps30", awayProfile: "fps30" };
    assert.deepEqual(A.plan(laptop, current), []);
});

test("Plan never switches the renderer, the decoder or hand-tuned profiles", () => {
    // OpenGL may be the app's own fallback after a Vulkan crash; a chosen decoder and custom values are deliberate.
    const current = { videoPreset: 3, rendererBackend: 1, decoder: "d3d11va", d3d11VkBridge: false,
                      vulkanDecodeMode: 2, matchRefresh: false, homeProfile: "custom", awayProfile: "custom" };
    const keys = A.plan(laptop, current).map((c) => c.key).sort();
    assert.deepEqual(keys, ["d3d11VkBridge", "matchRefresh"]);
});

test("Plan does not downgrade Best upscaling", () => {
    const current = { videoPreset: 4, rendererBackend: 0, decoder: "auto", d3d11VkBridge: true,
                      vulkanDecodeMode: 2, matchRefresh: true, homeProfile: "stable", awayProfile: "recommended" };
    assert.deepEqual(A.plan(laptop, current), []);
});

test("Plan keeps hand-made Custom upscaling", () => {
    const current = { videoPreset: 5, rendererBackend: 0, decoder: "auto", d3d11VkBridge: true,
                      vulkanDecodeMode: 2, matchRefresh: true, homeProfile: "stable", awayProfile: "recommended" };
    assert.deepEqual(A.plan(laptop, current), []);
});

test("Plan is empty when everything already matches", () => {
    const current = { videoPreset: 4, rendererBackend: 0, decoder: "auto", d3d11VkBridge: true,
                      vulkanDecodeMode: 0, matchRefresh: true, homeProfile: "recommended", awayProfile: "recommended" };
    assert.deepEqual(A.plan(desktop, current), []);
});

if (failed) {
    console.log(failed + " test(s) failed");
    process.exit(1);
}
console.log("all SystemAdvice tests passed");

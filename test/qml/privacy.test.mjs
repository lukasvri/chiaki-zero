// Tests for what the QML pages say and show about accounts and personal data, run with plain Node:
//   node test/qml/privacy.test.mjs
import { existsSync, readdirSync, readFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import { dirname, join } from "node:path";
import assert from "node:assert/strict";

const qmlDir = join(dirname(fileURLToPath(import.meta.url)), "../../gui/src/qml");
const read = (file) => readFileSync(join(qmlDir, file), "utf8");

let failed = 0;
function test(name, fn) {
    try { fn(); console.log("ok   " + name); }
    catch (e) { failed++; console.log("FAIL " + name + "\n     " + e.message); }
}

test("Onboarding: linking on the home network needs the account ID, and says so", () => {
    const home = read("OnboardingView.qml").match(/qsTr\("([^"]*8-digit code[^"]*)"\)/);
    assert.ok(home, "the text for the home network choice is missing");
    assert.doesNotMatch(home[1], /no account/i);
    assert.match(home[1], /account ID/);
});

test("The PSN online ID is empty in streamer mode", () => {
    assert.ok(existsSync(join(qmlDir, "ui/Privacy.js")), "ui/Privacy.js is missing");
    const src = read("ui/Privacy.js").replace(/^\.pragma library\s*$/m, "");
    const onlineId = new Function(src + "\nreturn onlineId;")();
    assert.equal(onlineId("player_one", false), "player_one");
    assert.equal(onlineId("player_one", true), "");
    assert.equal(onlineId("", false), "");
    assert.equal(onlineId(undefined, false), "");
});

test("Every page asks Privacy.js before it shows the PSN online ID", () => {
    const direct = [];
    for (const file of readdirSync(qmlDir, { recursive: true }).filter((f) => f.endsWith(".qml"))) {
        read(file).split("\n").forEach((line, i) => {
            if (line.replaceAll("Privacy.onlineId(Chiaki.psnOnlineId,", "").includes("Chiaki.psnOnlineId"))
                direct.push(file + ":" + (i + 1));
        });
    }
    assert.deepEqual(direct, []);
});

test("Add console: no address as a name and no log in streamer mode", () => {
    const wizard = read("AddConsoleWizard.qml").replace(/nameForAddress\([^)]*\)/g, "masked");
    assert.deepEqual(wizard.match(/name: [^,]*\baddress\b(?=[,)])/g) || [], []);
    assert.ok(/id: detailsExpander\s+visible: !wizard\.streamer && /.test(wizard), "\"Show details\" is visible");
});

console.log(failed ? failed + " failed" : "all passed");
process.exit(failed ? 1 : 0);

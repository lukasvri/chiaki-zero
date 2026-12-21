// Tests for what the QML pages say and show about accounts and personal data, run with plain Node:
//   node test/qml/privacy.test.mjs
import { readFileSync } from "node:fs";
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

console.log(failed ? failed + " failed" : "all passed");
process.exit(failed ? 1 : 0);

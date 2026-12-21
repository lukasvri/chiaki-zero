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

// A function of the wizard page, called with streamer mode on or off
function wizardFunction(name, streamer) {
    const src = read("AddConsoleWizard.qml").match(new RegExp("^    function " + name + "\\([^]*?^    }", "m"));
    assert.ok(src, name + " is missing");
    return new Function("streamer", "qsTr", src[0] + "\nreturn " + name + ";")(streamer, (text) => text);
}

test("Add console: the address helpers hide the address in streamer mode only", () => {
    const address = "192.0.2.7";
    for (const name of ["nameForAddress", "maskedAddress"]) {
        assert.equal(wizardFunction(name, false)(address), address);
        const hidden = wizardFunction(name, true)(address);
        assert.ok(hidden, name + " gives no text");
        assert.doesNotMatch(hidden, /192/, name);
    }
});

test("Add console: the list of found consoles leaves the address out in streamer mode", () => {
    const list = read("AddConsoleWizard.qml").match(/id: foundRepeater[^]*?subtitle: \{([^]*?)\n {24}\}/);
    assert.ok(list, "the subtitle of a found console is missing");
    const subtitle = new Function("wizard", "Theme", "modelData", list[1]);
    const show = (streamer) => subtitle({ streamer, consoleLabel: () => "PS5" }, { statusText: () => "On" },
        { ps5: true, state: "ready", address: "192.0.2.7" });
    assert.match(show(false), /192\.0\.2\.7/);
    assert.doesNotMatch(show(true), /192/);
});

// PlayerVisibleName itself is tested by PlayerTextSelfTest
test("The console list masks names that are addresses, also when streamer mode changes", () => {
    const backend = readFileSync(join(qmlDir, "../qmlbackend.cpp"), "utf8");
    const names = backend.match(/^\s*m\["name"\] = .*(?=\n)/gm) || [];
    assert.ok(names.length > 0, "no names found");
    assert.deepEqual(names.filter((line) => /GetHostAddr|host_addr|GetHost\(/.test(line) && !line.includes("PlayerVisibleName(")), []);
    assert.ok(names.some((line) => line.includes("PlayerVisibleName(")), "no name goes through PlayerVisibleName");
    assert.match(backend, /connect\([^;]*&QmlSettings::streamerModeChanged, this, &QmlBackend::hostsChanged\)/);
});

console.log(failed ? failed + " failed" : "all passed");
process.exit(failed ? 1 : 0);

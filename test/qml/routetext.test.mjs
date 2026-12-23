// Tests for gui/src/qml/ui/RouteText.js (PSN and Tailscale in the menu of a console), run with plain Node:
//   node test/qml/routetext.test.mjs
import { readdirSync, readFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import { dirname, join } from "node:path";
import assert from "node:assert/strict";

const here = dirname(fileURLToPath(import.meta.url));
const src = readFileSync(join(here, "../../gui/src/qml/ui/RouteText.js"), "utf8").replace(/^\.pragma library\s*$/m, "");
const R = new Function("qsTranslate", src + "\nreturn { psnText, addressText, tailscaleText };")((_ctx, s) => s);
const rows = (routes) => [R.psnText(routes), R.addressText(routes), R.tailscaleText(routes)].filter((t) => t !== "");

const PSN = "Play over PSN";
// Settings > Advanced > "Use Tailscale when away"
const on = (routes) => ({ ...routes, useTailscale: true });
const cases = [
    ["not linked", null, []],
    ["unknown console", on({ psn: "", address: "", tailscale: "on" }), []],
    ["answers over Tailscale", on({ psn: "ready", address: "tailscale", tailscale: "on" }), [PSN, "Play over Tailscale"]],
    ["at home", on({ psn: "ready", address: "lan", tailscale: "on" }), [PSN, "Play over local network"]],
    ["public address", on({ psn: "ready", address: "internet", tailscale: "" }), [PSN, "Play over saved address"]],
    ["only PSN, Tailscale on", on({ psn: "ready", address: "", tailscale: "on" }), [PSN, "Add Tailscale address…"]],
    ["only PSN, Tailscale off", on({ psn: "ready", address: "", tailscale: "off" }), [PSN, "Open Tailscale…"]],
    ["saved home address, Tailscale off", on({ psn: "ready", address: "saved", tailscale: "off" }), [PSN, "Play over saved address", "Open Tailscale…"]],
    ["saved Tailscale address, Tailscale off", on({ psn: "ready", address: "tailscale", tailscale: "off" }), [PSN, "Play over Tailscale", "Open Tailscale…"]],
    ["no Tailscale on the PC", on({ psn: "ready", address: "", tailscale: "" }), [PSN]],
    ["signed out", on({ psn: "signIn", address: "tailscale", tailscale: "on" }), ["Sign in to play over PSN…", "Play over Tailscale"]],
    ["not on the account: the click explains it", on({ psn: "missing", address: "lan", tailscale: "" }), [PSN, "Play over local network"]],
    // The switch is off by default: PSN, the home network and an address that is not Tailscale's are what is left
    ["off: away, answers over Tailscale", { psn: "ready", address: "tailscale", tailscale: "on" }, [PSN]],
    ["off: signed out", { psn: "signIn", address: "tailscale", tailscale: "on" }, ["Sign in to play over PSN…"]],
    ["off: only PSN, Tailscale on", { psn: "ready", address: "", tailscale: "on" }, [PSN]],
    ["off: only PSN, Tailscale off", { psn: "ready", address: "", tailscale: "off" }, [PSN]],
    ["off: at home", { psn: "ready", address: "lan", tailscale: "on" }, [PSN, "Play over local network"]],
    ["off: public address", { psn: "ready", address: "internet", tailscale: "off" }, [PSN, "Play over saved address"]],
    ["off: saved home address", { psn: "ready", address: "saved", tailscale: "off" }, [PSN, "Play over saved address"]]
];
let failed = 0;
for (const [name, routes, want] of cases) {
    try { assert.deepEqual(rows(routes), want); console.log("ok   " + name); }
    catch (e) { failed++; console.log("FAIL " + name + "\n     " + e.message); }
}

// No other text in the pages, the guide for new players or the menus advises or mentions Tailscale
const button = /qsTr\("Play over Tailscale"\)/; // offered when PSN has failed and the console answers this way
const allowed = {
    "ui/RouteText.js": /./, // the cases above
    "settings/AdvancedPage.qml": /./,
    "settings/SettingsSearchIndex.js": /page: "advanced", rowId: "useTailscale"/,
    "stream/StreamPanel.qml": /reason === "tailscale" \? "Tailscale"/, // how this stream is connected
    "StreamView.qml": button,
    "ui/ConnectOverlay.qml": button
};
const qmlDir = join(here, "../../gui/src/qml");
const mentions = [];
for (const file of readdirSync(qmlDir, { recursive: true }).filter((f) => /\.(qml|js)$/.test(f))) {
    const allow = allowed[file.replaceAll("\\", "/")];
    readFileSync(join(qmlDir, file), "utf8").split("\n").forEach((line, i) => {
        if (/"[^"]*Tailscale/.test(line) && !(allow && allow.test(line)))
            mentions.push(file + ":" + (i + 1));
    });
}
try { assert.deepEqual(mentions, []); console.log("ok   no other page mentions Tailscale"); }
catch (e) { failed++; console.log("FAIL no other page mentions Tailscale\n     " + e.message); }
process.exit(failed ? 1 : 0);

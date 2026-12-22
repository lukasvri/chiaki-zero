// Tests for gui/src/qml/ui/RouteText.js (PSN and Tailscale in the menu of a console), run with plain Node:
//   node test/qml/routetext.test.mjs
import { readFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import { dirname, join } from "node:path";
import assert from "node:assert/strict";

const here = dirname(fileURLToPath(import.meta.url));
const src = readFileSync(join(here, "../../gui/src/qml/ui/RouteText.js"), "utf8").replace(/^\.pragma library\s*$/m, "");
const R = new Function("qsTranslate", src + "\nreturn { psnText, addressText, tailscaleText };")((_ctx, s) => s);
const rows = (routes) => [R.psnText(routes), R.addressText(routes), R.tailscaleText(routes)].filter((t) => t !== "");

const PSN = "Play over PSN";
const cases = [
    ["not linked", null, []],
    ["unknown console", { psn: "", address: "", tailscale: "on" }, []],
    ["answers over Tailscale", { psn: "ready", address: "tailscale", tailscale: "on" }, [PSN, "Play over Tailscale"]],
    ["at home", { psn: "ready", address: "lan", tailscale: "on" }, [PSN, "Play over local network"]],
    ["public address", { psn: "ready", address: "internet", tailscale: "" }, [PSN, "Play over saved address"]],
    ["only PSN, Tailscale on", { psn: "ready", address: "", tailscale: "on" }, [PSN, "Add Tailscale address…"]],
    ["only PSN, Tailscale off", { psn: "ready", address: "", tailscale: "off" }, [PSN, "Open Tailscale…"]],
    ["saved home address, Tailscale off", { psn: "ready", address: "saved", tailscale: "off" }, [PSN, "Play over saved address", "Open Tailscale…"]],
    ["saved Tailscale address, Tailscale off", { psn: "ready", address: "tailscale", tailscale: "off" }, [PSN, "Play over Tailscale", "Open Tailscale…"]],
    ["no Tailscale on the PC", { psn: "ready", address: "", tailscale: "" }, [PSN]],
    ["signed out", { psn: "signIn", address: "tailscale", tailscale: "on" }, ["Sign in to play over PSN…", "Play over Tailscale"]],
    ["not on the account: the click explains it", { psn: "missing", address: "lan", tailscale: "" }, [PSN, "Play over local network"]]
];
let failed = 0;
for (const [name, routes, want] of cases) {
    try { assert.deepEqual(rows(routes), want); console.log("ok   " + name); }
    catch (e) { failed++; console.log("FAIL " + name + "\n     " + e.message); }
}
process.exit(failed ? 1 : 0);

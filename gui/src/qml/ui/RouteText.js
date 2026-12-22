.pragma library

// The ways to reach one console, as menu rows of its card on the home screen.
// routes: Chiaki.connectRoutes(hostId) = { psn: "ready" | "signIn" | "missing" | "" ,
//   address: "tailscale" | "lan" (answers on this network) | "saved" | "internet" | "", tailscale: "on" | "off" | "" (not installed),
//   useTailscale: Settings > Advanced; without it no row is about Tailscale }

function tr(s) { return qsTranslate("RouteText", s); }

function psnText(routes) {
    if (!routes || !routes.psn)
        return "";
    return routes.psn === "signIn" ? tr("Sign in to play over PSN…") : tr("Play over PSN");
}

function addressText(routes) {
    switch (routes ? routes.address : "") {
    case "tailscale": return routes.useTailscale ? tr("Play over Tailscale") : "";
    case "lan": return tr("Play over local network");
    case "saved":
    case "internet": return tr("Play over saved address");
    default: return "";
    }
}

// What is missing for playing over Tailscale, when it is on this PC.
function tailscaleText(routes) {
    if (!routes || !routes.psn || !routes.useTailscale)
        return "";
    if (routes.tailscale === "off")
        return tr("Open Tailscale…");
    return routes.tailscale === "on" && !routes.address ? tr("Add Tailscale address…") : "";
}

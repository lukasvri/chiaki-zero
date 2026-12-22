.pragma library

// The ways to reach one console, as menu rows of its card on the home screen.
// routes: Chiaki.connectRoutes(hostId) = { psn: "ready" | "signIn" | "missing" | "" ,
//   address: "tailscale" | "lan" | "internet" | "", tailscale: "on" | "off" | "" (not installed) }

function tr(s) { return qsTranslate("RouteText", s); }

function psnText(routes) {
    if (!routes || !routes.psn)
        return "";
    return routes.psn === "signIn" ? tr("Sign in to play over PSN…") : tr("Play over PSN");
}

function addressText(routes) {
    switch (routes ? routes.address : "") {
    case "tailscale": return tr("Play over Tailscale");
    case "lan": return tr("Play over the local network");
    case "internet": return tr("Play over the saved address");
    default: return "";
    }
}

// Tailscale is on this PC, but this console can't be played over it yet.
function tailscaleText(routes) {
    if (!routes || !routes.psn || routes.address === "tailscale")
        return "";
    if (routes.tailscale === "off")
        return tr("Open Tailscale…");
    return routes.tailscale === "on" && !routes.address ? tr("Add Tailscale address…") : "";
}

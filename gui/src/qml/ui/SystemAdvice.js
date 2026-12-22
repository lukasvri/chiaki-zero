.pragma library

// Recommendations for THIS PC: what to pick depends on the GPU, the display, the network link and the
// platform, so the same app gives a laptop on Wi-Fi other advice than a wired desktop with a big GPU.
// Import with: import "../ui/SystemAdvice.js" as SystemAdvice
//
// sys is Chiaki.systemInfo (QmlBackend::systemInfo, gui/src/systeminfo.cpp):
//   { os: "windows" | "osx" | "linux" | "other", steamDeck: bool,
//     gpuVendor: "intel" | "nvidia" | "amd" | "apple" | "other" | "", gpuName: string,
//     displayWidth, displayHeight (physical pixels), displayHz, link: "wifi" | "wired" | "other" | "" }
// Unknown fields are allowed: every function then falls back to the general recommendation.
//
// Each advice function returns { value, text, reason } or null when the setting does not apply here.
// value uses the setting's stored values; text is the value as shown; reason says why, for this PC.
// Tests: test/qml/systemadvice.test.mjs (node).

function info(sys) {
    return sys || {};
}

function isWindows(sys) {
    return info(sys).os === "windows";
}

function dedicatedGpu(sys) {
    var v = info(sys).gpuVendor;
    return v === "nvidia" || v === "amd";
}

function vendorName(v) {
    switch (v) {
    case "intel": return "Intel";
    case "nvidia": return "NVIDIA";
    case "amd": return "AMD";
    case "apple": return "Apple";
    default: return "";
    }
}

function displayText(sys) {
    var s = info(sys);
    if (!(s.displayWidth > 0 && s.displayHeight > 0))
        return "";
    var t = s.displayWidth + "×" + s.displayHeight;
    if (s.displayHz > 0)
        t = qsTranslate("SystemAdvice", "%1 at %2 Hz").arg(t).arg(Math.round(s.displayHz));
    return t;
}

function linkText(link) {
    switch (link) {
    case "wifi": return qsTranslate("SystemAdvice", "Wi-Fi");
    case "wired": return qsTranslate("SystemAdvice", "wired network");
    default: return "";
    }
}

// "Intel(R) Arc(TM) Graphics · 2560×1440 at 120 Hz · Wi-Fi · Windows" (only the parts that are known).
function summary(sys) {
    var s = info(sys);
    var parts = [];
    var gpu = s.gpuName || vendorName(s.gpuVendor);
    if (gpu)
        parts.push(gpu);
    var d = displayText(s);
    if (d)
        parts.push(d);
    var l = linkText(s.link);
    if (l)
        parts.push(l);
    if (s.steamDeck)
        parts.push("Steam Deck");
    else if (s.os === "windows")
        parts.push("Windows");
    else if (s.os === "osx")
        parts.push("macOS");
    else if (s.os === "linux")
        parts.push("Linux");
    return parts.join(" · ");
}

// Settings > Picture > Upscaling (videoPreset: 0 Fast, 3 Balanced, 4 Best).
function upscaling(sys) {
    var s = info(sys);
    if (s.steamDeck && !(s.displayHeight > 1080))
        return { value: 0, text: qsTranslate("SystemAdvice", "Fast"),
                 reason: qsTranslate("SystemAdvice", "Steam Deck: the screen is smaller than the 1080p stream, so Fast looks the same and saves battery.") };
    if (s.displayHeight >= 2160 && dedicatedGpu(s))
        return { value: 4, text: qsTranslate("SystemAdvice", "Best"),
                 reason: qsTranslate("SystemAdvice", "A 4K display doubles the stream's size; %1 has the headroom for the sharper base filter.").arg(vendorName(s.gpuVendor)) };
    if (s.displayHeight > 1080)
        return { value: 3, text: qsTranslate("SystemAdvice", "Balanced"),
                 reason: qsTranslate("SystemAdvice", "Enlarges the 1080p stream to your %1 display with sharper edges, light enough for integrated GPUs.").arg(s.displayWidth + "×" + s.displayHeight) };
    if (s.displayHeight > 0)
        return { value: 3, text: qsTranslate("SystemAdvice", "Balanced"),
                 reason: qsTranslate("SystemAdvice", "Your display matches the 1080p stream; Balanced still removes banding and cleans up colour edges.") };
    return { value: 3, text: qsTranslate("SystemAdvice", "Balanced"), reason: "" };
}

// Settings > Advanced > Renderer (rendererBackend: 0 Vulkan, 1 OpenGL).
function renderer(sys) {
    var s = info(sys);
    if (s.os !== "windows" && s.os !== "linux")
        return null;
    return { value: 0, text: "Vulkan",
             reason: isWindows(s)
                 ? qsTranslate("SystemAdvice", "Vulkan runs directly on your GPU for lowest lag and full HDR support. OpenGL is slower.")
                 : qsTranslate("SystemAdvice", "Vulkan supports HDR and lower display lag.") };
}

// Settings > Advanced > Direct3D 11 -> Vulkan bridge (Windows only).
function bridge(sys) {
    if (!isWindows(sys))
        return null;
    return { value: true, text: qsTranslate("SystemAdvice", "On"),
             reason: qsTranslate("SystemAdvice", "Connects Direct3D 11 video decoding directly to Vulkan on your GPU for lowest lag.") };
}

// Settings > Advanced > Vulkan video decoding (Intel) (vulkanDecodeMode: 0 Automatic, 1 Always, 2 Never).
// Intel's Windows driver lost the GPU device on the first Vulkan-decoded frame on an Intel laptop
// (v2.1.1 log, 2026-12-21); Automatic now means Direct3D 11 decode (Settings::IntelVulkanDecodeChoice).
function vulkanDecode(sys) {
    var s = info(sys);
    if (!isWindows(s) || s.gpuVendor !== "intel")
        return null;
    return { value: 0, text: qsTranslate("SystemAdvice", "Automatic"),
             reason: qsTranslate("SystemAdvice", "Automatic uses Direct3D 11 video decoding with Vulkan on Intel GPUs for best stability, avoiding known Intel Vulkan decoder crashes.") };
}

// Settings > Stream > Stream profile, per place ("recommended" | "fps30" | "stable").
function streamProfile(sys, loc) {
    var s = info(sys);
    if (loc === "home") {
        if (s.link === "wifi")
            return { value: "stable", text: qsTranslate("SystemAdvice", "Weak connection"),
                     reason: qsTranslate("SystemAdvice", "This PC is on Wi-Fi: 30 Mbps with adaptive bitrate avoids stutter and dropped frames on wireless connections.") };
        return { value: "recommended", text: qsTranslate("SystemAdvice", "Recommended"),
                 reason: s.link === "wired"
                     ? qsTranslate("SystemAdvice", "Wired network: the full 120 Mbps gives the cleanest picture.")
                     : "" };
    }
    return { value: "recommended", text: qsTranslate("SystemAdvice", "Recommended"),
             reason: qsTranslate("SystemAdvice", "Up to 50 Mbps takes advantage of fast fiber over Tailscale. On a slower network, adaptive bitrate makes the next stream ask for less.") };
}

// Settings > Picture > Match display refresh rate (Windows only).
function matchRefresh(sys) {
    var s = info(sys);
    if (!isWindows(s))
        return null;
    // Same rule as RefreshFits in gui/src/picturelogic.cpp for a 60 fps stream: keep a multiple of 60 (Windows
    // reports 59.94 Hz as 59, 119.88 as 119), else switch to the highest one that is not above the current rate.
    var hz = Math.round(s.displayHz || 0);
    var reason = "";
    if (hz > 0 && (hz % 60 === 0 || (hz + 1) % 60 === 0))
        reason = qsTranslate("SystemAdvice", "%1 Hz already shows 30 and 60 fps evenly, so it rarely switches; leaving it on costs nothing.").arg(hz);
    else if (hz >= 60)
        reason = qsTranslate("SystemAdvice", "%1 Hz does not divide evenly by 60: while streaming the display switches to %2 Hz so every frame is shown equally long.")
            .arg(hz).arg(Math.floor(hz / 60) * 60);
    else if (hz > 0)
        reason = qsTranslate("SystemAdvice", "%1 Hz is below 60, so there is no rate to switch to; it changes nothing here.").arg(hz);
    return { value: true, text: qsTranslate("SystemAdvice", "On"), reason: reason };
}

// What "Use recommended settings for this PC" changes, given the current values:
//   current = { videoPreset, d3d11VkBridge, vulkanDecodeMode, matchRefresh, homeProfile, awayProfile }
// Left alone on purpose: the renderer (OpenGL may be the app's own fallback after a Vulkan crash, and
// switching needs a restart), the decoder (a specific one is a deliberate choice), Custom and Best
// upscaling, "30 fps games" (picked for a game) and customized profiles ("custom": hand-tuned values).
// Returns [{ key, value, label }] for the settings that differ; the caller applies them.
function plan(sys, current) {
    var out = [];
    if (!sys)
        return out;
    var c = current || {};
    function add(key, advice, label) {
        if (advice && c[key] !== undefined && c[key] !== advice.value)
            out.push({ key: key, value: advice.value, label: label + ": " + advice.text });
    }
    if (c.videoPreset !== 5 && c.videoPreset !== 4)
        add("videoPreset", upscaling(sys), qsTranslate("SystemAdvice", "Upscaling"));
    add("d3d11VkBridge", bridge(sys), qsTranslate("SystemAdvice", "Direct3D 11 → Vulkan bridge"));
    if (c.vulkanDecodeMode === 1) // Never and Automatic decode the same way on Intel; only Always is risky
        add("vulkanDecodeMode", vulkanDecode(sys), qsTranslate("SystemAdvice", "Vulkan video decoding"));
    add("matchRefresh", matchRefresh(sys), qsTranslate("SystemAdvice", "Match display refresh rate"));
    if (c.homeProfile !== "fps30" && c.homeProfile !== "custom")
        add("homeProfile", streamProfile(sys, "home"), qsTranslate("SystemAdvice", "Home profile"));
    if (c.awayProfile !== "fps30" && c.awayProfile !== "custom")
        add("awayProfile", streamProfile(sys, "away"), qsTranslate("SystemAdvice", "Away profile"));
    return out;
}

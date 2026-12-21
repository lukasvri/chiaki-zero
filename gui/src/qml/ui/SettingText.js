.pragma library

// Shared title / help / recommendation texts for settings that appear both in Settings and in the
// in-stream panel (F1), so both say the same thing. Other rows keep their own qsTr strings.
//   title(key), help(key), recommended(key, loc)   loc: "home" | "away" (only where it differs)

function entry(key, loc) {
    switch (key) {
    case "streamProfile":
        return { title: qsTranslate("SettingText", "Stream profile"),
                 help: qsTranslate("SettingText", "Sets resolution, frame rate, bitrate, codec and adaptive bitrate together. Picture and audio settings stay separate."),
                 recommended: qsTranslate("SettingText", "Recommended") };
    case "fps":
        return { title: qsTranslate("SettingText", "Frame rate"),
                 help: qsTranslate("SettingText", "60 fps makes motion smoother. Choose 30 fps for games that run at 30 fps."),
                 recommended: qsTranslate("SettingText", "60 (30 for 30 fps games)") };
    case "bitrate":
        return { title: qsTranslate("SettingText", "Maximum bitrate"),
                 help: qsTranslate("SettingText", "A lower maximum leaves room for other traffic and helps prevent packet loss."),
                 recommended: loc === "away" ? qsTranslate("SettingText", "12 Mbps") : qsTranslate("SettingText", "120 Mbps") };
    case "codec":
        return { title: qsTranslate("SettingText", "Video codec"),
                 help: qsTranslate("SettingText", "H.265 gives the same picture for far fewer bits and decodes most efficiently on most current GPUs."),
                 recommended: "H.265" };
    case "autoBitrate":
        return { title: qsTranslate("SettingText", "Adaptive bitrate"),
                 help: qsTranslate("SettingText", "If a stream had repeated packet loss while it was busy, the next stream asks for less; clean streams restore the maximum."),
                 recommended: loc === "home" ? qsTranslate("SettingText", "Off") : qsTranslate("SettingText", "On") };
    case "upscaling":
        return { title: qsTranslate("SettingText", "Upscaling"),
                 help: qsTranslate("SettingText", "How the 1080p stream is enlarged to your screen. Fast: lightweight bicubic. Balanced: spline16 with anti-ringing and sharper colour edges, recommended for gaming. Best: lanczos with strong anti-ringing and sharper colour edges, measured sharpest for 1440p."),
                 recommended: qsTranslate("SettingText", "Balanced") };
    // Fast, Balanced and Best. The default lives only in gui/src/settings.cpp (kUpscaleSharpnessDefault);
    // the UI shows it via Chiaki.settings.upscaleSharpnessDefault, so there is no "recommended" text here.
    case "upscaleSharpness":
        return { title: qsTranslate("SettingText", "Sharpness"),
                 help: qsTranslate("SettingText", "How much edges are sharpened after upscaling. Lower looks more natural; higher looks crisper but can look harsh. 0 % turns sharpening off.") };
    case "deband":
        return { title: qsTranslate("SettingText", "Remove banding"),
                 help: qsTranslate("SettingText", "Smooths the stripes the stream's compression leaves in dark skies and flat walls. Costs well under 1 ms and kept the same detail in tests."),
                 recommended: qsTranslate("SettingText", "On") };
    case "scalingFilter":
        return { title: qsTranslate("SettingText", "Scaling filter"),
                 help: qsTranslate("SettingText", "The filter Balanced uses to enlarge the picture before sharpening; Spline16 is slightly lighter, Lanczos slightly crisper."),
                 recommended: "Spline16" };
    case "vsync":
        return { title: qsTranslate("SettingText", "VSync"),
                 help: qsTranslate("SettingText", "Prevents tearing at the cost of a little delay; the app's frame pacing usually makes it unnecessary."),
                 recommended: qsTranslate("SettingText", "Off") };
    case "matchRefresh":
        return { title: qsTranslate("SettingText", "Match display refresh rate"),
                 help: qsTranslate("SettingText", "Switches your monitor to 120 Hz while streaming so 30 and 60 fps frames are shown evenly, and switches it back afterwards."),
                 recommended: qsTranslate("SettingText", "On") };
    case "volume":
        return { title: qsTranslate("SettingText", "Volume"),
                 help: qsTranslate("SettingText", "Stream volume, separate from the system volume."),
                 recommended: "100 %" };
    case "outputDevice":
        return { title: qsTranslate("SettingText", "Output device"),
                 help: qsTranslate("SettingText", "Where game sound plays; Automatic follows the system default output."),
                 recommended: qsTranslate("SettingText", "Automatic") };
    case "lowLatencyAudio":
        return { title: qsTranslate("SettingText", "Low-latency audio"),
                 help: qsTranslate("SettingText", "Keeps the sound buffer small and adapts it to the network."),
                 recommended: qsTranslate("SettingText", "On") };
    default:
        return { title: key, help: "", recommended: "" };
    }
}

function title(key) {
    return entry(key).title;
}

function help(key) {
    return entry(key).help;
}

function recommended(key, loc) {
    return entry(key, loc).recommended;
}

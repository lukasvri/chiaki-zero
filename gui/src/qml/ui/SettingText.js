.pragma library

// Shared title / help / recommendation texts for settings that appear both in Settings and in the
// in-stream panel (F1), so both say the same thing. Other rows keep their own qsTr strings.
//   title(key), help(key), recommended(key, loc)   loc: "home" | "away" (only where it differs)

function entry(key, loc) {
    switch (key) {
    case "streamProfile":
        return { title: qsTranslate("SettingText", "Stream profile"),
                 help: qsTranslate("SettingText", "A ready-made set of resolution, smoothness, and video quality for this location. Picture and sound settings stay separate."),
                 recommended: qsTranslate("SettingText", "Recommended") };
    case "fps":
        return { title: qsTranslate("SettingText", "Frame rate"),
                 help: qsTranslate("SettingText", "60 fps makes motion smoother. Choose 30 fps for games that run at 30 fps."),
                 recommended: qsTranslate("SettingText", "60 (30 for 30 fps games)") };
    case "bitrate":
        return { title: qsTranslate("SettingText", "Maximum bitrate"),
                 help: qsTranslate("SettingText", "Higher gives a cleaner picture on fast internet. Lower leaves room for other devices and prevents stutter."),
                 recommended: loc === "away" ? qsTranslate("SettingText", "50 Mbps") : qsTranslate("SettingText", "120 Mbps") };
    case "codec":
        return { title: qsTranslate("SettingText", "Video codec"),
                 help: qsTranslate("SettingText", "H.265 gives a much sharper picture at the same bitrate and decodes efficiently on modern GPUs."),
                 recommended: "H.265" };
    case "autoBitrate":
        return { title: qsTranslate("SettingText", "Adaptive bitrate"),
                 help: qsTranslate("SettingText", "If a stream repeatedly loses packets, the next stream asks for a lower bitrate. After steady streams it goes back up step by step. Away from home it starts at 20 Mbps. The bitrate doesn't change during a stream."),
                 recommended: loc === "home" ? qsTranslate("SettingText", "Off") : qsTranslate("SettingText", "On") };
    case "upscaling":
        return { title: qsTranslate("SettingText", "Upscaling"),
                 help: qsTranslate("SettingText", "How the 1080p stream is enlarged to fit your screen. Fast: lightest and coolest. Balanced: sharp ZeroWave-43 picture with low GPU load (recommended). Best: a sharper base filter for slightly more GPU use, almost the same picture with ZeroWave at 50 % sharpness."),
                 recommended: qsTranslate("SettingText", "Balanced") };
    // Fast, Balanced and Best. The default lives only in gui/src/settings.cpp (kUpscaleSharpnessDefault);
    // the UI shows it via Chiaki.settings.upscaleSharpnessDefault, so there is no "recommended" text here.
    case "upscaleSharpness":
        return { title: qsTranslate("SettingText", "Sharpness"),
                 help: qsTranslate("SettingText", "Controls how strongly fine detail is sharpened. Lower looks softer and more natural; higher looks crisper. 0 % turns it off.") };
    case "deband":
        return { title: qsTranslate("SettingText", "Remove banding"),
                 help: qsTranslate("SettingText", "Smooths visible colour stripes in dark skies and shadows with almost zero GPU cost."),
                 recommended: qsTranslate("SettingText", "On") };
    case "scalingFilter":
        return { title: qsTranslate("SettingText", "Scaling style"),
                 help: qsTranslate("SettingText", "Smooth is light and clean (recommended). Crisp is sharper. Soft smooths angled lines at higher GPU cost. With ZeroWave at 50 % sharpness you will hardly see a difference."),
                 recommended: qsTranslate("SettingText", "Smooth") };
    case "vsync":
        return { title: qsTranslate("SettingText", "VSync"),
                 help: qsTranslate("SettingText", "Stops screen tearing at the cost of a little delay. Usually not needed because frame pacing already keeps motion smooth."),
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
                 help: qsTranslate("SettingText", "Keeps the audio buffer small and adapts automatically to your network."),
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

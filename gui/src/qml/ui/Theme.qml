pragma Singleton
import QtQuick

import org.streetpea.chiaking

// Design tokens for the whole app. Screens and components only read it.
// Sizes scale with `s` (TV mode = 1.33). Every token name from the first version is kept
// (some as aliases of the newer, more specific tokens), so older screens keep working.
//
// Layers, from back to front: bg (canvas) -> surface1 (cards, sidebar) -> surface2 (menus,
// popups, toasts, stream panel) -> surface3 (dialogs, sheets). Control fills (fill*) are
// translucent so they work on any layer.
QtObject {
    id: theme

    // ---- mode / scale ----
    readonly property bool tv: Chiaki.settings.uiMode === 1
    readonly property real s: tv ? 1.33 : 1.0
    // Reduced motion: all durations become 0. No setting yet; kept as one switch for later.
    readonly property bool reduceMotion: false

    // ---- font ----
    // The Material style would otherwise pick Roboto when it happens to be installed and the
    // system font elsewhere, so the same build looked different per machine. Pick the first
    // modern UI family that exists on this system.
    readonly property string fontFamily: {
        const wanted = ["Inter", "Segoe UI Variable Text", "Segoe UI", "SF Pro Text", ".AppleSystemUIFont",
                        "Helvetica Neue", "Noto Sans", "Cantarell", "Ubuntu", "DejaVu Sans"];
        const have = Qt.fontFamilies();
        for (let i = 0; i < wanted.length; ++i) {
            if (have.indexOf(wanted[i]) >= 0)
                return wanted[i];
        }
        return Qt.application.font.family;
    }
    readonly property string fontMono: Qt.platform.os === "windows" ? "Consolas"
                                     : (Qt.platform.os === "osx" ? "Menlo" : "monospace")

    // ---- colours: layers (opaque) ----
    // bg / bgTop / bgBottom / bgHero are baked into ui/bg_dither*.png: change them together.
    readonly property color bg: "#0b0f14"
    readonly property color bgTop: "#10151d"
    readonly property color bgBottom: "#07090c"
    readonly property color bgHero: "#0f1d2c"
    readonly property color surface1: "#151a23"
    readonly property color surface2: "#1c222d"
    readonly property color surface3: "#232a37"
    readonly property color scrim: Qt.rgba(0, 0, 0, 0.55)

    // ---- colours: control fills (translucent, nest on any layer) ----
    readonly property color fill: Qt.rgba(1, 1, 1, 0.06)
    readonly property color fillHover: Qt.rgba(1, 1, 1, 0.10)
    readonly property color fillPressed: Qt.rgba(1, 1, 1, 0.04)
    readonly property color fillSelected: Qt.rgba(1, 1, 1, 0.12)
    readonly property color rowHover: Qt.rgba(1, 1, 1, 0.035)

    // ---- colours: strokes ----
    readonly property color stroke: Qt.rgba(1, 1, 1, 0.08)
    readonly property color strokeStrong: Qt.rgba(1, 1, 1, 0.16)
    readonly property color highlight: Qt.rgba(1, 1, 1, 0.05)     // 1 px top edge on raised cards
    readonly property color outline: "#6b778c"                     // field / switch borders (3.8:1)

    // ---- colours: text ----
    readonly property color text: "#f2f5f9"
    readonly property color textSubtle: "#aab4c3"
    readonly property color textMuted: "#8892a2"                   // readable secondary info (>= 5:1)
    readonly property color textDisabled: "#636d7e"                // disabled controls only

    // ---- colours: accent ----
    readonly property color accent: "#00a7ff"
    readonly property color accentHover: "#33b8ff"
    readonly property color accentPressed: "#0090e0"
    // Text / icons on accent fills (7.2:1). Not called "onAccent": next to the `accent` property QML
    // reads that name as a signal handler and the whole Theme fails to load.
    readonly property color textOnAccent: "#04121f"
    readonly property color accentSubtle: Qt.rgba(0, 0.655, 1, 0.14)
    readonly property color accentSubtleHover: Qt.rgba(0, 0.655, 1, 0.20)
    readonly property color accentStroke: Qt.rgba(0, 0.655, 1, 0.45)

    // ---- colours: semantic ----
    readonly property color success: "#4cc38a"
    readonly property color warning: "#f5b84a"
    readonly property color danger: "#ff7b72"
    readonly property color info: accent

    // ---- colours: focus ----
    readonly property color focusRing: "#ffffff"

    // ---- aliases kept from the first token set ----
    readonly property color card: fill
    readonly property color cardBorder: stroke
    readonly property color cardHover: fillHover
    readonly property color accentSoft: accentSubtle
    readonly property color panelBg: Qt.rgba(bgTop.r, bgTop.g, bgTop.b, 0.94)

    // ---- radii (controls radiusS, cards / popups radiusM, dialogs radiusL) ----
    readonly property real radiusXS: 4
    readonly property real radiusS: 8
    readonly property real radiusM: 12
    readonly property real radiusL: 16
    readonly property real radiusXL: 24
    readonly property real radiusPill: 999

    // ---- spacing (4 / 8 grid) ----
    readonly property real spaceHalf: 2 * s
    readonly property real space1: 4 * s
    readonly property real space2: 8 * s
    readonly property real space3: 12 * s
    readonly property real space4: 16 * s
    readonly property real space5: 20 * s
    readonly property real space6: 24 * s
    readonly property real space8: 32 * s
    readonly property real space10: 40 * s
    readonly property real space12: 48 * s

    // ---- type (pixel sizes) ----
    readonly property int fontCaption: Math.round(12 * s)
    readonly property int fontSmall: Math.round(13 * s)
    readonly property int fontBody: Math.round(15 * s)
    readonly property int fontLabel: Math.round(16 * s)
    readonly property int fontTitle: Math.round(20 * s)
    readonly property int fontTitleLarge: Math.round(22 * s)
    readonly property int fontHeadline: Math.round(28 * s)
    readonly property int fontDisplay: Math.round(36 * s)

    readonly property int weightRegular: Font.Normal
    readonly property int weightMedium: Font.Medium
    readonly property int weightSemibold: Font.DemiBold
    readonly property int weightBold: Font.Bold

    readonly property real trackingOverline: 1.0
    readonly property real trackingHeadline: -0.3
    readonly property real lineHeightBody: 1.3

    // ---- sizes ----
    readonly property real controlHeightSmall: 32 * s
    readonly property real controlHeight: 38 * s
    readonly property real controlHeightLarge: 46 * s
    readonly property real iconS: 16 * s
    readonly property real iconM: 20 * s
    readonly property real iconL: 24 * s
    readonly property real barHeight: 44 * s
    readonly property real toolbarHeight: 64 * s
    readonly property real sidebarWidth: 240 * s
    readonly property real panelWidth: 440 * s
    readonly property real touchMin: 44 * s
    readonly property real focusWidth: tv ? 3 : 2
    readonly property real focusGap: 2

    // ---- motion ----
    readonly property int durInstant: reduceMotion ? 0 : 80
    readonly property int animFast: reduceMotion ? 0 : 120
    readonly property int animMed: reduceMotion ? 0 : 200
    readonly property int animPage: reduceMotion ? 0 : 240
    readonly property int animSlow: reduceMotion ? 0 : 320
    readonly property int easeOut: Easing.OutCubic
    readonly property int easeIn: Easing.InCubic
    readonly property int easeInOut: Easing.InOutCubic
    // Use with easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveEmphasized
    readonly property var curveEmphasized: [0.2, 0, 0, 1, 1, 1]

    // ---- helpers ----
    function alpha(c, a) {
        return Qt.rgba(c.r, c.g, c.b, a);
    }
    // Chip / badge fill and border for a tone colour.
    function tint(c) {
        return Qt.rgba(c.r, c.g, c.b, 0.14);
    }
    function tintStroke(c) {
        return Qt.rgba(c.r, c.g, c.b, 0.40);
    }
    // Readable text colour on a filled background: dark on bright fills, white on dark ones.
    function onColor(c) {
        const lin = (v) => v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4);
        const lum = 0.2126 * lin(c.r) + 0.7152 * lin(c.g) + 0.0722 * lin(c.b);
        return lum > 0.19 ? textOnAccent : "#ffffff";
    }

    // Console state colour. state: "ready" | "standby" | "unknown" (discovery strings), or
    // "psn" / "remote" for a console only reachable through PSN.
    function statusColor(state) {
        switch (state) {
        case "ready": return success;
        case "standby": return warning;
        case "psn":
        case "remote": return accent;
        default: return textMuted;
        }
    }

    // Console state text for cards and lists. psnOnly: reachable through PSN only (not on the LAN).
    function statusText(state, registered, psnOnly) {
        if (psnOnly)
            return qsTr("Available via PSN");
        switch (state) {
        case "ready": return qsTr("Ready");
        case "standby": return qsTr("Rest mode");
        default: return registered ? qsTr("Not found on the network") : qsTr("Unknown");
        }
    }
}

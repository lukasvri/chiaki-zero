import QtQuick
import QtQuick.Layouts
import QtQuick.Controls

import org.streetpea.chiaking

import "../ui"

// In-scene stream statistics (Vulkan; OpenGL keeps the old StatsOverlayWidget).
// level 1: one compact line. level 2: stream / pipeline / latency estimate / pacing / audio / errors.
// Numbers come from Chiaki.streamStats (1 s windows of the frame thread), Chiaki.session and
// Chiaki.window (presentedFps, displayRefreshHz, pipelineStats = last 5 s [pipeline] window).
Item {
    id: overlay

    property int level: 1
    readonly property var st: Chiaki.streamStats || ({})
    readonly property var ps: Chiaki.window.pipelineStats || ({})
    readonly property var session: Chiaki.session
    readonly property var audio: session && session.audioStats ? session.audioStats : ({})

    implicitWidth: level >= 2 ? detailed.implicitWidth : compact.implicitWidth
    implicitHeight: level >= 2 ? detailed.implicitHeight : compact.implicitHeight
    width: implicitWidth
    height: implicitHeight

    function num(v, digits) {
        const x = Number(v);
        if (!isFinite(x))
            return "–";
        return x.toFixed(digits === undefined ? 1 : digits);
    }
    function ms(v) {
        const x = Number(v);
        if (!isFinite(x))
            return "–";
        return (x < 10 ? x.toFixed(1) : x.toFixed(0)) + " ms";
    }
    function stage(name, field) {
        const s = ps[name];
        return s && s[field] !== undefined ? Number(s[field]) : NaN;
    }
    readonly property real rttMs: session ? session.rttMs : NaN
    readonly property real lossPct: session && isFinite(session.averagePacketLoss) ? session.averagePacketLoss * 100 : 0
    readonly property real mbps: session ? session.measuredBitrate : 0
    readonly property real fps: st.fps !== undefined ? st.fps : NaN
    // render (CPU side of the libplacebo render call) + swap (present call, includes the wait for
    // the display with VSync), p95 of the last 5 s
    readonly property real presentP95: {
        const r = stage("render_image", "p95"), w = stage("swap_call", "p95");
        if (!isFinite(r) && !isFinite(w))
            return NaN;
        return (isFinite(r) ? r : 0) + (isFinite(w) ? w : 0);
    }
    readonly property real pacerHold: st.pacerHoldMs !== undefined ? st.pacerHoldMs : 0
    readonly property real latencyEstimate: {
        let total = 0, any = false;
        for (const v of [isFinite(rttMs) && rttMs > 0 ? rttMs / 2 : NaN, st.decodeMs, st.prepareMs, pacerHold, presentP95]) {
            const x = Number(v);
            if (isFinite(x)) {
                total += x;
                any = true;
            }
        }
        return any ? total : NaN;
    }
    readonly property color goodColor: Theme.success
    function lossColor(p) {
        return p >= 2 ? Theme.danger : (p >= 0.5 ? Theme.warning : Theme.text);
    }

    // widest: sample text of the widest value, so the pill keeps its width while the digits change
    component Part: Label {
        id: part
        property string widest: ""
        width: Math.max(implicitWidth, partMetrics.advanceWidth)
        horizontalAlignment: Text.AlignRight
        font.pixelSize: Theme.fontBody
        font.features: ({ "tnum": 1 })
        color: Theme.text
        TextMetrics {
            id: partMetrics
            font: part.font
            text: part.widest
        }
    }
    component Dot: Label {
        text: "·"
        font.pixelSize: Theme.fontBody
        color: Theme.textSubtle
    }
    component Section: Label {
        Layout.topMargin: Theme.space1
        Layout.columnSpan: 2
        font.pixelSize: Theme.fontCaption
        font.weight: Theme.weightBold
        font.letterSpacing: Theme.trackingOverline
        // white, not accent: the accent is too dark to read over a bright picture
        color: Theme.text
    }
    component Key: Label {
        font.pixelSize: Theme.fontSmall
        color: Theme.alpha(Theme.text, 0.78)
    }
    component Val: Label {
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignRight
        font.pixelSize: Theme.fontSmall
        font.features: ({ "tnum": 1 })
        color: Theme.text
        elide: Text.ElideLeft
        Layout.maximumWidth: 260 * Theme.s
    }

    // ---------------- level 1 ----------------
    Rectangle {
        id: compact
        visible: overlay.level === 1
        implicitWidth: compactRow.implicitWidth + 2 * Theme.space3
        implicitHeight: compactRow.implicitHeight + 2 * Theme.space1 + 2
        radius: height / 2
        color: Theme.alpha(Theme.surface2, 0.9)
        border.width: 1
        border.color: Theme.stroke

        Row {
            id: compactRow
            anchors.centerIn: parent
            spacing: Theme.space2
            Part {
                widest: qsTr("%1 fps").arg("000")
                text: qsTr("%1 fps").arg(overlay.num(overlay.fps, 0))
            }
            Dot {}
            Part {
                widest: qsTr("%1 ms").arg("000")
                text: isFinite(overlay.rttMs) && overlay.rttMs > 0 ? qsTr("%1 ms").arg(overlay.num(overlay.rttMs, 0)) : qsTr("– ms")
            }
            Dot {}
            Part {
                widest: qsTr("%1 Mbps").arg("000.0")
                text: qsTr("%1 Mbps").arg(overlay.num(overlay.mbps, 1))
            }
            Dot {}
            Part {
                widest: qsTr("%1 % loss").arg("00.0")
                text: qsTr("%1 % loss").arg(overlay.num(overlay.lossPct, 1))
                color: overlay.lossColor(overlay.lossPct)
            }
        }
    }

    // ---------------- level 2 ----------------
    Rectangle {
        id: detailed
        visible: overlay.level >= 2
        implicitWidth: Math.max(340 * Theme.s, detailColumn.implicitWidth + 2 * Theme.space4)
        implicitHeight: detailColumn.implicitHeight + 2 * Theme.space3
        radius: Theme.radiusM
        color: Theme.alpha(Theme.surface2, 0.92)
        border.width: 1
        border.color: Theme.stroke

        GridLayout {
            id: detailColumn
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: Theme.space3
            anchors.leftMargin: Theme.space4
            anchors.rightMargin: Theme.space4
            columns: 2
            columnSpacing: Theme.space4
            rowSpacing: 2

            Section { text: qsTr("STREAM") }
            Key { text: qsTr("Format") }
            Val {
                text: {
                    const w = overlay.st.streamWidth || overlay.st.width, h = overlay.st.streamHeight || overlay.st.height;
                    let t = w && h ? "%1×%2".arg(w).arg(h) : "–";
                    if (overlay.st.codec)
                        t += " · " + overlay.st.codec;
                    if (overlay.st.targetFps)
                        t += " · " + qsTr("%1 fps target").arg(overlay.st.targetFps);
                    return t;
                }
            }
            Key { text: qsTr("Frame rate") }
            Val {
                text: {
                    const hz = Chiaki.window.displayRefreshHz;
                    let t = qsTr("%1 in → %2 shown").arg(overlay.num(overlay.fps, 0)).arg(overlay.num(Chiaki.window.presentedFps, 0));
                    if (hz > 0)
                        t += " · " + qsTr("%1 Hz display").arg(hz) + (Chiaki.window.displayRefreshMatched ? qsTr(" (matched)") : "");
                    return t;
                }
            }
            Key { text: qsTr("Bitrate") }
            Val {
                text: {
                    let t = qsTr("%1 Mbps").arg(overlay.num(overlay.mbps, 1));
                    if (overlay.st.requestedKbps > 0)
                        t += " / " + qsTr("%1 requested").arg((overlay.st.requestedKbps / 1000).toFixed(0));
                    return t;
                }
            }

            Section { text: qsTr("PIPELINE") }
            Key { text: qsTr("Path") }
            Val { text: Chiaki.lastVideoPipeline || overlay.st.decoder || "–" }
            // What the renderer really ran last frame (re-read with every 1 s stats window).
            Key { text: qsTr("Picture") }
            Val {
                elide: Text.ElideNone
                wrapMode: Text.WordWrap
                text: overlay.st && Chiaki.window ? Chiaki.window.renderChainLabel() : "–"
            }
            Key {
                text: qsTr("Zero copy")
                visible: overlay.st.zcFrames !== undefined
            }
            Val {
                visible: overlay.st.zcFrames !== undefined
                text: overlay.st.n ? qsTr("%1 % of frames").arg(Math.round(100 * overlay.st.zcFrames / overlay.st.n)) : "–"
            }
            Key {
                text: qsTr("Smooth 30→60")
                visible: overlay.st.smoothOn === true
            }
            Val {
                visible: overlay.st.smoothOn === true
                text: overlay.st.smoothActive
                      ? qsTr("%1 % interpolated · %2").arg(Math.round((overlay.st.smoothShare || 0) * 100)).arg(overlay.ms(overlay.st.smoothGpuMs))
                      : qsTr("waiting for a 30 fps game")
            }

            Section { text: qsTr("LATENCY (ESTIMATE)") }
            Key { text: qsTr("Network ½ RTT") }
            Val { text: isFinite(overlay.rttMs) && overlay.rttMs > 0 ? overlay.ms(overlay.rttMs / 2) : "–" }
            Key { text: qsTr("Decode") }
            Val { text: overlay.ms(overlay.st.decodeMs) + (overlay.st.decodeMaxMs !== undefined ? qsTr(" (max %1)").arg(overlay.ms(overlay.st.decodeMaxMs)) : "") }
            Key { text: qsTr("GPU post-process") }
            Val { text: overlay.ms(overlay.st.prepareMs) }
            Key {
                text: qsTr("Pacer hold")
                visible: overlay.st.pacerHoldMs !== undefined
            }
            Val {
                visible: overlay.st.pacerHoldMs !== undefined
                text: overlay.ms(overlay.st.pacerHoldMs)
            }
            Key { text: qsTr("Render + present p95") }
            Val { text: overlay.ms(overlay.presentP95) + (isFinite(overlay.stage("gpu_render", "p95")) ? qsTr(" (GPU %1)").arg(overlay.ms(overlay.stage("gpu_render", "p95"))) : "") }
            Key {
                text: qsTr("Total")
                font.bold: true
                color: Theme.text
            }
            Val {
                text: "≈ " + overlay.ms(overlay.latencyEstimate)
                font.bold: true
                color: Theme.accent
            }

            Section { text: qsTr("SMOOTHNESS") }
            Key { text: qsTr("Pacer drops") }
            Val {
                text: overlay.st.pacerDrops !== undefined ? qsTr("%1 /s").arg(overlay.st.pacerDrops) : qsTr("pacer off")
                color: overlay.st.pacerDrops > 0 ? Theme.warning : Theme.text
            }
            Key { text: qsTr("Dropped / lost frames") }
            Val {
                text: "%1 / %2".arg(Chiaki.window.droppedFrames).arg(overlay.session ? overlay.session.framesLost : 0)
                color: (overlay.session && overlay.session.framesLost > 0) ? Theme.warning : Theme.text
            }
            Key { text: qsTr("FEC failures") }
            Val {
                text: overlay.st.fecFailures !== undefined ? String(overlay.st.fecFailures) : "–"
                color: overlay.st.fecFailures > 0 ? Theme.warning : Theme.text
            }
            Key { text: qsTr("Packet loss") }
            Val {
                text: qsTr("%1 %").arg(overlay.num(overlay.lossPct, 1))
                color: overlay.lossColor(overlay.lossPct)
            }

            Section { text: qsTr("AUDIO") }
            Key { text: qsTr("Queue") }
            Val {
                text: overlay.audio.queueMs !== undefined
                      ? qsTr("%1 (target %2)").arg(overlay.ms(overlay.audio.queueMs)).arg(overlay.ms(overlay.audio.targetMs))
                        + (overlay.audio.lowLatency ? qsTr(" · low latency") : "")
                      : "–"
            }
            Key { text: qsTr("Underruns") }
            Val {
                text: overlay.audio.starves !== undefined ? String(overlay.audio.starves) : "–"
                color: overlay.audio.starves > 0 ? Theme.warning : Theme.text
            }

            Label {
                Layout.columnSpan: 2
                Layout.topMargin: Theme.space1
                text: qsTr("F2: change stats view")
                font.pixelSize: Theme.fontCaption
                color: Theme.alpha(Theme.text, 0.7)
            }
        }
    }
}

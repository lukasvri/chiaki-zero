.pragma library

// Status texts for adaptive bitrate (ABR), shared by Settings > Stream and the in-stream panel.
// Reads the QmlSettings properties autoBitrateLocal/Remote, bitrate*PS5, codec*PS5, fps*PS5,
// abrStateLocal/Remote ({kbps, cap, codec, fps, time, reason}, empty when nothing is stored) and
// abrLastLocal/Remote (summary of the last stream: {time, seconds, lossPct (percent), lossSeconds,
// episodes, rateEpisodes, severeSeconds, p95Mbps, peakMbps, decision, newKbps, reason, cap, wouldLower}).
// loc is "home" or "away".

function isHome(loc) {
    return loc === "home";
}

function mbps(kbps) {
    return Math.round((kbps || 0) / 1000);
}

function info(settings, loc) {
    var home = isHome(loc);
    return {
        on: home ? !!settings.autoBitrateLocal : !!settings.autoBitrateRemote,
        cap: home ? settings.bitrateLocalPS5 : settings.bitrateRemotePS5,
        codec: home ? settings.codecLocalPS5 : settings.codecRemotePS5,
        fps: home ? settings.fpsLocalPS5 : settings.fpsRemotePS5,
        state: (home ? settings.abrStateLocal : settings.abrStateRemote) || ({}),
        last: (home ? settings.abrLastLocal : settings.abrLastRemote) || ({})
    };
}

function shortDate(iso) {
    if (!iso)
        return "";
    var d = new Date(iso);
    if (isNaN(d.getTime()))
        return "";
    return Qt.formatDate(d, "d MMM");
}

// A stored lowered value that the next stream will actually use (same cap, codec and fps, < 7 days).
function storedValid(i) {
    var st = i.state;
    if (!st || !(st.kbps > 0) || !(i.cap > 0))
        return false;
    if (st.kbps >= i.cap || st.cap !== i.cap || st.codec !== i.codec || st.fps !== i.fps)
        return false;
    var t = new Date(st.time);
    if (!isNaN(t.getTime()) && (Date.now() - t.getTime()) > 7 * 24 * 3600 * 1000)
        return false;
    return true;
}

// True when a lowered value is stored for this place (valid or not): "Forget" makes sense.
function hasStored(settings, loc) {
    if (!settings)
        return false;
    var st = info(settings, loc).state;
    return !!st && st.kbps > 0;
}

function capText(cap) {
    return cap > 0 ? String(mbps(cap)) : qsTranslate("AbrText", "automatic");
}

// Multi-line status for Settings > Stream.
function status(settings, loc) {
    if (!settings)
        return "";
    var i = info(settings, loc);
    var last = i.last;
    var hasLast = last && last.decision !== undefined;
    if (!i.on) {
        var t = qsTranslate("AbrText", "Off: every stream asks for your maximum (%1 Mbps). The PS5 still lowers its bitrate briefly by itself if packets are lost.")
            .arg(capText(i.cap));
        if (hasLast && last.wouldLower)
            t += " " + qsTranslate("AbrText", "The last stream had repeated loss; consider turning this on.");
        return t;
    }
    if (!(i.cap > 0))
        return qsTranslate("AbrText", "On, but it needs a fixed maximum bitrate to work.");
    if (storedValid(i)) {
        var s = qsTranslate("AbrText", "Lowered to %1 Mbps on %2: %3.")
            .arg(mbps(i.state.kbps)).arg(shortDate(i.state.time) || qsTranslate("AbrText", "an earlier stream"))
            .arg(i.state.reason || qsTranslate("AbrText", "repeated packet loss"));
        if (hasLast && last.peakMbps > 0)
            s += " " + qsTranslate("AbrText", "Your stream peaks around %1 Mbps, so there is little visible difference above that.")
                .arg(Math.round(last.peakMbps));
        return s;
    }
    if (hasStored(settings, loc))
        return qsTranslate("AbrText", "A lowered value (%1 Mbps) is stored, but your maximum, codec or frame rate changed since, so the next stream asks for the maximum %2 Mbps.")
            .arg(mbps(i.state.kbps)).arg(mbps(i.cap));
    if (!hasLast)
        return qsTranslate("AbrText", "On. No stream measured yet; the next stream asks for the maximum %1 Mbps.").arg(mbps(i.cap));
    // Nothing stored from here on: the next stream asks for the maximum. Say why, from what the last
    // stream actually measured; "clean" only when it really had no loss episodes.
    var decision = last.decision;
    var episodes = Number(last.episodes || 0);
    var max = mbps(i.cap);
    if (decision === "lowered" || decision === "raised")
        return qsTranslate("AbrText", "On. The lowered value was forgotten, so the next stream asks for the maximum %1 Mbps.")
            .arg(max);
    if (last.reason === "too short" || (last.seconds !== undefined && last.seconds < 120))
        return qsTranslate("AbrText", "Last stream was under 2 minutes; nothing changed.");
    if (decision === "off" && last.wouldLower)
        return qsTranslate("AbrText", "On. The last stream (with this turned off) had repeated loss while busy; the next stream asks for the maximum %1 Mbps and lowers only if that happens again.")
            .arg(max);
    if (last.reason === "loss not linked to bitrate")
        return qsTranslate("AbrText", "On. Last stream had loss that did not follow the bitrate (the line itself was unsteady); ignored, the next stream asks for the maximum %1 Mbps.")
            .arg(max);
    if (decision === "cleared" && episodes > 0)
        return episodes === 1
            ? qsTranslate("AbrText", "On. Last stream was long with only 1 short loss burst, so the next stream asks for the maximum %1 Mbps again.").arg(max)
            : qsTranslate("AbrText", "On. Last stream was long with only %1 short loss bursts, so the next stream asks for the maximum %2 Mbps again.").arg(episodes).arg(max);
    if (episodes > 0)
        return episodes === 1
            ? qsTranslate("AbrText", "On. Last stream had 1 short loss burst; ignored, the next stream asks for the maximum %1 Mbps.").arg(max)
            : qsTranslate("AbrText", "On. Last stream had %1 short loss bursts; ignored, the next stream asks for the maximum %2 Mbps.").arg(episodes).arg(max);
    if (decision === "cleared" || decision === "unchanged" || decision === "off") {
        var loss = Number(last.lossPct || 0);
        return qsTranslate("AbrText", "On. Last stream was clean (%1 % loss), so the next stream asks for the maximum %2 Mbps.")
            .arg(loss.toFixed(loss < 0.1 ? 2 : 1)).arg(max);
    }
    return qsTranslate("AbrText", "On. The next stream asks for the maximum %1 Mbps.").arg(max);
}

// One line for the in-stream panel, e.g. "Away: asking 85 of 100 Mbps (lowered 6 Dec)".
function shortStatus(settings, loc) {
    if (!settings)
        return "";
    var i = info(settings, loc);
    var place = isHome(loc) ? qsTranslate("AbrText", "Home") : qsTranslate("AbrText", "Away");
    if (!(i.cap > 0))
        return qsTranslate("AbrText", "%1: automatic bitrate").arg(place);
    if (!i.on)
        return qsTranslate("AbrText", "%1: adaptive bitrate off, asking the maximum %2 Mbps").arg(place).arg(mbps(i.cap));
    if (storedValid(i))
        return qsTranslate("AbrText", "%1: asking %2 of %3 Mbps (lowered %4)").arg(place).arg(mbps(i.state.kbps))
            .arg(mbps(i.cap)).arg(shortDate(i.state.time));
    return qsTranslate("AbrText", "%1: asking the maximum %2 Mbps").arg(place).arg(mbps(i.cap));
}

.pragma library

// Stream profiles per place (Home = local network, Away = internet / PSN), shared by the home screen,
// Settings > Stream and the in-stream panel.
// Import with: import "ui/StreamProfiles.js" as StreamProfiles  (or "../ui/StreamProfiles.js").
//
// A profile covers network and stream only: resolution, frame rate, maximum bitrate, codec and
// adaptive bitrate (ABR) of ONE place. It never touches the upscaler (videoPreset) or the audio buffer.
// "custom" is derived (the place's values differ from its base profile) and is never stored.
// The same numbers live in gui/src/settings.cpp (stream_profile_table, used by the migration): keep
// both in sync.
//
// loc is "home" or "away". Resolution 4 = 1080p, 3 = 720p; codec 0 = H.264, 1 = H.265, 2 = H.265 HDR.

var names = ["recommended", "fps30", "stable"];
var bitrateSteps = [8000, 12000, 20000, 30000, 50000, 80000, 100000, 120000];

var profiles = {
    recommended: { home: { resolution: 4, fps: 60, kbps: 120000, codec: 1, abr: false },
                   away: { resolution: 4, fps: 60, kbps: 50000,  codec: 1, abr: true } },
    fps30:       { home: { resolution: 4, fps: 30, kbps: 120000, codec: 1, abr: false },
                   away: { resolution: 4, fps: 30, kbps: 50000,  codec: 1, abr: true } },
    stable:      { home: { resolution: 4, fps: 60, kbps: 30000,  codec: 1, abr: true },
                   away: { resolution: 4, fps: 60, kbps: 8000,   codec: 1, abr: true } }
};

function normLoc(loc) {
    return loc === "home" ? "home" : "away";
}

// QmlSettings property names of one place.
function keys(loc) {
    if (normLoc(loc) === "home")
        return { resolution: "resolutionLocalPS5", fps: "fpsLocalPS5", kbps: "bitrateLocalPS5",
                 codec: "codecLocalPS5", abr: "autoBitrateLocal", profile: "streamProfileLocalPS5" };
    return { resolution: "resolutionRemotePS5", fps: "fpsRemotePS5", kbps: "bitrateRemotePS5",
             codec: "codecRemotePS5", abr: "autoBitrateRemote", profile: "streamProfileRemotePS5" };
}

// { resolution, fps, kbps, codec, abr } as stored for this place.
function values(settings, loc) {
    if (!settings)
        return { resolution: 4, fps: 60, kbps: 0, codec: 1, abr: false };
    var k = keys(loc);
    return { resolution: settings[k.resolution], fps: settings[k.fps], kbps: settings[k.kbps],
             codec: settings[k.codec], abr: !!settings[k.abr] };
}

// The stored profile name of this place ("recommended" when unknown).
function base(settings, loc) {
    if (!settings)
        return "recommended";
    var name = settings[keys(loc).profile];
    return profiles[name] ? name : "recommended";
}

function profileValues(name, loc) {
    var p = profiles[name] || profiles.recommended;
    return p[normLoc(loc)];
}

function isCustom(settings, loc) {
    var v = values(settings, loc);
    var p = profileValues(base(settings, loc), loc);
    return v.resolution !== p.resolution || v.fps !== p.fps || v.kbps !== p.kbps
        || v.codec !== p.codec || v.abr !== p.abr;
}

// Writes the 5 values and the profile name of one place. ABR memory is not reset here: a stored
// lowered value is dropped by itself at the next stream start when the cap, codec or fps changed.
function apply(settings, name, loc) {
    if (!settings || !profiles[name])
        return false;
    var k = keys(loc);
    var p = profileValues(name, loc);
    settings[k.resolution] = p.resolution;
    settings[k.fps] = p.fps;
    settings[k.kbps] = p.kbps;
    settings[k.codec] = p.codec;
    settings[k.abr] = p.abr;
    settings[k.profile] = name;
    return true;
}

// Copies the setup of one place to the other. A place on a profile gives the other place the same
// profile (with that place's own values, e.g. Away has adaptive bitrate on, Home off), so both read the same;
// a custom place copies its 5 values and its base profile name.
function copy(settings, from, to) {
    if (!settings || normLoc(from) === normLoc(to))
        return false;
    if (!isCustom(settings, from))
        return apply(settings, base(settings, from), to);
    var v = values(settings, from);
    var k = keys(to);
    settings[k.resolution] = v.resolution;
    settings[k.fps] = v.fps;
    settings[k.kbps] = v.kbps;
    settings[k.codec] = v.codec;
    settings[k.abr] = v.abr;
    settings[k.profile] = base(settings, from);
    return true;
}

function mbps(kbps) {
    return Math.round((kbps || 0) / 1000);
}

function mbpsText(kbps) {
    if (!kbps)
        return qsTranslate("StreamProfiles", "Automatic");
    return qsTranslate("StreamProfiles", "%1 Mbps").arg(mbps(kbps));
}

function resolutionName(preset) {
    switch (preset) {
    case 1: return "360p";
    case 2: return "540p";
    case 3: return "720p";
    case 4: return "1080p";
    case 5: return "1440p";
    case 6: return "4K";
    default: return "?";
    }
}

function codecName(codec) {
    switch (codec) {
    case 0: return "H.264";
    case 1: return "H.265";
    case 2: return qsTranslate("StreamProfiles", "H.265 HDR");
    default: return "?";
    }
}

function placeName(loc) {
    return normLoc(loc) === "home" ? qsTranslate("StreamProfiles", "Home") : qsTranslate("StreamProfiles", "Away");
}

// Label of a profile name. Also accepts the old names (lowLatency / balanced / best) for old callers.
function profileLabel(name) {
    switch (name) {
    case "recommended": return qsTranslate("StreamProfiles", "Recommended");
    case "fps30": return qsTranslate("StreamProfiles", "30 fps games");
    case "stable": return qsTranslate("StreamProfiles", "Weak connection");
    case "lowLatency": return qsTranslate("StreamProfiles", "Lowest latency");
    case "balanced": return qsTranslate("StreamProfiles", "Balanced");
    case "best": return qsTranslate("StreamProfiles", "Best quality");
    default: return qsTranslate("StreamProfiles", "Custom");
    }
}

// label(settings, loc): "Recommended" or "Custom, based on Recommended".
// label(name): the plain profile label (compatibility).
function label(settingsOrName, loc) {
    if (typeof settingsOrName === "string" || settingsOrName === undefined || settingsOrName === null)
        return profileLabel(settingsOrName);
    var b = base(settingsOrName, loc);
    if (isCustom(settingsOrName, loc))
        return qsTranslate("StreamProfiles", "Custom, based on %1").arg(profileLabel(b));
    return profileLabel(b);
}

function description(name, loc) {
    var p = profileValues(name, loc);
    var reason = name === "stable"
        ? qsTranslate("StreamProfiles", "Leaves more bandwidth free to reduce stutter on weak connections.")
        : name === "fps30"
          ? qsTranslate("StreamProfiles", "Sends fewer frames for games that run at 30 fps.")
          : loc === "home"
            ? qsTranslate("StreamProfiles", "For fast local networks. Use Weak connection if Wi-Fi stutters.")
            : qsTranslate("StreamProfiles", "Up to 50 Mbps with adaptive bitrate for fast fiber over Tailscale. If a stream loses packets, the next one asks for less.");
    var adaptive = p.abr ? qsTranslate("StreamProfiles", "Adaptive bitrate on")
                         : qsTranslate("StreamProfiles", "Adaptive bitrate off");
    return resolutionName(p.resolution) + " · " + p.fps + " fps · " + codecName(p.codec)
        + " · " + mbpsText(p.kbps) + " · " + adaptive + ". " + reason;
}

function explain(settings, loc) {
    return customText(settings, loc) || description(base(settings, loc), loc);
}

// What differs from the base profile, e.g. ["30 fps instead of 60", "80 Mbps instead of 120"].
function diff(settings, loc) {
    var out = [];
    if (!settings)
        return out;
    var v = values(settings, loc);
    var p = profileValues(base(settings, loc), loc);
    if (v.resolution !== p.resolution)
        out.push(qsTranslate("StreamProfiles", "%1 instead of %2").arg(resolutionName(v.resolution)).arg(resolutionName(p.resolution)));
    if (v.fps !== p.fps)
        out.push(qsTranslate("StreamProfiles", "%1 fps instead of %2").arg(v.fps).arg(p.fps));
    if (v.kbps !== p.kbps)
        out.push(v.kbps > 0
                 ? qsTranslate("StreamProfiles", "%1 Mbps instead of %2").arg(mbps(v.kbps)).arg(mbps(p.kbps))
                 : qsTranslate("StreamProfiles", "automatic bitrate instead of %1 Mbps").arg(mbps(p.kbps)));
    if (v.codec !== p.codec)
        out.push(qsTranslate("StreamProfiles", "%1 instead of %2").arg(codecName(v.codec)).arg(codecName(p.codec)));
    if (v.abr !== p.abr)
        out.push(v.abr ? qsTranslate("StreamProfiles", "adaptive bitrate on instead of off")
                       : qsTranslate("StreamProfiles", "adaptive bitrate off instead of on"));
    return out;
}

// "Custom, based on Recommended: 100 Mbps instead of 120" (or "" when not custom).
function customText(settings, loc) {
    if (!isCustom(settings, loc))
        return "";
    return qsTranslate("StreamProfiles", "Custom, based on %1: %2").arg(profileLabel(base(settings, loc)))
        .arg(diff(settings, loc).join(", "));
}

// "Recommended · 1080p60 · H.265 · up to 120 Mbps" or "Custom (Recommended) · 1080p30 · H.265 · up to 80 Mbps"
function summary(settings, loc) {
    if (!settings)
        return "";
    loc = loc || "away";
    var v = values(settings, loc);
    var b = profileLabel(base(settings, loc));
    var name = isCustom(settings, loc) ? qsTranslate("StreamProfiles", "Custom (%1)").arg(b) : b;
    var rate = v.kbps > 0 ? qsTranslate("StreamProfiles", "up to %1 Mbps").arg(mbps(v.kbps))
                          : qsTranslate("StreamProfiles", "automatic bitrate");
    return name + " · " + resolutionName(v.resolution) + v.fps + " · " + codecName(v.codec) + " · " + rate;
}

// Index of the bitrateSteps entry nearest to kbps (for a D-pad start point when kbps is off the grid).
function nearestStep(kbps) {
    var best = 0;
    for (var i = 1; i < bitrateSteps.length; ++i) {
        if (Math.abs(bitrateSteps[i] - kbps) < Math.abs(bitrateSteps[best] - kbps))
            best = i;
    }
    return best;
}

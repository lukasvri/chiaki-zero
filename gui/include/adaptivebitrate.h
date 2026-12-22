// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#pragma once

// Adaptive bitrate (ABR) decision, pure and testable: no settings, no session. QmlBackend feeds it one sample
// per counted second of a finished stream and stores the result per place (Home / Away), see qmlbackend.cpp.
//
// Only real network loss counts (measured congestion units and FEC failures, once per frame). Local frame drops
// never do. A session lowers the next request only after repeated loss episodes that happened while the stream
// was busy (high bitrate), or on heavy loss; clean sessions step a lowered value back up by 30 % each until it
// reaches the maximum.
//
// Away from home nothing is known about the line before the first stream, and a player whose picture breaks up quits
// before anything is learned. So Away starts at AbrStartKbps and works its way up, and heavy loss right after the
// start counts in a stream that was ended early.

#include <QtGlobal>
#include <QDateTime>
#include <QString>
#include <QVector>

struct AbrSample
{
	float loss = 0.0f;  // d_lost / (d_rx + d_lost) for this second
	int fec = 0;        // unique FEC failures in this second
	float mbps = 0.0f;  // measured received bitrate
	unsigned units = 0; // d_rx + d_lost (weight for loss_pct; 0 = unweighted)
};

struct AbrInputs
{
	QVector<AbrSample> s; // counted samples only (startup, final tail and empty seconds already removed)
	QVector<AbrSample> early; // from the startup, only used for heavy loss in a short stream
	unsigned cap_kbps = 0, used_kbps = 0;
};

struct AbrDecision
{
	enum Kind { NoChange, Lower, Raise, Clear } kind = NoChange;
	unsigned next_kbps = 0; // 0 = use the cap
	QString reason;         // short English text
	int n = 0, loss_s = 0, episodes = 0, rate_episodes = 0, severe_s = 0;
	double loss_pct = 0.0, p95_mbps = 0.0, peak_mbps = 0.0; // loss_pct as a fraction (0.01 = 1 %)
};

AbrDecision AbrEvaluate(const AbrInputs &in);

/**
 * What to ask for when nothing is stored for this place.
 */
unsigned AbrStartKbps(bool remote, unsigned cap_kbps);

/**
 * False for a one-second interval whose lost count cannot be real (e.g. about 2^64 after the 16-bit packet
 * sequence number wrapped in the library's packet stats). The sampler treats it like a restart: new baseline,
 * no sample.
 */
bool AbrIntervalPlausible(quint64 d_rx, quint64 d_lost);

// Adaptive bitrate sampler: one tick per second (QmlBackend::abr_timer, from the first decoded frame). Each tick
// turns the session's packet totals into one sample; the first 15 samples (startup, IDR, display mode switch),
// the last 5 before quit and seconds without any packets are not counted. A total that goes down (the stream
// connection restarted) only sets a new baseline.
struct AbrSampler
{
	static constexpr int kSkipFirst = 15;
	static constexpr int kSkipEarly = 3; // of those, not even kept in early
	static constexpr int kDropLast = 5;
	QVector<AbrSample> counted;
	QVector<AbrSample> early; // the rest of the first kSkipFirst, only of the first connection
	bool early_done = false;
	QVector<AbrSample> tail;
	quint64 last_rx = 0, last_lost = 0;
	bool have_base = false;
	int seen = 0;
	void reset();
	// The connection was lost and another one follows: what was measured around the loss is not counted, and the
	// next connection has a startup of its own.
	void interrupted();
	void tick(quint64 rx, quint64 lost, int fec, double mbps);
};

// "lowered" / "raised" / "cleared" / "unchanged"
QString AbrKindName(AbrDecision::Kind kind);

/**
 * Whether a stored lower request may be used for this session. Returns an empty string when it is usable,
 * otherwise why it was dropped ("cap changed 80000->120000", "codec changed", "fps changed", "expired",
 * "not below the cap").
 */
QString AbrStoredRejectReason(unsigned stored_kbps, unsigned stored_cap, int stored_codec, int stored_fps,
	const QDateTime &stored_time, unsigned cap, int codec, int fps, const QDateTime &now);

/**
 * True when a finished session with decision d confirms the stored lower request, so its timestamp should be
 * renewed (otherwise a value that is still needed expires after 7 days and costs one lossy session at the cap):
 * d is NoChange, the session was long enough to count (>= 2 min), it actually streamed at the stored value
 * (used == stored, i.e. the start-time check accepted it) and cap, codec and fps still match.
 */
bool AbrConfirmsStored(const AbrDecision &d, unsigned stored_kbps, unsigned stored_cap, int stored_codec, int stored_fps,
	unsigned used_kbps, unsigned cap, int codec, int fps);

// Runs the built-in cases and logs "ABR selftest <case>: PASS/FAIL (...)". Returns true if all passed.
bool AbrSelfTest();

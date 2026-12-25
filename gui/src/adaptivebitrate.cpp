// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "adaptivebitrate.h"

#include <QLoggingCategory>
#include <QtGlobal>

#include <algorithm>
#include <cmath>

Q_DECLARE_LOGGING_CATEGORY(chiakiGui)

namespace
{
// ---- Per counted second ----
constexpr double kLossSecond = 0.01;      // loss second: loss > 1 % (or at least one FEC failure)
constexpr double kSevereSecond = 0.05;    // severe second: loss > 5 %
constexpr int kMergeGap = 1;              // one clean second between two loss seconds still merges them
constexpr int kLongEpisode = 2;           // long episode: 2 s or longer
constexpr int kRatePreSeconds = 2;        // rate-related: mean mbps over the episode plus the 2 s before it ...
constexpr double kRateFactor = 0.6;       // ... is at least 0.6 x the session's p95 mbps
// ---- Lower rules ----
constexpr int kEpisodesMinSeconds = 120;  // (a) n >= 120 and ...
constexpr int kRateEpisodesToLower = 3;   //     ... at least 3 rate-related episodes ...
constexpr int kSecondsPerRateEpisode = 600; //   ... and at least one per 10 minutes (long sessions need more)
constexpr int kShareMinSeconds = 300;     // (b) n >= 300 and ...
constexpr double kLossShareToLower = 0.03;//     ... loss seconds > 3 % of the stream and ...
constexpr double kRateShareOfLoss = 0.6;  //     ... at least 60 % of them in rate-related episodes
constexpr int kSevereMinSeconds = 30;     // (c) n >= 30, ...
constexpr int kSevereMinCount = 10;       //     severe seconds >= 10 and ...
constexpr double kSevereShare = 0.20;     //     severe seconds > 20 % of the stream
constexpr int kShortSevereMinCount = 4;   // (d) n < 120, severe seconds including the startup >= 4 and ...
constexpr double kShortSevereShare = 0.10;//     ... > 10 % of the stream: the player gave up on it
// ---- Step sizes ----
constexpr unsigned kAwayStartKbps = 35000;// first stream away from home (reaches 50 Mbps in 2 clean sessions instead of 4)
constexpr double kLowerFactor = 0.85;     // next = min(used x 0.85, p95 x 1.2), rounded down to 5000
constexpr double kP95Headroom = 1.2;
constexpr unsigned kFloorKbps = 30000;
constexpr unsigned kSevereFloorKbps = 20000;
constexpr unsigned kStepKbps = 5000;
// On links that are clearly slow - a maximum meant for playing away from home (default 50000), or a session
// that still lost packets at kFloorKbps or less - go further down in smaller steps.
constexpr unsigned kLowCapKbps = 50000;
constexpr unsigned kLowFloorKbps = 6000;
constexpr unsigned kLowSevereFloorKbps = 4000;
constexpr unsigned kLowStepKbps = 1000;
// But not to less than 40 % in one go: the received rate the target follows can also be low because
// the picture was quiet (a menu), and recovering takes many sessions.
constexpr double kLowMaxDropFactor = 0.4;
constexpr double kRaiseFactor = 1.3;      // clean session (>= 2 min) below the cap: +30 %, Clear once that reaches the cap
constexpr double kCleanShare = 0.01;      // clean: loss seconds < 1 % and no rate-related episode
constexpr int kRaiseMinSeconds = 120;
constexpr int kRecoverMinSeconds = 600;   // a long stream (>= 10 min) with few bursts also steps a lowered
constexpr int kRecoverSecondsPerEpisode = 1200; // value back up (+30 %): at most one rate burst per 20 minutes
// ---- Plausibility of one sampled second ----
constexpr quint64 kMaxLostPerSecond = 10000000;
// ---- Stored value ----
constexpr qint64 kMaxAgeSeconds = 7 * 86400;
}

QString AbrKindName(AbrDecision::Kind kind)
{
	switch(kind)
	{
		case AbrDecision::Lower: return QStringLiteral("lowered");
		case AbrDecision::Raise: return QStringLiteral("raised");
		case AbrDecision::Clear: return QStringLiteral("cleared");
		default: return QStringLiteral("unchanged");
	}
}

unsigned AbrStartKbps(bool remote, unsigned cap_kbps)
{
	return remote ? qMin(cap_kbps, kAwayStartKbps) : cap_kbps;
}

static double P95(QVector<float> v)
{
	std::sort(v.begin(), v.end());
	const int n = v.size();
	return v[qBound(0, int(std::ceil(0.95 * n)) - 1, n - 1)];
}

static float Mbps(const AbrSample &x)
{
	return std::isfinite(x.mbps) ? qMax(0.0f, x.mbps) : 0.0f;
}

AbrDecision AbrEvaluate(const AbrInputs &in)
{
	AbrDecision d;
	const QVector<AbrSample> &s = in.s;
	const int n = s.size();
	d.n = n;

	bool rule_d = false;
	double short_p95 = 0.0;
	if(n < kEpisodesMinSeconds)
	{
		QVector<float> rates;
		int severe = 0;
		for(const QVector<AbrSample> *part : { &in.early, &s })
			for(const AbrSample &x : *part)
			{
				rates.append(Mbps(x));
				severe += std::isfinite(x.loss) && x.loss > kSevereSecond;
			}
		rule_d = severe >= kShortSevereMinCount && severe > kShortSevereShare * rates.size();
		if(rule_d)
			short_p95 = P95(rates);
	}
	if(n == 0 && !rule_d)
	{
		d.reason = QStringLiteral("too short");
		return d;
	}

	QVector<float> sorted;
	sorted.reserve(n);
	double lost_w = 0.0, units_w = 0.0, loss_sum = 0.0;
	QVector<bool> loss_second(n, false);
	for(int i = 0; i < n; i++)
	{
		const AbrSample &x = s[i];
		sorted.append(Mbps(x));
		const double loss = std::isfinite(x.loss) ? qBound(0.0, double(x.loss), 1.0) : 0.0;
		loss_sum += loss;
		if(x.units)
		{
			lost_w += loss * x.units;
			units_w += x.units;
		}
		loss_second[i] = loss > kLossSecond || x.fec >= 1;
		if(loss_second[i])
			d.loss_s++;
		if(loss > kSevereSecond)
			d.severe_s++;
	}
	if(n > 0)
	{
		d.peak_mbps = *std::max_element(sorted.cbegin(), sorted.cend());
		d.p95_mbps = P95(sorted);
		d.loss_pct = units_w > 0.0 ? lost_w / units_w : loss_sum / n;
	}

	// Episodes: runs of loss seconds, a single clean second in between still merges them.
	struct Episode { int a, b; };
	QVector<Episode> episodes;
	for(int i = 0; i < n; i++)
	{
		if(!loss_second[i])
			continue;
		if(!episodes.isEmpty() && i - episodes.last().b - 1 <= kMergeGap)
			episodes.last().b = i;
		else
			episodes.append({ i, i });
	}
	d.episodes = episodes.size();
	const double rate_threshold = kRateFactor * d.p95_mbps;
	int loss_s_in_rate = 0;
	for(const Episode &e : episodes)
	{
		if(e.b - e.a + 1 < kLongEpisode || rate_threshold <= 0.0)
			continue;
		const int from = qMax(0, e.a - kRatePreSeconds);
		double sum = 0.0;
		for(int i = from; i <= e.b; i++)
			sum += std::isfinite(s[i].mbps) ? qMax(0.0f, s[i].mbps) : 0.0f;
		if(sum / (e.b - from + 1) < rate_threshold)
			continue;
		d.rate_episodes++;
		for(int i = e.a; i <= e.b; i++)
			if(loss_second[i])
				loss_s_in_rate++;
	}

	const double loss_share = n > 0 ? double(d.loss_s) / n : 0.0;
	const int rate_needed = qMax(kRateEpisodesToLower, (n + kSecondsPerRateEpisode - 1) / kSecondsPerRateEpisode);
	const bool rule_a = n >= kEpisodesMinSeconds && d.rate_episodes >= rate_needed;
	const bool b_share = n >= kShareMinSeconds && loss_share > kLossShareToLower;
	const bool b_rate = d.loss_s > 0 && double(loss_s_in_rate) / d.loss_s >= kRateShareOfLoss;
	const bool rule_b = b_share && b_rate;
	const bool rule_c = n >= kSevereMinSeconds && d.severe_s >= kSevereMinCount && double(d.severe_s) / n > kSevereShare;

	if(rule_a || rule_b || rule_c || rule_d)
	{
		if(rule_c)
			d.reason = QStringLiteral("heavy loss (%1 % of the stream)").arg(qRound(d.loss_pct * 100.0));
		else if(rule_a)
			d.reason = QStringLiteral("%1 loss bursts while the stream was busy").arg(d.rate_episodes);
		else if(rule_d)
			d.reason = QStringLiteral("heavy loss in a short stream");
		else
			d.reason = QStringLiteral("loss in %1 % of the stream while busy").arg(loss_share * 100.0, 0, 'f', 1);
		const bool low = in.cap_kbps <= kLowCapKbps || in.used_kbps <= kFloorKbps;
		const unsigned floor = low
			? qMax(rule_c ? kLowSevereFloorKbps : kLowFloorKbps, unsigned(in.used_kbps * kLowMaxDropFactor))
			: (rule_c ? kSevereFloorKbps : kFloorKbps);
		const unsigned step = low ? kLowStepKbps : kStepKbps;
		const double p95_mbps = rule_d ? short_p95 : d.p95_mbps;
		const double target = qMin(double(in.used_kbps) * kLowerFactor, p95_mbps * 1000.0 * kP95Headroom);
		const unsigned rounded = target > 0.0 ? unsigned(target / step) * step : 0u;
		const unsigned next = qMax(floor, rounded);
		if(in.used_kbps == 0 || next >= in.used_kbps)
		{
			d.kind = AbrDecision::NoChange;
			d.reason = QStringLiteral("already at or below the useful minimum");
			return d;
		}
		d.kind = AbrDecision::Lower;
		d.next_kbps = next;
		return d;
	}

	if(d.rate_episodes == 0 && loss_share < kCleanShare && n >= kRaiseMinSeconds)
	{
		d.reason = QStringLiteral("clean stream");
		// Back to the cap only when this clean session already ran at it. Below the cap, step up by 30 % per clean
		// session whatever its length: jumping straight to the cap after one clean session at the lowered rate
		// made sessions alternate between clean (lowered) and lossy (cap).
		if(in.used_kbps >= in.cap_kbps)
		{
			d.kind = AbrDecision::Clear;
			d.next_kbps = 0;
			return d;
		}
		const unsigned next = qMin(in.cap_kbps, unsigned(double(in.used_kbps) * kRaiseFactor));
		if(next >= in.cap_kbps)
		{
			d.kind = AbrDecision::Clear;
			d.next_kbps = 0;
		}
		else
		{
			d.kind = AbrDecision::Raise;
			d.next_kbps = next;
		}
		return d;
	}

	// A long stream with only a few short bursts (no lower rule fired) lets a lowered value recover step by
	// step, so long play sessions with the odd burst do not keep the bitrate down until it expires.
	if(d.rate_episodes > 0 && loss_share < kCleanShare && n >= kRecoverMinSeconds
		&& d.rate_episodes * kRecoverSecondsPerEpisode <= n && in.used_kbps < in.cap_kbps)
	{
		d.reason = QStringLiteral("only %1 short loss bursts in a long stream").arg(d.rate_episodes);
		const unsigned next = qMin(in.cap_kbps, unsigned(double(in.used_kbps) * kRaiseFactor));
		d.kind = next >= in.cap_kbps ? AbrDecision::Clear : AbrDecision::Raise;
		d.next_kbps = next >= in.cap_kbps ? 0u : next;
		return d;
	}

	d.kind = AbrDecision::NoChange;
	if(n < kRaiseMinSeconds)
		d.reason = QStringLiteral("too short");
	else if(b_share && !b_rate)
		d.reason = QStringLiteral("loss not linked to bitrate");
	else if(d.episodes > 0)
		d.reason = QStringLiteral("isolated bursts ignored");
	else
		d.reason = QStringLiteral("no clear signal");
	return d;
}

bool AbrIntervalPlausible(quint64 d_rx, quint64 d_lost)
{
	// A real second loses at most a few sequence ranges (65536 each) more than it receives.
	return d_lost <= kMaxLostPerSecond && d_lost <= d_rx * 10 + 65536;
}

QString AbrStoredRejectReason(unsigned stored_kbps, unsigned stored_cap, int stored_codec, int stored_fps,
	const QDateTime &stored_time, unsigned cap, int codec, int fps, const QDateTime &now)
{
	if(stored_cap != cap)
		return QStringLiteral("cap changed %1->%2").arg(stored_cap).arg(cap);
	if(stored_codec != codec)
		return QStringLiteral("codec changed");
	if(stored_fps != fps)
		return QStringLiteral("fps changed");
	if(!stored_time.isValid() || qAbs(stored_time.secsTo(now)) > kMaxAgeSeconds)
		return QStringLiteral("expired");
	if(stored_kbps == 0 || stored_kbps > cap) // the cap itself: Away, the line has shown that it can take it
		return QStringLiteral("not below the cap");
	return QString();
}

bool AbrConfirmsStored(const AbrDecision &d, unsigned stored_kbps, unsigned stored_cap, int stored_codec, int stored_fps,
	unsigned used_kbps, unsigned cap, int codec, int fps)
{
	return d.kind == AbrDecision::NoChange && d.n >= kRaiseMinSeconds && stored_kbps != 0 && stored_kbps <= cap
		&& stored_kbps == used_kbps && stored_cap == cap && stored_codec == codec && stored_fps == fps;
}

// ---------------------------------------------------------------------------------------------------------
// Self-test (CHIAKI_ABR_SELFTEST=1): synthetic counted samples, see the settings redesign spec section 7.3.

namespace
{
QVector<AbrSample> Background(int n, float low, float high)
{
	// every 12th second at `high` (8.3 %), so p95 == high
	QVector<AbrSample> v(n);
	for(int i = 0; i < n; i++)
	{
		v[i].mbps = (i % 12 == 0) ? high : low;
		v[i].units = 5000;
	}
	return v;
}

void Burst(QVector<AbrSample> &v, int at, int len, float loss, float mbps, float pre_mbps, int fec_total = 0)
{
	for(int i = qMax(0, at - 2); i < at; i++)
		v[i].mbps = pre_mbps;
	for(int i = at; i < at + len && i < v.size(); i++)
	{
		v[i].loss = loss;
		v[i].mbps = mbps;
		v[i].fec = fec_total / len + (i - at < fec_total % len ? 1 : 0);
	}
}

QString Describe(const AbrDecision &d)
{
	return QStringLiteral("%1, next %2, reason \"%3\", n %4, loss_s %5, episodes %6, rate %7, severe %8, loss %9 %, p95 %10, peak %11")
		.arg(AbrKindName(d.kind)).arg(d.next_kbps).arg(d.reason).arg(d.n).arg(d.loss_s).arg(d.episodes)
		.arg(d.rate_episodes).arg(d.severe_s).arg(d.loss_pct * 100.0, 0, 'f', 2).arg(d.p95_mbps, 0, 'f', 1)
		.arg(d.peak_mbps, 0, 'f', 1);
}

bool Report(const char *name, bool ok, const QString &details)
{
	qCInfo(chiakiGui).noquote() << QStringLiteral("ABR selftest %1: %2 (%3)")
		.arg(QLatin1String(name), ok ? QStringLiteral("PASS") : QStringLiteral("FAIL"), details);
	return ok;
}
}

void AbrSampler::reset()
{
	counted.clear();
	early.clear();
	early_done = false;
	tail.clear();
	last_rx = last_lost = 0;
	have_base = false;
	seen = 0;
}

void AbrSampler::tick(quint64 rx, quint64 lost, int fec, double mbps)
{
	if(!have_base || rx < last_rx || lost < last_lost)
	{
		// first tick, or the stream connection restarted (totals start again at 0): new baseline, no sample
		have_base = true;
		last_rx = rx;
		last_lost = lost;
		return;
	}
	const quint64 d_rx = rx - last_rx, d_lost = lost - last_lost;
	last_rx = rx;
	last_lost = lost;
	if(!AbrIntervalPlausible(d_rx, d_lost))
		return; // impossible loss count (16-bit sequence wrap in the packet stats): new baseline, no sample
	const bool startup = ++seen <= kSkipFirst; // IDR, display mode switch
	if((startup && (early_done || seen <= kSkipEarly)) || d_rx + d_lost == 0)
		return;
	AbrSample x;
	x.units = static_cast<unsigned>(qMin<quint64>(d_rx + d_lost, 0xffffffffu));
	x.loss = static_cast<float>(static_cast<double>(d_lost) / static_cast<double>(d_rx + d_lost));
	x.fec = fec;
	x.mbps = std::isfinite(mbps) ? static_cast<float>(mbps) : 0.0f;
	if(startup)
	{
		early.append(x);
		return;
	}
	// The last kDropLast samples before quit are never counted (quit, network teardown).
	tail.append(x);
	if(tail.size() > kDropLast)
		counted.append(tail.takeFirst());
}

void AbrSampler::interrupted()
{
	// The last kDropLast samples belong to the outage, also those from the start of the stream. Called every tick
	// while reconnecting, so only once.
	if(!early_done)
		early.resize(qMax<qsizetype>(0, early.size() - (kDropLast - tail.size())));
	tail.clear();
	have_base = false;
	seen = 0;
	early_done = true;
}

bool AbrSelfTest()
{
	bool all = true;
	{
		// a: 638 s clean with one 2 s burst (2 %, 13 FEC failures) at 45 Mbps, p95 44
		AbrInputs in;
		in.s = Background(638, 20.0f, 44.0f);
		Burst(in.s, 300, 2, 0.02f, 45.0f, 44.0f, 13);
		in.cap_kbps = in.used_kbps = 120000;
		const AbrDecision d = AbrEvaluate(in);
		all &= Report("a", d.kind == AbrDecision::NoChange && d.reason == QLatin1String("isolated bursts ignored")
			&& qFuzzyCompare(d.p95_mbps, 44.0), Describe(d));
	}
	{
		// b: 1014 s at 0.00 %, used 73600 (after a lower), cap 120000: steps up by 30 %, does not jump to the cap
		AbrInputs in;
		in.s = Background(1014, 15.0f, 40.0f);
		in.cap_kbps = 120000;
		in.used_kbps = 73600;
		const AbrDecision d = AbrEvaluate(in);
		all &= Report("b", d.kind == AbrDecision::Raise && d.next_kbps == 95680 && d.loss_s == 0 && d.episodes == 0,
			Describe(d));
	}
	{
		// c: 600 s, 4 episodes of 3 s at 3 % loss with mbps ~ p95 45, used 80000
		AbrInputs in;
		in.s = Background(600, 25.0f, 45.0f);
		for(int at : { 100, 200, 300, 400 })
			Burst(in.s, at, 3, 0.03f, 45.0f, 45.0f);
		in.cap_kbps = 120000;
		in.used_kbps = 80000;
		const AbrDecision d = AbrEvaluate(in);
		all &= Report("c", d.kind == AbrDecision::Lower && d.next_kbps == 50000 && d.rate_episodes == 4, Describe(d));
	}
	{
		// d: 90 s with 3 loss episodes
		AbrInputs in;
		in.s = Background(90, 25.0f, 45.0f);
		for(int at : { 20, 45, 70 })
			Burst(in.s, at, 3, 0.03f, 45.0f, 45.0f);
		in.cap_kbps = in.used_kbps = 100000;
		const AbrDecision d = AbrEvaluate(in);
		all &= Report("d", d.kind == AbrDecision::NoChange && d.reason == QLatin1String("too short"), Describe(d));
	}
	{
		// e: 60 s at 30 % loss in every second
		AbrInputs in;
		in.s = Background(60, 10.0f, 10.0f);
		for(AbrSample &x : in.s)
			x.loss = 0.30f;
		in.cap_kbps = in.used_kbps = 100000;
		const AbrDecision d = AbrEvaluate(in);
		all &= Report("e", d.kind == AbrDecision::Lower && d.next_kbps == 20000 && d.reason.startsWith(QLatin1String("heavy loss")),
			Describe(d));
		in.cap_kbps = in.used_kbps = 12000;
		const AbrDecision away = AbrEvaluate(in);
		all &= Report("Away 12 Mbps", away.kind == AbrDecision::Lower && away.next_kbps == 10000, Describe(away));
		in.cap_kbps = in.used_kbps = 8000;
		const AbrDecision weak = AbrEvaluate(in);
		all &= Report("Away 8 Mbps", weak.kind == AbrDecision::Lower && weak.next_kbps == 6000, Describe(weak));
	}
	{
		// f: 400 s with 5 long episodes, all at mbps < 0.3 x p95
		AbrInputs in;
		in.s = Background(400, 40.0f, 40.0f);
		for(int at : { 50, 120, 190, 260, 330 })
			Burst(in.s, at, 3, 0.03f, 5.0f, 8.0f);
		in.cap_kbps = in.used_kbps = 100000;
		const AbrDecision d = AbrEvaluate(in);
		all &= Report("f", d.kind == AbrDecision::NoChange && d.rate_episodes == 0
			&& (d.reason == QLatin1String("loss not linked to bitrate") || d.reason == QLatin1String("isolated bursts ignored")),
			Describe(d));
	}
	{
		// v: the connection is lost at second 11, after 4 bad seconds, and comes back clean: the outage does not count
		AbrSampler sampler;
		quint64 rx = 0, lost = 0;
		for(int i = 0; i <= 11; i++)
		{
			rx += 1000;
			lost += i > 7 ? 200 : 0;
			sampler.tick(rx, lost, 0, 18.0);
		}
		for(int i = 0; i < 3; i++)
			sampler.interrupted();
		rx = 0;
		for(int i = 0; i <= 40; i++)
			sampler.tick(rx += 1000, 0, 0, 18.0);
		AbrInputs in;
		in.s = sampler.counted;
		in.early = sampler.early;
		in.cap_kbps = 50000;
		in.used_kbps = 20000;
		const AbrDecision d = AbrEvaluate(in);
		all &= Report("v", !in.early.isEmpty() && d.kind == AbrDecision::NoChange, Describe(d));
	}
	{
		// g: stored state validity at session start
		const QDateTime now = QDateTime::currentDateTimeUtc();
		const QDateTime day = now.addDays(-1);
		const QString cap = AbrStoredRejectReason(64000, 80000, 1, 60, day, 120000, 1, 60, now);
		const QString codec = AbrStoredRejectReason(85000, 100000, 0, 60, day, 100000, 1, 60, now);
		const QString fps = AbrStoredRejectReason(85000, 100000, 1, 30, day, 100000, 1, 60, now);
		const QString old = AbrStoredRejectReason(85000, 100000, 1, 60, now.addDays(-8), 100000, 1, 60, now);
		const QString ok = AbrStoredRejectReason(85000, 100000, 1, 60, day, 100000, 1, 60, now);
		const bool pass = cap == QLatin1String("cap changed 80000->120000") && codec == QLatin1String("codec changed")
			&& fps == QLatin1String("fps changed") && old == QLatin1String("expired") && ok.isEmpty();
		all &= Report("g", pass, QStringLiteral("cap: %1; codec: %2; fps: %3; 8 days: %4; valid: %5")
			.arg(cap, codec, fps, old, ok.isEmpty() ? QStringLiteral("used") : ok));
	}
	{
		// h: a sequence-number wrap in the packet stats gives a d_lost of about 2^64 for one tick: never a sample
		const quint64 wrap = quint64(0) - quint64(65480);
		const bool pass = !AbrIntervalPlausible(5000, wrap) && !AbrIntervalPlausible(0, wrap)
			&& !AbrIntervalPlausible(5000, wrap - 5000) && AbrIntervalPlausible(5000, 50)
			&& AbrIntervalPlausible(0, 3000) && AbrIntervalPlausible(5000, 5000);
		all &= Report("h", pass, QStringLiteral("2^64-65480 lost rejected, normal seconds kept"));
	}
	{
		// i: a 2 h stream with 4 rate-related bursts at the cap: not enough to lower (one per 10 min needed)
		AbrInputs in;
		in.s = Background(7200, 20.0f, 44.0f);
		for(int at : { 1000, 2800, 4600, 6400 })
			Burst(in.s, at, 3, 0.03f, 45.0f, 44.0f);
		in.cap_kbps = in.used_kbps = 100000;
		const AbrDecision d = AbrEvaluate(in);
		all &= Report("i", d.kind == AbrDecision::NoChange && d.rate_episodes == 4
			&& d.reason == QLatin1String("isolated bursts ignored"), Describe(d));
	}
	{
		// j: the same 2 h stream after an earlier lower (45000 of 100000): steps back up by 30 %
		AbrInputs in;
		in.s = Background(7200, 20.0f, 44.0f);
		for(int at : { 1000, 2800, 4600, 6400 })
			Burst(in.s, at, 3, 0.03f, 45.0f, 44.0f);
		in.cap_kbps = 100000;
		in.used_kbps = 45000;
		const AbrDecision d = AbrEvaluate(in);
		all &= Report("j", d.kind == AbrDecision::Raise && d.next_kbps == 58500, Describe(d));
	}
	{
		// k: 2 h with 13 rate-related bursts (more than one per 10 min) still lowers
		AbrInputs in;
		in.s = Background(7200, 20.0f, 44.0f);
		for(int k = 0; k < 13; k++)
			Burst(in.s, 300 + k * 520, 3, 0.03f, 45.0f, 44.0f);
		in.cap_kbps = in.used_kbps = 100000;
		const AbrDecision d = AbrEvaluate(in);
		all &= Report("k", d.kind == AbrDecision::Lower && d.rate_episodes == 13, Describe(d));
	}
	{
		// l: a short clean session (150 s) after a lower (50000 of 120000) is raised, not cleared
		AbrInputs in;
		in.s = Background(150, 15.0f, 40.0f);
		in.cap_kbps = 120000;
		in.used_kbps = 50000;
		const AbrDecision d = AbrEvaluate(in);
		all &= Report("l", d.kind == AbrDecision::Raise && d.next_kbps == 65000, Describe(d));
	}
	{
		// m: clean at 95680 of 120000 (the +30 % step reaches the cap) clears; clean at the cap clears too
		AbrInputs in;
		in.s = Background(1014, 15.0f, 40.0f);
		in.cap_kbps = 120000;
		in.used_kbps = 95680;
		const AbrDecision d = AbrEvaluate(in);
		in.used_kbps = 120000;
		const AbrDecision at_cap = AbrEvaluate(in);
		all &= Report("m", d.kind == AbrDecision::Clear && d.next_kbps == 0 && at_cap.kind == AbrDecision::Clear,
			Describe(d) + QStringLiteral("; at cap: ") + AbrKindName(at_cap.kind));
	}
	{
		// n: a NoChange session that ran at the stored value (45000 of 100000) renews its timestamp, so an
		//    8-day-old value stays usable; a session at another rate, a short one or a changed fps does not renew
		AbrInputs in;
		in.s = Background(638, 20.0f, 44.0f);
		Burst(in.s, 300, 2, 0.02f, 45.0f, 44.0f, 13);
		in.cap_kbps = 100000;
		in.used_kbps = 45000;
		const AbrDecision d = AbrEvaluate(in);
		const QDateTime now = QDateTime::currentDateTimeUtc();
		const QDateTime old = now.addDays(-8);
		const bool confirms = AbrConfirmsStored(d, 45000, 100000, 1, 60, 45000, 100000, 1, 60);
		const QDateTime stored_time = confirms ? now : old; // what evaluateAutoBitrate stores
		const QString after = AbrStoredRejectReason(45000, 100000, 1, 60, stored_time, 100000, 1, 60, now.addDays(1));
		const QString without = AbrStoredRejectReason(45000, 100000, 1, 60, old, 100000, 1, 60, now.addDays(1));
		AbrDecision short_d = d;
		short_d.n = 90;
		const bool other_rate = AbrConfirmsStored(d, 45000, 100000, 1, 60, 100000, 100000, 1, 60);
		const bool too_short = AbrConfirmsStored(short_d, 45000, 100000, 1, 60, 45000, 100000, 1, 60);
		const bool fps_changed = AbrConfirmsStored(d, 45000, 100000, 1, 30, 45000, 100000, 1, 60);
		const bool pass = d.kind == AbrDecision::NoChange && confirms && after.isEmpty()
			&& without == QLatin1String("expired") && !other_rate && !too_short && !fps_changed;
		all &= Report("n", pass, QStringLiteral("%1; renewed: %2, next day: %3, without renewal: %4")
			.arg(Describe(d), confirms ? QStringLiteral("yes") : QStringLiteral("no"),
				after.isEmpty() ? QStringLiteral("used") : after, without));
	}
	{
		// o: the Away default (50 Mbps) on a 5 Mbps line with heavy loss: goes down session by session until it fits,
		//    to 40 % at most each time (one bad session in a quiet menu must not cost all the quality)
		AbrInputs in;
		in.s = Background(60, 5.0f, 5.0f);
		for(AbrSample &x : in.s)
			x.loss = 0.30f;
		in.cap_kbps = in.used_kbps = 50000;
		QStringList steps;
		while(steps.size() < 6)
		{
			const AbrDecision d = AbrEvaluate(in);
			if(d.kind != AbrDecision::Lower)
				break;
			in.used_kbps = d.next_kbps;
			steps.append(QString::number(d.next_kbps));
		}
		const QString path = steps.join(QStringLiteral(" "));
		all &= Report("o", path == QLatin1String("20000 8000 6000 5000 4000"), path);
	}
	{
		// p: 20 Mbps is not the end: a session that still loses packets there goes lower, whatever the maximum is
		AbrInputs in;
		in.s = Background(60, 10.0f, 10.0f);
		for(AbrSample &x : in.s)
			x.loss = 0.30f;
		in.used_kbps = 20000;
		in.cap_kbps = 50000;
		const AbrDecision away = AbrEvaluate(in);
		in.cap_kbps = 120000;
		const AbrDecision home = AbrEvaluate(in);
		all &= Report("p", away.kind == AbrDecision::Lower && away.next_kbps == 12000
			&& home.kind == AbrDecision::Lower && home.next_kbps == 12000, Describe(away) + QStringLiteral("; home ") + Describe(home));
	}
	{
		// q: at 30 Mbps of 120 with a few loss bursts, one step down follows (no "useful minimum" yet)
		AbrInputs in;
		in.s = Background(600, 20.0f, 28.0f);
		for(int at : { 100, 200, 300, 400 })
			Burst(in.s, at, 3, 0.03f, 28.0f, 28.0f);
		in.cap_kbps = 120000;
		in.used_kbps = 30000;
		const AbrDecision d = AbrEvaluate(in);
		all &= Report("q", d.kind == AbrDecision::Lower && d.next_kbps == 25000, Describe(d));
	}
	{
		// r: a lost connection in the middle of a clean stream: the bad seconds before it, the pause itself and the
		//    startup after it are not counted
		AbrSampler sampler;
		quint64 rx = 0, lost = 0;
		const auto seconds = [&](int n, int lost_per_s) {
			for(int i = 0; i < n; i++)
			{
				rx += 1000 - lost_per_s;
				lost += lost_per_s;
				sampler.tick(rx, lost, 0, 20.0);
			}
		};
		seconds(1 + AbrSampler::kSkipFirst + 100, 0);
		seconds(5, 300);
		for(int i = 0; i < 10; i++)
			sampler.tick(rx, lost, 0, 0.0); // nothing arrives
		sampler.interrupted();
		rx = lost = 0; // the new connection counts from 0
		seconds(1 + 15, 300);
		seconds(105, 0);
		int bad = 0;
		for(const AbrSample &x : std::as_const(sampler.counted))
			bad += x.loss > 0.0f;
		all &= Report("r", bad == 0 && sampler.counted.size() == 200, QStringLiteral("%1 counted, %2 of them bad").arg(sampler.counted.size()).arg(bad));
	}
	// Runs a stream through the sampler, one loss share per second
	const auto play = [](const QVector<float> &loss, double mbps, unsigned used, unsigned cap) {
		AbrSampler sampler;
		quint64 rx = 0, lost = 0;
		sampler.tick(rx, lost, 0, mbps);
		for(float share : loss)
		{
			const quint64 l = quint64(2000 * share);
			rx += 2000 - l;
			lost += l;
			sampler.tick(rx, lost, 0, mbps);
		}
		AbrInputs in;
		in.s = sampler.counted;
		in.early = sampler.early;
		in.used_kbps = used;
		in.cap_kbps = cap;
		return AbrEvaluate(in);
	};
	{
		// s: the picture breaks up from the start and the player quits, as in a real stream over a VPN on 2026-12-22:
		//    the next one asks for less, also when nothing was counted
		QVector<float> loss(34, 0.0f);
		for(int at : { 5, 6, 7, 8, 13, 17, 18, 19, 26 })
			loss[at] = 0.12f;
		const AbrDecision d = play(loss, 21.0, 50000, 50000);
		const AbrDecision at_once = play(loss.mid(0, 14), 21.0, 50000, 50000);
		// the same for 65 s, with all the heavy loss before the first counted second
		QVector<float> begin(65, 0.0f);
		for(int at : { 5, 6, 7, 8, 9, 10, 11 })
			begin[at] = 0.12f;
		const AbrDecision later = play(begin, 21.0, 50000, 50000);
		all &= Report("s", d.kind == AbrDecision::Lower && d.next_kbps == 25000 && at_once.kind == AbrDecision::Lower
			&& at_once.n == 0 && later.kind == AbrDecision::Lower,
			Describe(d) + QStringLiteral("; at once: ") + Describe(at_once) + QStringLiteral("; later: ") + Describe(later));
	}
	{
		// t: what is not enough: one bad moment, loss in the first 3 s only, and a bad start of a long clean stream
		QVector<float> blip(50, 0.0f), first(50, 0.0f), clean(300, 0.0f);
		blip[20] = blip[21] = blip[22] = 0.30f;
		first[0] = first[1] = first[2] = 0.50f;
		for(int at = 4; at < 12; at++)
			clean[at] = 0.12f;
		const AbrDecision a = play(blip, 21.0, 20000, 50000), b = play(first, 21.0, 20000, 50000), c = play(clean, 15.0, 20000, 50000);
		all &= Report("t", a.kind == AbrDecision::NoChange && b.kind == AbrDecision::NoChange && c.kind == AbrDecision::Raise,
			QStringLiteral("%1, %2, %3").arg(AbrKindName(a.kind), AbrKindName(b.kind), AbrKindName(c.kind)));
	}
	{
		// u: Away starts at 35 Mbps and reaches the maximum with clean streams; that is then kept, not started over
		const QDateTime now = QDateTime::currentDateTimeUtc();
		QStringList steps;
		unsigned used = AbrStartKbps(true, 50000);
		steps.append(QString::number(used));
		while(steps.size() < 10)
		{
			const AbrDecision d = play(QVector<float>(200, 0.0f), 15.0, used, 50000);
			used = d.kind == AbrDecision::Clear ? 50000 : d.next_kbps;
			steps.append(QString::number(used));
			if(d.kind != AbrDecision::Raise)
				break;
		}
		const QString path = steps.join(QStringLiteral(" "));
		all &= Report("u", path == QLatin1String("35000 45500 50000")
			&& AbrStartKbps(true, 8000) == 8000 && AbrStartKbps(false, 120000) == 120000
			&& AbrStoredRejectReason(50000, 50000, 1, 60, now, 50000, 1, 60, now).isEmpty()
			&& !AbrStoredRejectReason(60000, 50000, 1, 60, now, 50000, 1, 60, now).isEmpty(), path);
	}
	qCInfo(chiakiGui).noquote() << QStringLiteral("ABR selftest: %1").arg(all ? QStringLiteral("all PASS") : QStringLiteral("FAILURES"));
	return all;
}

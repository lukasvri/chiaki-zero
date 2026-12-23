// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// AudioQueueSelfTest: plays minutes of made-up networks through the real AudioQueue with a simulated clock and
// device, and compares its two sets of rules by what comes out: how late the sound is, and where it is missing.

#include "audioqueue.h"

#include <chiaki/log.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kRate = 48000, kFrame = 480; // 10 ms
constexpr double kFrameMs = 10.0;

// Own generator, because the ones in <random> give other numbers on other systems
struct Random {
	uint64_t state;
	double Uniform()
	{
		state += 0x9E3779B97F4A7C15ull;
		uint64_t z = state;
		z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
		z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
		return static_cast<double>((z ^ (z >> 31)) >> 11) / 9007199254740992.0;
	}
	double Exponential(double mean) { return -mean * std::log(1.0 - Uniform()); }
	double Normal() { return std::sqrt(-2.0 * std::log(1.0 - Uniform())) * std::cos(2.0 * kPi * Uniform()); }
};

double Quantile(std::vector<double> v, double p)
{
	if (v.empty())
		return 0.0;
	const size_t k = std::min(v.size() - 1, static_cast<size_t>(v.size() * p));
	std::nth_element(v.begin(), v.begin() + k, v.end());
	return v[k];
}

using Trace = std::vector<double>; // when each frame arrives, ms. Frame i was sent at 10 * i

// arrival_gap_ms p50, p95 and max of the 5 s windows of four sessions away from home (2026-12-21 and -22)
struct Window {
	double p50, p95, max;
};
const std::vector<std::vector<Window>> kAwayLogs = {
	{{0.3, 55.8, 131.5}, {0.5, 44.1, 482.7}, {1.6, 43.4, 96.7}, {1.3, 41.8, 217.0}, {4.4, 32.6, 86.1}, {1.1, 35.2, 348.4}},
	{{2.5, 37.0, 102.3}, {4.1, 36.6, 78.6}, {4.6, 33.5, 113.6}, {4.9, 30.4, 50.6}, {5.0, 32.6, 61.8}, {4.4, 35.2, 167.3},
		{1.6, 34.3, 98.2}, {0.8, 38.2, 91.7}, {0.9, 35.5, 59.6}, {2.4, 36.7, 47.6}, {0.8, 37.7, 77.9}, {1.4, 35.9, 84.3},
		{0.6, 37.6, 99.9}},
	{{0.4, 37.0, 90.1}, {1.2, 34.6, 101.0}, {1.0, 34.7, 105.3}, {1.8, 36.8, 68.7}, {2.5, 34.8, 53.0}, {2.1, 33.2, 57.3},
		{1.8, 35.3, 64.8}, {1.0, 36.8, 137.7}, {0.9, 37.8, 125.3}, {0.3, 42.2, 90.8}},
	{{1.0, 36.5, 95.2}, {0.6, 36.1, 166.4}, {0.3, 40.2, 128.4}, {0.3, 39.8, 201.7}, {0.3, 38.2, 196.4}, {0.3, 42.9, 143.9},
		{0.3, 50.0, 117.1}, {0.3, 43.4, 118.1}, {0.3, 44.3, 126.0}, {0.3, 44.1, 124.8}, {0.4, 39.7, 82.3}, {0.5, 36.1, 129.3}},
};

// 5 s more of a link that only lets packets through now and then: everything sent since comes at once. One pause is
// the window's largest gap, and on average one more lies between the usual and the largest.
void AddWindow(Trace &out, double &open, Random r, const Window &w, double pause, double spread, double spacing)
{
	const size_t end = out.size() + 500;
	const double start = out.size() * kFrameMs;
	std::vector<std::pair<double, double>> stalls = {{0.0, w.max}};
	for (double p = r.Uniform(); p > std::exp(-1.0); p *= r.Uniform())
		stalls.push_back({0.0, w.p95 * std::pow(w.max / w.p95, r.Uniform())});
	for (auto &s : stalls)
		s.first = start + r.Uniform() * (5000.0 - w.max);
	std::sort(stalls.begin(), stalls.end());
	size_t stall = 0;
	open = std::max(open, start);
	while (out.size() < end) {
		double at = open;
		while (out.size() < end && out.size() * kFrameMs <= at) {
			out.push_back(out.empty() ? at : std::max(at, out.back() + 0.05));
			at = out.back() + r.Exponential(spacing);
		}
		double wait = pause * std::exp(spread * r.Normal());
		if (stall < stalls.size() && open >= stalls[stall].first)
			wait = stalls[stall++].second;
		open = std::max(open, out.empty() ? 0.0 : out.back()) + wait;
	}
}

// Tries link settings for every window and keeps the ones that give the logged percentiles
Trace AwayTrace(const std::vector<Window> &log, uint64_t seed, double *error)
{
	Random r{seed * 7919};
	Trace out;
	double open = 0.0;
	for (const Window &w : log) {
		Trace best;
		double best_open = 0.0, best_error = 1e9;
		for (int i = 0; i < 60; i++) {
			Trace t = out;
			double o = open;
			const double pause = w.p95 * (0.4 + 0.6 * r.Uniform()), spread = 0.05 + 0.5 * r.Uniform();
			const double spacing = std::max(0.05, w.p50 * (0.6 + 1.6 * r.Uniform()));
			AddWindow(t, o, Random{static_cast<uint64_t>(r.Uniform() * 1e15)}, w, pause, spread, spacing);
			std::vector<double> gaps;
			for (size_t k = std::max<size_t>(1, out.size()); k < t.size(); k++)
				gaps.push_back(t[k] - t[k - 1]);
			const double e = std::abs(Quantile(gaps, 0.5) - w.p50) / 2 + std::abs(Quantile(gaps, 0.95) - w.p95) / 4
				+ std::abs(*std::max_element(gaps.begin(), gaps.end()) - w.max) / 20;
			if (e < best_error) {
				best_error = e;
				best = t;
				best_open = o;
			}
		}
		out = best;
		open = best_open;
		*error = std::max(*error, best_error);
	}
	return out;
}

// A good network. drift: how much slower the console's clock is than this PC's
Trace CalmTrace(uint64_t seed, double drift)
{
	Random r{seed};
	Trace out;
	for (int i = 0; i < 24000; i++) {
		const double at = i * kFrameMs * (1.0 + drift) + r.Exponential(0.6) + (r.Uniform() < 0.01 ? 5.0 * r.Uniform() : 0.0);
		out.push_back(out.empty() ? at : std::max(at, out.back() + 0.05));
	}
	return out;
}

// Good, except for one to four stalls of 50-95 ms close together every 8 s or more
Trace RareStallTrace(uint64_t seed)
{
	Random r{seed};
	Trace out;
	double next = 5000.0, until = 0.0;
	int more = 0;
	for (int i = 0; i < 24000; i++) {
		const double sent = i * kFrameMs;
		if (sent >= next) {
			until = next + 50.0 + 45.0 * r.Uniform();
			if (more-- > 0)
				next = until + 300.0 + r.Exponential(1500.0);
			else {
				more = static_cast<int>(4.0 * r.Uniform());
				next = until + 8000.0 + r.Exponential(12000.0);
			}
		}
		const double at = std::max(sent, until) + r.Exponential(1.0) + (r.Uniform() < 0.05 ? 12.0 * r.Uniform() : 0.0);
		out.push_back(out.empty() ? at : std::max(at, out.back() + 0.2));
	}
	return out;
}

// Like the session over PSN of 2026-12-23: the console's frames come two at a time every 20 ms, calm except for one
// stall of 45-65 ms every 15 s or so
Trace PsnTrace(uint64_t seed)
{
	Random r{seed};
	Trace out;
	double next = 3000.0 + r.Exponential(12000.0), until = 0.0;
	for (int i = 0; i < 24000; i++) {
		const double sent = (i / 2) * 2 * kFrameMs;
		if (sent >= next) {
			until = next + 45.0 + 20.0 * r.Uniform();
			next = until + 3000.0 + r.Exponential(12000.0);
		}
		const double at = std::max(sent, until) + r.Exponential(0.8);
		out.push_back(out.empty() ? at : std::max(at, out.back() + 0.3 + r.Exponential(0.9)));
	}
	return out;
}

// Like the session over the home Wi-Fi of 2026-12-23: the frames come three at a time every 30 ms, and once a minute
// everything stops for 100-190 ms
Trace HomeWifiTrace(uint64_t seed)
{
	Random r{seed};
	Trace out;
	double next = 5000.0 + 20000.0 * r.Uniform(), until = 0.0;
	for (int i = 0; i < 24000; i++) {
		const double sent = (i / 3) * 3 * kFrameMs;
		if (sent >= next) {
			until = next + 100.0 + 90.0 * r.Uniform();
			next = until + 45000.0 + r.Exponential(15000.0);
		}
		const double at = std::max(sent, until) + r.Exponential(2.5);
		out.push_back(out.empty() ? at : std::max(at, out.back() + 0.3 + r.Exponential(0.9)));
	}
	return out;
}

// The way there gets 150 ms longer for half a minute, and shorter again
Trace DetourTrace(double jitter_ms = 1.0, double longer_ms = 150.0)
{
	Random r{8};
	Trace out;
	for (int i = 0; i < 18000; i++) {
		const double at = i * kFrameMs + (i / 3000 % 2 ? longer_ms : 0.0) + r.Exponential(jitter_ms);
		out.push_back(out.empty() ? at : std::max(at, out.back() + 0.2));
	}
	return out;
}

struct Result {
	std::vector<double> queued_ms;
	double seconds = 0.0;
	double filled_ms = 0.0, silent_ms = 0.0, sped_ms = 0.0, skipped_ms = 0.0;
	int gaps = 0; // the device found too little
	int dropouts = 0; // and heard silence
	int largest_step = 0; // between two samples

	double Average() const
	{
		double sum = 0.0;
		for (double q : queued_ms)
			sum += q;
		return queued_ms.empty() ? 0.0 : sum / queued_ms.size();
	}
};

// 1 s of a loud chord that repeats without a seam
std::vector<int16_t> Chord()
{
	std::vector<int16_t> pcm(kRate * 2);
	for (int i = 0; i < kRate; i++) {
		const double t = 2.0 * kPi * i / kRate;
		const double v = 4000.0 * std::sin(110.0 * t) + 3000.0 * std::sin(330.0 * t) + 2000.0 * std::sin(523.0 * t);
		pcm[2 * i] = static_cast<int16_t>(v);
		pcm[2 * i + 1] = static_cast<int16_t>(0.8 * v);
	}
	return pcm;
}

// uneven_device: takes two periods at once every 20 ms, as some sound drivers do
void Play(const Trace &trace, AudioQueue::Mode mode, bool uneven_device, Result &result)
{
	static const std::vector<int16_t> chord = Chord();
	AudioQueue queue;
	queue.Open(mode, 2, kRate);
	int16_t out[kFrame * 2], last = 0;
	const double start = trace.front() + 2000.0; // the first 2 s find their level and do not count
	double next = trace.front() + 3.7;
	AudioQueue::Stats before = {};
	bool gap = false, dropout = false, even = false;
	for (size_t i = 0; i < trace.size(); i++) {
		for (; next <= trace[i]; next += uneven_device ? ((even = !even) ? 0.5 : 19.5) : kFrameMs) {
			queue.Pull(out, kFrame);
			const AudioQueue::Stats now = queue.GetStats();
			const bool silent = now.silent_ms > before.silent_ms, missing = silent || now.filled_ms > before.filled_ms;
			if (next > start) {
				result.gaps += missing && !gap;
				result.dropouts += silent && !dropout;
				result.filled_ms += now.filled_ms - before.filled_ms;
				result.silent_ms += now.silent_ms - before.silent_ms;
				result.sped_ms += now.sped_ms - before.sped_ms;
				result.skipped_ms += (now.skipped - before.skipped) * kFrameMs;
				for (int k = 0; k < kFrame; k++) {
					result.largest_step = std::max(result.largest_step, std::abs(out[2 * k] - last));
					last = out[2 * k];
				}
			}
			last = out[2 * kFrame - 2];
			gap = missing;
			dropout = silent;
			before = now;
		}
		if (trace[i] > start)
			result.queued_ms.push_back(queue.QueuedMs());
		queue.Push(static_cast<int64_t>(trace[i] * 1000.0) + 1000000, &chord[(i % 100) * kFrame * 2], kFrame);
	}
	result.seconds += (trace.back() - start) / 1000.0;
}

// Muted for a second while a gap is being filled. The largest step when the sound comes back
int StepAfterMute()
{
	const std::vector<int16_t> chord = Chord();
	AudioQueue queue;
	queue.Open(AudioQueue::Mode::Adaptive, 2, kRate);
	int16_t out[kFrame * 2], last = 0;
	int step = 0;
	for (int i = 0; i < 400; i++) {
		const int64_t now_us = (i + 1) * 10000;
		if (i < 200 || i >= 302)
			queue.Push(now_us, &chord[(i % 100) * kFrame * 2], kFrame);
		else if (i >= 202)
			queue.Pause();
		queue.Pull(out, kFrame);
		for (int k = 0; k < kFrame; k++) {
			if (i >= 302)
				step = std::max(step, std::abs(out[2 * k] - last));
			last = out[2 * k];
		}
	}
	return step;
}

} // namespace

bool AudioQueueSelfTest()
{
	bool all = true;
	const auto check = [&](const char *name, bool ok) {
		CHIAKI_LOGI(NULL, "Audio queue selftest %s: %s", name, ok ? "PASS" : "FAIL");
		all &= ok;
	};
	const auto play = [](const char *name, const std::vector<Trace> &traces, bool uneven_device, Result (&results)[2]) {
		const AudioQueue::Mode modes[2] = {AudioQueue::Mode::Legacy, AudioQueue::Mode::Adaptive};
		for (int m = 0; m < 2; m++) {
			Result &r = results[m];
			for (const Trace &t : traces)
				Play(t, modes[m], uneven_device, r);
			const double per = 5.0 / r.seconds;
			CHIAKI_LOGI(NULL, "Audio queue %-14s %s: queued avg %5.1f p95 %5.1f ms | per 5 s: gaps %.2f dropouts %.2f, filled %4.1f"
				" silent %5.1f skipped %5.1f sped up %4.1f ms | largest step %d", name, m ? "new" : "old", r.Average(),
				Quantile(r.queued_ms, 0.95), r.gaps * per, r.dropouts * per, r.filled_ms * per, r.silent_ms * per,
				r.skipped_ms * per, r.sped_ms * per, r.largest_step);
		}
	};

	std::vector<Trace> away;
	double error = 0.0;
	for (size_t l = 0; l < kAwayLogs.size(); l++) {
		std::vector<Trace> traces;
		for (uint64_t seed = 1; seed <= 5; seed++)
			traces.push_back(AwayTrace(kAwayLogs[l], seed * 10 + l, &error));
		Result r[2];
		const std::string name = "away " + std::to_string(l + 1);
		play(name.c_str(), traces, false, r);
		check((name + ": a fifth less delay").c_str(), r[1].Average() <= 0.8 * r[0].Average());
		away.insert(away.end(), traces.begin(), traces.end());
	}
	check("the traces have the logged gaps", error < 2.0);
	{
		Result r[2];
		play("away, all", away, false, r);
		check("away: 30 % less delay", r[1].Average() <= 0.7 * r[0].Average()
			&& Quantile(r[1].queued_ms, 0.95) <= 0.7 * Quantile(r[0].queued_ms, 0.95));
		check("away: no more dropouts or silence", r[1].dropouts <= r[0].dropouts && r[1].silent_ms <= r[0].silent_ms);
		// The chord itself has steps of up to 327
		check("away: no clicks", r[1].largest_step < 500);
	}
	const struct {
		const char *name;
		std::vector<Trace> traces;
		bool uneven_device;
	} others[] = {
		{"calm", {CalmTrace(1, 0.0), CalmTrace(2, 0.0)}, false},
		{"slow console", {CalmTrace(3, 0.0002)}, false},
		{"fast console", {CalmTrace(4, -0.0002)}, false},
		{"rare stalls", {RareStallTrace(1), RareStallTrace(2), RareStallTrace(3)}, false},
		{"uneven device", {CalmTrace(5, 0.0)}, true},
		{"over PSN", {PsnTrace(1), PsnTrace(2), PsnTrace(3)}, false},
		{"home Wi-Fi", {HomeWifiTrace(1), HomeWifiTrace(2), HomeWifiTrace(3)}, false},
	};
	for (const auto &o : others) {
		Result r[2];
		play(o.name, o.traces, o.uneven_device, r);
		check((std::string(o.name) + ": no worse").c_str(), r[1].Average() <= r[0].Average() + 1.0
			&& r[1].dropouts <= r[0].dropouts && r[1].silent_ms <= r[0].silent_ms && r[1].largest_step < 500);
	}
	{
		// One hiccup a minute must not cost delay for the whole minute
		Result r[2];
		play("home Wi-Fi", {HomeWifiTrace(4), HomeWifiTrace(5), HomeWifiTrace(6)}, false, r);
		check("home Wi-Fi: half the delay", r[1].Average() <= 0.5 * r[0].Average());
	}
	{
		Result r[2];
		play("detour", {DetourTrace()}, false, r);
		check("detour: no worse", r[1].dropouts <= r[0].dropouts && r[1].silent_ms <= r[0].silent_ms);
	}
	for (double jitter_ms : {3.0, 6.0, 10.0}) {
		Result r[2], without[2];
		const std::string name = "detour, " + std::to_string(static_cast<int>(jitter_ms)) + " ms";
		play(name.c_str(), {DetourTrace(jitter_ms)}, false, r);
		play("  without it", {DetourTrace(jitter_ms, 0.0)}, false, without);
		// It gets longer three times
		check((name + ": sound again at once").c_str(), r[1].gaps - without[1].gaps <= 3 * 15
			&& r[1].filled_ms - without[1].filled_ms <= 3 * 200.0);
	}
	check("muted during a gap: no click", StepAfterMute() < 500);
	return all;
}

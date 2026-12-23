// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "audioqueue.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

// Adaptive. Chosen with the simulation in audioqueuetest.cpp, see docs/fork/ARCHITECTURE.md section 4.
static constexpr double kWindowUs = 3e6; // for the fastest frame and the usual lateness
static constexpr double kPeakWindowUs = 45e6; // stalls are remembered this long
static constexpr double kLonePeakUs = 10e6; // but one that did not come again only this long
static constexpr double kApartUs = 2e6; // peaks closer than this are the same stall
static constexpr size_t kShiftFrames = 20; // this many frames that are all later by
static constexpr double kShiftMs = 20; // this mean that the way got longer, not that something stalled
static constexpr double kUsual = 0.97; // share of the frames that should be in time without any filling
static constexpr double kStallFillMs = 25; // of the worst stall, this much is left to the filling
static constexpr double kSpareMs = 4;
static constexpr double kMaxTargetMs = 90;
static constexpr double kFillMs = 50; // the filling is silent after this
static constexpr double kFillHoldMs = 10; // and starts to fade here
static constexpr double kBurstUs = 8000; // frames closer than this come faster than they play

static double Quantile(std::vector<double> &v, double p)
{
	const size_t k = std::min(v.size() - 1, static_cast<size_t>(v.size() * p));
	std::nth_element(v.begin(), v.begin() + k, v.end());
	return v[k];
}

static int16_t ToSample(double v)
{
	return static_cast<int16_t>(std::lround(std::clamp(v, -32768.0, 32767.0)));
}

// Fades from `from` into `to` over `frames`
static void Crossfade(const int16_t *from, const int16_t *to, size_t frames, size_t channels, int16_t *out)
{
	for (size_t i = 0; i < frames; i++) {
		const double w = (i + 1.0) / (frames + 1.0);
		for (size_t c = 0; c < channels; c++)
			out[i * channels + c] = ToSample(from[i * channels + c] * (1.0 - w) + to[i * channels + c] * w);
	}
}

// How alike two stretches of sound are, 1 = the same waveform
static double Likeness(const int16_t *a, const int16_t *b, size_t frames, size_t channels)
{
	double ab = 0.0, aa = 1.0, bb = 1.0;
	for (size_t i = 0; i < frames * channels; i += 2 * channels + 1) { // every other frame, in turn from each channel
		const double x = a[i], y = b[i];
		ab += x * y;
		aa += x * x;
		bb += y * y;
	}
	return ab / std::sqrt(aa * bb);
}

// Shortens a frame by `remove` sample frames with linear interpolation: 1-2 % faster, and higher by as much
static size_t SqueezeFrame(const int16_t *in, size_t frames, size_t channels, size_t remove, int16_t *out)
{
	const size_t out_frames = frames - remove;
	// first and last input samples are kept, so consecutive frames join without a step
	const double step = static_cast<double>(frames - 1) / static_cast<double>(out_frames - 1);
	for (size_t i = 0; i < out_frames; i++) {
		const double pos = i * step;
		const size_t i0 = std::min(static_cast<size_t>(pos), frames - 2);
		const double f = pos - static_cast<double>(i0);
		for (size_t c = 0; c < channels; c++)
			out[i * channels + c] = ToSample(in[i0 * channels + c] * (1.0 - f) + in[(i0 + 1) * channels + c] * f);
	}
	return out_frames;
}

void AudioQueue::Open(Mode new_mode, int new_channels, int rate)
{
	std::lock_guard<std::mutex> l(mutex);
	mode = new_mode;
	channels = static_cast<size_t>(std::max(1, new_channels));
	per_ms = (rate > 0 ? rate : 48000) / 1000.0;
	overlap = static_cast<size_t>(2.5 * per_ms);
	ring_frames = static_cast<size_t>(300 * per_ms);
	ring.assign(ring_frames * channels, 0);
	const size_t fill_longest = static_cast<size_t>(15 * per_ms);
	fill_last.assign((fill_longest + 2 * overlap) * channels, 0);
	write_pos = fill = written = filled = pull_frames = 0;
	period.clear();
	period.reserve(fill_longest * channels);
	period_step.assign(channels, 0.0);
	stats = {};
	tail.clear();
	pushed = false;
	ResetMeasuring();
}

void AudioQueue::ResetMeasuring()
{
	target_ms = mode == Mode::Fixed ? 0.0 : 24.0;
	media_ms = usual_ms = 0.0;
	arrivals.clear();
	peaks.clear();
	delay_ms = uneven_ms = 0.0;
	resuming = false;
	gaps_ms.clear();
	gaps_pos = 0;
	frames_total = 0;
	safety_ms = 10.0;
	window_min_ms = prev_min_ms = 1e9;
	removed_since_min_ms = 0.0;
	last_bump_us = last_trim_us = last_big_gap_us = 0;
	big_gaps.clear();
}

void AudioQueue::Pause()
{
	std::lock_guard<std::mutex> l(mutex);
	pushed = false;
}

double AudioQueue::QueuedMs() const
{
	std::lock_guard<std::mutex> l(mutex);
	return fill / per_ms;
}

double AudioQueue::TargetMs() const
{
	std::lock_guard<std::mutex> l(mutex);
	return target_ms;
}

AudioQueue::Stats AudioQueue::GetStats() const
{
	std::lock_guard<std::mutex> l(mutex);
	return stats;
}

AudioQueue::Step AudioQueue::DecideAdaptive(int64_t now_us, double queued_ms, double frame_ms)
{
	Step step;
	const bool burst = now_us - last_push_us < kBurstUs;
	const double arrival = now_us / 1000.0 - media_ms;
	media_ms += frame_ms;
	frames_total++;

	fastest_ms = arrivals.empty() ? arrival : std::min(fastest_ms, arrival);
	arrivals.emplace_back(now_us, arrival);
	while (arrivals.front().first < now_us - kWindowUs)
		arrivals.pop_front();
	if (frames_total % 25 == 0) {
		std::vector<double> late;
		late.reserve(arrivals.size());
		for (const auto &a : arrivals)
			late.push_back(a.second);
		fastest_ms = *std::min_element(late.begin(), late.end());
		usual_ms = Quantile(late, kUsual) - fastest_ms;
	}
	// Ran dry, and not one of the last frames was near the fastest: the way got longer. Waiting until the old frames
	// are out of the window would be seconds of an empty queue.
	if (filled && arrivals.size() > kShiftFrames) {
		const auto recent = arrivals.end() - kShiftFrames;
		const auto by_time = [](const auto &a, const auto &b) { return a.second < b.second; };
		const double fastest_now_ms = std::min_element(recent, arrivals.end(), by_time)->second;
		if (fastest_now_ms - fastest_ms > kShiftMs) {
			arrivals.erase(arrivals.begin(), recent);
			fastest_ms = fastest_now_ms;
			std::vector<double> late;
			for (const auto &a : arrivals)
				late.push_back(a.second);
			usual_ms = Quantile(late, kUsual) - fastest_ms;
		}
	}
	const double late_ms = arrival - fastest_ms;

	if (peaks.empty() || now_us - peaks.back().first >= 1000000)
		peaks.emplace_back(now_us, late_ms);
	else
		peaks.back().second = std::max(peaks.back().second, late_ms);
	while (peaks.front().first < now_us - kPeakWindowUs)
		peaks.pop_front();
	const auto worst = *std::max_element(peaks.begin(), peaks.end(), [](const auto &a, const auto &b) { return a.second < b.second; });
	double peak_ms = 0.0;
	for (const auto &x : peaks)
		if (now_us - x.first <= kLonePeakUs || std::abs(x.first - worst.first) >= kApartUs)
			peak_ms = std::max(peak_ms, x.second);

	// The device takes a whole period at once. When it ran dry although this frame was in time, it takes them less
	// evenly than that, and needs more.
	const double period_ms = pull_frames / per_ms;
	if (filled && late_ms + period_ms < delay_ms)
		uneven_ms = std::min(uneven_ms + 5.0, 40.0);
	else
		uneven_ms = std::max(uneven_ms - 0.0001 * frame_ms, 0.0);
	target_ms = std::min(std::max(usual_ms, peak_ms - kStallFillMs) + period_ms + kSpareMs + uneven_ms, kMaxTargetMs);

	// How far the sound is behind the fastest possible: what waits here, and what this frame waited on its way
	delay_ms = queued_ms + late_ms;
	const double excess_ms = delay_ms - target_ms;
	if (filled)
		resuming = true;
	else if (!burst)
		resuming = false;
	if (filled && excess_ms < -5.0)
		step.pad = true;
	else if (resuming && burst && excess_ms >= frame_ms)
		step.skip = true; // the filling was heard in its place
	else if (excess_ms >= 1.0 && queued_ms >= frame_ms)
		step.squeeze_ms = frame_ms * (excess_ms >= 5.0 ? 0.02 : 0.01);
	return step;
}

AudioQueue::Step AudioQueue::DecideLegacy(int64_t now_us, double queued_ms, double frame_ms, int peak)
{
	Step step;
	const double gap_ms = (now_us - last_push_us) / 1000.0;
	if (gaps_ms.size() < 200)
		gaps_ms.push_back(gap_ms);
	else
		gaps_ms[gaps_pos] = gap_ms;
	gaps_pos = (gaps_pos + 1) % 200;
	frames_total++;
	const bool starved = frames_total > 100 && queued_ms == 0.0;
	// The level the queue may not fall below: min(45, 1.2 * the largest gap of 45 s - 10)
	if (gap_ms >= 25.0)
		big_gaps.emplace_back(now_us, gap_ms);
	if (gap_ms >= 40.0)
		last_big_gap_us = now_us;
	while (!big_gaps.empty() && big_gaps.front().first < now_us - 45000000)
		big_gaps.pop_front();
	double gap_peak_ms = 0.0;
	for (const auto &g : big_gaps)
		gap_peak_ms = std::max(gap_peak_ms, g.second);
	const double floor_ms = gap_peak_ms > 0.0 ? std::min(45.0, 1.2 * gap_peak_ms - 10.0) : 0.0;
	// A margin that grows by 10 ms when the device ran dry and shrinks by 0.5 ms per second
	if (starved && now_us - last_bump_us > 500000) {
		safety_ms = std::min(40.0, safety_ms + 10.0);
		last_bump_us = now_us;
		if (safety_ms < 40.0 || prev_min_ms < std::max(safety_ms, floor_ms))
			step.pad = true;
	}
	// The lowest queue level per second. What stays above the margin is dropped or played faster.
	if (queued_ms < window_min_ms - removed_since_min_ms) {
		window_min_ms = queued_ms;
		removed_since_min_ms = 0.0;
	}
	if (frames_total % 100 == 0) {
		prev_min_ms = std::max(0.0, window_min_ms - removed_since_min_ms);
		window_min_ms = 1e9;
		removed_since_min_ms = 0.0;
		safety_ms = std::max(5.0, safety_ms - 0.5);
	}
	const double min_ms = std::min(prev_min_ms, window_min_ms - removed_since_min_ms);
	const double slack_ms = min_ms - std::max(safety_ms, floor_ms);
	if (min_ms < 1e8 && !step.pad) {
		if (slack_ms >= frame_ms && now_us - last_trim_us > 100000 && (peak < 800 || slack_ms >= 3 * frame_ms)) {
			step.skip = true;
			last_trim_us = now_us;
		} else if (slack_ms >= 1.0 && now_us - last_bump_us > 10000000
				&& (!last_big_gap_us || now_us - last_big_gap_us >= 30000000))
			step.squeeze_ms = std::min(slack_ms, frame_ms * (slack_ms >= 5.0 ? 0.02 : 0.01));
		const double removed_ms = step.skip ? frame_ms : std::floor(step.squeeze_ms * per_ms) / per_ms;
		prev_min_ms -= removed_ms;
		removed_since_min_ms += removed_ms;
	}
	if (frames_total % 100 == 0) {
		std::vector<double> g = gaps_ms;
		const double want = std::clamp(Quantile(g, 0.95) + frame_ms, 12.0, 80.0);
		target_ms = want > target_ms ? want : std::max(want, target_ms - 2.0);
	}
	return step;
}

bool AudioQueue::Push(int64_t now_us, const int16_t *pcm, size_t frames)
{
	std::lock_guard<std::mutex> l(mutex);
	if (!ring_frames || !frames || frames > ring_frames / 4)
		return false;
	const double queued_ms = fill / per_ms, frame_ms = frames / per_ms;
	Step step;
	if (!pushed)
		ResetMeasuring();
	else if (mode == Mode::Adaptive) {
		if (now_us - last_push_us > 1000000) // the console paused, that says nothing about the network
			ResetMeasuring();
		step = DecideAdaptive(now_us, queued_ms, frame_ms);
	} else if (mode == Mode::Legacy) {
		int peak = 0;
		for (size_t i = 0; i < frames * channels; i++)
			peak = std::max(peak, std::abs(static_cast<int>(pcm[i])));
		step = DecideLegacy(now_us, queued_ms, frame_ms, peak);
	}
	pushed = true;
	last_push_us = now_us;

	const size_t join = std::min(overlap, frames);
	if (step.skip) {
		if (tail.empty())
			tail.assign(pcm, pcm + join * channels);
		stats.skipped++;
		return false;
	}
	if (step.pad) {
		work.assign(frames * channels, 0);
		Fill(work.data(), frames, filled);
		Write(work.data(), frames);
		filled += frames;
	}
	if (filled) { // the filling goes on under the start of the new sound
		tail.assign(join * channels, 0);
		Fill(tail.data(), join, filled);
		filled = 0;
	}
	work.assign(pcm, pcm + frames * channels);
	if (tail.size() == join * channels)
		Crossfade(tail.data(), pcm, join, channels, work.data());
	tail.clear();

	const size_t squeeze = static_cast<size_t>(step.squeeze_ms * per_ms);
	size_t left = frames;
	if (squeeze && squeeze < frames / 2) {
		squeezed.resize(frames * channels);
		left = SqueezeFrame(work.data(), frames, channels, squeeze, squeezed.data());
		stats.sped_ms += squeeze / per_ms;
	}
	Write(left < frames ? squeezed.data() : work.data(), left);
	return true;
}

void AudioQueue::Write(const int16_t *pcm, size_t frames)
{
	if (frames > ring_frames - fill)
		fill = ring_frames - frames; // the oldest goes
	const size_t first = std::min(frames, ring_frames - write_pos);
	memcpy(&ring[write_pos * channels], pcm, first * channels * sizeof(int16_t));
	memcpy(&ring[0], pcm + first * channels, (frames - first) * channels * sizeof(int16_t));
	write_pos = (write_pos + frames) % ring_frames;
	fill += frames;
	written = std::min(written + frames, ring_frames);
}

void AudioQueue::Pull(int16_t *out, size_t frames)
{
	std::lock_guard<std::mutex> l(mutex);
	pull_frames = std::max(pull_frames, frames);
	const size_t have = std::min(frames, fill);
	if (have) {
		const size_t read_pos = (write_pos + ring_frames - fill) % ring_frames;
		const size_t first = std::min(have, ring_frames - read_pos);
		memcpy(out, &ring[read_pos * channels], first * channels * sizeof(int16_t));
		memcpy(out + first * channels, &ring[0], (have - first) * channels * sizeof(int16_t));
		fill -= have;
	}
	out += have * channels;
	frames -= have;
	if (!frames)
		return;
	memset(out, 0, frames * channels * sizeof(int16_t));
	const size_t limit = static_cast<size_t>(kFillMs * per_ms);
	if (!pushed) { // nothing is expected, and what comes next starts from silence
		filled = limit;
		return;
	}
	if (!filled) {
		stats.starved++;
		if (mode == Mode::Adaptive)
			StartFill();
	}
	if (mode != Mode::Adaptive) {
		stats.silent_ms += frames / per_ms;
		filled += frames;
		return;
	}
	Fill(out, frames, filled);
	const size_t sound = filled < limit && !period.empty() ? std::min(frames, limit - filled) : 0;
	stats.filled_ms += sound / per_ms;
	stats.silent_ms += (frames - sound) / per_ms;
	filled += frames;
	const size_t recent = std::min(frames, ring_frames); // played already, but the next filling starts from what was heard
	Write(out + (frames - recent) * channels, recent);
	fill = 0;
}

// Finds the period of the sound that was played last. The ring still holds it.
// Uses pre-allocated buffers from Open() so the real-time audio callback never allocates.
void AudioQueue::StartFill()
{
	const size_t shortest = static_cast<size_t>(2.5 * per_ms), longest = static_cast<size_t>(15 * per_ms);
	const size_t need = longest + 2 * overlap;
	period.clear();
	if (written < need || fill_last.size() < need * channels || period_step.size() < channels)
		return;
	const size_t start = (write_pos + ring_frames - need) % ring_frames;
	const size_t first = std::min(need, ring_frames - start);
	memcpy(fill_last.data(), &ring[start * channels], first * channels * sizeof(int16_t));
	memcpy(fill_last.data() + first * channels, &ring[0], (need - first) * channels * sizeof(int16_t));
	const int16_t *end = fill_last.data() + need * channels;
	const int16_t *match = end - 2 * overlap * channels;
	size_t lag = shortest;
	double best = -2.0;
	for (size_t t = shortest; t <= longest; t += 2) {
		const double l = Likeness(match, match - t * channels, 2 * overlap, channels);
		if (l > best) {
			best = l;
			lag = t;
		}
	}
	period.assign(end - lag * channels, end);
	// The end of the period leads into its start
	Crossfade(end - overlap * channels, end - (lag + overlap) * channels, overlap, channels, &period[(lag - overlap) * channels]);
	for (size_t c = 0; c < channels; c++)
		period_step[c] = static_cast<double>((end - channels)[c]) - period[c];
}

void AudioQueue::Fill(int16_t *out, size_t frames, size_t pos) const
{
	const size_t hold = static_cast<size_t>(kFillHoldMs * per_ms), limit = static_cast<size_t>(kFillMs * per_ms);
	const size_t lag = period.size() / channels;
	for (size_t i = 0; i < frames; i++, pos++) {
		if (!lag || pos >= limit)
			return;
		const double gain = pos < hold ? 1.0 : static_cast<double>(limit - pos) / (limit - hold);
		const double step = pos < overlap ? 1.0 - static_cast<double>(pos) / overlap : 0.0;
		for (size_t c = 0; c < channels; c++)
			out[i * channels + c] = ToSample(gain * (period[(pos % lag) * channels + c] + step * period_step[c]));
	}
}

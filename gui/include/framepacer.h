// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Even frame pacing for Smooth 30 -> 60.
//
// Network jitter makes stream frames arrive in clumps. The window only shows the newest frame, so a
// frame that arrives right behind another one is thrown away, and with interpolation that is often
// the in-between picture: motion looks like 30 fps again. The pacer keeps about one frame in hand
// and releases frames on an even clock at the stream rate. When frames pile up it runs slightly
// faster, when it runs dry it restarts the clock on the next arrival, so the added delay stays at
// roughly one frame.
#pragma once

#include <chiaki/ffmpegdecoder.h>

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

class FramePacer
{
public:
	struct Item {
		ChiakiFfmpegFrame frame;
		int32_t frames_lost;
	};
	using Release = std::function<void(Item &)>;
	using Discard = std::function<void(Item &)>;

	// interval_us: the release clock (unchanged 60 Hz default; at 30 fps it acts as a fixed hold of target_hold
	// plus 10 ms burst spreading). grid_interval_us: the arrival rate the jitter measurement expects (the
	// stream rate; 0 = interval_us). Only the measurement uses it, so the clock and its latency stay as before.
	FramePacer(Release release, Discard discard, int64_t interval_us = 16667, int64_t grid_interval_us = 0);
	~FramePacer();

	void Push(const Item &item);
	// Hands a frame on through the pacer, or straight to `direct` when there is none. Every frame of a session
	// must take the same way: one that skips the pacer is shown before older frames still waiting in it.
	static void Deliver(FramePacer *pacer, const Item &item, const Release &direct);
	// Released frames per second that were not held back, and frames dropped because the queue overflowed.
	// target_ms: the jitter buffer depth in use (adaptive, see Push).
	// Lower bound for the adaptive hold (Smooth 30 -> 60 needs 4 ms: interpolated frames take longer).
	void SetMinHoldUs(int64_t us) { std::lock_guard<std::mutex> l(mutex); min_hold_us = us; if (target_hold_us < us) target_hold_us = us; }
	// Fixed jitter-buffer hold in us (settings/pacer_hold_us); 0 = adaptive. CHIAKI_EXP_PACER_HOLD_US read in the
	// constructor stays as an override, so pass the effective value (Settings::GetEffectivePacerHoldUs).
	void SetFixedHoldUs(int64_t us);
	void TakeStats(int *released, int *overflow_drops, double *avg_hold_ms, double *target_ms = nullptr);

private:
	void Loop();

	Release release;
	Discard discard;
	const int64_t interval_us;
	const int64_t grid_interval_us;
	std::mutex mutex;
	std::condition_variable cv;
	struct Entry { Item item; int64_t arrival_us; };
	std::deque<Entry> queue;
	bool stop = false;
	int stat_released = 0, stat_drops = 0;
	int64_t stat_hold_us = 0;
	// Adaptive hold: arrival lateness against a grid anchored on the earliest arrivals. The hold must
	// cover the spread of lateness (p95 - mean) plus wake-up slack, between 0.6 and 4 ms. CHIAKI_EXP_PACER_HOLD_US fixes it instead.
	int64_t fixed_hold_us = 0;
	int64_t min_hold_us = 600;
	int64_t target_hold_us = 1800;
	int64_t grid_us = 0;
	std::vector<int64_t> lateness;
	size_t lateness_pos = 0;
	int frames_since_update = 0;
	std::thread thread;
};

bool FramePacerSelfTest();

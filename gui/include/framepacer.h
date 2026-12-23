// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Even frame pacing.
//
// Network jitter makes stream frames arrive in clumps. The window only shows the newest frame, so a
// frame that arrives right behind another one is thrown away, and with interpolation that is often
// the in-between picture: motion looks like 30 fps again. The pacer works out when the console sent each
// frame and shows it a fixed time later (at most one frame), so motion runs as evenly as it was made. A
// frame that comes too late for that is shown at once, or not at all when a newer one is due as well.
#pragma once

#include <chiaki/ffmpegdecoder.h>

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

// Which frame is shown when. No thread, lock or clock of its own, so that the self-test can run minutes of
// uneven arrivals through it in no time. FramePacer below runs it live.
class FramePacerSchedule
{
public:
	struct Item {
		ChiakiFfmpegFrame frame;
		int32_t frames_lost;
	};

	// legacy: the rules before 2026-12-23 (CHIAKI_EXP_PACER_LEGACY=1), to compare on a real network
	FramePacerSchedule(int64_t interval_us, int64_t grid_interval_us, bool legacy);

	void Push(const Item &item, int64_t now_us, std::vector<Item> &dropped);
	void Clear(std::vector<Item> &dropped) { while (!queue.empty()) DropFront(dropped); }
	bool Empty() const { return queue.empty(); }
	int64_t NextUs(int64_t now_us); // when Pop has something to do; only while a frame waits
	// Takes the frame to show now. false: not yet, a later arrival moved the time.
	bool Pop(int64_t now_us, Item &item, int64_t &hold_us, std::vector<Item> &dropped);

	void SetFixedHoldUs(int64_t us);
	void SetMinHoldUs(int64_t us) { min_hold_us = us; if (target_hold_us < us) target_hold_us = us; }
	int64_t TargetHoldUs() const { return target_hold_us; }

private:
	struct Entry { Item item; int64_t arrival_us; int64_t number; };

	int64_t DueUs(int64_t number) const { return base_us + number * grid_interval_us + target_hold_us; }
	void DropFront(std::vector<Item> &dropped);
	void UpdateTargetHold();
	void PushLegacy(int64_t now_us);

	const int64_t interval_us;
	const int64_t grid_interval_us;
	const bool legacy;
	std::deque<Entry> queue;
	// Adaptive hold, see UpdateTargetHold. A fixed one takes its place.
	int64_t fixed_hold_us = 0;
	int64_t min_hold_us = 600;
	int64_t target_hold_us = 1800;
	int frames_since_update = 0;
	// Frame n was sent at base_us + n * grid_interval_us, seen from here: the shortest way through the network
	// that one of the latest frames had.
	int64_t number = 0;
	int64_t base_us = 0;
	std::deque<int64_t> offsets; // arrival minus n * grid_interval_us
	int64_t last_release_us = INT64_MIN / 2;
	// legacy only
	int64_t next_us = 0;
	int64_t grid_us = 0;
	std::vector<int64_t> lateness;
	size_t lateness_pos = 0;
};

class FramePacer
{
public:
	using Item = FramePacerSchedule::Item;
	using Release = std::function<void(Item &)>;
	using Discard = std::function<void(Item &)>;

	// interval_us: 60 Hz, also at 30 fps. It bounds the hold and how fast frames follow each other in a burst.
	// grid_interval_us: the time between the frames the console sends (0 = interval_us).
	FramePacer(Release release, Discard discard, int64_t interval_us = 16667, int64_t grid_interval_us = 0);
	~FramePacer();

	void Push(const Item &item);
	// Hands a frame on through the pacer, or straight to `direct` when there is none. Every frame of a session
	// must take the same way: one that skips the pacer is shown before older frames still waiting in it.
	static void Deliver(FramePacer *pacer, const Item &item, const Release &direct);
	// Frames shown and dropped (too late: a newer one was due as well, or more than two waiting) since the last call.
	// target_ms: the jitter buffer depth in use (adaptive, see FramePacerSchedule::UpdateTargetHold).
	// Lower bound for the adaptive hold (Smooth 30 -> 60 needs 4 ms: interpolated frames take longer).
	void SetMinHoldUs(int64_t us) { std::lock_guard<std::mutex> l(mutex); schedule.SetMinHoldUs(us); }
	// Fixed jitter-buffer hold in us (settings/pacer_hold_us); 0 = adaptive. CHIAKI_EXP_PACER_HOLD_US read in the
	// constructor stays as an override, so pass the effective value (Settings::GetEffectivePacerHoldUs).
	void SetFixedHoldUs(int64_t us);
	void TakeStats(int *released, int *overflow_drops, double *avg_hold_ms, double *target_ms = nullptr);

private:
	void Loop();
	void SleepUntilUs(int64_t deadline, void *timer_handle, uint64_t gen);
	void SignalWake();

	Release release;
	Discard discard;
	std::mutex mutex;
	std::condition_variable cv;
	void *wake_event = nullptr; // Windows auto-reset HANDLE to wake SleepUntilUs early
	uint64_t wake_gen = 0;
	FramePacerSchedule schedule;
	bool stop = false;
	int stat_released = 0, stat_drops = 0;
	int64_t stat_hold_us = 0;
	std::thread thread;
};

bool FramePacerSelfTest();

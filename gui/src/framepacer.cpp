// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "framepacer.h"

#include <chiaki/time.h>
#include <chiaki/launchspec.h>
#include <chiaki/log.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <string>

#ifdef _WIN32
#include <windows.h>
#include <avrt.h>
#elif defined(__APPLE__)
#include <pthread.h>
#include <pthread/qos.h>
#endif

namespace {
int64_t now_us() { return static_cast<int64_t>(chiaki_time_now_monotonic_us()); }

#ifdef _WIN32
struct HiResTimer
{
	HANDLE handle = nullptr;
	HiResTimer()
	{
#ifdef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
		handle = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
#endif
	}
	~HiResTimer()
	{
		if (handle)
			CloseHandle(handle);
	}
	HiResTimer(const HiResTimer &) = delete;
	HiResTimer &operator=(const HiResTimer &) = delete;
};
#endif

// Sleep until the deadline: Windows high-resolution waitable timer (~0.3 ms accuracy, minimal CPU spin),
// falling back to coarse sleep + short yield on other platforms.
void sleep_until_us(int64_t deadline, void *timer_handle)
{
	for (;;) {
		const int64_t left = deadline - now_us();
		if (left <= 0)
			return;
#ifdef _WIN32
		if (timer_handle && left > 600) {
			LARGE_INTEGER due;
			// Negative 100 ns units = relative wait; wake 400 us early for final sub-ms spin.
			due.QuadPart = -static_cast<LONGLONG>((left - 400) * 10);
			if (SetWaitableTimer(static_cast<HANDLE>(timer_handle), &due, 0, nullptr, nullptr, FALSE)) {
				WaitForSingleObject(static_cast<HANDLE>(timer_handle), INFINITE);
				continue;
			}
		}
#else
		(void)timer_handle;
#endif
		if (left > 1500)
			std::this_thread::sleep_for(std::chrono::microseconds(left - 1200));
		else
			std::this_thread::yield();
	}
}
} // namespace

FramePacer::FramePacer(Release release, Discard discard, int64_t interval_us, int64_t grid_interval_us)
	: release(std::move(release)), discard(std::move(discard)), interval_us(interval_us),
	  grid_interval_us(grid_interval_us > 0 ? grid_interval_us : interval_us)
{
	if (const char *e = chiaki_exp_get("CHIAKI_EXP_PACER_HOLD_US"))
		fixed_hold_us = std::max<int64_t>(0, std::min<int64_t>(20000, std::strtoll(e, nullptr, 10)));
	if (fixed_hold_us > 0)
		target_hold_us = fixed_hold_us;
	lateness.reserve(240);
	thread = std::thread([this]() {
#ifdef _WIN32
		SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
#elif defined(__APPLE__)
		// The unprivileged macOS equivalent: schedule like UI/render work.
		pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
#endif
		// Linux: default priority (raising it needs privileges that desktop and Flatpak processes lack).
		Loop();
	});
}

FramePacer::~FramePacer()
{
	{
		std::lock_guard<std::mutex> l(mutex);
		stop = true;
	}
	cv.notify_all();
	thread.join();
	for (auto &e : queue)
		discard(e.item);
	queue.clear();
}

void FramePacer::Push(const Item &item)
{
	{
		std::lock_guard<std::mutex> l(mutex);
		const int64_t t = now_us();
		queue.push_back({item, t});
		// Lateness against the arrival grid (stream rate). Early frames pull the grid back, lost frames
		// (whole intervals) are stepped over, and a slow pull follows clock drift between PS5 and PC.
		// Stepping over: without it one lost frame counted as a full interval late and the slow pull
		// spread that over seconds of samples, pinning Auto at its 4 ms cap on any lossy path.
		if (grid_us) {
			const int64_t gi = grid_interval_us;
			grid_us += gi;
			int64_t late = t - grid_us;
			if (late >= gi / 2) {
				grid_us += (late + gi / 2) / gi * gi;
				late = t - grid_us;
			}
			if (late < 0 || late > gi * 3 / 2) {
				grid_us = t;
				late = 0;
			} else {
				grid_us += late / 64;
			}
			if (lateness.size() < 240)
				lateness.push_back(late);
			else
				lateness[lateness_pos] = late;
			lateness_pos = (lateness_pos + 1) % 240;
		} else {
			grid_us = t;
		}
		if (fixed_hold_us <= 0 && ++frames_since_update >= 30 && lateness.size() >= 60) {
			frames_since_update = 0;
			std::vector<int64_t> v(lateness);
			std::sort(v.begin(), v.end());
			int64_t sum = 0;
			for (int64_t x : v)
				sum += x;
			const int64_t mean = sum / static_cast<int64_t>(v.size());
			const int64_t p95 = v[v.size() * 95 / 100];
			// Grow at once, shrink slowly (one frame with a big spike should not cause a hitch next time).
			// Capped at the old fixed 4 ms, so a bursty path is never held longer than before.
			const int64_t want = std::max<int64_t>(min_hold_us, std::min<int64_t>(4000, p95 - mean + 600));
			target_hold_us = want > target_hold_us ? want : target_hold_us - std::min<int64_t>(250, target_hold_us - want);
		}
		// Never hold more than 2 frames: drop the oldest, latency matters more than one frame.
		while (queue.size() > 2) {
			discard(queue.front().item);
			queue.pop_front();
			stat_drops++;
		}
	}
	cv.notify_one();
}

void FramePacer::Deliver(FramePacer *pacer, const Item &item, const Release &direct)
{
	if (pacer) {
		pacer->Push(item);
		return;
	}
	Item copy = item;
	direct(copy);
}

void FramePacer::SetFixedHoldUs(int64_t us)
{
	std::lock_guard<std::mutex> l(mutex);
	fixed_hold_us = std::max<int64_t>(0, std::min<int64_t>(20000, us));
	if (fixed_hold_us > 0)
		target_hold_us = fixed_hold_us;
	else if (target_hold_us < min_hold_us)
		target_hold_us = min_hold_us;
}

void FramePacer::TakeStats(int *released, int *overflow_drops, double *avg_hold_ms, double *target_ms)
{
	std::lock_guard<std::mutex> l(mutex);
	if (target_ms)
		*target_ms = target_hold_us / 1000.0;
	*released = stat_released;
	*overflow_drops = stat_drops;
	*avg_hold_ms = stat_released ? stat_hold_us / 1000.0 / stat_released : 0.0;
	stat_released = stat_drops = 0;
	stat_hold_us = 0;
}

void FramePacer::Loop()
{
	// Jitter buffer: frames are shown on an even clock, each about target_hold after it arrived.
	// The clock period follows the measured arrival rate; its phase is nudged so the average hold
	// stays at target_hold. Interpolated frames take a few ms longer to prepare than repeats, so
	// without this the on-screen intervals alternate (e.g. 12 / 21 ms) even on a perfect network.
	double base = static_cast<double>(interval_us);
	int64_t next = 0, last_arrival = 0;
	int64_t target_hold = 1800;
#ifdef _WIN32
	HiResTimer hires_timer;
	void *timer_handle = hires_timer.handle;
	DWORD mmcss_task_idx = 0;
	HANDLE mmcss_handle = AvSetMmThreadCharacteristicsW(L"Games", &mmcss_task_idx);
	if (mmcss_handle)
		AvSetMmThreadPriority(mmcss_handle, AVRT_PRIORITY_CRITICAL);
	struct MmcssGuard {
		HANDLE h;
		~MmcssGuard() { if (h) AvRevertMmThreadCharacteristics(h); }
	} mmcss_guard{mmcss_handle};
#else
	void *timer_handle = nullptr;
#endif
	for (;;) {
		int64_t front_arrival;
		{
			std::unique_lock<std::mutex> l(mutex);
			cv.wait(l, [this]() { return stop || !queue.empty(); });
			if (stop)
				return;
			front_arrival = queue.front().arrival_us;
			target_hold = target_hold_us;
		}
		if (!next || front_arrival > next + static_cast<int64_t>(base / 2))
			next = front_arrival + target_hold; // (re)start: no frame for a while
		sleep_until_us(next, timer_handle);
		Entry e;
		size_t depth;
		int64_t hold;
		{
			std::lock_guard<std::mutex> l(mutex);
			if (stop)
				return;
			if (queue.empty())
				continue;
			e = queue.front();
			queue.pop_front();
			depth = queue.size();
			hold = now_us() - e.arrival_us;
			stat_released++;
			stat_hold_us += hold;
		}
		release(e.item);
		// The period stays at the stream interval. Learning it from arrival gaps went wrong with
		// bursts (a 33 ms gap counted, the 1 ms catch-up ignored): the clock slowed below 60 Hz and
		// frames piled up to ~40 ms hold with overflow drops (measured 2026-12-05).
		last_arrival = e.arrival_us;
		double step = base - std::max(-2000.0, std::min(4000.0, (hold - target_hold) * 0.25));
		if (depth >= 1)
			step = base * 0.6; // another frame is already waiting: catch up quickly
		next += static_cast<int64_t>(step);
		if (now_us() - next > static_cast<int64_t>(base))
			next = 0;
	}
}

bool FramePacerSelfTest()
{
	std::mutex m;
	std::vector<int64_t> shown;
	const auto show = [&](FramePacer::Item &item) {
		std::lock_guard<std::mutex> l(m);
		shown.push_back(item.frame.pts);
	};
	const auto item = [](int64_t pts, bool recovered) {
		FramePacer::Item i = {};
		i.frame.pts = pts;
		i.frame.recovered = recovered;
		return i;
	};
	const auto check = [&](const char *name, const std::vector<int64_t> &want) {
		std::lock_guard<std::mutex> l(m);
		std::string order;
		for (int64_t pts : shown)
			order += (order.empty() ? "" : " ") + std::to_string(pts);
		const bool ok = shown == want;
		CHIAKI_LOGI(NULL, "Frame pacer selftest %s: %s (shown %s)", name, ok ? "PASS" : "FAIL", order.c_str());
		return ok;
	};

	bool all = true;
	{
		// Two frames at most: the pacer drops the oldest when more are waiting
		FramePacer pacer(show, [](FramePacer::Item &) {});
		pacer.SetFixedHoldUs(20000);
		FramePacer::Deliver(&pacer, item(1, false), show);
		FramePacer::Deliver(&pacer, item(2, true), show);
		for (int i = 0; i < 200; i++) {
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
			std::lock_guard<std::mutex> l(m);
			if (shown.size() >= 2)
				break;
		}
		all &= check("recovered frame waits for the older one", {1, 2});
	}
	shown.clear();
	FramePacer::Deliver(nullptr, item(3, true), show);
	FramePacer::Deliver(nullptr, item(4, false), show);
	all &= check("no pacer", {3, 4});
	return all;
}

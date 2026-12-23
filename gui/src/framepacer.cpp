// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "framepacer.h"

#include <chiaki/time.h>
#include <chiaki/launchspec.h>
#include <chiaki/log.h>

#include <algorithm>
#include <chrono>
#include <cmath>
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

constexpr size_t kOffsets = 240; // frames the hold is measured over
constexpr size_t kNear = 20;     // frames that share one base: long enough to have one that nothing held up

bool LegacyWanted()
{
	const char *e = chiaki_exp_get("CHIAKI_EXP_PACER_LEGACY");
	return e && *e == '1';
}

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
} // namespace

// Sleep until the deadline or until woken early (new frame arrival, hold change, or stop).
// Uses a Windows high-resolution waitable timer (~0.3 ms accuracy, minimal CPU spin), falling back to
// a wakeable condition_variable wait + short yield on other platforms.
void FramePacer::SleepUntilUs(int64_t deadline, void *timer_handle, uint64_t gen)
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
				if (wake_event) {
					HANDLE handles[2] = { static_cast<HANDLE>(timer_handle), static_cast<HANDLE>(wake_event) };
					if (WaitForMultipleObjects(2, handles, FALSE, INFINITE) == WAIT_OBJECT_0 + 1)
						return;
				} else {
					WaitForSingleObject(static_cast<HANDLE>(timer_handle), INFINITE);
				}
				continue;
			}
		}
#else
		(void)timer_handle;
#endif
		if (left > 1500) {
			std::unique_lock<std::mutex> l(mutex);
			if (cv.wait_for(l, std::chrono::microseconds(left - 1200), [this, gen]() { return stop || wake_gen != gen; }))
				return;
		} else {
			std::this_thread::yield();
		}
	}
}

FramePacerSchedule::FramePacerSchedule(int64_t interval_us, int64_t grid_interval_us, bool legacy)
	: interval_us(interval_us), grid_interval_us(grid_interval_us > 0 ? grid_interval_us : interval_us), legacy(legacy)
{
	lateness.reserve(240);
}

void FramePacerSchedule::SetFixedHoldUs(int64_t us)
{
	fixed_hold_us = std::max<int64_t>(0, std::min<int64_t>(20000, us));
	if (fixed_hold_us > 0)
		target_hold_us = fixed_hold_us;
	else if (target_hold_us < min_hold_us)
		target_hold_us = min_hold_us;
}

void FramePacerSchedule::DropFront(std::vector<Item> &dropped)
{
	const int32_t lost = std::max<int32_t>(0, queue.front().item.frames_lost);
	dropped.push_back(queue.front().item);
	queue.pop_front();
	if (!queue.empty())
		queue.front().item.frames_lost = std::max<int32_t>(0, queue.front().item.frames_lost) + lost; // they still count as lost
}

void FramePacerSchedule::Push(const Item &item, int64_t now_us, std::vector<Item> &dropped)
{
	// Lost frames took their time too, so they count
	number += 1 + std::max<int32_t>(0, item.frames_lost);
	queue.push_back({item, now_us, number});
	if (legacy) {
		PushLegacy(now_us);
	} else {
		offsets.push_back(now_us - number * grid_interval_us);
		if (offsets.size() > kOffsets)
			offsets.pop_front();
		// Only the latest frames: the clocks of PS5 and PC drift, the route changes, and the console can leave out a
		// frame without a word. Then everything counts as late, and is shown at once, for a third of a second.
		base_us = *std::min_element(offsets.end() - std::min(offsets.size(), kNear + 1), offsets.end());
		if (fixed_hold_us <= 0 && ++frames_since_update >= 30 && offsets.size() >= 60) {
			frames_since_update = 0;
			UpdateTargetHold();
		}
	}
	// Never hold more than 2 frames: drop the oldest, latency matters more than one frame.
	while (queue.size() > 2)
		DropFront(dropped);
}

// The hold covers the lateness of nine frames in ten, up to one frame and as long as frames wait 7 ms on average at
// most. More would even out more, but every frame that is on time pays for it.
// Simulated with the arrivals of four real sessions (2026-12-22) the 4 ms cap of before gave the same delay: late
// frames restarted its clock, and frames then waited 7 to 9 ms on average. Without the limit on the average, networks
// with many slightly late frames waited 4 to 7 ms longer than before.
void FramePacerSchedule::UpdateTargetHold()
{
	std::vector<int64_t> late;
	late.reserve(offsets.size());
	for (size_t i = 0; i < offsets.size(); i++) {
		// Against the frames before and after: when the route gets longer or the console leaves out a frame, everything
		// from then on is later by the same amount, and holding frames longer would not help.
		const auto at = offsets.begin() + i;
		const int64_t before = *std::min_element(at - std::min(i, kNear), at + 1);
		const int64_t after = *std::min_element(at, at + std::min(offsets.size() - i, kNear + 1));
		late.push_back(offsets[i] - std::max(before, after));
	}
	std::sort(late.begin(), late.end());
	// At 30 fps a whole 60 Hz interval would add 2 to 3 ms on average to what the pacer did before, 12 ms adds 0.5.
	const int64_t max_hold_us = grid_interval_us > interval_us ? 12000 : interval_us;
	// A frame waits for what is left of the hold when it arrives. The longest hold that the i + 1 most punctual
	// frames can have is the limit for all, plus their own lateness, shared among them.
	int64_t mean_limit_us = 0, sum = static_cast<int64_t>(late.size()) * 7000;
	for (size_t i = 0; i < late.size(); i++) {
		sum += late[i];
		mean_limit_us = sum / static_cast<int64_t>(i + 1);
		if (i + 1 < late.size() && mean_limit_us <= late[i + 1])
			break;
	}
	const int64_t want = std::max<int64_t>(min_hold_us,
		std::min({max_hold_us, mean_limit_us, late[late.size() * 9 / 10] + 600}));
	// Grow at once, shrink slowly (one frame with a big spike should not cause a hitch next time).
	target_hold_us = want > target_hold_us ? want : target_hold_us - std::min<int64_t>(250, target_hold_us - want);
}

int64_t FramePacerSchedule::NextUs(int64_t now_us)
{
	if (legacy) {
		if (!next_us || queue.front().arrival_us > next_us + interval_us / 2)
			next_us = queue.front().arrival_us + target_hold_us; // (re)start: no frame for a while
		return next_us;
	}
	int64_t next = std::max(DueUs(queue.front().number), last_release_us + interval_us * 6 / 10);
	// Behind by more than a frame: the next one was sent long ago and usually comes in the same burst. Wait for it for
	// a moment rather than keep the GPU busy with a picture that is out of date already.
	if (DueUs(queue.back().number + 1) <= now_us)
		next = std::max(next, queue.back().arrival_us + 2000);
	return next;
}

bool FramePacerSchedule::Pop(int64_t now_us, Item &item, int64_t &hold_us, std::vector<Item> &dropped)
{
	if (queue.empty() || NextUs(now_us) > now_us)
		return false;
	if (!legacy) {
		while (queue.size() > 1 && DueUs(queue[1].number) <= now_us)
			DropFront(dropped);
	}
	item = queue.front().item;
	hold_us = now_us - queue.front().arrival_us;
	queue.pop_front();
	last_release_us = now_us;
	if (legacy) {
		// The period stays at the stream interval. Learning it from arrival gaps went wrong with
		// bursts (a 33 ms gap counted, the 1 ms catch-up ignored): the clock slowed below 60 Hz and
		// frames piled up to ~40 ms hold with overflow drops (measured 2026-12-05).
		const double base = static_cast<double>(interval_us);
		double step = base - std::max(-2000.0, std::min(4000.0, (hold_us - target_hold_us) * 0.25));
		if (!queue.empty())
			step = base * 0.6; // another frame is already waiting: catch up quickly
		next_us += static_cast<int64_t>(step);
		if (now_us - next_us > interval_us)
			next_us = 0;
	}
	return true;
}

// Lateness against an arrival grid that every early frame pulls back and every late one steps over
void FramePacerSchedule::PushLegacy(int64_t now_us)
{
	if (grid_us) {
		const int64_t gi = grid_interval_us;
		grid_us += gi;
		int64_t late = now_us - grid_us;
		if (late >= gi / 2) {
			grid_us += (late + gi / 2) / gi * gi;
			late = now_us - grid_us;
		}
		if (late < 0 || late > gi * 3 / 2) {
			grid_us = now_us;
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
		grid_us = now_us;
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
		const int64_t want = std::max<int64_t>(min_hold_us, std::min<int64_t>(4000, p95 - mean + 600));
		target_hold_us = want > target_hold_us ? want : target_hold_us - std::min<int64_t>(250, target_hold_us - want);
	}
}

FramePacer::FramePacer(Release release, Discard discard, int64_t interval_us, int64_t grid_interval_us)
	: release(std::move(release)), discard(std::move(discard)), schedule(interval_us, grid_interval_us, LegacyWanted())
{
	if (const char *e = chiaki_exp_get("CHIAKI_EXP_PACER_HOLD_US"))
		schedule.SetFixedHoldUs(std::strtoll(e, nullptr, 10));
#ifdef _WIN32
	wake_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
#endif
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

void FramePacer::SignalWake()
{
	wake_gen++;
#ifdef _WIN32
	if (wake_event)
		SetEvent(static_cast<HANDLE>(wake_event));
#endif
}

FramePacer::~FramePacer()
{
	{
		std::lock_guard<std::mutex> l(mutex);
		stop = true;
		SignalWake();
	}
	cv.notify_all();
	thread.join();
#ifdef _WIN32
	if (wake_event) {
		CloseHandle(static_cast<HANDLE>(wake_event));
		wake_event = nullptr;
	}
#endif
	std::vector<Item> left;
	schedule.Clear(left);
	for (Item &item : left)
		discard(item);
}

void FramePacer::Push(const Item &item)
{
	std::vector<Item> dropped;
	{
		std::lock_guard<std::mutex> l(mutex);
		schedule.Push(item, now_us(), dropped);
		stat_drops += static_cast<int>(dropped.size());
		SignalWake();
	}
	cv.notify_one();
	for (Item &d : dropped)
		discard(d);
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
	{
		std::lock_guard<std::mutex> l(mutex);
		schedule.SetFixedHoldUs(us);
		SignalWake();
	}
	cv.notify_one();
}

void FramePacer::TakeStats(int *released, int *overflow_drops, double *avg_hold_ms, double *target_ms)
{
	std::lock_guard<std::mutex> l(mutex);
	if (target_ms)
		*target_ms = schedule.TargetHoldUs() / 1000.0;
	*released = stat_released;
	*overflow_drops = stat_drops;
	*avg_hold_ms = stat_released ? stat_hold_us / 1000.0 / stat_released : 0.0;
	stat_released = stat_drops = 0;
	stat_hold_us = 0;
}

void FramePacer::Loop()
{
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
	std::vector<Item> dropped;
	for (;;) {
		int64_t next;
		uint64_t gen;
		{
			std::unique_lock<std::mutex> l(mutex);
			cv.wait(l, [this]() { return stop || !schedule.Empty(); });
			if (stop)
				return;
			next = schedule.NextUs(now_us());
			gen = wake_gen;
#ifdef _WIN32
			if (wake_event)
				ResetEvent(static_cast<HANDLE>(wake_event));
#endif
		}
		SleepUntilUs(next, timer_handle, gen);
		Item item;
		bool show;
		{
			std::lock_guard<std::mutex> l(mutex);
			if (stop)
				return;
			int64_t hold = 0;
			show = schedule.Pop(now_us(), item, hold, dropped);
			stat_drops += static_cast<int>(dropped.size());
			if (show) {
				stat_released++;
				stat_hold_us += hold;
			}
		}
		for (Item &d : dropped)
			discard(d);
		dropped.clear();
		if (show)
			release(item);
	}
}

namespace {
// A network path that lets nothing through every now and then, and then everything at once. That is how frames came
// in over Wi-Fi and Tailscale in the logs of 2026-12-22. per_s: how often, short_ms and long_ms: how long on average
// (long_share of them are long), jitter_ms: what every frame has on top.
struct PathModel
{
	double per_s, short_ms, long_ms, long_share, jitter_ms;
	double left_out; // share of frames the console leaves out without saying so
	int fps;
};

std::vector<int64_t> SimulateArrivals(const PathModel &path, uint64_t seed, int seconds)
{
	// The generators of the standard library differ between compilers
	const auto rnd = [&seed]() {
		seed = seed * 6364136223846793005ull + 1442695040888963407ull;
		return (static_cast<double>(seed >> 11) + 1.0) / 9007199254740994.0;
	};
	const auto exponential = [&rnd](double mean) { return -std::log(rnd()) * mean; };
	std::vector<int64_t> arrivals;
	double shut_from = exponential(1e6 / path.per_s), shut_until = shut_from, sent = 0.0, last = 0.0;
	while (sent < seconds * 1e6) {
		sent += 1e6 / path.fps * (rnd() < path.left_out ? 2 : 1);
		double t = sent + exponential(path.jitter_ms * 800);
		while (shut_until < t) {
			shut_from = shut_until + exponential(1e6 / path.per_s);
			const double part = (rnd() < path.long_share ? path.long_ms : path.short_ms) * 1000 / 4;
			shut_until = shut_from + exponential(part) + exponential(part) + exponential(part) + exponential(part);
		}
		if (t >= shut_from)
			t = shut_until;
		last = std::max(t + exponential(300), last + 80 + exponential(700));
		arrivals.push_back(static_cast<int64_t>(last));
	}
	return arrivals;
}

struct PacingResult
{
	double hold_ms = 0, hold_max_ms = 0;     // time in the pacer
	double interval_sd_ms = 0, interval_p95_ms = 0; // between two shown frames
	double freezes = 0, dropped = 0;         // per 5 s: more than 40 ms without a new frame; frames not shown
};

PacingResult SimulatePacing(const std::vector<int64_t> &arrivals, int fps, bool legacy)
{
	FramePacerSchedule schedule(16667, 1000000 / fps, legacy);
	std::vector<FramePacerSchedule::Item> dropped;
	std::vector<double> intervals;
	PacingResult r;
	size_t i = 0;
	int shown = 0;
	int64_t now = 0, last = 0;
	const auto arrive = [&]() {
		for (; i < arrivals.size() && arrivals[i] <= now; i++)
			schedule.Push({}, arrivals[i], dropped);
	};
	while (i < arrivals.size() || !schedule.Empty()) {
		if (schedule.Empty())
			now = std::max(now, arrivals[i]);
		arrive();
		now = std::max(now, schedule.NextUs(now));
		arrive();
		FramePacerSchedule::Item item;
		int64_t hold = 0;
		if (!schedule.Pop(now, item, hold, dropped))
			continue;
		shown++;
		r.hold_ms += hold / 1000.0;
		r.hold_max_ms = std::max(r.hold_max_ms, hold / 1000.0);
		if (last)
			intervals.push_back((now - last) / 1000.0);
		last = now;
	}
	const double windows = now / 5e6;
	double sum = 0, squares = 0;
	for (double x : intervals) {
		sum += x;
		squares += x * x;
		r.freezes += x > 40.0 ? 1 / windows : 0;
	}
	const double n = static_cast<double>(intervals.size());
	std::sort(intervals.begin(), intervals.end());
	r.interval_sd_ms = std::sqrt(squares / n - sum / n * sum / n);
	r.interval_p95_ms = intervals[intervals.size() * 95 / 100];
	r.hold_ms /= shown;
	r.dropped = dropped.size() / windows;
	return r;
}

// Uneven arrivals like those of real sessions. The limits lie between the old rules (CHIAKI_EXP_PACER_LEGACY=1, which
// fail here) and the present ones, so a change that brings the stutter or a longer wait back shows up.
bool PacingSelfTest()
{
	const struct { const char *name; PathModel path; double max_hold_ms, max_sd_ms, max_p95_ms, max_freezes; } cases[] = {
		{"session a5ef", {50.3, 22.5, 59.4, 0.09, 7.6, 0, 60}, 8.4, 13.2, 44, 17.5},
		{"session 5f6d", {41.6, 15.4, 28.3, 0.23, 8.7, 0, 60}, 8, 8.8, 37, 10.8},
		{"session 9c64", {22.1, 17.8, 45.1, 0.04, 11.0, 0, 60}, 8, 9.3, 37.5, 11},
		{"session 3e48", {38.5, 31.1, 47.7, 0.16, 5.7, 0, 60}, 9, 14, 51, 24.5},
		{"many slightly late frames", {45.0, 12.0, 30.0, 0.1, 1.5, 0, 60}, 7.5, 6.1, 26, 4.6},
		{"few late, by a lot", {8.0, 25.0, 50.0, 0.1, 1.5, 0, 60}, 7.8, 7.6, 29, 7.8},
		{"home Wi-Fi", {6.0, 10.0, 30.0, 0.1, 1.0, 0, 60}, 2.9, 3.3, 17.8, 1.5},
		{"calm network", {0.15, 6.0, 20.0, 0.05, 0.8, 0, 60}, 1.8, 0.6, 17.3, 0.1},
		{"over PSN, 2026-12-23", {0.07, 55.0, 55.0, 0, 0.9, 0, 60}, 1.8, 2.2, 17.3, 0.6},
		{"calm network, frames left out", {0.15, 6.0, 20.0, 0.05, 0.8, 0.01, 60}, 1.8, 2.1, 18, 0.1},
		{"30 fps, session 5f6d", {41.6, 15.4, 28.3, 0.23, 8.7, 0, 30}, 5, 13, 57, 35},
	};
	bool all = true;
	for (const auto &c : cases) {
		PacingResult r;
		constexpr int kSeeds = 5;
		for (uint64_t seed = 1; seed <= kSeeds; seed++) {
			const PacingResult one = SimulatePacing(SimulateArrivals(c.path, seed, 60), c.path.fps, LegacyWanted());
			r.hold_ms += one.hold_ms / kSeeds;
			r.hold_max_ms = std::max(r.hold_max_ms, one.hold_max_ms);
			r.interval_sd_ms += one.interval_sd_ms / kSeeds;
			r.interval_p95_ms += one.interval_p95_ms / kSeeds;
			r.freezes += one.freezes / kSeeds;
			r.dropped += one.dropped / kSeeds;
		}
		// 2026-12-05: a clock that ran slow piled frames up to 40 ms
		const bool ok = r.hold_ms <= c.max_hold_ms && r.hold_max_ms <= 22.0 && r.interval_sd_ms <= c.max_sd_ms
			&& r.interval_p95_ms <= c.max_p95_ms && r.freezes <= c.max_freezes;
		CHIAKI_LOGI(NULL, "Frame pacer selftest %s: %s (hold %.1f ms, at most %.1f; interval sd %.1f p95 %.1f ms; per 5 s: %.1f freezes, %.1f dropped)",
			c.name, ok ? "PASS" : "FAIL", r.hold_ms, r.hold_max_ms, r.interval_sd_ms, r.interval_p95_ms, r.freezes, r.dropped);
		all &= ok;
	}
	return all;
}
} // namespace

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

	bool all = PacingSelfTest();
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
	{
		// Lowering the hold while Loop() is sleeping must wake it up promptly instead of waiting out the old deadline
		int64_t shown_at = 0;
		std::condition_variable done_cv;
		const auto timed_show = [&](FramePacer::Item &item) {
			std::lock_guard<std::mutex> l(m);
			shown.push_back(item.frame.pts);
			shown_at = now_us();
			done_cv.notify_all();
		};
		FramePacer pacer(timed_show, [](FramePacer::Item &) {});
		pacer.SetFixedHoldUs(20000);
		FramePacer::Deliver(&pacer, item(5, false), timed_show);
		const int64_t t0 = now_us();
		while (now_us() - t0 < 2000)
			std::this_thread::yield();
		const int64_t lowered_at = now_us();
		pacer.SetFixedHoldUs(1000);
		{
			std::unique_lock<std::mutex> l(m);
			done_cv.wait_for(l, std::chrono::milliseconds(100), [&]() { return !shown.empty(); });
		}
		const double wake_ms = shown_at ? (shown_at - lowered_at) / 1000.0 : 999.0;
		const bool ok = shown == std::vector<int64_t>{5} && wake_ms < 8.0;
		CHIAKI_LOGI(NULL, "Frame pacer selftest early wakeup: %s (%.1f ms)", ok ? "PASS" : "FAIL", wake_ms);
		all &= ok;
	}
	shown.clear();
	FramePacer::Deliver(nullptr, item(3, true), show);
	FramePacer::Deliver(nullptr, item(4, false), show);
	all &= check("no pacer", {3, 4});
	return all;
}

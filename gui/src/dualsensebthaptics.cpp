// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// DualSense haptics over Bluetooth, see dualsensebthaptics.h.
// Report format: SAxense by Sdore, https://github.com/egormanga/SAxense (MPL-2.0).

#include "dualsensebthaptics.h"

#include <SDL.h>
#if SDL_VERSION_ATLEAST(2, 0, 18)
#include <SDL_hidapi.h>
#define CHIAKI_HAVE_SDL_HID 1
#else
// SDL_hid_* arrived in SDL 2.0.18. Older SDL: stubs, so Start() reports the feature unavailable.
#define CHIAKI_HAVE_SDL_HID 0
static int SDL_hid_init(void) { return -1; }
static int SDL_hid_exit(void) { return 0; }
static SDL_hid_device_ *SDL_hid_open_path(const char *, int) { return nullptr; }
static void SDL_hid_close(SDL_hid_device_ *) {}
static int SDL_hid_write(SDL_hid_device_ *, const unsigned char *, size_t) { return -1; }
#endif

#include <algorithm>
#include <chrono>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#include <timeapi.h>
#endif

namespace
{
using clk = std::chrono::steady_clock;

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

// Sleeps until an absolute steady_clock point with sub-millisecond accuracy where the OS allows it.
class PreciseSleeper
{
	public:
		PreciseSleeper()
		{
#ifdef _WIN32
			timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
			if(!timer)
			{
				timeBeginPeriod(1);
				raised_period = true;
			}
#endif
		}
		~PreciseSleeper()
		{
#ifdef _WIN32
			if(timer)
				CloseHandle(timer);
			if(raised_period)
				timeEndPeriod(1);
#endif
		}
		void SleepUntil(clk::time_point t)
		{
			auto now = clk::now();
			if(t <= now)
				return;
#ifdef _WIN32
			if(timer)
			{
				LARGE_INTEGER due;
				due.QuadPart = -std::chrono::duration_cast<std::chrono::nanoseconds>(t - now).count() / 100;
				if(due.QuadPart < 0 && SetWaitableTimerEx(timer, &due, 0, nullptr, nullptr, nullptr, 0))
				{
					WaitForSingleObject(timer, INFINITE);
					return;
				}
			}
#endif
			std::this_thread::sleep_until(t);
		}
	private:
#ifdef _WIN32
		HANDLE timer = nullptr;
		bool raised_period = false;
#endif
};

std::string Lower(std::string s)
{
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
	return s;
}
}

DualSenseBtHaptics::DualSenseBtHaptics(LogFn log) : log(std::move(log))
{
	memset(ring, 0, sizeof(ring));
}

DualSenseBtHaptics::~DualSenseBtHaptics()
{
	Stop();
}

bool DualSenseBtHaptics::IsBluetoothPath(const std::string &p)
{
	const std::string l = Lower(p);
	// Windows: HID over the Bluetooth HID service ({00001124-...}); the BLE service is 00001812.
	if(l.find("{00001124-0000-1000-8000-00805f9b34fb}") != std::string::npos)
		return true;
	if(l.find("{00001812-0000-1000-8000-00805f9b34fb}") != std::string::npos)
		return true;
	// Windows Bluetooth enumerator names the VID as vid&0002054c, USB as vid_054c.
	if(l.find("vid&0002054c") != std::string::npos)
		return true;
	// Linux hidraw / macOS don't put the bus in the path in a stable way; the caller decides there.
	return false;
}

uint32_t DualSenseBtHaptics::Crc32(const uint8_t *data, size_t size, uint32_t prev)
{
	uint32_t crc = ~prev;
	while(size--)
	{
		crc ^= *data++;
		for(int i = 0; i < 8; i++)
			crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
	}
	return ~crc;
}

void DualSenseBtHaptics::BuildReport(uint8_t *rep, uint8_t seq, uint8_t counter, const int8_t *frames64)
{
	memset(rep, 0, kReportSize);
	rep[0] = 0x32;
	rep[1] = (uint8_t)((seq & 0x0f) << 4); // sequence in the high nibble, tag 0
	// Packet 0x11 (sized): audio control
	rep[2] = 0x80 | 0x11;
	rep[3] = 7;
	rep[4] = 0xfe;
	rep[5] = 0; rep[6] = 0; rep[7] = 0; rep[8] = 0;
	rep[9] = 0xff;
	rep[10] = counter;
	// Packet 0x12 (sized): 64 bytes = 32 stereo s8 frames at 3 kHz
	rep[11] = 0x80 | 0x12;
	rep[12] = 64;
	memcpy(rep + 13, frames64, 64);
	// CRC32 over the BT HIDP header byte 0xA2 followed by the report
	static const uint8_t hdr = 0xa2;
	uint32_t crc = Crc32(&hdr, 1, 0);
	crc = Crc32(rep, kReportSize - 4, crc);
	rep[kReportSize - 4] = (uint8_t)(crc & 0xff);
	rep[kReportSize - 3] = (uint8_t)((crc >> 8) & 0xff);
	rep[kReportSize - 2] = (uint8_t)((crc >> 16) & 0xff);
	rep[kReportSize - 1] = (uint8_t)((crc >> 24) & 0xff);
}

bool DualSenseBtHaptics::OpenDevice()
{
	CloseDevice();
	dev = SDL_hid_open_path(path.c_str(), 0);
	if(!dev)
	{
		if(log)
			log(2, std::string("[bt-haptics] could not open HID path: ") + SDL_GetError());
		return false;
	}
	return true;
}

void DualSenseBtHaptics::CloseDevice()
{
	if(dev)
	{
		SDL_hid_close(dev);
		dev = nullptr;
	}
}

bool DualSenseBtHaptics::Start(const std::string &hid_path)
{
	Stop();
	path = hid_path;
#if !CHIAKI_HAVE_SDL_HID
	if(log)
		log(1, "[bt-haptics] not available: this build uses SDL older than 2.0.18 (no SDL_hid API)");
	return false;
#endif
	if(SDL_hid_init() != 0)
	{
		if(log)
			log(2, std::string("[bt-haptics] SDL_hid_init failed: ") + SDL_GetError());
		return false;
	}
	if(!OpenDevice())
	{
		SDL_hid_exit();
		return false;
	}
	{
		std::lock_guard<std::mutex> lk(mtx);
		r = w = 0;
		active = false;
		silent_reports = 0;
		stats = Stats();
		queue_ms_sum = 0;
		queue_ms_n = 0;
		consecutive_failures = 0;
	}
	quit = false;
	running = true;
	thread = std::thread(&DualSenseBtHaptics::Run, this);
	if(log)
		log(0, "[bt-haptics] streaming haptics to the DualSense over Bluetooth HID (report 0x32, 32 frames @ 3 kHz)");
	return true;
}

void DualSenseBtHaptics::Stop()
{
	if(!thread.joinable())
	{
		running = false;
		return;
	}
	{
		std::lock_guard<std::mutex> lk(mtx);
		quit = true;
	}
	cv.notify_all();
	thread.join();
	running = false;
	CloseDevice();
	SDL_hid_exit();
	if(log)
	{
		Stats s = GetStats();
		log(0, "[bt-haptics] stopped: reports=" + std::to_string(s.reports) + " underruns=" + std::to_string(s.underruns)
		    + " dropped_frames=" + std::to_string(s.dropped_frames) + " write_failures=" + std::to_string(s.write_failures)
		    + " reopens=" + std::to_string(s.reopens));
	}
}

bool DualSenseBtHaptics::Push(const int16_t *stereo, size_t frames, float gain)
{
	if(!running || frames == 0)
		return false;
	int peak = 0;
	int8_t tmp[2 * 64];
	size_t done = 0;
	bool any_signal = false;
	while(done < frames)
	{
		const size_t n = std::min<size_t>(frames - done, 64);
		peak = 0;
		for(size_t i = 0; i < n * 2; i++)
		{
			// S16 -> S8 with gain and rounding; the actuators are driven by the 8-bit value
			int v = (int)((float)stereo[done * 2 + i] * gain);
			v = (v + (v >= 0 ? 128 : -128)) / 256;
			v = std::clamp(v, -128, 127);
			tmp[i] = (int8_t)v;
			peak = std::max(peak, std::abs(v));
		}
		const bool signal = peak > 1;
		any_signal = any_signal || signal;
		{
			std::lock_guard<std::mutex> lk(mtx);
			if(!active && !signal && Buffered() == 0)
			{
				done += n;
				continue; // idle and silent: nothing to send
			}
			for(size_t i = 0; i < n; i++)
			{
				if(Buffered() >= kRingFrames - 1)
				{
					r = (r + 1) & kRingMask; // overflow: drop oldest
					stats.dropped_frames++;
				}
				ring[w * 2] = tmp[i * 2];
				ring[w * 2 + 1] = tmp[i * 2 + 1];
				w = (w + 1) & kRingMask;
			}
		}
		done += n;
	}
	if(any_signal)
		cv.notify_one();
	return any_signal;
}

void DualSenseBtHaptics::Flush()
{
	std::lock_guard<std::mutex> lk(mtx);
	r = w;
	active = false;
	silent_reports = 0;
}

DualSenseBtHaptics::Stats DualSenseBtHaptics::GetStats()
{
	std::lock_guard<std::mutex> lk(mtx);
	Stats s = stats;
	s.queue_ms_avg = queue_ms_n ? queue_ms_sum / (double)queue_ms_n : 0.0;
	return s;
}

void DualSenseBtHaptics::Run()
{
#ifdef _WIN32
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
#endif
	PreciseSleeper sleeper;
	const auto period = std::chrono::nanoseconds(1000000000LL * kFramesPerReport / kSampleRate); // 10.667 ms
	clk::time_point next = clk::now();
	clk::time_point next_reopen = clk::now();
	uint8_t report[kReportSize];
	int8_t block[kFramesPerReport * 2];

	while(true)
	{
		{
			std::unique_lock<std::mutex> lk(mtx);
			if(quit)
				break;
			if(!active)
			{
				// Wait for enough signal to absorb one step of network jitter, then start on a fresh clock
				cv.wait_for(lk, std::chrono::milliseconds(100), [this] { return quit.load() || Buffered() >= kStartFrames; });
				if(quit)
					break;
				if(Buffered() < kStartFrames)
					continue;
				active = true;
				silent_reports = 0;
				holds_in_row = 0;
				window_min = SIZE_MAX;
				window_reports = 0;
				next = clk::now();
			}

			size_t buffered = Buffered();
			if(buffered > kMaxFrames)
			{
				const size_t drop = buffered - kTrimFrames;
				r = (r + drop) & kRingMask;
				stats.dropped_frames += drop;
				buffered = kTrimFrames;
			}
			// Mid-effect and short of a full block: hold this tick once or twice instead of sending a
			// padded block. The gap is the same, but the buffer grows by one block, so the jitter that
			// caused it does not cause the next one too.
			if(buffered < (size_t)kFramesPerReport && silent_reports == 0 && holds_in_row < 2)
			{
				holds_in_row++;
				stats.underruns++;
				lk.unlock();
				next += period;
				sleeper.SleepUntil(next);
				continue;
			}
			holds_in_row = 0;

			// Shrink a buffer that stayed larger than needed for ~2 s (network calmed down): drop a few
			// frames at a time, which the actuators cannot resolve
			window_min = std::min(window_min, buffered);
			if(++window_reports >= 188)
			{
				if(window_min != SIZE_MAX && window_min > kTrimSlackFrames)
				{
					const size_t drop = std::min<size_t>(window_min - kTrimSlackFrames, 12);
					r = (r + drop) & kRingMask;
					stats.dropped_frames += drop;
					buffered -= drop;
				}
				window_min = SIZE_MAX;
				window_reports = 0;
			}

			queue_ms_sum += (double)buffered * 1000.0 / kSampleRate;
			queue_ms_n++;

			const size_t n = std::min<size_t>(buffered, kFramesPerReport);
			for(size_t i = 0; i < n; i++)
			{
				block[i * 2] = ring[r * 2];
				block[i * 2 + 1] = ring[r * 2 + 1];
				r = (r + 1) & kRingMask;
			}
			memset(block + n * 2, 0, (kFramesPerReport - n) * 2);

			int peak = 0;
			for(int i = 0; i < kFramesPerReport * 2; i++)
				peak = std::max(peak, std::abs((int)block[i]));
			if(peak <= 1)
				silent_reports++;
			else
				silent_reports = 0;
			if(silent_reports > kTailReports)
			{
				// Signal ended: stop sending until the next effect; what is left is silence
				active = false;
				r = w;
				continue;
			}
		}

		if(!dev && clk::now() >= next_reopen)
		{
			{
				std::lock_guard<std::mutex> lk(mtx);
				stats.reopens++;
			}
			if(!OpenDevice())
				next_reopen = clk::now() + std::chrono::seconds(1);
			else
				consecutive_failures = 0;
		}

		if(dev)
		{
			BuildReport(report, seq++, counter++, block);
			const auto t0 = clk::now();
			const int res = SDL_hid_write(dev, report, kReportSize);
			const double write_ms = std::chrono::duration<double, std::milli>(clk::now() - t0).count();
			std::lock_guard<std::mutex> lk(mtx);
			stats.write_ms_max = std::max(stats.write_ms_max, write_ms);
			if(res < 0)
			{
				stats.write_failures++;
				if(log && (stats.write_failures == 1 || stats.write_failures % 200 == 0))
					log(1, std::string("[bt-haptics] write failed: ") + SDL_GetError());
				if(++consecutive_failures >= 20)
				{
					// The controller probably reconnected; reopen its path
					if(log)
						log(1, "[bt-haptics] 20 failed writes in a row, reopening the device");
					CloseDevice();
					next_reopen = clk::now() + std::chrono::milliseconds(500);
				}
			}
			else
			{
				consecutive_failures = 0;
				stats.reports++;
			}
		}

		next += period;
		const auto now = clk::now();
		if(now > next + period)
			next = now; // fell behind (blocked write): resync instead of bursting
		sleeper.SleepUntil(next);
	}
}

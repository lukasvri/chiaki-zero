// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// DualSense haptics over Bluetooth.
//
// Over Bluetooth the DualSense has no audio endpoint, but it accepts the haptic waveform in HID
// output report 0x32: 32 stereo frames of signed 8-bit samples at 3 kHz per report (10.67 ms).
// The PS5 sends haptics as 3 kHz stereo S16, so the samples only need narrowing, no resampling.
//
// Report layout and CRC follow the clean-room research in SAxense by Sdore
// (https://github.com/egormanga/SAxense, MPL-2.0).

#ifndef CHIAKI_DUALSENSEBTHAPTICS_H
#define CHIAKI_DUALSENSEBTHAPTICS_H

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

struct SDL_hid_device_;

class DualSenseBtHaptics
{
	public:
		static constexpr int kReportSize = 142;
		static constexpr int kFramesPerReport = 32;
		static constexpr int kSampleRate = 3000;

		struct Stats
		{
			uint64_t reports = 0;       // 0x32 reports written
			uint64_t underruns = 0;     // reports padded because too few frames had arrived
			uint64_t dropped_frames = 0;// frames dropped to keep latency bounded
			uint64_t write_failures = 0;
			uint64_t reopens = 0;
			double write_ms_max = 0.0;
			double queue_ms_avg = 0.0;  // average buffered audio when a report was built
		};

		using LogFn = std::function<void(int level, const std::string &msg)>; // level 0 info, 1 warn, 2 error

		explicit DualSenseBtHaptics(LogFn log = nullptr);
		~DualSenseBtHaptics();

		// Opens the controller's HID path and starts the sender thread.
		bool Start(const std::string &hid_path);
		void Stop();
		bool IsRunning() const { return running.load(); }

		// Called from the network thread with interleaved stereo S16 frames at 3 kHz.
		// Returns true if the block carried a non-silent signal.
		bool Push(const int16_t *stereo, size_t frames, float gain);

		// Drops what is buffered (e.g. when rumble took over the actuators).
		void Flush();

		Stats GetStats();

		// True for a HID path that belongs to a Bluetooth link (Windows HID service GUID / hidraw BT bus).
		static bool IsBluetoothPath(const std::string &path);

		// Builds one complete 0x32 report from 32 interleaved stereo int8 frames. Exposed for tests.
		static void BuildReport(uint8_t *report, uint8_t seq, uint8_t counter, const int8_t *frames64);
		static uint32_t Crc32(const uint8_t *data, size_t size, uint32_t seed_crc);

	private:
		void Run();
		bool OpenDevice();
		void CloseDevice();
		size_t Buffered() const { return (w - r) & kRingMask; }

		static constexpr size_t kRingFrames = 1024; // 341 ms
		static constexpr size_t kRingMask = kRingFrames - 1;
		// Start sending once this much has arrived (frames); keeps one network jitter step in hand.
		static constexpr size_t kStartFrames = 48;  // 16 ms
		// Above this the oldest audio is dropped down to kTrimFrames.
		static constexpr size_t kMaxFrames = 160;   // 53 ms
		static constexpr size_t kTrimFrames = 64;   // 21 ms
		// Silent reports sent after the signal ends before the sender goes idle.
		static constexpr int kTailReports = 8;

		LogFn log;
		std::string path;
		SDL_hid_device_ *dev = nullptr;

		std::thread thread;
		std::atomic<bool> running{false};
		std::atomic<bool> quit{false};

		std::mutex mtx;
		std::condition_variable cv;
		int8_t ring[kRingFrames * 2];
		size_t r = 0, w = 0;
		bool active = false;         // sender is streaming reports
		int silent_reports = 0;
		int holds_in_row = 0;
		size_t window_min = SIZE_MAX;
		int window_reports = 0;
		// Smallest buffer kept when the network is calm: a little above one block
		static constexpr size_t kTrimSlackFrames = 40;

		Stats stats;
		double queue_ms_sum = 0.0;
		uint64_t queue_ms_n = 0;
		uint8_t seq = 0;
		uint8_t counter = 0;
		int consecutive_failures = 0;
};

#endif // CHIAKI_DUALSENSEBTHAPTICS_H

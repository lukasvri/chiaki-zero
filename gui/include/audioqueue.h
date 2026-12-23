// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// The sound that waits between the network and the sound device, and every decision about how long it waits.
//
// The network thread calls Push for each 10 ms frame, the sound device calls Pull for each period. Nothing here
// knows SDL, Qt or the clock, so AudioQueueSelfTest can run minutes of a bad network in a moment.
//
// Adaptive (the default) measures how late each frame is compared with the fastest one of the last 3 s. The
// queue plus that lateness is the delay the player hears, and it does not move when packets come in clumps, so
// it can be held at a target. When the device runs dry, the last sound goes on and fades out, and the frames that
// come too late for their place are skipped, so a stall does not leave a longer delay behind it. Any other excess is
// played 1-2 % faster.
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <vector>

class AudioQueue
{
public:
	enum class Mode {
		Adaptive,
		Legacy, // CHIAKI_EXP_AUDIO_QUEUE=legacy: the rules up to version 2.2, for comparison
		Fixed, // CHIAKI_EXP_AUDIO_LOWLAT=0: plays everything as it comes
	};

	// Since Open. Read them from the thread that calls Push.
	struct Stats {
		int starved = 0; // times the device found too little
		int skipped = 0; // whole frames left out
		double sped_ms = 0; // removed by playing faster
		double filled_ms = 0; // gaps filled with the last sound
		double silent_ms = 0; // gaps with nothing left to play
	};

	void Open(Mode mode, int channels, int rate);
	// False when the frame was left out
	bool Push(int64_t now_us, const int16_t *pcm, size_t frames);
	void Pull(int16_t *out, size_t frames);
	// No frames for a while, and that is not the network: what is queued plays out and the measuring starts again
	void Pause();

	double QueuedMs() const;
	double TargetMs() const { return target_ms; }
	Stats GetStats() const;

private:
	struct Step {
		bool skip = false;
		bool pad = false; // add a frame of filling before this one
		double squeeze_ms = 0; // play it this much shorter, with a higher pitch
	};
	Step DecideAdaptive(int64_t now_us, double queued_ms, double frame_ms);
	Step DecideLegacy(int64_t now_us, double queued_ms, double frame_ms, int peak);
	void ResetMeasuring();
	void Write(const int16_t *pcm, size_t frames);
	void StartFill();
	void Fill(int16_t *out, size_t frames, size_t pos) const;

	mutable std::mutex mutex;
	Mode mode = Mode::Adaptive;
	size_t channels = 2;
	double per_ms = 48.0; // frames per ms
	size_t overlap = 120; // frames of a crossfade, 2.5 ms
	std::vector<int16_t> ring;
	size_t pull_frames = 0; // the device's period
	size_t ring_frames = 0, write_pos = 0, fill = 0, written = 0;
	Stats stats;

	// Filling a gap: one period of the last sound, repeated
	std::vector<int16_t> fill_last; // pre-allocated scratch for StartFill() on the audio thread
	std::vector<int16_t> period;
	std::vector<double> period_step; // from the last real sample to the period, per channel
	size_t filled = 0; // frames since the queue ran dry, 0 while it has sound
	std::vector<int16_t> tail; // what would have come next, for the crossfade after skipped frames
	std::vector<int16_t> work, squeezed;

	double target_ms = 24.0;
	bool pushed = false;
	int64_t last_push_us = 0;

	// Adaptive
	double media_ms = 0.0;
	std::deque<std::pair<int64_t, double>> arrivals; // time, arrival minus media time (ms)
	double fastest_ms = 0.0;
	std::deque<std::pair<int64_t, double>> peaks; // time, most late frame per second
	double usual_ms = 0.0;
	double delay_ms = 0.0;
	double uneven_ms = 0.0;
	bool resuming = false; // the late frames after a gap are coming in

	// Legacy
	std::vector<double> gaps_ms;
	size_t gaps_pos = 0;
	int frames_total = 0;
	double safety_ms = 10.0, window_min_ms = 1e9, prev_min_ms = 1e9, removed_since_min_ms = 0.0;
	int64_t last_bump_us = 0, last_trim_us = 0, last_big_gap_us = 0;
	std::deque<std::pair<int64_t, double>> big_gaps;
};

bool AudioQueueSelfTest();

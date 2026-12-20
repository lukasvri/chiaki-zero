// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Frame interpolation for 30 fps games streamed at 60 fps ("Smooth 30 -> 60").
//
// A 30 fps game in a 60 fps Remote Play stream sends every picture twice: R0 D0 R1 D1 ...
// where D is an exact repeat. When a new picture R(k) arrives we output the midpoint frame
// I(R(k-1), R(k)); the repeat D(k) that follows shows R(k). The output keeps the stream's
// 60 Hz cadence, every picture moves smoothly, and the added latency is one stream frame.
//
// Everything runs in D3D11 compute shaders on the decoder's GPU:
// 3-level hierarchical symmetric block matching (1/8, 1/4, 1/2 resolution, 16 px blocks),
// median-smoothed vector field, per-pixel candidate selection and bidirectional blending.
// Repeat / scene-cut detection is done on the GPU as well, so there is no CPU sync point
// besides the readback the presentation path needs anyway.
#pragma once

#ifdef _WIN32
#include <cstdint>
#include <memory>

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11Texture2D;
struct AVFrame;

struct FrameInterpStats {
	uint64_t frames = 0;
	uint64_t repeats = 0;       // input frames detected as repeats
	uint64_t interpolated = 0;  // output frames that were generated
	uint64_t cuts = 0;          // scene cuts (passed through)
	bool active = false;        // 30-in-60 cadence detected and interpolation running
	bool last_interpolated = false;
	bool last_repeat = false;
	uint32_t last_changed = 0;  // changed luma samples in the last frame
	uint32_t last_sad = 0;      // sum of absolute luma differences in the last frame
};

class FrameInterp
{
public:
	FrameInterp();
	~FrameInterp();

	// In-between frames for 30 fps content.
	void SetEnabled(bool enabled);
	bool InterpolationEnabled() const;
	// Temporal upscaler: output size (0 = off). Uses the motion field of the interpolator, a history
	// buffer at output resolution, neighbourhood clamping and contrast-adaptive sharpening.
	void SetUpscale(int out_w, int out_h);
	void SetTemporalParams(float history_weight, float sharpen);
	void OutputSize(int in_w, int in_h, int *out_w, int *out_h) const;
	// True when either feature is on.
	bool Enabled() const;
	void Reset();

	// Processes a D3D11 NV12 texture (array slice). Writes the output picture (OutputSize) into
	// outY / outUV (CPU memory). lock/unlock guard the immediate context (may be null).
	typedef void (*LockFn)(void *);
	bool ProcessTexture(ID3D11Device *dev, ID3D11DeviceContext *ctx, ID3D11Texture2D *tex, unsigned slice,
		int width, int height, uint8_t *outY, int pitchY, uint8_t *outUV, int pitchUV,
		LockFn lock = nullptr, LockFn unlock = nullptr, void *lock_ctx = nullptr);

	// Tuning / debugging. force: interpolate every new frame that follows a repeat, without
	// waiting for the 30-in-60 cadence to be established.
	void SetForce(bool force);
	// Last error message (empty when fine).
	const char *LastError() const;
	// Per-stage GPU times of the last frame when FRAMEINTERP_PROFILE is set.
	const char *ProfileText() const;

#ifdef FRAMEINTERP_WITH_FFMPEG
	// For AV_PIX_FMT_D3D11 frames: produces a software NV12 frame (like av_hwframe_transfer_data).
	bool Process(const AVFrame *in, AVFrame **out);
#endif

	FrameInterpStats Stats() const;
	double LastGpuMs() const;

private:
	struct Impl;
	std::unique_ptr<Impl> impl;
};
#endif

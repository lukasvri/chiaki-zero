// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Intel driver video post-processing for d3d11va frames:
// Video Super Resolution (VSR) and driver noise reduction through the D3D11 video processor.
#ifndef CHIAKI_INTELVPP_H
#define CHIAKI_INTELVPP_H

#include <QtGlobal>

extern "C" {
#include <libavutil/frame.h>
}

enum class IntelVsrMode : int {
	Off = 0,
	Auto = 1,     // VSR to display height when the scale factor is large enough, otherwise the driver scaler + sharpening
	Always2x = 2, // VSR to 2x stream size, renderer scales the rest
};

struct IntelVppConfig {
	IntelVsrMode vsr_mode = IntelVsrMode::Auto;
	int denoise_percent = 0; // 0 = off, 100 = driver maximum
	int sharpen_percent = 0; // driver edge enhancement, 0 = off, 100 = driver maximum
	int display_width = 0;
	int display_height = 0;
};

#ifdef Q_OS_WIN

class IntelVpp
{
public:
	IntelVpp();
	~IntelVpp();
	IntelVpp(const IntelVpp &) = delete;
	IntelVpp &operator=(const IntelVpp &) = delete;

	// True when the first DXGI adapter is an Intel GPU.
	static bool IntelAdapterPresent();

	void SetConfig(const IntelVppConfig &config);
	bool Enabled() const;

	// Processes an AV_PIX_FMT_D3D11 frame. On success *out is a new NV12 software frame
	// (already processed) and true is returned. Returns false if the frame should go
	// through the normal path instead (unsupported format, processing off, or an error).
	bool Process(const AVFrame *in, AVFrame **out);

	// Clears all D3D11 objects (call when the session ends).
	void Reset();

private:
	struct Impl;
	Impl *d;
};

#endif

#endif // CHIAKI_INTELVPP_H

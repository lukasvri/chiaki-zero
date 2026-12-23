// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#pragma once

// Decisions about the picture (display rate, renderer recovery, decode path, detail filter), pure and testable:
// no settings, no window, no GPU. The callers collect the facts and act on the answer.

#include <QString>

#include <cstdint>
#include <vector>

struct pl_color_space;

// Whether every stream frame can be shown for the same number of refreshes. Windows cuts 59.94, 119.88 and
// 239.76 Hz down to 59, 119 and 239, so a rate one below a multiple fits too.
bool RefreshFits(unsigned int hz, unsigned int fps);
// cur_hz if it fits, otherwise the highest mode that fits and is not above it, otherwise 0
unsigned int BestRefreshHz(unsigned int cur_hz, const std::vector<unsigned int> &modes, unsigned int fps);

// What to do when libplacebo does not hand back the texture Qt draws the menu and overlay into
// (QmlMainWindow::beginFrame). timed_out: the hand-over was submitted, but the GPU has not finished it; otherwise
// it was refused. failures in a row, this one included; failing_us since the first of them.
enum class QuickHoldAction { WaitAgain, Rebuild, DeviceLost, GiveUp };
// Rebuild makes a new swapchain and texture. Never after a timeout: destroying a swapchain waits without a limit for
// everything submitted, the unfinished hand-over included. GiveUp takes three failures and at least 3 s: a refusal
// comes at once, and three attempts would then be over before anything had time to recover.
QuickHoldAction AfterQuickHoldFailure(bool timed_out, bool device_lost, int failures, int64_t failing_us);

// What to do at a start with the Vulkan renderer. pending: the last run ended while Vulkan or a stream was
// starting (settings/vulkan_startup_pending); failures: how often that has happened already.
struct VulkanStartupPlan
{
	bool use_vulkan;    // false: save OpenGL
	bool second_chance; // tell the player that Vulkan is tried once more
	int failures;       // to store before Vulkan is touched
};
VulkanStartupPlan PlanVulkanStartup(bool pending, int failures);

// How decoded frames get to the renderer, for the "Path" row of F2 and "Last used" in Settings. frames == 0: the
// plan at the start of a session. Afterwards the counters of the last second decide, because a frame that Smooth,
// Intel VPP or the bridge refuses (HDR, Ctrl+R, an error) takes another way whatever the plan was.
struct VideoPathState
{
	QString decoder;         // empty = software
	bool smooth = false;     // Smooth 30 -> 60
	bool vpp = false;        // Intel VSR / noise reduction
	bool zero_copy = false;  // planned: the D3D11 -> Vulkan bridge, or Vulkan frames mapped directly
	bool hdr = false;
	QString cpu_reason;      // why frames go through the CPU, when known
	int frames = 0, gpu_frames = 0; // last second: all frames, and those that stayed on the GPU
	int smooth_frames = 0, vpp_frames = 0; // and those that came out of Smooth or Intel VPP
};
QString VideoPathText(const VideoPathState &s);

// The output filter that restores detail. The first two are the values of CHIAKI_EXP_SHARPEN_MODE
// (QmlMainWindow::sharpen_mode_idx).
enum class DetailFilter
{
	None = -1,
	ZeroWave = 0,        // the whole of ZeroWave43.glsl
	Rcas = 1,
	ZeroWaveNative = 2,  // only its last pass, the one that runs when the picture is not enlarged
	ZeroWaveWhole = 3,   // the whole file, although only that pass runs: the pass alone would look different
};
// zerowave_wanted: false for RCAS (experiment, or ZeroWave-43 does not run on this PC). sdr_converted: an SDR stream
// whose colours libplacebo converts for the screen. Sizes: the picture in the stream and on screen.
DetailFilter DetailFilterFor(bool zerowave_wanted, int sharpness_pct, bool sdr_converted, float src_w, float src_h, float dst_w, float dst_h);
// The same choice before the picture sizes are known, for a picture that is enlarged
DetailFilter PlannedDetailFilter(bool zerowave_wanted, int sharpness_pct);
QString DetailFilterLabel(DetailFilter filter);
// The last pass of ZeroWave43.glsl as a shader of its own, or an empty string if the file is not as expected.
// libplacebo prepares the whole linear-light scaling chain as soon as a shader has a LINEAR pass, even if none of
// those passes will run. At 1:1 this pass alone needs half the GPU passes.
QString ZeroWaveNativeShader(const QString &zerowave);

// Whether libplacebo's main scaler enlarges, shrinks (in at least one direction) or does nothing
enum class ScaleDirection { None, Up, Down };
ScaleDirection ScaleDirectionFor(float src_w, float src_h, float dst_w, float dst_h);

// How long a change of the menu, a message or the statistics waits for the next video frame, to be drawn with it: a
// picture of its own costs the GPU the whole filter chain again (7.5 ms on an integrated one), and a video frame that
// comes meanwhile has to wait for that. 0 = draw now: no video is running, or none came for 50 ms (20 ms while the menu
// or a dialog is open, so that it moves evenly also at 30 fps). Times in us; last_frame_us 0 = no video yet.
int64_t OverlayWaitUs(int64_t now_us, int64_t last_frame_us, int64_t last_picture_us, bool menu_open);

// "HDR brightness" in nits for the target of this frame, 0 = Auto. Only for HDR pictures: on an SDR one it would
// darken everything, and the row that could undo it is hidden then.
int TargetPeakFor(int stored_nits, const struct pl_color_space *frame);

bool PictureSelfTest();

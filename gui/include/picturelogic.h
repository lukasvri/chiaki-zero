// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#pragma once

// Decisions about the picture (display rate, renderer recovery, decode path, detail filter), pure and testable:
// no settings, no window, no GPU. The callers collect the facts and act on the answer.

#include <QString>

#include <cstdint>
#include <vector>

// Whether every stream frame can be shown for the same number of refreshes. Windows cuts 59.94, 119.88 and
// 239.76 Hz down to 59, 119 and 239, so a rate one below a multiple fits too.
bool RefreshFits(unsigned int hz, unsigned int fps);
// cur_hz if it fits, otherwise the highest mode that fits and is not above it, otherwise 0
unsigned int BestRefreshHz(unsigned int cur_hz, const std::vector<unsigned int> &modes, unsigned int fps);

// What to do when libplacebo does not hand back the texture Qt draws the menu and overlay into
// (QmlMainWindow::beginFrame). failures in a row, this one included; failing_us since the first of them.
enum class QuickHoldAction { Retry, DeviceLost, GiveUp };
// Retry builds a new texture. GiveUp takes three failures and at least 3 s: a hold can also fail at once, and
// three attempts would then be over before anything had time to recover.
QuickHoldAction AfterQuickHoldFailure(bool device_lost, int failures, int64_t failing_us);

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
// plan at the start of a session. Afterwards the counters of the last second decide, because a frame the bridge
// refuses (HDR, a failed self-check) goes through the CPU whatever the plan was.
struct VideoPathState
{
	QString decoder;         // empty = software
	bool smooth = false;     // Smooth 30 -> 60
	bool vpp = false;        // Intel VSR / noise reduction
	bool zero_copy = false;  // planned: the D3D11 -> Vulkan bridge, or Vulkan frames mapped directly
	bool hdr = false;
	QString cpu_reason;      // why frames go through the CPU, when known
	int frames = 0, gpu_frames = 0; // last second: all frames, and those that stayed on the GPU
};
QString VideoPathText(const VideoPathState &s);

bool PictureSelfTest();

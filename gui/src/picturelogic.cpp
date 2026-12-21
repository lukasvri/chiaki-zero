// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "picturelogic.h"
#include "restartenv.h"

#include <chiaki/log.h>

bool RefreshFits(unsigned int hz, unsigned int fps)
{
	return fps > 0 && hz > 1 && (hz % fps == 0 || (hz + 1) % fps == 0);
}

unsigned int BestRefreshHz(unsigned int cur_hz, const std::vector<unsigned int> &modes, unsigned int fps)
{
	if (RefreshFits(cur_hz, fps))
		return cur_hz;
	unsigned int best = 0;
	for (unsigned int hz : modes) {
		if (RefreshFits(hz, fps) && hz <= cur_hz && hz > best)
			best = hz;
	}
	return best;
}

QuickHoldAction AfterQuickHoldFailure(bool device_lost, int failures, int64_t failing_us)
{
	if (device_lost)
		return QuickHoldAction::DeviceLost;
	return failures >= 3 && failing_us >= 3000000 ? QuickHoldAction::GiveUp : QuickHoldAction::Retry;
}

VulkanStartupPlan PlanVulkanStartup(bool pending, int failures)
{
	if (!pending)
		return { true, false, failures };
	if (failures < 1)
		return { true, true, failures + 1 };
	return { false, false, 0 };
}

static bool RefreshSelfTest()
{
	struct Case { unsigned int cur; std::vector<unsigned int> modes; unsigned int fps, want; };
	const Case cases[] = {
		{ 239, { 60, 120, 239 }, 60, 239 },
		{ 119, { 60, 119 }, 60, 119 },
		{ 59, { 59 }, 60, 59 },
		{ 59, { 59 }, 30, 59 },
		{ 143, { 60, 119, 143 }, 60, 119 },
		{ 143, { 60, 119, 120, 143 }, 60, 120 },
		{ 144, { 60, 120, 144 }, 60, 120 },
		{ 165, { 60, 120, 165 }, 60, 120 },
		{ 75, { 60, 75 }, 60, 60 },
		{ 100, { 60, 100, 120 }, 60, 60 }, // never above the current rate
		{ 50, { 50 }, 60, 0 },
		{ 61, { 61 }, 60, 0 },
	};
	bool all = true;
	for (const Case &c : cases) {
		const unsigned int got = BestRefreshHz(c.cur, c.modes, c.fps);
		const bool ok = got == c.want;
		all = all && ok;
		CHIAKI_LOGI(NULL, "Picture selftest refresh %u Hz at %u fps -> %u Hz: %s", c.cur, c.fps, got, ok ? "PASS" : "FAIL");
	}
	return all;
}

static bool QuickHoldSelfTest()
{
	struct Case { const char *name; bool device_lost; int failures; int64_t failing_us; QuickHoldAction want; };
	const Case cases[] = {
		{ "first failure", false, 1, 0, QuickHoldAction::Retry },
		{ "device lost", true, 1, 0, QuickHoldAction::DeviceLost },
		{ "device lost on the third", true, 3, 15000000, QuickHoldAction::DeviceLost },
		{ "second timeout", false, 2, 10000000, QuickHoldAction::Retry },
		{ "third timeout", false, 3, 15000000, QuickHoldAction::GiveUp },
		{ "three quick failures", false, 3, 20000, QuickHoldAction::Retry },
		{ "quick failures for 3 s", false, 90, 3000000, QuickHoldAction::GiveUp },
	};
	bool all = true;
	for (const Case &c : cases) {
		const bool ok = AfterQuickHoldFailure(c.device_lost, c.failures, c.failing_us) == c.want;
		all = all && ok;
		CHIAKI_LOGI(NULL, "Picture selftest texture hold, %s: %s", c.name, ok ? "PASS" : "FAIL");
	}
	return all;
}

// Plays runs of the app against the rule. Steps: 's' start, 'm' the menu is up (clears the marker, not the
// count), 'v' a stream starts (sets the marker), 'V' it has shown video for a while (clears both), 'q' normal
// exit, 'x' the process dies.
static bool VulkanStartupSelfTest()
{
	struct Case { const char *name; const char *steps; bool want_vulkan, want_notice; };
	const Case cases[] = {
		{ "clean starts", "smq s", true, false },
		{ "one unclean start", "sx s", true, true },
		{ "two unclean starts", "sx sx s", false, false },
		{ "one death at stream start", "smvx s", true, true },
		{ "menu works, every stream dies", "smvx smvx s", false, false },
		{ "menu works in between", "smvx smq smvx s", false, false },
		{ "a good stream in between", "smvx smvVq smvx s", true, true },
		{ "start after the second chance", "sx smq s", true, false },
		{ "OpenGL is not left again", "sx sx smq s", false, false },
	};
	bool all = true;
	for (const Case &c : cases) {
		bool vulkan = true, pending = false, notice = false;
		int failures = 0;
		for (const char *step = c.steps; *step; step++) {
			if (*step == 's')
				notice = false;
			if (!vulkan)
				continue;
			switch (*step) {
			case 's': {
				const VulkanStartupPlan plan = PlanVulkanStartup(pending, failures);
				vulkan = pending = plan.use_vulkan;
				notice = plan.second_chance;
				failures = plan.failures;
				break;
			}
			case 'v': pending = true; break;
			case 'V': failures = 0; [[fallthrough]];
			case 'm':
			case 'q': pending = false; break;
			}
		}
		const bool ok = vulkan == c.want_vulkan && notice == c.want_notice;
		all = all && ok;
		CHIAKI_LOGI(NULL, "Picture selftest Vulkan start, %s: %s", c.name, ok ? "PASS" : "FAIL");
	}
	return all;
}

static bool RestartEnvironmentSelfTest()
{
	const char *const one_run[] = { "CHIAKI_FORCE_VULKAN_FALLBACK", "CHIAKI_FORCE_VULKAN_FALLBACK_REASON", "CHIAKI_DECODER_FALLBACK_NOTICE" };
	for (const char *name : one_run)
		qputenv(name, "1");
	qputenv("CHIAKI_PICTURE_SELFTEST", "kept");
	const QProcessEnvironment env = RestartEnvironment();
	bool ok = env.value(QStringLiteral("CHIAKI_PICTURE_SELFTEST")) == QLatin1String("kept");
	qunsetenv("CHIAKI_PICTURE_SELFTEST");
	for (const char *name : one_run) {
		ok = ok && !env.contains(QLatin1String(name));
		qunsetenv(name);
	}
	CHIAKI_LOGI(NULL, "Picture selftest restart without one-run variables: %s", ok ? "PASS" : "FAIL");
	return ok;
}

bool PictureSelfTest()
{
	bool all = true;
	all &= RefreshSelfTest();
	all &= QuickHoldSelfTest();
	all &= VulkanStartupSelfTest();
	all &= RestartEnvironmentSelfTest();
	return all;
}

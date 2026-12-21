// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "picturelogic.h"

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

bool PictureSelfTest()
{
	bool all = true;
	all &= RefreshSelfTest();
	all &= QuickHoldSelfTest();
	return all;
}

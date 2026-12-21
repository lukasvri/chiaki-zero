// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "deviceplan.h"

#include <QLoggingCategory>

Q_DECLARE_LOGGING_CATEGORY(chiakiGui)

HapticsPlan PlanHaptics(const std::vector<HapticsPad> &pads, int bt_id)
{
	HapticsPlan plan = { false, bt_id >= 0, -1 };
	for(const HapticsPad &pad : pads)
	{
		if(pad.id == bt_id)
			plan.stop_bt = false;
		if(!pad.dualsense)
			continue;
		if(!pad.bluetooth)
			plan.keep_wired = true;
		else if(plan.start_bt_id < 0)
			plan.start_bt_id = pad.id;
	}
	if(bt_id >= 0 && !plan.stop_bt)
		plan.start_bt_id = -1; // only one pad plays haptics over Bluetooth at a time
	return plan;
}

bool DevicePlanSelfTest()
{
	bool all = true;
	const HapticsPad usb1 = { 1, true, false }, usb2 = { 2, true, false };
	const HapticsPad bt3 = { 3, true, true }, bt4 = { 4, true, true };
	const HapticsPad xbox = { 5, false, false };
	const struct { const char *name; std::vector<HapticsPad> pads; int bt_id; HapticsPlan want; } haptics[] = {
		{ "USB and Bluetooth, Bluetooth leaves", { usb1 }, 3, { true, true, -1 } },
		{ "USB and Bluetooth, USB leaves", { bt3 }, 3, { false, false, -1 } },
		{ "two USB, one leaves", { usb2 }, -1, { true, false, -1 } },
		{ "two Bluetooth, the active one leaves", { bt4 }, 3, { false, true, 4 } },
		{ "two Bluetooth, the other one leaves", { bt3 }, 3, { false, false, -1 } },
		{ "the next Bluetooth pad left before it started", { bt4 }, -1, { false, false, 4 } },
		{ "the last DualSense leaves", { xbox }, 3, { false, true, -1 } },
		{ "another pad leaves", { usb1, bt3 }, 3, { true, false, -1 } },
	};
	for(const auto &c : haptics)
	{
		const HapticsPlan got = PlanHaptics(c.pads, c.bt_id);
		if(got.keep_wired == c.want.keep_wired && got.stop_bt == c.want.stop_bt && got.start_bt_id == c.want.start_bt_id)
			continue;
		all = false;
		qCWarning(chiakiGui) << "Device plan selftest FAIL:" << c.name << "-> keep wired" << got.keep_wired
			<< "stop bt" << got.stop_bt << "start bt" << got.start_bt_id;
	}
	qCInfo(chiakiGui) << "Device plan selftest:" << (all ? "PASS" : "FAIL");
	return all;
}

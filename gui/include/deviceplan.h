// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_DEVICEPLAN_H
#define CHIAKI_DEVICEPLAN_H

#include <vector>

// What a stream does when controllers and audio devices come and go. Only the decisions, without SDL or a
// session, so they can be tested; StreamSession carries them out on the GUI thread.

struct HapticsPad
{
	int id;
	bool dualsense;
	bool bluetooth;
};

struct HapticsPlan
{
	bool keep_wired; // a DualSense that plays haptics through its audio device is still here
	bool stop_bt;    // the pad that played haptics over Bluetooth is gone
	int start_bt_id; // the Bluetooth DualSense that takes over, or -1
};

// After a controller left. pads: the ones that stay. bt_id: the pad playing haptics over Bluetooth, or -1.
HapticsPlan PlanHaptics(const std::vector<HapticsPad> &pads, int bt_id);

// Runs in chiaki.exe --test-stream-profiles
bool DevicePlanSelfTest();

#endif // CHIAKI_DEVICEPLAN_H

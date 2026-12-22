// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_DEVICEPLAN_H
#define CHIAKI_DEVICEPLAN_H

#include <QString>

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

struct AudioOutState
{
	QString wanted;    // the output device from the settings, empty for the system default
	quint32 device;    // the open SDL_AudioDeviceID, 0 when none could be opened
	bool on_fallback;  // the wanted device was not there, so the system default is open instead
};

// Whether the sound of a running stream must be opened again (the wanted device first, else the default).
// The system default moves by itself: SDL follows it.
bool ReopenForSetting(const AudioOutState &state, const QString &new_wanted);
bool ReopenForAddedDevice(const AudioOutState &state, const QString &name);
bool ReopenForRemovedDevice(const AudioOutState &state, quint32 id);
// After a device appeared for which ReopenForAddedDevice is true: how long to wait before the next try to open
// it (attempt counts from 0), or -1 to stop. It may not open for a while after it appears.
int AudioOutRetryDelayMs(const AudioOutState &state, int attempt);

// The microphone. The player's choice always counts at once; the console can only be told while it is connected.
struct MicState
{
	bool muted = true;
	bool announced = false; // the console knows about the microphone; every connection starts without it
	bool offline = false;   // the connection is gone, nothing may be sent
};
// What to send to the console: announce the microphone, then whether it is on
struct MicMessages
{
	bool announce;
	bool state;
};
MicMessages MicToggle(MicState &mic);
void MicOffline(MicState &mic);
MicMessages MicOnline(MicState &mic);

// Runs in chiaki.exe --test-stream-profiles
bool DevicePlanSelfTest();

#endif // CHIAKI_DEVICEPLAN_H

// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "deviceplan.h"

#include <QLoggingCategory>

#include <iterator>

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

bool ReopenForSetting(const AudioOutState &state, const QString &new_wanted)
{
	return state.wanted != new_wanted;
}

bool ReopenForAddedDevice(const AudioOutState &state, const QString &name)
{
	return !state.device || (state.on_fallback && name == state.wanted);
}

bool ReopenForRemovedDevice(const AudioOutState &state, quint32 id)
{
	return id && id == state.device;
}

int AudioOutRetryDelayMs(const AudioOutState &state, int attempt)
{
	static const int delays_ms[] = { 1000, 1000, 2000, 2000, 4000, 4000 };
	const bool playing_as_wanted = state.device && !state.on_fallback;
	return playing_as_wanted || attempt >= static_cast<int>(std::size(delays_ms)) ? -1 : delays_ms[attempt];
}

MicMessages MicToggle(MicState &mic)
{
	mic.muted = !mic.muted;
	if(mic.offline)
		return { false, false };
	const MicMessages messages = { !mic.announced, true };
	mic.announced = true;
	return messages;
}

void MicOffline(MicState &mic)
{
	mic.offline = true;
	mic.announced = false;
}

MicMessages MicOnline(MicState &mic)
{
	mic.offline = false;
	if(mic.muted)
		return { false, false }; // how every connection starts
	mic.announced = true;
	return { true, true };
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
	const QString headset = QStringLiteral("Headset"), speakers = QStringLiteral("Speakers");
	const AudioOutState on_headset = { headset, 2, false }, on_default = { QString(), 2, false };
	const AudioOutState fallback = { headset, 3, true }, silent = { QString(), 0, false };
	const struct { const char *name; bool got, want; } audio[] = {
		{ "setting unchanged", ReopenForSetting(on_headset, headset), false },
		{ "setting changed to another device", ReopenForSetting(on_headset, speakers), true },
		{ "setting changed to the default", ReopenForSetting(on_headset, QString()), true },
		{ "our device is gone", ReopenForRemovedDevice(on_headset, 2), true },
		{ "another device is gone", ReopenForRemovedDevice(on_headset, 3), false },
		{ "a device we never opened is gone", ReopenForRemovedDevice(silent, 0), false },
		{ "the wanted device is back", ReopenForAddedDevice(fallback, headset), true },
		{ "another device appears during the fallback", ReopenForAddedDevice(fallback, speakers), false },
		{ "the wanted device appears twice", ReopenForAddedDevice(on_headset, headset), false },
		{ "a device appears while the default plays", ReopenForAddedDevice(on_default, speakers), false },
		{ "a device appears while nothing could be opened", ReopenForAddedDevice(silent, speakers), true },
	};
	for(const auto &c : audio)
	{
		if(c.got == c.want)
			continue;
		all = false;
		qCWarning(chiakiGui) << "Device plan selftest FAIL: audio output," << c.name << "-> reopen" << c.got;
	}
	// A Bluetooth headset can take several seconds before it opens, but the tries must end
	const struct { const char *name; AudioOutState state; int min_ms, max_ms; } retries[] = {
		{ "the wanted device does not open yet", fallback, 10000, 20000 },
		{ "nothing opens yet", silent, 10000, 20000 },
		{ "the wanted device plays", on_headset, 0, 0 },
		{ "the default was wanted and plays", on_default, 0, 0 },
	};
	for(const auto &c : retries)
	{
		int total_ms = 0;
		for(int attempt = 0; attempt < 100; attempt++)
		{
			const int delay_ms = AudioOutRetryDelayMs(c.state, attempt);
			if(delay_ms < 0)
				break;
			total_ms += delay_ms;
		}
		if(total_ms >= c.min_ms && total_ms <= c.max_ms)
			continue;
		all = false;
		qCWarning(chiakiGui) << "Device plan selftest FAIL: audio output retries," << c.name << "-> for" << total_ms << "ms";
	}
	// t: the player presses mute, x: the connection is lost, c: connected again. Expected messages per step:
	// a: announces the microphone, 1/0: says that it is on/off, -: nothing
	const struct { const char *name; const char *steps; const char *want; bool muted; } mics[] = {
		{ "on, off, on", "ttt", "a1 0 1", false },
		{ "never touched", "xc", "- -", true },
		{ "on, lost, back", "txc", "a1 - a1", false },
		{ "on, lost, muted meanwhile, back", "txtc", "a1 - - -", true },
		{ "muted again meanwhile, on later", "txtct", "a1 - - - a1", false },
		{ "off, lost, on meanwhile, back", "xtc", "- - a1", false },
		{ "on and off, lost, back, on", "ttxct", "a1 0 - - a1", false },
		{ "pressed twice meanwhile", "txttc", "a1 - - - a1", false },
		{ "lost twice", "txcxc", "a1 - a1 - a1", false },
		{ "a second attempt before it is back", "txxc", "a1 - - a1", false },
	};
	for(const auto &c : mics)
	{
		MicState mic;
		QStringList sent;
		for(const char *step = c.steps; *step; step++)
		{
			MicMessages messages = { false, false };
			if(*step == 't')
				messages = MicToggle(mic);
			else if(*step == 'x')
				MicOffline(mic);
			else
				messages = MicOnline(mic);
			sent += !messages.announce && !messages.state ? QStringLiteral("-")
				: QString::fromLatin1(messages.announce ? "a" : "") + QString::fromLatin1(!messages.state ? "" : mic.muted ? "0" : "1");
		}
		if(sent.join(QLatin1Char(' ')) == QLatin1String(c.want) && mic.muted == c.muted)
			continue;
		all = false;
		qCWarning(chiakiGui) << "Device plan selftest FAIL: microphone," << c.name << "-> sent" << sent << "muted" << mic.muted;
	}
	qCInfo(chiakiGui) << "Device plan selftest:" << (all ? "PASS" : "FAIL");
	return all;
}

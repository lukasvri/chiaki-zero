// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_VIBRATION_H
#define CHIAKI_VIBRATION_H

#include <QString>
#include <QtGlobal>

#include <cstdint>

// "Vibration strength" (settings/vibration_strength), one value in percent for every controller:
// 100 = as the game sends it, 0 = no vibration at all.
namespace Vibration
{
	constexpr int kDefaultPercent = 100;
	constexpr int kMaxPercent = 400;

	// The strength of a store from before the slider, which had three: haptics (factor), Bluetooth haptics
	// (factor on top of it) and rumble (name, for controllers without haptics). A changed haptics or Bluetooth
	// strength wins over the rumble strength.
	inline int FromOldSettings(double haptics, double bt_gain, const QString &rumble)
	{
		bt_gain = qBound(0.1, bt_gain, 4.0);
		if(qRound(haptics * 100.0) == 100 && qRound(bt_gain * 100.0) == 100)
		{
			if(rumble == QLatin1String("Off"))
				return 0;
			if(rumble == QLatin1String("Very weak"))
				return 20;
			if(rumble == QLatin1String("Weak"))
				return 50;
			if(rumble == QLatin1String("Strong"))
				return 200;
			if(rumble == QLatin1String("Very Strong"))
				return 400; // it was 500 %
			return kDefaultPercent;
		}
		return qRound(qBound(0.0, haptics * bt_gain * 100.0, double(kMaxPercent)));
	}

	// Rumble motor level (0-65535) for a haptics level (0-65535), on controllers without haptics
	inline uint16_t RumbleFromHaptics(uint32_t level, int percent)
	{
		const uint32_t v = qMin<uint32_t>(level * static_cast<uint32_t>(percent) / 100, UINT16_MAX);
		// Some controllers shift the value up to 9 bits, so a smaller one would be lost
		return static_cast<uint16_t>(v > 0 && v < (1 << 9) ? (1 << 9) : v);
	}

	// Rumble value (0-255) the game sends itself. ps5_factor: the vibration setting of the PS5
	inline uint8_t GameRumble(uint8_t value, float ps5_factor, int percent)
	{
		return static_cast<uint8_t>(qMin(static_cast<int>(value * ps5_factor) * percent / 100, 255));
	}
}

#endif // CHIAKI_VIBRATION_H

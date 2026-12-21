// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "displayrefresh.h"
#include "picturelogic.h"

#ifdef _WIN32
#include <windows.h>

QString DisplayRefreshMatcher::Apply(void *native_window, unsigned int stream_fps)
{
	if (!native_window || stream_fps == 0)
		return QString();
	HMONITOR mon = MonitorFromWindow(reinterpret_cast<HWND>(native_window), MONITOR_DEFAULTTONEAREST);
	MONITORINFOEXW mi = {};
	mi.cbSize = sizeof(mi);
	if (!mon || !GetMonitorInfoW(mon, &mi))
		return QStringLiteral("[display] refresh match: no monitor info");
	const QString dev = QString::fromWCharArray(mi.szDevice);

	// Called again when the window moves to another monitor: nothing to do if it is still on the one that was
	// checked; otherwise give the old monitor its own mode back and match the new one.
	if (dev == checked_device)
		return QString();
	QString prefix;
	if (Active())
		prefix = Restore() + QStringLiteral("; ");
	checked_device = dev;

	DEVMODEW cur = {};
	cur.dmSize = sizeof(cur);
	if (!EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &cur))
		return prefix + QStringLiteral("[display] refresh match: no current mode");
	const unsigned int cur_hz = cur.dmDisplayFrequency;
	if (RefreshFits(cur_hz, stream_fps))
		return prefix + QStringLiteral("[display] %1 %2x%3@%4 Hz already fits %5 fps").arg(dev).arg(cur.dmPelsWidth)
			.arg(cur.dmPelsHeight).arg(cur_hz).arg(stream_fps);

	// Highest rate that fits the stream at the same resolution and depth, not above the current rate
	// (the current one is what the user picked; going higher could leave the monitor's tested range).
	std::vector<unsigned int> modes;
	DEVMODEW m = {};
	m.dmSize = sizeof(m);
	for (DWORD i = 0; EnumDisplaySettingsW(mi.szDevice, i, &m); i++) {
		if (m.dmPelsWidth != cur.dmPelsWidth || m.dmPelsHeight != cur.dmPelsHeight || m.dmBitsPerPel != cur.dmBitsPerPel)
			continue;
		modes.push_back(m.dmDisplayFrequency);
	}
	const unsigned int best_hz = BestRefreshHz(cur_hz, modes, stream_fps);
	if (best_hz == 0)
		return prefix + QStringLiteral("[display] %1 %2 Hz: no mode that fits %3 fps").arg(dev).arg(cur_hz).arg(stream_fps);

	DEVMODEW want = {};
	want.dmSize = sizeof(want);
	want.dmPelsWidth = cur.dmPelsWidth;
	want.dmPelsHeight = cur.dmPelsHeight;
	want.dmBitsPerPel = cur.dmBitsPerPel;
	want.dmDisplayFrequency = best_hz;
	want.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFREQUENCY;
	const LONG rc = ChangeDisplaySettingsExW(mi.szDevice, &want, nullptr, CDS_FULLSCREEN, nullptr);
	if (rc != DISP_CHANGE_SUCCESSFUL)
		return prefix + QStringLiteral("[display] %1 switch %2 -> %3 Hz failed rc=%4").arg(dev).arg(cur_hz).arg(best_hz).arg(rc);
	device = dev;
	old_hz = cur_hz;
	return prefix + QStringLiteral("[display] %1 %2x%3 switched %4 -> %5 Hz for %6 fps").arg(dev).arg(cur.dmPelsWidth)
		.arg(cur.dmPelsHeight).arg(cur_hz).arg(best_hz).arg(stream_fps);
}

QString DisplayRefreshMatcher::Restore()
{
	checked_device.clear();
	if (!Active())
		return QString();
	std::wstring dev = device.toStdWString();
	// A null mode restores what is stored in the registry, i.e. the user's own setting
	const LONG rc = ChangeDisplaySettingsExW(dev.c_str(), nullptr, nullptr, 0, nullptr);
	const QString line = QStringLiteral("[display] %1 restored to %2 Hz rc=%3").arg(device).arg(old_hz).arg(rc);
	device.clear();
	old_hz = 0;
	return line;
}

#else

QString DisplayRefreshMatcher::Apply(void *, unsigned int) { return QString(); }
QString DisplayRefreshMatcher::Restore() { return QString(); }

#endif

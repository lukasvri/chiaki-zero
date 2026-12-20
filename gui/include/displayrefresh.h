// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Matches the monitor refresh rate to the stream while a session runs.
//
// 60 fps on a 144 Hz display shows frames for 2 or 3 refreshes in turn (2.4 on average), which reads
// as judder, and 30 fps game content on top makes it worse. When the monitor offers a rate that is a
// whole multiple of the stream rate at the same resolution (120 Hz for 60 or 30 fps), the display is
// switched to it for the session and switched back afterwards. The switch is made with
// CDS_FULLSCREEN, so Windows also restores the old mode by itself if the client exits or crashes.
#pragma once

#include <QString>

class DisplayRefreshMatcher
{
public:
	~DisplayRefreshMatcher() { Restore(); }

	// native_window is the HWND on Windows. Returns a line for the log (empty when nothing was done).
	// Call again when the window moves to another monitor: the old one gets its mode back, the new one is matched.
	QString Apply(void *native_window, unsigned int stream_fps);
	// Restores the mode that was active before Apply. Returns a line for the log.
	QString Restore();
	bool Active() const { return !device.isEmpty(); }

private:
	QString device;          // \\.\DISPLAYn that was switched
	QString checked_device;  // monitor the window was on at the last Apply (cleared by Restore)
	unsigned int old_hz = 0;
};

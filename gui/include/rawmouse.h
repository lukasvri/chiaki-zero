// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_RAWMOUSE_H
#define CHIAKI_RAWMOUSE_H

#include <QObject>
#include <QAbstractNativeEventFilter>

class QWindow;
class QTimer;

// Windows Raw Input mouse for mouse aim (Windows only; rawmouse_win.cpp).
//
// Attach(window) installs a native event filter on qApp and subclasses the stream window (the
// QmlMainWindow HWND, decision D1) so it can:
//  - block the Alt key's system menu (WM_SYSCOMMAND / SC_KEYMENU) while keyboard play is on (A3),
//  - see the fake left Ctrl Windows sends with AltGr (IsFakeLeftCtrl),
//  - while captured: register raw mouse input on the window (relative counts, buttons, wheel), hide the
//    cursor (WM_SETCURSOR) and confine it with ClipCursor to the window centre, re-applied on
//    WM_SIZE / WM_MOVE / WM_ACTIVATE / display changes and every 500 ms.
// Capture is released (ClipCursor(nullptr), RIDEV_REMOVE, cursor back where it was) by
// SetCaptured(false), Detach(), the destructor and when the window is deactivated (CaptureLost()).
class RawMouse : public QObject, public QAbstractNativeEventFilter
{
	Q_OBJECT

	public:
		explicit RawMouse(QObject *parent = nullptr);
		~RawMouse() override;

		bool Attach(QWindow *window);
		void Detach();
		bool IsAttached() const { return hwnd != 0; }

		bool SetCaptured(bool captured);
		bool IsCaptured() const { return captured; }

		// Block the system menu of a lone Alt tap (keyboard play uses Alt as a game key)
		void SetBlockAltMenu(bool block) { block_alt_menu = block; }
		bool BlockAltMenu() const { return block_alt_menu; }

		// True when a left Ctrl key press with this timestamp (QKeyEvent::timestamp, = MSG::time) was
		// the fake Ctrl that Windows sends together with AltGr.
		bool IsFakeLeftCtrl(ulong timestamp) const { return fake_lctrl_valid && timestamp == fake_lctrl_time; }

		bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) override;

		// Used by the window procedure hook (rawmouse_win.cpp)
		void ApplyClip();
		void NotifyCaptureLost();

	signals:
		void Motion(int dx, int dy);
		// 0 left, 1 right, 2 middle, 3 x1 (back), 4 x2 (forward)
		void ButtonChanged(int button, bool down);
		// WHEEL_DELTA (120) units, positive = up / right
		void WheelMoved(int delta, bool horizontal);
		void CaptureLost();

	private:
		quintptr hwnd = 0;
		bool captured = false;
		bool block_alt_menu = false;
		bool filter_installed = false;
		bool raw_registered = false;
		bool fake_lctrl_valid = false;
		ulong fake_lctrl_time = 0;
		int saved_cursor_x = 0, saved_cursor_y = 0;
		bool saved_cursor_valid = false;
		bool abs_valid = false;
		int abs_last_x = 0, abs_last_y = 0;
		int wheel_acc = 0, hwheel_acc = 0;
		QTimer *clip_timer = nullptr;

		bool RegisterRaw(bool on);
};

#endif // CHIAKI_RAWMOUSE_H

// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "rawmouse.h"

#include <QCoreApplication>
#include <QTimer>
#include <QWindow>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

// The stream window is subclassed while a RawMouse is attached (one session at a time).
static RawMouse *g_raw_mouse = nullptr;
static HWND g_hwnd = nullptr;
static WNDPROC g_prev_proc = nullptr;

static LRESULT CALLBACK RawMouseWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
	WNDPROC prev = g_prev_proc;
	RawMouse *self = (hwnd == g_hwnd) ? g_raw_mouse : nullptr;
	if(self)
	{
		switch(msg)
		{
			case WM_SYSCOMMAND:
				// A lone Alt tap (lparam 0) would put the window in menu mode and eat the next key; while
				// captured Alt+Space is blocked too.
				if((wparam & 0xfff0) == SC_KEYMENU && self->BlockAltMenu() && (lparam == 0 || self->IsCaptured()))
					return 0;
				break;
			case WM_SETCURSOR:
				if(self->IsCaptured() && LOWORD(lparam) == HTCLIENT)
				{
					SetCursor(nullptr);
					return TRUE;
				}
				break;
			case WM_ACTIVATE:
				if(self->IsCaptured())
				{
					if(LOWORD(wparam) == WA_INACTIVE)
						self->NotifyCaptureLost();
					else
						self->ApplyClip();
				}
				break;
			case WM_SIZE:
			case WM_MOVE:
			case WM_WINDOWPOSCHANGED:
			case WM_DISPLAYCHANGE:
#ifdef WM_DPICHANGED
			case WM_DPICHANGED:
#endif
			{
				const LRESULT r = CallWindowProcW(prev, hwnd, msg, wparam, lparam);
				if(self->IsCaptured())
					self->ApplyClip();
				return r;
			}
			case WM_NCDESTROY:
			{
				// The window goes away before us: unhook and drop the capture
				ClipCursor(nullptr);
				SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(prev));
				g_hwnd = nullptr;
				g_prev_proc = nullptr;
				g_raw_mouse = nullptr;
				return CallWindowProcW(prev, hwnd, msg, wparam, lparam);
			}
			default:
				break;
		}
	}
	return prev ? CallWindowProcW(prev, hwnd, msg, wparam, lparam) : DefWindowProcW(hwnd, msg, wparam, lparam);
}

RawMouse::RawMouse(QObject *parent)
	: QObject(parent)
{
	clip_timer = new QTimer(this);
	clip_timer->setInterval(500);
	connect(clip_timer, &QTimer::timeout, this, [this] {
		if(!captured || !hwnd)
			return;
		if(GetForegroundWindow() != reinterpret_cast<HWND>(hwnd))
		{
			NotifyCaptureLost();
			return;
		}
		ApplyClip();
	});
}

RawMouse::~RawMouse()
{
	Detach();
}

bool RawMouse::Attach(QWindow *window)
{
	if(!window)
		return false;
	const HWND h = reinterpret_cast<HWND>(window->winId());
	if(!h)
		return false;
	if(hwnd == reinterpret_cast<quintptr>(h))
		return true;
	Detach();
	if(g_raw_mouse)
		return false;	// another session still owns the window hook
	if(g_hwnd != h)
	{
		const LONG_PTR prev = SetWindowLongPtrW(h, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(RawMouseWndProc));
		if(!prev)
			return false;
		g_prev_proc = reinterpret_cast<WNDPROC>(prev);
		g_hwnd = h;
	}
	// else: our procedure is still in the window's chain from an earlier session, reuse it
	g_raw_mouse = this;
	hwnd = reinterpret_cast<quintptr>(h);
	if(!filter_installed)
	{
		QCoreApplication::instance()->installNativeEventFilter(this);
		filter_installed = true;
	}
	return true;
}

void RawMouse::Detach()
{
	SetCaptured(false);
	if(filter_installed && QCoreApplication::instance())
	{
		QCoreApplication::instance()->removeNativeEventFilter(this);
		filter_installed = false;
	}
	if(g_raw_mouse == this)
	{
		// Unhook unless somebody subclassed the window after us; then our procedure stays in their
		// chain and passes everything through while no RawMouse owns it.
		if(g_hwnd && GetWindowLongPtrW(g_hwnd, GWLP_WNDPROC) == reinterpret_cast<LONG_PTR>(RawMouseWndProc))
		{
			SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_prev_proc));
			g_hwnd = nullptr;
			g_prev_proc = nullptr;
		}
		g_raw_mouse = nullptr;
	}
	hwnd = 0;
}

bool RawMouse::RegisterRaw(bool on)
{
	if(on == raw_registered)
		return true;
	RAWINPUTDEVICE rid = {};
	rid.usUsagePage = 0x01;	// generic desktop
	rid.usUsage = 0x02;		// mouse
	rid.dwFlags = on ? 0 : RIDEV_REMOVE;
	rid.hwndTarget = on ? reinterpret_cast<HWND>(hwnd) : nullptr;
	if(!RegisterRawInputDevices(&rid, 1, sizeof(rid)))
		return false;
	raw_registered = on;
	return true;
}

void RawMouse::ApplyClip()
{
	if(!captured || !hwnd)
		return;
	const HWND h = reinterpret_cast<HWND>(hwnd);
	RECT client;
	if(!GetClientRect(h, &client))
		return;
	POINT centre = { (client.left + client.right) / 2, (client.top + client.bottom) / 2 };
	ClientToScreen(h, &centre);
	// Keep the (hidden) cursor at the window centre: no Qt mouse moves, and it cannot leave the window
	const RECT clip = { centre.x, centre.y, centre.x + 1, centre.y + 1 };
	ClipCursor(&clip);
}

void RawMouse::NotifyCaptureLost()
{
	if(!captured)
		return;
	// Leave the window procedure first; the owner releases the capture from the event loop
	QMetaObject::invokeMethod(this, [this] {
		if(captured)
			emit CaptureLost();
	}, Qt::QueuedConnection);
}

bool RawMouse::SetCaptured(bool on)
{
	if(on == captured)
		return true;
	if(on)
	{
		if(!hwnd)
			return false;
		if(!RegisterRaw(true))
			return false;
		POINT p;
		saved_cursor_valid = GetCursorPos(&p) != 0;
		saved_cursor_x = p.x;
		saved_cursor_y = p.y;
		abs_valid = false;
		wheel_acc = hwheel_acc = 0;
		captured = true;
		ApplyClip();
		SetCursor(nullptr);
		clip_timer->start();
		return true;
	}
	captured = false;
	clip_timer->stop();
	ClipCursor(nullptr);
	RegisterRaw(false);
	if(hwnd)
	{
		const HWND h = reinterpret_cast<HWND>(hwnd);
		if(saved_cursor_valid)
		{
			// Back where the pointer was when the capture started, if that is still inside the window
			RECT wr;
			POINT p = { saved_cursor_x, saved_cursor_y };
			if(GetWindowRect(h, &wr) && PtInRect(&wr, p))
				SetCursorPos(p.x, p.y);
		}
		// Let Qt put its own cursor back
		SendMessageW(h, WM_SETCURSOR, reinterpret_cast<WPARAM>(h), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
	}
	saved_cursor_valid = false;
	return true;
}

bool RawMouse::nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result)
{
	Q_UNUSED(result);
	if(eventType != "windows_generic_MSG" || !message || !hwnd)
		return false;
	MSG *msg = static_cast<MSG *>(message);
	switch(msg->message)
	{
		case WM_KEYDOWN:
		case WM_SYSKEYDOWN:
		{
			// AltGr = a fake left Ctrl down followed by a right Alt down with the same time stamp
			if(msg->wParam != VK_CONTROL || (msg->lParam & (1 << 24)))
				break;
			MSG next;
			if(PeekMessageW(&next, nullptr, WM_KEYDOWN, WM_SYSKEYDOWN, PM_NOREMOVE)
				&& (next.message == WM_KEYDOWN || next.message == WM_SYSKEYDOWN)
				&& next.wParam == VK_MENU && (next.lParam & (1 << 24)) && next.time == msg->time)
			{
				fake_lctrl_valid = true;
				fake_lctrl_time = msg->time;
			}
			break;
		}
		case WM_INPUT:
		{
			if(!captured)
				break;
			RAWINPUT raw;
			UINT size = sizeof(raw);
			if(GetRawInputData(reinterpret_cast<HRAWINPUT>(msg->lParam), RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) == (UINT)-1)
				break;
			if(raw.header.dwType != RIM_TYPEMOUSE)
				break;
			const RAWMOUSE &m = raw.data.mouse;
			int dx = 0, dy = 0;
			if(m.usFlags & MOUSE_MOVE_ABSOLUTE)
			{
				// Remote desktop / VMs send absolute positions (0..65535)
				const bool virtual_desktop = (m.usFlags & MOUSE_VIRTUAL_DESKTOP) != 0;
				const int w = GetSystemMetrics(virtual_desktop ? SM_CXVIRTUALSCREEN : SM_CXSCREEN);
				const int h = GetSystemMetrics(virtual_desktop ? SM_CYVIRTUALSCREEN : SM_CYSCREEN);
				const int x = static_cast<int>(m.lLastX / 65535.0 * w);
				const int y = static_cast<int>(m.lLastY / 65535.0 * h);
				if(abs_valid)
				{
					dx = x - abs_last_x;
					dy = y - abs_last_y;
				}
				abs_last_x = x;
				abs_last_y = y;
				abs_valid = true;
			}
			else
			{
				dx = m.lLastX;
				dy = m.lLastY;
			}
			if(dx || dy)
				emit Motion(dx, dy);
			const USHORT f = m.usButtonFlags;
			if(f)
			{
				static const USHORT downs[5] = { RI_MOUSE_LEFT_BUTTON_DOWN, RI_MOUSE_RIGHT_BUTTON_DOWN, RI_MOUSE_MIDDLE_BUTTON_DOWN, RI_MOUSE_BUTTON_4_DOWN, RI_MOUSE_BUTTON_5_DOWN };
				static const USHORT ups[5] = { RI_MOUSE_LEFT_BUTTON_UP, RI_MOUSE_RIGHT_BUTTON_UP, RI_MOUSE_MIDDLE_BUTTON_UP, RI_MOUSE_BUTTON_4_UP, RI_MOUSE_BUTTON_5_UP };
				for(int i = 0; i < 5; i++)
				{
					if(f & downs[i])
						emit ButtonChanged(i, true);
					if(f & ups[i])
						emit ButtonChanged(i, false);
				}
				if(f & RI_MOUSE_WHEEL)
					emit WheelMoved(static_cast<SHORT>(m.usButtonData), false);
#ifdef RI_MOUSE_HWHEEL
				if(f & RI_MOUSE_HWHEEL)
					emit WheelMoved(static_cast<SHORT>(m.usButtonData), true);
#endif
			}
			break;
		}
		default:
			break;
	}
	return false;
}

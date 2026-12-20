// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "kbmbindings.h"
#include "settings.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QKeySequence>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace KbmBindings
{

static QString Tr(const char *text)
{
	return QCoreApplication::translate("KbmBindings", text);
}

QStringList Actions()
{
	static const QStringList actions = {
		QStringLiteral("LS_UP"), QStringLiteral("LS_DOWN"), QStringLiteral("LS_LEFT"), QStringLiteral("LS_RIGHT"),
		QStringLiteral("WALK"),
		QStringLiteral("RS_UP"), QStringLiteral("RS_DOWN"), QStringLiteral("RS_LEFT"), QStringLiteral("RS_RIGHT"),
		QStringLiteral("CROSS"), QStringLiteral("CIRCLE"), QStringLiteral("SQUARE"), QStringLiteral("TRIANGLE"),
		QStringLiteral("L1"), QStringLiteral("R1"), QStringLiteral("L2"), QStringLiteral("R2"),
		QStringLiteral("L3"), QStringLiteral("R3"),
		QStringLiteral("DPAD_UP"), QStringLiteral("DPAD_DOWN"), QStringLiteral("DPAD_LEFT"), QStringLiteral("DPAD_RIGHT"),
		QStringLiteral("OPTIONS"), QStringLiteral("CREATE"), QStringLiteral("TOUCHPAD"), QStringLiteral("PS"),
		QStringLiteral("MIC"),
		QStringLiteral("TOUCHPAD_DRAG"), QStringLiteral("CAPTURE_TOGGLE"),
	};
	return actions;
}

bool IsValidAction(const QString &action)
{
	return Actions().contains(action);
}

// ---- physical key codes ---------------------------------------------------------------------------

#if defined(Q_OS_LINUX)
// Qt on xcb, Wayland and eglfs/libinput reports the XKB keycode, which is the evdev code + 8.
static bool LinuxEvdevPlatform()
{
	static const bool evdev = []() {
		const QString p = QGuiApplication::platformName();
		return p == QLatin1String("xcb") || p.startsWith(QLatin1String("wayland"))
			|| p == QLatin1String("eglfs") || p == QLatin1String("linuxfb");
	}();
	return evdev;
}

// evdev (linux/input-event-codes.h) -> set-1. Codes 1..88 are identical (KEY_ESC = 1 ... KEY_F12 = 88);
// the rest are the keys Windows reports with the extended bit (0x100).
static quint32 EvdevToSet1(quint32 evdev)
{
	if(evdev >= 1 && evdev <= 88)
		return evdev == 69 ? 0x145 : evdev; // Num Lock carries the extended bit on Windows
	switch(evdev)
	{
		case 96: return 0x11c;  // keypad Enter
		case 97: return 0x11d;  // right Ctrl
		case 98: return 0x135;  // keypad /
		case 99: return 0x137;  // Print Screen
		case 100: return 0x138; // right Alt (AltGr)
		case 102: return 0x147; // Home
		case 103: return 0x148; // Up
		case 104: return 0x149; // Page Up
		case 105: return 0x14b; // Left
		case 106: return 0x14d; // Right
		case 107: return 0x14f; // End
		case 108: return 0x150; // Down
		case 109: return 0x151; // Page Down
		case 110: return 0x152; // Insert
		case 111: return 0x153; // Delete
		case 119: return 0x45;  // Pause
		case 125: return 0x15b; // left Meta / Windows key
		case 126: return 0x15c; // right Meta
		case 127: return 0x15d; // Menu
		default: return 0;
	}
}
#endif

#if defined(Q_OS_MACOS)
// kVK_* virtual key codes (Carbon HIToolbox/Events.h, positions on the ANSI layout) -> set-1.
static quint32 MacVirtualKeyToSet1(quint32 vk)
{
	switch(vk)
	{
		case 0x00: return 0x1e; // A
		case 0x01: return 0x1f; // S
		case 0x02: return 0x20; // D
		case 0x03: return 0x21; // F
		case 0x04: return 0x23; // H
		case 0x05: return 0x22; // G
		case 0x06: return 0x2c; // Z
		case 0x07: return 0x2d; // X
		case 0x08: return 0x2e; // C
		case 0x09: return 0x2f; // V
		case 0x0a: return 0x56; // ISO section key (left of 1 / next to left Shift)
		case 0x0b: return 0x30; // B
		case 0x0c: return 0x10; // Q
		case 0x0d: return 0x11; // W
		case 0x0e: return 0x12; // E
		case 0x0f: return 0x13; // R
		case 0x10: return 0x15; // Y
		case 0x11: return 0x14; // T
		case 0x12: return 0x02; // 1
		case 0x13: return 0x03; // 2
		case 0x14: return 0x04; // 3
		case 0x15: return 0x05; // 4
		case 0x16: return 0x07; // 6
		case 0x17: return 0x06; // 5
		case 0x18: return 0x0d; // =
		case 0x19: return 0x0a; // 9
		case 0x1a: return 0x08; // 7
		case 0x1b: return 0x0c; // -
		case 0x1c: return 0x09; // 8
		case 0x1d: return 0x0b; // 0
		case 0x1e: return 0x1b; // ]
		case 0x1f: return 0x18; // O
		case 0x20: return 0x16; // U
		case 0x21: return 0x1a; // [
		case 0x22: return 0x17; // I
		case 0x23: return 0x19; // P
		case 0x24: return 0x1c; // Return
		case 0x25: return 0x26; // L
		case 0x26: return 0x24; // J
		case 0x27: return 0x28; // '
		case 0x28: return 0x25; // K
		case 0x29: return 0x27; // ;
		case 0x2a: return 0x2b; // backslash
		case 0x2b: return 0x33; // ,
		case 0x2c: return 0x35; // /
		case 0x2d: return 0x31; // N
		case 0x2e: return 0x32; // M
		case 0x2f: return 0x34; // .
		case 0x30: return 0x0f; // Tab
		case 0x31: return 0x39; // Space
		case 0x32: return 0x29; // `
		case 0x33: return 0x0e; // Delete (Backspace)
		case 0x35: return 0x01; // Escape
		case 0x36: return 0x15c; // right Command
		case 0x37: return 0x15b; // Command
		case 0x38: return 0x2a; // Shift
		case 0x39: return 0x3a; // Caps Lock
		case 0x3a: return 0x38; // Option
		case 0x3b: return 0x1d; // Control
		case 0x3c: return 0x36; // right Shift
		case 0x3d: return 0x138; // right Option
		case 0x3e: return 0x11d; // right Control
		case 0x41: return 0x53; // keypad .
		case 0x43: return 0x37; // keypad *
		case 0x45: return 0x4e; // keypad +
		case 0x4b: return 0x135; // keypad /
		case 0x4c: return 0x11c; // keypad Enter
		case 0x4e: return 0x4a; // keypad -
		case 0x52: return 0x52; // keypad 0
		case 0x53: return 0x4f; // keypad 1
		case 0x54: return 0x50; // keypad 2
		case 0x55: return 0x51; // keypad 3
		case 0x56: return 0x4b; // keypad 4
		case 0x57: return 0x4c; // keypad 5
		case 0x58: return 0x4d; // keypad 6
		case 0x59: return 0x47; // keypad 7
		case 0x5b: return 0x48; // keypad 8
		case 0x5c: return 0x49; // keypad 9
		case 0x60: return 0x3f; // F5
		case 0x61: return 0x40; // F6
		case 0x62: return 0x41; // F7
		case 0x63: return 0x3d; // F3
		case 0x64: return 0x42; // F8
		case 0x65: return 0x43; // F9
		case 0x67: return 0x57; // F11
		case 0x6d: return 0x44; // F10
		case 0x6f: return 0x58; // F12
		case 0x72: return 0x152; // Help / Insert
		case 0x73: return 0x147; // Home
		case 0x74: return 0x149; // Page Up
		case 0x75: return 0x153; // forward Delete
		case 0x76: return 0x3e; // F4
		case 0x77: return 0x14f; // End
		case 0x78: return 0x3c; // F2
		case 0x79: return 0x151; // Page Down
		case 0x7a: return 0x3b; // F1
		case 0x7b: return 0x14b; // Left
		case 0x7c: return 0x14d; // Right
		case 0x7d: return 0x150; // Down
		case 0x7e: return 0x148; // Up
		default: return 0;
	}
}
#endif

bool PhysicalKeysSupported()
{
	// macOS: Qt reports no scan code there (always 0), so key capture cannot tell a real key from a
	// synthesized one yet; hidden until it has been built and tested on a Mac.
#if defined(Q_OS_WIN)
	return true;
#elif defined(Q_OS_LINUX)
	return LinuxEvdevPlatform();
#else
	return false;
#endif
}

bool MouseAimSupported()
{
#if defined(Q_OS_WIN)
	return true;
#elif defined(Q_OS_MACOS)
	// The cursor-warp fallback reads QCursor::pos() right after an asynchronous warp on macOS, which can
	// cancel motion. Off until a relative-pointer backend (CGAssociateMouseAndMouseCursorPosition) exists.
	return false;
#else
	static const bool supported = !QGuiApplication::platformName().startsWith(QLatin1String("wayland"));
	return supported;
#endif
}

int NormaliseScanCode(quint32 native_scan_code)
{
	if(!native_scan_code)
		return 0;
#if defined(Q_OS_WIN)
	return static_cast<int>(native_scan_code);
#elif defined(Q_OS_LINUX)
	if(!LinuxEvdevPlatform() || native_scan_code < 8)
		return -1;
	const quint32 sc = EvdevToSet1(native_scan_code - 8);
	return sc ? static_cast<int>(sc) : -1;
#else
	return -1;
#endif
}

quint32 PhysicalKey(const QKeyEvent *event)
{
	if(!event)
		return 0;
#if defined(Q_OS_WIN)
	return event->nativeScanCode();
#elif defined(Q_OS_LINUX)
	const int sc = NormaliseScanCode(event->nativeScanCode());
	return sc > 0 ? static_cast<quint32>(sc) : 0;
#elif defined(Q_OS_MACOS)
	// No scan code on macOS (Qt always reports 0). kVK_ANSI_A is 0, so tell synthesized keys apart by
	// spontaneous() instead of by a zero virtual key.
	if(!event->spontaneous())
		return 0;
	const quint32 vk = event->nativeVirtualKey();
	switch(event->key())
	{
		// kVK 0 is the A key, so a modifier event that carries no virtual key must not become A.
		// (Qt::Key_Control is Command and Qt::Key_Meta is Control on macOS.)
		case Qt::Key_Shift: return vk ? MacVirtualKeyToSet1(vk) : 0x2a;
		case Qt::Key_Alt: return vk ? MacVirtualKeyToSet1(vk) : 0x38;
		case Qt::Key_Control: return vk ? MacVirtualKeyToSet1(vk) : 0x15b;
		case Qt::Key_Meta: return vk ? MacVirtualKeyToSet1(vk) : 0x1d;
		case Qt::Key_CapsLock: return vk ? MacVirtualKeyToSet1(vk) : 0x3a;
		default: return MacVirtualKeyToSet1(vk);
	}
#else
	return 0;
#endif
}

// ---- input ids ----------------------------------------------------------------------------------

static int KeyScanCode(const QString &inputId, bool *ok)
{
	*ok = false;
	if(!inputId.startsWith(QLatin1String("key:")))
		return 0;
	const int sc = inputId.mid(4).toInt(ok, 0);
	return *ok ? sc : 0;
}

bool IsReservedInput(const QString &inputId)
{
	bool ok = false;
	const int sc = KeyScanCode(inputId, &ok);
	if(ok)
	{
		switch(sc)
		{
			case 0x3b: // F1: stream menu
			case 0x3c: // F2: stats
			case 0x57: // F11: fullscreen
			case 0x15b: // left Windows key
			case 0x15c: // right Windows key
				return true;
			default:
				return sc <= 0;
		}
	}
	if(inputId.startsWith(QLatin1String("qtkey:")))
	{
		const int key = inputId.mid(6).toInt(&ok, 0);
		return !ok || key == Qt::Key_F1 || key == Qt::Key_F2 || key == Qt::Key_F11 || key == Qt::Key_Meta;
	}
	return false;
}

#ifndef Q_OS_WIN
// Names of common set-1 scan codes (US layout) for non-Windows builds.
static QString FallbackScanCodeName(int sc)
{
	static const QMap<int, QString> names = {
		{0x01, "Esc"}, {0x02, "1"}, {0x03, "2"}, {0x04, "3"}, {0x05, "4"}, {0x06, "5"}, {0x07, "6"},
		{0x08, "7"}, {0x09, "8"}, {0x0a, "9"}, {0x0b, "0"}, {0x0c, "-"}, {0x0d, "="}, {0x0e, "Backspace"},
		{0x0f, "Tab"}, {0x10, "Q"}, {0x11, "W"}, {0x12, "E"}, {0x13, "R"}, {0x14, "T"}, {0x15, "Y"},
		{0x16, "U"}, {0x17, "I"}, {0x18, "O"}, {0x19, "P"}, {0x1a, "["}, {0x1b, "]"}, {0x1c, "Enter"},
		{0x1d, "Ctrl"}, {0x1e, "A"}, {0x1f, "S"}, {0x20, "D"}, {0x21, "F"}, {0x22, "G"}, {0x23, "H"},
		{0x24, "J"}, {0x25, "K"}, {0x26, "L"}, {0x27, ";"}, {0x28, "'"}, {0x29, "`"}, {0x2a, "Shift"},
		{0x2b, "\\"}, {0x2c, "Z"}, {0x2d, "X"}, {0x2e, "C"}, {0x2f, "V"}, {0x30, "B"}, {0x31, "N"},
		{0x32, "M"}, {0x33, ","}, {0x34, "."}, {0x35, "/"}, {0x36, "Right Shift"}, {0x38, "Alt"},
		{0x39, "Space"}, {0x3a, "Caps Lock"}, {0x3b, "F1"}, {0x3c, "F2"}, {0x3d, "F3"}, {0x3e, "F4"},
		{0x3f, "F5"}, {0x40, "F6"}, {0x41, "F7"}, {0x42, "F8"}, {0x43, "F9"}, {0x44, "F10"}, {0x57, "F11"},
		{0x58, "F12"}, {0x47, "Num 7"}, {0x48, "Num 8"}, {0x49, "Num 9"}, {0x4a, "Num -"}, {0x4b, "Num 4"},
		{0x4c, "Num 5"}, {0x4d, "Num 6"}, {0x4e, "Num +"}, {0x4f, "Num 1"}, {0x50, "Num 2"}, {0x51, "Num 3"},
		{0x52, "Num 0"}, {0x53, "Num ."}, {0x37, "Num *"}, {0x135, "Num /"}, {0x15b, "Left Meta"},
		{0x15c, "Right Meta"}, {0x11c, "Num Enter"}, {0x11d, "Right Ctrl"},
		{0x138, "Right Alt"}, {0x147, "Home"}, {0x148, "Up"}, {0x149, "Page Up"}, {0x14b, "Left"},
		{0x14d, "Right"}, {0x14f, "End"}, {0x150, "Down"}, {0x151, "Page Down"}, {0x152, "Insert"},
		{0x153, "Delete"},
	};
	return names.value(sc);
}
#endif

static QString ScanCodeName(int sc)
{
	QString name;
#ifdef Q_OS_WIN
	wchar_t buf[64] = {};
	const LONG lparam = ((sc & 0xff) << 16) | ((sc & 0x100) ? (1 << 24) : 0);
	const int n = GetKeyNameTextW(lparam, buf, 63);
	if(n > 0)
		name = QString::fromWCharArray(buf, n);
	// GetKeyNameText calls both Ctrl/Alt/Shift keys the same; tell left and right apart.
	switch(sc)
	{
		case 0x1d: name = Tr("Left Ctrl"); break;
		case 0x11d: name = Tr("Right Ctrl"); break;
		case 0x2a: name = Tr("Left Shift"); break;
		case 0x36: name = Tr("Right Shift"); break;
		case 0x38: name = Tr("Left Alt"); break;
		case 0x138: name = Tr("Right Alt (AltGr)"); break;
		default: break;
	}
#else
	name = FallbackScanCodeName(sc);
#endif
	if(name.isEmpty())
		name = Tr("Key 0x%1").arg(sc, 0, 16);
	else if(name.size() == 1)
		name = name.toUpper();
	return name;
}

QString DisplayName(const QString &inputId)
{
	bool ok = false;
	const int sc = KeyScanCode(inputId, &ok);
	if(ok)
		return ScanCodeName(sc);
	if(inputId.startsWith(QLatin1String("qtkey:")))
	{
		const int key = inputId.mid(6).toInt(&ok, 0);
		if(ok)
		{
			const QString s = QKeySequence(key).toString(QKeySequence::NativeText);
			if(!s.isEmpty())
				return s;
		}
		return inputId;
	}
	if(inputId == QLatin1String("mouse:left")) return Tr("Left mouse button");
	if(inputId == QLatin1String("mouse:right")) return Tr("Right mouse button");
	if(inputId == QLatin1String("mouse:middle")) return Tr("Mouse wheel click");
	if(inputId == QLatin1String("mouse:x1")) return Tr("Mouse back button");
	if(inputId == QLatin1String("mouse:x2")) return Tr("Mouse forward button");
	if(inputId == QLatin1String("wheel:up")) return Tr("Mouse wheel up");
	if(inputId == QLatin1String("wheel:down")) return Tr("Mouse wheel down");
	if(inputId == QLatin1String("wheel:left")) return Tr("Mouse wheel left");
	if(inputId == QLatin1String("wheel:right")) return Tr("Mouse wheel right");
	return inputId;
}

// ---- JSON ----------------------------------------------------------------------------------------

static QString ModeName(Mode mode)
{
	switch(mode)
	{
		case Mode::Toggle: return QStringLiteral("toggle");
		case Mode::Turbo: return QStringLiteral("turbo");
		default: return QStringLiteral("hold");
	}
}

static Mode ModeFromName(const QString &name)
{
	if(name == QLatin1String("toggle"))
		return Mode::Toggle;
	if(name == QLatin1String("turbo"))
		return Mode::Turbo;
	return Mode::Hold;
}

QList<Binding> Parse(const QString &json)
{
	QList<Binding> out;
	const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
	if(!doc.isArray())
		return out;
	const QJsonArray arr = doc.array();
	for(const QJsonValue &v : arr)
	{
		if(!v.isObject())
			continue;
		const QJsonObject o = v.toObject();
		Binding b;
		b.input = o.value(QStringLiteral("input")).toString();
		b.action = o.value(QStringLiteral("action")).toString();
		b.mode = ModeFromName(o.value(QStringLiteral("mode")).toString());
		b.value = qBound(0.0, o.value(QStringLiteral("value")).toDouble(1.0), 1.0);
		if(b.input.isEmpty() || !IsValidAction(b.action) || IsReservedInput(b.input))
			continue;
		out.append(b);
	}
	return out;
}

QString ToJson(const QList<Binding> &bindings)
{
	QJsonArray arr;
	for(const Binding &b : bindings)
	{
		QJsonObject o;
		o.insert(QStringLiteral("input"), b.input);
		o.insert(QStringLiteral("action"), b.action);
		if(b.mode != Mode::Hold)
			o.insert(QStringLiteral("mode"), ModeName(b.mode));
		if(b.value < 0.999)
			o.insert(QStringLiteral("value"), qRound(b.value * 1000.0) / 1000.0);
		arr.append(o);
	}
	return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

// ---- presets -------------------------------------------------------------------------------------

static Binding K(int scancode, const char *action, Mode mode = Mode::Hold, double value = 1.0)
{
	Binding b;
	b.input = QStringLiteral("key:%1").arg(scancode);
	b.action = QString::fromLatin1(action);
	b.mode = mode;
	b.value = value;
	return b;
}

static Binding I(const char *input, const char *action)
{
	Binding b;
	b.input = QString::fromLatin1(input);
	b.action = QString::fromLatin1(action);
	return b;
}

// The built-in default of the old Qt::Key map (Settings::GetControllerMapping without keymap/*).
static QMap<int, Qt::Key> DefaultLegacyKeyMap()
{
	return {
		{CHIAKI_CONTROLLER_BUTTON_CROSS     , Qt::Key::Key_Return},
		{CHIAKI_CONTROLLER_BUTTON_MOON      , Qt::Key::Key_Backspace},
		{CHIAKI_CONTROLLER_BUTTON_BOX       , Qt::Key::Key_Backslash},
		{CHIAKI_CONTROLLER_BUTTON_PYRAMID   , Qt::Key::Key_C},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT , Qt::Key::Key_Left},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT, Qt::Key::Key_Right},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_UP   , Qt::Key::Key_Up},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN , Qt::Key::Key_Down},
		{CHIAKI_CONTROLLER_BUTTON_L1        , Qt::Key::Key_2},
		{CHIAKI_CONTROLLER_BUTTON_R1        , Qt::Key::Key_3},
		{CHIAKI_CONTROLLER_BUTTON_L3        , Qt::Key::Key_5},
		{CHIAKI_CONTROLLER_BUTTON_R3        , Qt::Key::Key_6},
		{CHIAKI_CONTROLLER_BUTTON_OPTIONS   , Qt::Key::Key_O},
		{CHIAKI_CONTROLLER_BUTTON_SHARE     , Qt::Key::Key_F},
		{CHIAKI_CONTROLLER_BUTTON_TOUCHPAD  , Qt::Key::Key_T},
		{CHIAKI_CONTROLLER_BUTTON_PS        , Qt::Key::Key_Escape},
		{CHIAKI_CONTROLLER_ANALOG_BUTTON_L2 , Qt::Key::Key_1},
		{CHIAKI_CONTROLLER_ANALOG_BUTTON_R2 , Qt::Key::Key_4},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_UP)   , Qt::Key::Key_BracketRight},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_DOWN) , Qt::Key::Key_BracketLeft},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_UP)   , Qt::Key::Key_Insert},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_DOWN) , Qt::Key::Key_Delete},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_UP)  , Qt::Key::Key_Equal},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_DOWN), Qt::Key::Key_Minus},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_UP)  , Qt::Key::Key_PageUp},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_DOWN), Qt::Key::Key_PageDown},
	};
}

static QString LegacyAction(int button)
{
	switch(button)
	{
		case CHIAKI_CONTROLLER_BUTTON_CROSS: return QStringLiteral("CROSS");
		case CHIAKI_CONTROLLER_BUTTON_MOON: return QStringLiteral("CIRCLE");
		case CHIAKI_CONTROLLER_BUTTON_BOX: return QStringLiteral("SQUARE");
		case CHIAKI_CONTROLLER_BUTTON_PYRAMID: return QStringLiteral("TRIANGLE");
		case CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT: return QStringLiteral("DPAD_LEFT");
		case CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT: return QStringLiteral("DPAD_RIGHT");
		case CHIAKI_CONTROLLER_BUTTON_DPAD_UP: return QStringLiteral("DPAD_UP");
		case CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN: return QStringLiteral("DPAD_DOWN");
		case CHIAKI_CONTROLLER_BUTTON_L1: return QStringLiteral("L1");
		case CHIAKI_CONTROLLER_BUTTON_R1: return QStringLiteral("R1");
		case CHIAKI_CONTROLLER_BUTTON_L3: return QStringLiteral("L3");
		case CHIAKI_CONTROLLER_BUTTON_R3: return QStringLiteral("R3");
		case CHIAKI_CONTROLLER_BUTTON_OPTIONS: return QStringLiteral("OPTIONS");
		case CHIAKI_CONTROLLER_BUTTON_SHARE: return QStringLiteral("CREATE");
		case CHIAKI_CONTROLLER_BUTTON_TOUCHPAD: return QStringLiteral("TOUCHPAD");
		case CHIAKI_CONTROLLER_BUTTON_PS: return QStringLiteral("PS");
		case CHIAKI_CONTROLLER_ANALOG_BUTTON_L2: return QStringLiteral("L2");
		case CHIAKI_CONTROLLER_ANALOG_BUTTON_R2: return QStringLiteral("R2");
		// X_UP = +x (right), Y_UP = -y (up): see the old StreamSession::HandleKeyboardEvent
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_UP): return QStringLiteral("LS_RIGHT");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_DOWN): return QStringLiteral("LS_LEFT");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_UP): return QStringLiteral("LS_UP");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_DOWN): return QStringLiteral("LS_DOWN");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_UP): return QStringLiteral("RS_RIGHT");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_DOWN): return QStringLiteral("RS_LEFT");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_UP): return QStringLiteral("RS_UP");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_DOWN): return QStringLiteral("RS_DOWN");
		case static_cast<int>(ControllerButtonExt::MISC1): return QStringLiteral("MIC");
		default: return QString();
	}
}

QList<Binding> FromLegacyKeyMap(const QMap<int, Qt::Key> &map)
{
	QList<Binding> out;
	for(auto it = map.cbegin(); it != map.cend(); ++it)
	{
		const QString action = LegacyAction(it.key());
		if(action.isEmpty() || it.value() == 0)
			continue;
		Binding b;
		b.input = QStringLiteral("qtkey:%1").arg(static_cast<int>(it.value()));
		b.action = action;
		if(!IsReservedInput(b.input))
			out.append(b);
	}
	return out;
}

static QList<Binding> GamingPreset()
{
	return {
		// movement (left stick) and walk
		K(0x11, "LS_UP"), K(0x1f, "LS_DOWN"), K(0x1e, "LS_LEFT"), K(0x20, "LS_RIGHT"),
		K(0x38, "WALK"),
		// face buttons
		K(0x39, "CROSS"),
		K(0x2e, "CIRCLE"), K(0x1d, "CIRCLE"),
		K(0x13, "SQUARE"),
		K(0x12, "TRIANGLE"), K(0x21, "TRIANGLE"),
		// shoulders, triggers, sticks
		K(0x10, "L1"), K(0x2d, "R1"), I("mouse:middle", "R1"),
		I("mouse:right", "L2"), I("mouse:left", "R2"),
		K(0x2a, "L3"), K(0x2f, "R3"),
		// system
		K(0x0f, "TOUCHPAD"), K(0x01, "OPTIONS"), K(0x22, "CREATE"), K(0x147, "PS"),
		K(0x15, "MIC"),
		K(0x14, "TOUCHPAD_DRAG"),
		// d-pad
		K(0x02, "DPAD_UP"), K(0x03, "DPAD_RIGHT"), K(0x04, "DPAD_DOWN"), K(0x05, "DPAD_LEFT"),
		I("wheel:up", "DPAD_UP"), I("wheel:down", "DPAD_DOWN"),
	};
}

static QList<Binding> MenuPreset()
{
	return {
		K(0x148, "DPAD_UP"), K(0x150, "DPAD_DOWN"), K(0x14b, "DPAD_LEFT"), K(0x14d, "DPAD_RIGHT"),
		K(0x1c, "CROSS"), K(0x11c, "CROSS"),
		K(0x0e, "CIRCLE"),
		K(0x01, "OPTIONS"),
		K(0x147, "PS"),
	};
}

static QList<Binding> GamingVehicleOverrides()
{
	return {
		K(0x11, "R2"),		// W: accelerate
		K(0x1f, "L2"),		// S: brake / reverse
		K(0x1e, "LS_LEFT"), K(0x20, "LS_RIGHT"),	// A / D: steer
		K(0x39, "R1"),		// Space: handbrake
	};
}

QString DefaultVehicleJson(const QString &preset)
{
	if(preset == QLatin1String("classic") || preset == QLatin1String("menu"))
		return QStringLiteral("[]");
	return ToJson(GamingVehicleOverrides());
}

QString DefaultJson(const QString &preset)
{
	if(preset == QLatin1String("classic"))
		return ToJson(FromLegacyKeyMap(DefaultLegacyKeyMap()));
	if(preset == QLatin1String("menu"))
		return ToJson(MenuPreset());
	return ToJson(GamingPreset());
}

// ---- migration (decision D2) ---------------------------------------------------------------------

bool HasCustomLegacyKeyMap(Settings *settings)
{
	if(!settings)
		return false;
	return settings->GetControllerMapping() != DefaultLegacyKeyMap();
}

bool MigrateLegacy(Settings *settings)
{
	if(!settings)
		return false;
	// Runs once: the first run of this version fixes the preset, and writing it makes the decision
	// permanent. Later the user's own preset choice (KeyboardMousePage: kbmPreset = id, bindings = "")
	// must stick, so an old custom key map is never migrated a second time.
	if(settings->HasKbmPreset())
		return false;
	// An old custom key map becomes the Classic preset with exactly that map (as qtkey ids).
	const QMap<int, Qt::Key> map = settings->GetControllerMapping();
	if(settings->GetKbmBindingsJson().isEmpty() && map != DefaultLegacyKeyMap())
	{
		settings->SetKbmPreset(QStringLiteral("classic"));
		settings->SetKbmBindingsJson(ToJson(FromLegacyKeyMap(map)));
		return true;
	}
	// An install that already has linked consoles existed before keyboard presets, so it keeps the old
	// key layout (Classic); only a fresh install gets Gaming.
	settings->SetKbmPreset(settings->GetRegisteredHosts().isEmpty() ? QStringLiteral("gaming") : QStringLiteral("classic"));
	return true;
}

QString EffectiveJson(Settings *settings)
{
	if(!settings)
		return DefaultJson(QStringLiteral("gaming"));
	MigrateLegacy(settings);
	const QString json = settings->GetKbmBindingsJson();
	if(!json.isEmpty())
		return json;
	return DefaultJson(settings->GetKbmPreset());
}

QString EffectiveVehicleJson(Settings *settings)
{
	if(!settings)
		return DefaultVehicleJson(QStringLiteral("gaming"));
	MigrateLegacy(settings);
	const QString json = settings->GetKbmVehicleBindingsJson();
	if(!json.isEmpty())
		return json;
	return DefaultVehicleJson(settings->GetKbmPreset());
}

}

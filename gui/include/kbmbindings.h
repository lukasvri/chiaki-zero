// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_KBMBINDINGS_H
#define CHIAKI_KBMBINDINGS_H

#include <QString>
#include <QList>
#include <QMap>
#include <QtGlobal>

class Settings;
class QKeyEvent;

// Keyboard & mouse bindings: a physical input -> a DualSense input (or a KB+M modifier).
//
// Input ids (strings, stored in settings/kbm_bindings as a JSON array):
//   "key:<n>"     Windows set-1 scan code as QKeyEvent::nativeScanCode() reports it on Windows (0x100 added
//                 for extended keys, e.g. "key:17" = W, "key:327" = Home). Layout independent. Other
//                 platforms translate their key codes into the same space (PhysicalKey), so stored
//                 bindings mean the same physical key everywhere.
//   "qtkey:<n>"   Qt::Key value (only the Classic preset / migrated old key maps; layout dependent,
//                 exactly what the old keymap/* settings did).
//   "mouse:left|right|middle|x1|x2", "wheel:up|down|left|right"
//
// Actions: CROSS CIRCLE SQUARE TRIANGLE DPAD_UP DPAD_DOWN DPAD_LEFT DPAD_RIGHT L1 R1 L2 R2 L3 R3
//          OPTIONS CREATE TOUCHPAD PS MIC LS_UP LS_DOWN LS_LEFT LS_RIGHT RS_UP RS_DOWN RS_LEFT RS_RIGHT
//          WALK (scales the left stick by kbmWalkScale while held), TOUCHPAD_DRAG (while held the
//          mouse moves a finger on the touchpad), CAPTURE_TOGGLE (capture / release the mouse).
//
// JSON entry: {"input": "key:17", "action": "LS_UP", "mode": "hold"|"toggle"|"turbo", "value": 1.0}
// ("mode" defaults to hold, "value" (0..1, analog strength for L2/R2/stick directions) to 1).
namespace KbmBindings
{
	enum class Mode { Hold, Toggle, Turbo };

	struct Binding
	{
		QString input;
		QString action;
		Mode mode = Mode::Hold;
		double value = 1.0;
	};

	// The physical key of a key event as a "key:<n>" code (Windows set-1, see above). Windows: the native
	// scan code unchanged. Linux (xcb, Wayland, eglfs/libinput): the evdev code (native - 8) translated.
	// macOS: the kVK_* virtual key code translated. 0 = no physical code (synthesized event, or a key
	// without a translation): callers then fall back to "qtkey:" ids.
	quint32 PhysicalKey(const QKeyEvent *event);
	// The scan-code-only form, for QML (its KeyEvent has nativeScanCode but no nativeVirtualKey).
	// 0 stays 0 (synthesized key). Returns -1 when the platform has no usable scan code (macOS, unknown
	// platforms) or the key has no translation: QML then uses "qtkey:" ids.
	int NormaliseScanCode(quint32 native_scan_code);
	// True where key ids are normalised to the set-1 space (Windows, Linux, macOS).
	bool PhysicalKeysSupported();
	// True where mouse aim can capture the pointer: Windows (Raw Input), X11 and macOS (cursor warp).
	// False on Wayland, where a client cannot warp the pointer (relative-pointer support is not built).
	bool MouseAimSupported();

	// Human readable name of an input id (shown in the UI), e.g. "W", "Left Shift", "Left mouse button".
	// Keys use the name of the physical key in the current keyboard layout (GetKeyNameText).
	QString DisplayName(const QString &inputId);
	// JSON array of bindings for a preset: "gaming" (default), "classic" (the old default key map),
	// "menu". Anything else ("custom", unknown) returns the gaming preset.
	QString DefaultJson(const QString &preset);

	// All action ids, in UI order.
	QStringList Actions();
	bool IsValidAction(const QString &action);
	// Inputs that can never be bound: F1 (stream menu), F2 (stats), F11 (fullscreen), the Windows keys.
	// (The Ctrl+S/Z/M/O/Q and Ctrl+Alt combos are reserved as combos; their single keys stay bindable.)
	bool IsReservedInput(const QString &inputId);

	QList<Binding> Parse(const QString &json);
	QString ToJson(const QList<Binding> &bindings);

	// The old Qt::Key map (Settings::GetControllerMapping: chiaki button -> Qt::Key) as bindings.
	QList<Binding> FromLegacyKeyMap(const QMap<int, Qt::Key> &map);
	// True when the old keymap/* settings differ from the built-in default key map.
	bool HasCustomLegacyKeyMap(Settings *settings);
	// Decision D2, once (only while settings/kbm_preset is not stored yet): an old custom key map becomes
	// preset "classic" with that map (as qtkey ids); otherwise the preset is "classic" when consoles are
	// already linked (existing install) and "gaming" for a fresh install. Later preset choices are never
	// overridden. Returns true when it wrote something.
	bool MigrateLegacy(Settings *settings);
	// The bindings a session uses: kbm_bindings if set, else the preset's defaults (after MigrateLegacy).
	QString EffectiveJson(Settings *settings);

	// Vehicle layer (sparse overrides on top of the bindings; inputs without an override fall through).
	// Gaming / Custom: W = R2, S = L2, A / D = left stick left / right, Space = R1 (handbrake). Classic /
	// Menu: none (the layer and its toggle key are off).
	QString DefaultVehicleJson(const QString &preset);
	// settings/kbm_vehicle_bindings if set ("[]" = no overrides), else DefaultVehicleJson(preset).
	QString EffectiveVehicleJson(Settings *settings);
	// The default input that switches between on foot and vehicle: Caps Lock.
	inline QString DefaultVehicleToggleInput() { return QStringLiteral("key:58"); }
}

#endif // CHIAKI_KBMBINDINGS_H

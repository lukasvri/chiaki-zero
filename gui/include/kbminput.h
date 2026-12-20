// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_KBMINPUT_H
#define CHIAKI_KBMINPUT_H

#include "kbmbindings.h"

#include <chiaki/controller.h>
#include <chiaki/log.h>

#include <QObject>
#include <QHash>
#include <QList>
#include <QElapsedTimer>

class QKeyEvent;
class QTimer;

// Keyboard & mouse settings a session uses (read on the GUI thread; see StreamSession::ReloadInputSettings).
struct KbmConfig
{
	bool keyboard_enabled = false;		// "Play with keyboard and mouse" (settings/keyboard_enabled)
	QString preset = QStringLiteral("gaming");
	QString bindings_json;				// effective bindings (KbmBindings::EffectiveJson)
	bool mouse_aim_enabled = true;		// settings/mouse_aim
	double sensitivity = 1.0;			// 0.1 - 10.0
	double y_ratio = 1.0;				// 0.25 - 4.0
	bool invert_y = false;
	double curve = 1.0;					// 0.5 - 2.0 (1 = linear, > 1 = accelerated)
	double boost = 0.0;					// 0 - 2: flick boost above half speed (0 = off)
	double anti_deadzone = 0.15;		// 0 - 0.5
	double smoothing_ms = 8.0;			// 0 - 20: mouse speed measured over at least this time (0 = per tick)
	bool auto_capture = true;			// capture the mouse on a click in the picture
	double walk_scale = 0.5;			// left stick scale while WALK is held
	// Vehicle layer: sparse overrides on top of the bindings (KbmBindings::EffectiveVehicleJson)
	QString vehicle_json;
	QString vehicle_toggle_input = QStringLiteral("key:58");	// Caps Lock; empty = no toggle key
	bool vehicle_auto_switch = false;	// the Triangle-bound input also switches the layer

	// Mouse aim only exists with the presets that bind the mouse (gaming / custom), and where the
	// pointer can be captured (KbmBindings::MouseAimSupported: not on Wayland).
	bool MouseAimAvailable() const
	{
		return KbmBindings::MouseAimSupported() && keyboard_enabled && mouse_aim_enabled
			&& (preset == QLatin1String("gaming") || preset == QLatin1String("custom"));
	}
};

// Keyboard & mouse -> DualSense state for a stream session.
//
// - Bindings (KbmBindings) are looked up by scan code ("key:<n>") and by Qt key ("qtkey:<n>", Classic);
//   held inputs are tracked by scan code so a release always undoes its press (no stuck keys when the
//   modifiers or the layout change the Qt key in between). Auto-repeat is ignored.
// - Stick directions use a last-input-wins stack per axis: holding D, pressing A and releasing A goes
//   back to D instead of centring the stick.
// - Mouse aim: raw counts -> velocity (counts/s, measured from report to report over at least
//   smoothing_ms (default 8 ms), held for max(12 ms, 1.5 x the report interval), then 0)
//   -> right stick on a 4 ms timer: full deflection at 2400 counts/s (9.6 counts per 4 ms tick) x
//   sensitivity, Y x y_ratio (inverted if invert_y), flick boost above half speed, radial curve
//   |v|^curve on [0,1], anti-deadzone adz + (1 - adz) * |v|. The timer stops when the mouse is idle.
// - Layers: "on foot" (the bindings) and "vehicle" (sparse overrides; inputs without an override fall
//   through). The toggle input (Caps Lock by default) or, optionally, the Triangle-bound input switches
//   the layer. Held inputs are re-mapped to the new layer at once, so nothing stays pressed; a toggle
//   that is on stays on only while its input still reaches it in the new layer (so it can be switched
//   off again), otherwise the switch turns it off.
// Everything runs on the GUI thread; StateChanged() asks the session to send the merged state.
class KbmInput : public QObject
{
	Q_OBJECT

	public:
		// Compiled form of a binding's action (see kbminput.cpp)
		struct ActionInfo
		{
			int kind = 0;
			uint32_t mask = 0;
			double sign = 1.0;
		};

		explicit KbmInput(ChiakiLog *log, QObject *parent = nullptr);
		~KbmInput() override;

		void SetConfig(const KbmConfig &config);
		const KbmConfig &Config() const { return config; }
		bool MouseAimAvailable() const { return config.MouseAimAvailable(); }

		// Keyboard event from the stream window. Returns true when it was bound (or swallowed by the
		// release combo / the AltGr fake Ctrl). fake_left_ctrl: the native filter saw this LCtrl press
		// as the fake Ctrl Windows sends with AltGr.
		bool HandleKey(QKeyEvent *event, bool fake_left_ctrl = false);
		// "mouse:left|right|middle|x1|x2" from raw input (or Qt while captured on other platforms).
		bool HandleMouseButton(const QString &input, bool down);
		// Wheel notches (positive = up / right). Each notch is a short press of the bound input.
		bool HandleWheel(int notches_y, int notches_x);
		// Relative mouse counts (raw input). Drives the right stick, or the touchpad while TOUCHPAD_DRAG.
		void HandleMouseMotion(int dx, int dy);

		// Mouse capture state (the session owns the capture; the release combo is only active while captured).
		void SetCaptured(bool captured);
		// Release every held input (keys, mouse buttons, wheel pulses), toggles and turbo, centre the mouse
		// stick and stop the timers. notify: emit StateChanged() if anything changed.
		// Returns true when something was held / toggled / moving.
		bool ReleaseAll(bool notify = true);
		// Release only the mouse inputs (buttons, wheel, aim, touchpad drag): used when the capture ends.
		void ReleaseMouse(bool notify = true);

		// Stick shaping of mouse aim (also used by the tests): v = mouse speed / full-deflection speed
		// (signed, per axis, Y already scaled). Returns the stick position in [-1, 1] per axis.
		static void ShapeAim(const KbmConfig &config, double vx, double vy, double *out_x, double *out_y);

		// Merge into a state built from the controllers: buttons / triggers / sticks are OR-ed like the
		// other sources; the mouse right stick overrides the right stick while the mouse is in use
		// (non-zero, or moved within the last 150 ms) so the controller and the mouse do not fight.
		void OrInto(ChiakiControllerState *state);
		void ApplyMouseAim(ChiakiControllerState *state);

		bool KeyUsedThisSession() const { return key_used; }
		// A Ctrl key (left / right scancode or the Qt key) has a binding.
		bool CtrlBound() const
		{
			for(const auto *m : { &by_input, &by_input_vehicle })
			{
				if(m->contains(QStringLiteral("key:29")) || m->contains(QStringLiteral("key:285"))
					|| m->contains(QStringLiteral("qtkey:%1").arg(int(Qt::Key_Control))))
					return true;
			}
			return false;
		}
		bool IsActive() const { return active; }

		// Binding layers
		enum Layer { LayerOnFoot = 0, LayerVehicle = 1 };
		int CurrentLayer() const { return layer; }
		bool VehicleLayerAvailable() const { return config.keyboard_enabled && vehicle_count > 0; }
		// Switch the layer (the vehicle layer only when it has bindings). Held inputs move to the new
		// layer's bindings at once. reason: for the log.
		void SetLayer(int layer, const char *reason = "api");

	signals:
		void StateChanged();
		void MicToggleRequested();
		void CaptureToggleRequested();
		void ReleaseComboPressed();
		void ActiveChanged();
		void LayerChanged();

	private:
		struct HeldInput
		{
			QList<int> bindings;		// indices into `bindings` that are held (hold / turbo / drag / walk)
			QStringList inputs;			// input ids, to look the bindings up again after a layer switch
			quint64 order = 0;			// press order (layer switch keeps last-input-wins)
			ulong timestamp = 0;
			bool suppressed = false;	// swallowed (fake Ctrl, release combo, layer toggle): no bindings
			bool pinned = false;		// keeps its bindings across the layer switch it triggers (auto-switch)
		};

		ChiakiLog *log;
		KbmConfig config;
		QList<KbmBindings::Binding> bindings;	// on-foot bindings, then the vehicle overrides
		QList<ActionInfo> compiled;		// parallel to `bindings`
		QHash<QString, QList<int>> by_input;			// on-foot layer
		QHash<QString, QList<int>> by_input_vehicle;	// vehicle overrides
		int vehicle_count = 0;
		int layer = LayerOnFoot;

		QHash<quint32, HeldInput> held;	// key: scan code (0x10000000|qtkey for synthetic, 0x20000000|n for mouse)
		QHash<int, int> hold_count;			// binding index -> number of held inputs (hold / turbo / drag / walk)
		QHash<int, quint64> hold_seq;		// binding index -> activation order (hold / turbo)
		QHash<int, quint64> toggled;		// binding index -> toggle-on order
		QHash<int, QStringList> toggle_inputs;	// binding index -> input ids that switched the toggle on
		quint64 seq = 0;
		quint64 press_seq = 0;
		bool turbo_phase = true;
		QTimer *turbo_timer;

		// wheel pulses
		struct WheelPulse { int pending = 0; bool down = false; };
		QHash<QString, WheelPulse> wheel;
		QTimer *wheel_timer;

		ChiakiControllerState key_state;	// buttons, triggers, key sticks, drag touch
		bool captured = false;
		bool key_used = false;

		// touchpad drag
		int8_t drag_touch_id = -1;
		float drag_x = 0, drag_y = 0;

		// mouse aim
		QElapsedTimer clock;
		QTimer *aim_timer;
		struct AimReport { qint64 t; int dx; int dy; };
		QList<AimReport> reports;			// raw reports of the current movement (last 100 ms)
		int reports_used = 0;				// reports already turned into a velocity (from the front)
		qint64 last_report_ns = 0;
		qint64 last_motion_ns = 0;
		double report_interval_ns = 8e6;
		qint64 move_gap_ns = 0;				// pause before the first report of the movement (0: none)
		qint64 acc_dx = 0, acc_dy = 0;		// counts not yet turned into a velocity
		double rate_x = 0, rate_y = 0;		// counts per second
		qint64 last_rate_ns = 0;			// last velocity computed from new reports
		qint64 test_now_ns = -1;			// tests: fixed clock (>= 0)
		int16_t mouse_rx = 0, mouse_ry = 0;

		// kbmActive
		QTimer *active_timer;
		qint64 last_activity_ns = 0;
		bool active = false;

		double HoldWindowNs() const;
		qint64 NowNs() const { return test_now_ns >= 0 ? test_now_ns : clock.nsecsElapsed(); }
		static quint32 KeyTrackId(QKeyEvent *event);
		QList<int> Lookup(const QStringList &inputs) const;
		bool IsBound(const QStringList &inputs) const { return !Lookup(inputs).isEmpty(); }
		bool IsVehicleToggle(const QStringList &inputs) const;
		bool PressBinding(int idx, bool first_press);
		void RemapHeld();
		void Activate(quint32 track_id, const QStringList &inputs, ulong timestamp);
		void Deactivate(quint32 track_id);
		void ReleaseHeld(HeldInput &h);
		void Recompute();
		void Changed();
		void AimTick();
		void StopAim();
		void WheelTick();
		void MarkActivity();
		bool ActionActive(int index) const;
		void StartDrag();
		void StopDrag();
};

#endif // CHIAKI_KBMINPUT_H

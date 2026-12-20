// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "kbminput.h"

#include <QKeyEvent>
#include <QTimer>
#include <QtMath>

#include <algorithm>
#include <cmath>

// Mouse aim constants
// Full stick deflection at 2400 counts/s at sensitivity 1.0 (9.6 counts per 4 ms tick): 1.5 in/s with a
// 1600 DPI mouse, 3 in/s at 800 DPI. (Before: 6000 counts/s, which needed far too much hand movement for
// a fast turn.)
static const double AIM_FULL_COUNTS_PER_SEC = 2400.0;
static const int AIM_TICK_MS = 4;
static const qint64 AIM_MIN_WINDOW_NS = 12000000;		// hold a velocity at least 12 ms between reports
static const qint64 AIM_SLOW_GAP_MAX_NS = 50000000;	// a lone count after a pause: speed = 1 count per pause (up to 50 ms)
static const qint64 AIM_MIN_UPDATE_NS = 2000000;		// with smoothing a report updates the stick at once, at most every 2 ms
static const qint64 AIM_OVERRIDE_NS = 150000000;		// mouse owns the right stick 150 ms after it moved
static const qint64 ACTIVE_NS = 2000000000;				// kbmActive: input within the last 2 s
static const int TURBO_MS = 40;
static const int WHEEL_PULSE_MS = 45;
static const float DRAG_COUNTS_SCALE = 2.0f;			// touchpad units per mouse count (x sensitivity)
static const float TOUCHPAD_W = 1919.0f;
static const float TOUCHPAD_H = 1079.0f;

static const quint32 TRACK_QTKEY = 0x10000000;
static const quint32 TRACK_MOUSE = 0x20000000;
static const quint32 TRACK_WHEEL = 0x30000000;
static const quint32 TRACK_KIND_MASK = 0xf0000000;

namespace
{
	enum class Kind { Button, L2, R2, LsX, LsY, RsX, RsY, Walk, Drag, Mic, Capture };
	struct Compiled
	{
		Kind kind = Kind::Button;
		uint32_t mask = 0;
		double sign = 1.0;
	};

	Kind KindOf(const KbmInput::ActionInfo &a) { return static_cast<Kind>(a.kind); }

	Compiled Compile(const QString &a)
	{
		static const QHash<QString, Compiled> table = [] {
			QHash<QString, Compiled> t;
			auto btn = [&t](const char *name, uint32_t mask) { Compiled c; c.kind = Kind::Button; c.mask = mask; t.insert(QString::fromLatin1(name), c); };
			auto axis = [&t](const char *name, Kind kind, double sign) { Compiled c; c.kind = kind; c.sign = sign; t.insert(QString::fromLatin1(name), c); };
			auto other = [&t](const char *name, Kind kind) { Compiled c; c.kind = kind; t.insert(QString::fromLatin1(name), c); };
			btn("CROSS", CHIAKI_CONTROLLER_BUTTON_CROSS);
			btn("CIRCLE", CHIAKI_CONTROLLER_BUTTON_MOON);
			btn("SQUARE", CHIAKI_CONTROLLER_BUTTON_BOX);
			btn("TRIANGLE", CHIAKI_CONTROLLER_BUTTON_PYRAMID);
			btn("DPAD_UP", CHIAKI_CONTROLLER_BUTTON_DPAD_UP);
			btn("DPAD_DOWN", CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN);
			btn("DPAD_LEFT", CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT);
			btn("DPAD_RIGHT", CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT);
			btn("L1", CHIAKI_CONTROLLER_BUTTON_L1);
			btn("R1", CHIAKI_CONTROLLER_BUTTON_R1);
			btn("L3", CHIAKI_CONTROLLER_BUTTON_L3);
			btn("R3", CHIAKI_CONTROLLER_BUTTON_R3);
			btn("OPTIONS", CHIAKI_CONTROLLER_BUTTON_OPTIONS);
			btn("CREATE", CHIAKI_CONTROLLER_BUTTON_SHARE);
			btn("TOUCHPAD", CHIAKI_CONTROLLER_BUTTON_TOUCHPAD);
			btn("PS", CHIAKI_CONTROLLER_BUTTON_PS);
			other("L2", Kind::L2);
			other("R2", Kind::R2);
			axis("LS_UP", Kind::LsY, -1.0);
			axis("LS_DOWN", Kind::LsY, 1.0);
			axis("LS_LEFT", Kind::LsX, -1.0);
			axis("LS_RIGHT", Kind::LsX, 1.0);
			axis("RS_UP", Kind::RsY, -1.0);
			axis("RS_DOWN", Kind::RsY, 1.0);
			axis("RS_LEFT", Kind::RsX, -1.0);
			axis("RS_RIGHT", Kind::RsX, 1.0);
			other("WALK", Kind::Walk);
			other("TOUCHPAD_DRAG", Kind::Drag);
			other("MIC", Kind::Mic);
			other("CAPTURE_TOGGLE", Kind::Capture);
			return t;
		}();
		return table.value(a);
	}

	int16_t ToAxis(double v)
	{
		return static_cast<int16_t>(qBound(-32767.0, std::round(v * 32767.0), 32767.0));
	}

	QString AxisText(int16_t v)
	{
		if(v >= 32767)
			return QStringLiteral("+max");
		if(v <= -32767)
			return QStringLiteral("-max");
		return QString::number(v);
	}
}

KbmInput::KbmInput(ChiakiLog *log, QObject *parent)
	: QObject(parent),
	log(log)
{
	chiaki_controller_state_set_idle(&key_state);
	clock.start();

	turbo_timer = new QTimer(this);
	turbo_timer->setTimerType(Qt::PreciseTimer);
	turbo_timer->setInterval(TURBO_MS);
	connect(turbo_timer, &QTimer::timeout, this, [this] {
		bool any = false;
		for(auto it = hold_seq.cbegin(); it != hold_seq.cend(); ++it)
		{
			if(bindings.value(it.key()).mode == KbmBindings::Mode::Turbo)
			{
				any = true;
				break;
			}
		}
		if(!any)
		{
			turbo_timer->stop();
			turbo_phase = true;
			return;
		}
		turbo_phase = !turbo_phase;
		Recompute();
		Changed();
	});

	wheel_timer = new QTimer(this);
	wheel_timer->setTimerType(Qt::PreciseTimer);
	wheel_timer->setInterval(WHEEL_PULSE_MS);
	connect(wheel_timer, &QTimer::timeout, this, &KbmInput::WheelTick);

	aim_timer = new QTimer(this);
	aim_timer->setTimerType(Qt::PreciseTimer);
	aim_timer->setInterval(AIM_TICK_MS);
	connect(aim_timer, &QTimer::timeout, this, &KbmInput::AimTick);

	active_timer = new QTimer(this);
	active_timer->setInterval(500);
	connect(active_timer, &QTimer::timeout, this, [this] {
		if(clock.nsecsElapsed() - last_activity_ns < ACTIVE_NS || !held.isEmpty())
			return;
		active_timer->stop();
		active = false;
		emit ActiveChanged();
	});
}

KbmInput::~KbmInput()
{
}

void KbmInput::SetConfig(const KbmConfig &c)
{
	const bool rebind = c.bindings_json != config.bindings_json || c.vehicle_json != config.vehicle_json
		|| c.keyboard_enabled != config.keyboard_enabled || c.preset != config.preset || bindings.isEmpty();
	const bool aim_lost = config.MouseAimAvailable() && !c.MouseAimAvailable();
	config = c;
	if(rebind)
	{
		ReleaseAll(false);
		bindings = KbmBindings::Parse(config.bindings_json);
		const int base_count = bindings.size();
		const QList<KbmBindings::Binding> vehicle = KbmBindings::Parse(config.vehicle_json);
		bindings += vehicle;
		vehicle_count = vehicle.size();
		by_input.clear();
		by_input_vehicle.clear();
		compiled.clear();
		compiled.reserve(bindings.size());
		for(int i = 0; i < bindings.size(); i++)
		{
			(i < base_count ? by_input : by_input_vehicle)[bindings[i].input].append(i);
			const Compiled cc = Compile(bindings[i].action);
			ActionInfo info;
			info.kind = static_cast<int>(cc.kind);
			info.mask = cc.mask;
			info.sign = cc.sign;
			compiled.append(info);
		}
		CHIAKI_LOGI(log, "[kbm] %d bindings (preset %s), %d vehicle overrides, keyboard %s, mouse aim %s",
			base_count, qPrintable(config.preset), vehicle_count, config.keyboard_enabled ? "on" : "off",
			config.MouseAimAvailable() ? "on" : "off");
	}
	else if(aim_lost)
		ReleaseMouse(false);
	if(layer == LayerVehicle && !VehicleLayerAvailable())
	{
		layer = LayerOnFoot;
		CHIAKI_LOGI(log, "[kbm] on-foot controls (vehicle layer has no bindings)");
		emit LayerChanged();
	}
	Recompute();
	Changed();
}

quint32 KbmInput::KeyTrackId(QKeyEvent *event)
{
	// Set-1 code on every platform (Windows: the native scan code unchanged), see KbmBindings::PhysicalKey.
	const quint32 sc = KbmBindings::PhysicalKey(event);
	if(sc)
		return sc & 0xffff;
	return TRACK_QTKEY | (static_cast<quint32>(event->key()) & 0x0fffffff);
}

bool KbmInput::HandleKey(QKeyEvent *event, bool fake_left_ctrl)
{
	const quint32 sc = KbmBindings::PhysicalKey(event);
	const quint32 id = KeyTrackId(event);
	const bool press = event->type() == QEvent::KeyPress;

	if(event->isAutoRepeat())
		return held.contains(id);

	if(!press)
	{
		if(!held.contains(id))
			return false;
		Deactivate(id);
		return true;
	}

	if(held.contains(id))
		return true;	// press without its release (missed while the window was inactive)

	// AltGr: Windows sends a fake left Ctrl right before the right Alt. It is not a game key and must
	// not count for the release combo.
	if(sc == 0x1d && fake_left_ctrl)
	{
		HeldInput h;
		h.timestamp = event->timestamp();
		h.suppressed = true;
		held.insert(id, h);
		CHIAKI_LOGD(log, "[kbm] ignoring the left Ctrl that comes with AltGr");
		return true;
	}
	if(sc == 0x138)
	{
		auto it = held.find(0x1d);
		if(it != held.end() && !it->suppressed && qAbs(static_cast<qint64>(event->timestamp()) - static_cast<qint64>(it->timestamp)) <= 2)
		{
			ReleaseHeld(*it);
			it->suppressed = true;
			Recompute();
			Changed();
			CHIAKI_LOGD(log, "[kbm] left Ctrl came with AltGr, undone");
		}
	}

	// Release combo (decision A3): LEFT Ctrl (0x1d) + LEFT Alt (0x38, not extended) while captured.
	if(captured && (sc == 0x1d || sc == 0x38))
	{
		const quint32 other = sc == 0x1d ? 0x38 : 0x1d;
		auto it = held.find(other);
		if(it != held.end() && !it->suppressed)
		{
			ReleaseHeld(*it);
			it->suppressed = true;
			HeldInput h;
			h.timestamp = event->timestamp();
			h.suppressed = true;
			held.insert(id, h);
			Recompute();
			Changed();
			emit ReleaseComboPressed();
			return true;
		}
	}

	QStringList inputs;
	if(sc)
		inputs.append(QStringLiteral("key:%1").arg(sc));
	if(event->key() && event->key() != Qt::Key_unknown)
		inputs.append(QStringLiteral("qtkey:%1").arg(event->key()));
	const bool toggle = IsVehicleToggle(inputs);
	if(!toggle && !IsBound(inputs))
		return false;
	if(!key_used)
	{
		key_used = true;
		CHIAKI_LOGI(log, "[kbm] keyboard play in use");
	}
	if(toggle)
	{
		// The layer toggle (Caps Lock by default) is not a game key; its release is swallowed too
		HeldInput h;
		h.timestamp = event->timestamp();
		h.suppressed = true;
		held.insert(id, h);
		MarkActivity();
		SetLayer(layer == LayerVehicle ? LayerOnFoot : LayerVehicle, "toggle key");
		return true;
	}
	Activate(id, inputs, event->timestamp());
	return true;
}

QList<int> KbmInput::Lookup(const QStringList &inputs) const
{
	// Vehicle layer: an input with an override uses only the override (also when the same physical key
	// has another id, e.g. its Qt key, in the on-foot layer); everything else falls through.
	QList<int> out;
	auto collect = [&out, &inputs](const QHash<QString, QList<int>> &map) {
		for(const QString &in : inputs)
		{
			for(int idx : map.value(in))
			{
				if(!out.contains(idx))
					out.append(idx);
			}
		}
	};
	if(layer == LayerVehicle)
	{
		collect(by_input_vehicle);
		if(!out.isEmpty())
			return out;
	}
	collect(by_input);
	return out;
}

bool KbmInput::IsVehicleToggle(const QStringList &inputs) const
{
	return VehicleLayerAvailable() && !config.vehicle_toggle_input.isEmpty() && inputs.contains(config.vehicle_toggle_input);
}

void KbmInput::SetLayer(int new_layer, const char *reason)
{
	if(new_layer != LayerOnFoot && new_layer != LayerVehicle)
		return;
	if(new_layer == LayerVehicle && !VehicleLayerAvailable())
		return;
	if(new_layer == layer)
		return;
	layer = new_layer;
	RemapHeld();
	Recompute();
	CHIAKI_LOGI(log, "[kbm] %s controls (%s)", layer == LayerVehicle ? "vehicle" : "on-foot", reason);
	Changed();
	emit LayerChanged();
}

void KbmInput::RemapHeld()
{
	// Inputs held across a layer switch take the new layer's bindings at once (W held while entering a
	// car becomes R2; R2 from W ends when the layer goes back to on foot), in press order so the newest
	// stick direction still wins. One-shot actions and toggles are not triggered again.
	QList<HeldInput *> list;
	for(auto it = held.begin(); it != held.end(); ++it)
	{
		if(it->suppressed || it->pinned || it->inputs.isEmpty() || (it.key() & TRACK_KIND_MASK) == TRACK_WHEEL)
			continue;
		list.append(&it.value());
	}
	std::sort(list.begin(), list.end(), [](const HeldInput *a, const HeldInput *b) { return a->order < b->order; });
	for(HeldInput *h : std::as_const(list))
		ReleaseHeld(*h);
	for(HeldInput *h : std::as_const(list))
	{
		for(int idx : Lookup(h->inputs))
		{
			if(PressBinding(idx, false))
				h->bindings.append(idx);
		}
	}
	// A toggle that is on stays on only while its input still reaches it: a vehicle toggle (e.g. W = R2
	// as toggle) would otherwise stay held on foot, where W is forward and cannot switch it off.
	for(auto it = toggled.begin(); it != toggled.end();)
	{
		const QStringList inputs = toggle_inputs.value(it.key(), QStringList{ bindings.value(it.key()).input });
		if(Lookup(inputs).contains(it.key()))
		{
			++it;
			continue;
		}
		CHIAKI_LOGI(log, "[kbm] layer switch: toggle %s (%s) switched off",
			qPrintable(bindings.value(it.key()).action), qPrintable(bindings.value(it.key()).input));
		toggle_inputs.remove(it.key());
		it = toggled.erase(it);
	}
}

static int MouseButtonIndex(const QString &input)
{
	static const QStringList names = { QStringLiteral("mouse:left"), QStringLiteral("mouse:right"),
		QStringLiteral("mouse:middle"), QStringLiteral("mouse:x1"), QStringLiteral("mouse:x2") };
	return names.indexOf(input);
}

bool KbmInput::HandleMouseButton(const QString &input, bool down)
{
	const int n = MouseButtonIndex(input);
	if(n < 0)
		return false;
	const quint32 id = TRACK_MOUSE | static_cast<quint32>(n);
	if(!down)
	{
		if(!held.contains(id))
			return false;
		Deactivate(id);
		return true;
	}
	if(held.contains(id))
		return false;
	const QStringList inputs = { input };
	if(IsVehicleToggle(inputs))
	{
		HeldInput h;
		h.suppressed = true;
		held.insert(id, h);
		MarkActivity();
		SetLayer(layer == LayerVehicle ? LayerOnFoot : LayerVehicle, "toggle button");
		return true;
	}
	if(!IsBound(inputs))
		return false;
	Activate(id, inputs, 0);
	return true;
}

bool KbmInput::HandleWheel(int notches_y, int notches_x)
{
	bool any = false;
	auto add = [this, &any](const QString &input, int n) {
		if(n <= 0)
			return;
		if(IsVehicleToggle({ input }))
		{
			any = true;
			SetLayer(layer == LayerVehicle ? LayerOnFoot : LayerVehicle, "toggle wheel");
			return;
		}
		if(!IsBound({ input }))
			return;
		WheelPulse &p = wheel[input];
		p.pending = qMin(p.pending + n, 6);
		any = true;
	};
	add(QStringLiteral("wheel:up"), notches_y);
	add(QStringLiteral("wheel:down"), -notches_y);
	add(QStringLiteral("wheel:right"), notches_x);
	add(QStringLiteral("wheel:left"), -notches_x);
	if(any)
	{
		MarkActivity();
		if(!wheel.isEmpty() && !wheel_timer->isActive())
		{
			WheelTick();
			wheel_timer->start();
		}
	}
	return any;
}

void KbmInput::WheelTick()
{
	static const QStringList order = { QStringLiteral("wheel:up"), QStringLiteral("wheel:down"),
		QStringLiteral("wheel:left"), QStringLiteral("wheel:right") };
	bool busy = false;
	for(int i = 0; i < order.size(); i++)
	{
		auto it = wheel.find(order[i]);
		if(it == wheel.end())
			continue;
		const quint32 id = TRACK_WHEEL | static_cast<quint32>(i);
		if(it->down)
		{
			// release, then the next pulse (if any) one tick later so the game sees a release
			it->down = false;
			Deactivate(id);
			busy = busy || it->pending > 0;
		}
		else if(it->pending > 0)
		{
			it->pending--;
			it->down = true;
			Activate(id, { order[i] }, 0);
			busy = true;
		}
		if(!it->down && it->pending == 0)
			wheel.erase(it);
	}
	if(!busy && wheel.isEmpty())
		wheel_timer->stop();
}

bool KbmInput::PressBinding(int idx, bool first_press)
{
	// Returns true when the binding is held until the input is released (hold / turbo / drag / walk).
	// first_press = false: re-pressed after a layer switch (no one-shots, no toggle flips).
	const KbmBindings::Binding &b = bindings[idx];
	const Kind kind = KindOf(compiled.value(idx));
	if(kind == Kind::Mic)
	{
		if(first_press)
			QMetaObject::invokeMethod(this, [this] { emit MicToggleRequested(); }, Qt::QueuedConnection);
		return false;
	}
	if(kind == Kind::Capture)
	{
		if(first_press)
			QMetaObject::invokeMethod(this, [this] { emit CaptureToggleRequested(); }, Qt::QueuedConnection);
		return false;
	}
	if(b.mode == KbmBindings::Mode::Toggle && kind != Kind::Drag)
	{
		if(first_press)
		{
			if(toggled.contains(idx))
				toggled.remove(idx);
			else
				toggled.insert(idx, ++seq);
		}
		return false;
	}
	const int count = hold_count.value(idx, 0);
	hold_count[idx] = count + 1;
	if(count == 0)
		hold_seq[idx] = ++seq;
	if(kind == Kind::Drag && drag_touch_id < 0)
		StartDrag();
	if(b.mode == KbmBindings::Mode::Turbo && !turbo_timer->isActive())
	{
		turbo_phase = true;
		turbo_timer->start();
	}
	return true;
}

void KbmInput::Activate(quint32 track_id, const QStringList &inputs, ulong timestamp)
{
	HeldInput h;
	h.timestamp = timestamp;
	h.inputs = inputs;
	h.order = ++press_seq;
	bool triangle = false;
	for(int idx : Lookup(inputs))
	{
		const ActionInfo &c = compiled[idx];
		if(KindOf(c) == Kind::Button && c.mask == CHIAKI_CONTROLLER_BUTTON_PYRAMID)
			triangle = true;
		if(PressBinding(idx, true))
			h.bindings.append(idx);
		else if(toggled.contains(idx))
			toggle_inputs.insert(idx, inputs);
		else
			toggle_inputs.remove(idx);
	}
	held.insert(track_id, h);
	MarkActivity();
	Recompute();
	Changed();
	// Optional: Triangle gets in / out of a vehicle in most games, so it also switches the layer. It can
	// get out of sync (Triangle in a menu, an exit that failed); the toggle key puts it right.
	if(triangle && config.vehicle_auto_switch && VehicleLayerAvailable())
	{
		// The Triangle press itself stays Triangle until the key is released, also when the new layer
		// gives that key another action (otherwise the game would only see a press of a few ms).
		auto it = held.find(track_id);
		if(it != held.end())
			it->pinned = true;
		SetLayer(layer == LayerVehicle ? LayerOnFoot : LayerVehicle, "Triangle");
		it = held.find(track_id);
		if(it != held.end())
			it->pinned = false;
	}
}

void KbmInput::ReleaseHeld(HeldInput &h)
{
	for(int idx : std::as_const(h.bindings))
	{
		const Kind kind = KindOf(compiled.value(idx));
		if(kind == Kind::Mic || kind == Kind::Capture)
			continue;
		if(!hold_count.contains(idx))
			continue;	// a toggle (stays on until pressed again)
		const int count = hold_count.value(idx) - 1;
		if(count > 0)
		{
			hold_count[idx] = count;
			continue;
		}
		hold_count.remove(idx);
		hold_seq.remove(idx);
		if(kind == Kind::Drag)
			StopDrag();
	}
	h.bindings.clear();
}

void KbmInput::Deactivate(quint32 track_id)
{
	auto it = held.find(track_id);
	if(it == held.end())
		return;
	HeldInput h = it.value();
	held.erase(it);
	ReleaseHeld(h);
	MarkActivity();
	Recompute();
	Changed();
}

bool KbmInput::ActionActive(int index) const
{
	if(toggled.contains(index))
		return true;
	if(!hold_count.contains(index))
		return false;
	if(bindings.value(index).mode == KbmBindings::Mode::Turbo)
		return turbo_phase;
	return true;
}

void KbmInput::Recompute()
{
	struct Pick { quint64 order = 0; double v = 0; bool set = false; };
	Pick lx, ly, rx, ry;
	uint32_t buttons = 0;
	double l2 = 0, r2 = 0;
	bool walk = false;

	auto consider = [&](int idx, quint64 order) {
		if(!ActionActive(idx) || idx >= compiled.size())
			return;
		const ActionInfo &c = compiled[idx];
		const double value = bindings[idx].value;
		auto pick = [&](Pick &p) {
			if(!p.set || order > p.order)
			{
				p.order = order;
				p.v = c.sign * value;
				p.set = true;
			}
		};
		switch(KindOf(c))
		{
			case Kind::Button: buttons |= c.mask; break;
			case Kind::L2: l2 = qMax(l2, value); break;
			case Kind::R2: r2 = qMax(r2, value); break;
			case Kind::LsX: pick(lx); break;
			case Kind::LsY: pick(ly); break;
			case Kind::RsX: pick(rx); break;
			case Kind::RsY: pick(ry); break;
			case Kind::Walk: walk = true; break;
			default: break;
		}
	};
	for(auto it = hold_seq.cbegin(); it != hold_seq.cend(); ++it)
		consider(it.key(), it.value());
	for(auto it = toggled.cbegin(); it != toggled.cend(); ++it)
		consider(it.key(), it.value());

	const double walk_scale = walk ? config.walk_scale : 1.0;
	const int16_t new_lx = ToAxis(lx.v * walk_scale), new_ly = ToAxis(ly.v * walk_scale);
	const int16_t new_rx = ToAxis(rx.v), new_ry = ToAxis(ry.v);
	if(new_lx != key_state.left_x)
		CHIAKI_LOGD(log, "[kbm] left_x=%s", qPrintable(AxisText(new_lx)));
	if(new_ly != key_state.left_y)
		CHIAKI_LOGD(log, "[kbm] left_y=%s", qPrintable(AxisText(new_ly)));
	if(new_rx != key_state.right_x)
		CHIAKI_LOGD(log, "[kbm] right_x=%s (keys)", qPrintable(AxisText(new_rx)));
	if(new_ry != key_state.right_y)
		CHIAKI_LOGD(log, "[kbm] right_y=%s (keys)", qPrintable(AxisText(new_ry)));
	key_state.buttons = buttons;
	key_state.l2_state = static_cast<uint8_t>(qBound(0.0, std::round(l2 * 255.0), 255.0));
	key_state.r2_state = static_cast<uint8_t>(qBound(0.0, std::round(r2 * 255.0), 255.0));
	key_state.left_x = new_lx;
	key_state.left_y = new_ly;
	key_state.right_x = new_rx;
	key_state.right_y = new_ry;
}

void KbmInput::Changed()
{
	emit StateChanged();
}

void KbmInput::MarkActivity()
{
	last_activity_ns = clock.nsecsElapsed();
	if(!active)
	{
		active = true;
		active_timer->start();
		emit ActiveChanged();
	}
}

void KbmInput::SetCaptured(bool c)
{
	if(captured == c)
		return;
	captured = c;
	if(!captured)
		ReleaseMouse(true);
}

void KbmInput::StartDrag()
{
	if(drag_touch_id >= 0)
		return;
	drag_x = TOUCHPAD_W / 2.0f;
	drag_y = TOUCHPAD_H / 2.0f;
	drag_touch_id = chiaki_controller_state_start_touch(&key_state, (uint16_t)drag_x, (uint16_t)drag_y);
}

void KbmInput::StopDrag()
{
	if(drag_touch_id < 0)
		return;
	chiaki_controller_state_stop_touch(&key_state, (uint8_t)drag_touch_id);
	drag_touch_id = -1;
}

void KbmInput::HandleMouseMotion(int dx, int dy)
{
	if(!captured || !config.MouseAimAvailable() || (dx == 0 && dy == 0))
		return;
	MarkActivity();
	if(drag_touch_id >= 0)
	{
		const float k = DRAG_COUNTS_SCALE * static_cast<float>(config.sensitivity);
		drag_x = qBound(0.0f, drag_x + dx * k, TOUCHPAD_W);
		drag_y = qBound(0.0f, drag_y + dy * k, TOUCHPAD_H);
		chiaki_controller_state_set_touch_pos(&key_state, (uint8_t)drag_touch_id, (uint16_t)drag_x, (uint16_t)drag_y);
		Changed();
		return;
	}
	const qint64 now = NowNs();
	qint64 gap = 0;
	if(last_report_ns)
	{
		gap = now - last_report_ns;
		// Reports that arrive together (coalesced) or after a pause say nothing about the polling rate
		if(gap > 200000 && gap < 50000000)
			report_interval_ns = report_interval_ns * 0.9 + static_cast<double>(gap) * 0.1;
	}
	if(!last_report_ns || static_cast<double>(gap) > HoldWindowNs())
	{
		// a new movement
		reports.clear();
		reports_used = 0;
		move_gap_ns = gap;
	}
	reports.append({ now, dx, dy });
	while(reports.size() > 2 && (now - reports.first().t > 100000000 || reports.size() > 1024))
	{
		reports.removeFirst();
		if(reports_used > 0)
			reports_used--;
	}
	last_report_ns = now;
	last_motion_ns = now;
	acc_dx += dx;
	acc_dy += dy;
	if(!aim_timer->isActive())
	{
		aim_timer->start();
		AimTick();
	}
	else if(config.smoothing_ms >= 0.5 && now - last_rate_ns >= AIM_MIN_UPDATE_NS)
		AimTick();	// do not wait up to 4 ms for the next tick (at most one update per 2 ms, like the controller poll)
}

double KbmInput::HoldWindowNs() const
{
	// A velocity is held this long after the last report (a slow or low-rate mouse does not report every
	// tick); after that the stick goes back to the centre.
	return qMax(static_cast<double>(AIM_MIN_WINDOW_NS), 1.5 * report_interval_ns);
}

void KbmInput::ShapeAim(const KbmConfig &c, double vx, double vy, double *out_x, double *out_y)
{
	*out_x = *out_y = 0.0;
	const double mag = std::hypot(vx, vy);
	if(mag <= 1e-9)
		return;
	double m = mag;
	// Flick boost: above half speed the stick is pushed further (x (1 + boost) at full speed), so fast
	// flicks reach a full turn sooner; slower movements are not changed.
	const double boost = qBound(0.0, c.boost, 2.0);
	if(boost > 0.0 && m > 0.5)
		m *= 1.0 + boost * (m - 0.5) * 2.0;
	m = qMin(m, 1.0);
	const double adz = qBound(0.0, c.anti_deadzone, 0.5);
	const double out = adz + (1.0 - adz) * std::pow(m, qBound(0.5, c.curve, 2.0));
	*out_x = vx / mag * out;
	*out_y = vy / mag * out;
}

void KbmInput::AimTick()
{
	const qint64 now = NowNs();
	const double window = HoldWindowNs();
	if((acc_dx || acc_dy) && !reports.isEmpty())
	{
		last_rate_ns = now;
		// Velocity from report to report (not from tick to tick): the counts after report j up to the
		// newest report k, over the time from j to k. j is at most the last report of the previous tick
		// (so every new count is used) and at least smoothing_ms before k: one count per 4 ms tick is
		// ~10 % of the stick, so a span of a few reports averages the count steps and the delivery jitter
		// out. A tick that sees no report keeps the velocity (hold window).
		const int k = reports.size() - 1;
		const qint64 rk = reports[k].t;
		// (half a report interval of tolerance: with delivery jitter a 125 Hz mouse would otherwise often
		// need a second report for an 8 ms span)
		const qint64 min_span = qMax<qint64>(1, static_cast<qint64>(config.smoothing_ms * 1e6 - 0.5 * report_interval_ns));
		int j = qMin(reports_used, k) - 1;
		while(j >= 0 && rk - reports[j].t < min_span)
			j--;
		// Reports that arrived bunched up (a late one right before an on-time one, or a burst after the
		// GUI thread was busy) span less time than they covered: reach back one more report while the
		// reports in the span came in faster than the mouse sends them.
		if(config.smoothing_ms >= 0.5)
		{
			while(j > 0 && static_cast<double>(rk - reports[j].t) < 0.75 * report_interval_ns * (k - j)
				&& rk - reports[j - 1].t <= static_cast<qint64>(2.0 * config.smoothing_ms * 1e6 + report_interval_ns))
				j--;
		}
		qint64 sx = 0, sy = 0;
		for(int i = j + 1; i <= k; i++)
		{
			sx += reports[i].dx;
			sy += reports[i].dy;
		}
		double span;
		if(j >= 0)
			span = static_cast<double>(rk - reports[j].t);
		else if(qMax(qAbs(sx), qAbs(sy)) <= 1 && move_gap_ns > 0)
		{
			// A lone count after a pause is a very slow movement (not the start of a fast one): one
			// count per pause (up to 50 ms). Assuming one report interval would make it a short jerk.
			span = static_cast<double>(rk - reports[0].t) + static_cast<double>(qMin(move_gap_ns, AIM_SLOW_GAP_MAX_NS));
		}
		else
		{
			// The movement started less than the span ago: everything since its start, the first report
			// covering one report interval (a fast start reacts at once)
			span = static_cast<double>(rk - reports[0].t) + report_interval_ns;
		}
		span = qMax(span, 1e6);
		rate_x = static_cast<double>(sx) * 1e9 / span;
		rate_y = static_cast<double>(sy) * 1e9 / span;
		acc_dx = acc_dy = 0;
		reports_used = reports.size();
	}
	else if(!last_report_ns || static_cast<double>(now - last_report_ns) > window)
		rate_x = rate_y = 0;

	const double scale = config.sensitivity / AIM_FULL_COUNTS_PER_SEC;
	double sx, sy;
	ShapeAim(config, rate_x * scale, rate_y * scale * config.y_ratio * (config.invert_y ? -1.0 : 1.0), &sx, &sy);
	const int16_t out_x = ToAxis(sx), out_y = ToAxis(sy);
	if(out_x != mouse_rx || out_y != mouse_ry)
	{
		mouse_rx = out_x;
		mouse_ry = out_y;
		Changed();
	}
	if(!mouse_rx && !mouse_ry && !acc_dx && !acc_dy && now - last_motion_ns > static_cast<qint64>(window) + AIM_OVERRIDE_NS)
	{
		aim_timer->stop();
		reports.clear();
		reports_used = 0;
		Changed();	// the mouse gives the right stick back to the controller
	}
}

void KbmInput::StopAim()
{
	aim_timer->stop();
	acc_dx = acc_dy = 0;
	rate_x = rate_y = 0;
	mouse_rx = mouse_ry = 0;
	reports.clear();
	reports_used = 0;
	move_gap_ns = 0;
	last_motion_ns = 0;
	last_report_ns = 0;
}

void KbmInput::ReleaseMouse(bool notify)
{
	const bool had = mouse_rx || mouse_ry || aim_timer->isActive() || !wheel.isEmpty();
	bool changed = had;
	for(auto it = held.begin(); it != held.end();)
	{
		const quint32 kind = it.key() & TRACK_KIND_MASK;
		if(kind == TRACK_MOUSE || kind == TRACK_WHEEL)
		{
			ReleaseHeld(it.value());
			it = held.erase(it);
			changed = true;
		}
		else
			++it;
	}
	wheel.clear();
	wheel_timer->stop();
	StopAim();
	Recompute();
	if(notify && changed)
		Changed();
}

bool KbmInput::ReleaseAll(bool notify)
{
	const bool changed = !held.isEmpty() || !toggled.isEmpty() || !wheel.isEmpty() || mouse_rx || mouse_ry || drag_touch_id >= 0
		|| key_state.buttons || key_state.left_x || key_state.left_y || key_state.right_x || key_state.right_y
		|| key_state.l2_state || key_state.r2_state;
	held.clear();
	hold_count.clear();
	hold_seq.clear();
	toggled.clear();
	toggle_inputs.clear();
	wheel.clear();
	wheel_timer->stop();
	turbo_timer->stop();
	turbo_phase = true;
	StopDrag();
	StopAim();
	Recompute();
	if(notify && changed)
		Changed();
	return changed;
}

void KbmInput::OrInto(ChiakiControllerState *state)
{
	chiaki_controller_state_or(state, state, &key_state);
}

void KbmInput::ApplyMouseAim(ChiakiControllerState *state)
{
	if(!mouse_rx && !mouse_ry)
	{
		if(!last_motion_ns || NowNs() - last_motion_ns >= AIM_OVERRIDE_NS)
			return;
	}
	state->right_x = mouse_rx;
	state->right_y = mouse_ry;
}

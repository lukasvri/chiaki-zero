// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "dualsenseedge.h"

#include <chiaki/log.h>

#include <algorithm>
#include <cmath>

DualSenseEdgeConfig DualSenseEdgeConfig::Clamped(DualSenseEdgeConfig cfg)
{
	const auto clamp_action = [](int v) { return std::clamp(v, 0, static_cast<int>(EdgePaddleAction::MaxAction)); };
	const auto clamp_curve = [](int v) { return std::clamp(v, 0, static_cast<int>(EdgeStickCurve::MaxCurve)); };
	cfg.paddle_rb = clamp_action(cfg.paddle_rb);
	cfg.paddle_lb = clamp_action(cfg.paddle_lb);
	cfg.paddle_fn_r = clamp_action(cfg.paddle_fn_r);
	cfg.paddle_fn_l = clamp_action(cfg.paddle_fn_l);
	cfg.l2_trigger_max = std::clamp(cfg.l2_trigger_max, 10, 100);
	cfg.r2_trigger_max = std::clamp(cfg.r2_trigger_max, 10, 100);
	cfg.trigger_deadzone = std::clamp(cfg.trigger_deadzone, 0, 25);
	cfg.left_stick_deadzone = std::clamp(cfg.left_stick_deadzone, 0, 30);
	cfg.left_stick_curve = clamp_curve(cfg.left_stick_curve);
	cfg.right_stick_deadzone = std::clamp(cfg.right_stick_deadzone, 0, 30);
	cfg.right_stick_curve = clamp_curve(cfg.right_stick_curve);
	return cfg;
}

uint32_t EdgeActionToPsButton(int action)
{
	switch(static_cast<EdgePaddleAction>(action))
	{
		case EdgePaddleAction::Cross: return CHIAKI_CONTROLLER_BUTTON_CROSS;
		case EdgePaddleAction::Circle: return CHIAKI_CONTROLLER_BUTTON_MOON;
		case EdgePaddleAction::Square: return CHIAKI_CONTROLLER_BUTTON_BOX;
		case EdgePaddleAction::Triangle: return CHIAKI_CONTROLLER_BUTTON_PYRAMID;
		case EdgePaddleAction::DpadLeft: return CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT;
		case EdgePaddleAction::DpadRight: return CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT;
		case EdgePaddleAction::DpadUp: return CHIAKI_CONTROLLER_BUTTON_DPAD_UP;
		case EdgePaddleAction::DpadDown: return CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN;
		case EdgePaddleAction::L1: return CHIAKI_CONTROLLER_BUTTON_L1;
		case EdgePaddleAction::R1: return CHIAKI_CONTROLLER_BUTTON_R1;
		case EdgePaddleAction::L3: return CHIAKI_CONTROLLER_BUTTON_L3;
		case EdgePaddleAction::R3: return CHIAKI_CONTROLLER_BUTTON_R3;
		case EdgePaddleAction::Options: return CHIAKI_CONTROLLER_BUTTON_OPTIONS;
		case EdgePaddleAction::Create: return CHIAKI_CONTROLLER_BUTTON_SHARE;
		case EdgePaddleAction::Touchpad: return CHIAKI_CONTROLLER_BUTTON_TOUCHPAD;
		case EdgePaddleAction::Ps: return CHIAKI_CONTROLLER_BUTTON_PS;
		default: return 0;
	}
}

bool EdgeActionIsAppAction(int action)
{
	return action >= static_cast<int>(EdgePaddleAction::ToggleMicMute)
		&& action <= static_cast<int>(EdgePaddleAction::TogglePictureFilters);
}

uint8_t ApplyEdgeTriggerTransform(uint8_t raw, int deadzone_pct, int max_pct)
{
	const int dz_pct = std::clamp(deadzone_pct, 0, 25);
	const int mx_pct = std::clamp(max_pct, 10, 100);
	if(dz_pct == 0 && mx_pct == 100)
		return raw;
	const double t = static_cast<double>(raw) / 255.0;
	const double mx = static_cast<double>(mx_pct) / 100.0;
	const double dz = std::min(static_cast<double>(dz_pct) / 100.0, mx - 0.05);
	if(t <= dz)
		return 0;
	if(t >= mx)
		return 255;
	const double scaled = (t - dz) / (mx - dz);
	return static_cast<uint8_t>(std::clamp(std::lround(scaled * 255.0), 0L, 255L));
}

static double EvaluateStickCurve(double r, int curve)
{
	r = std::clamp(r, 0.0, 1.0);
	switch(static_cast<EdgeStickCurve>(curve))
	{
		case EdgeStickCurve::Quick:
			return std::pow(r, 0.72);
		case EdgeStickCurve::Precise:
			return std::pow(r, 1.45);
		case EdgeStickCurve::Steady:
			// Smooth S-curve: gentle start, controlled mid-range
			return 0.35 * r + 0.65 * (r * r * (3.0 - 2.0 * r));
		case EdgeStickCurve::Digital:
			// Snappy ramp that reaches near-max early
			return std::min(1.0, std::pow(r, 0.45) * 1.08);
		case EdgeStickCurve::Dynamic:
			// Symmetric S-curve: fine center, steepest mid-range, softer outer shoulder
			return r < 0.5 ? 0.5 * std::pow(2.0 * r, 1.8) : 1.0 - 0.5 * std::pow(2.0 * (1.0 - r), 1.8);
		case EdgeStickCurve::Linear:
		default:
			return r;
	}
}

void ApplyEdgeStickTransform(int16_t raw_x, int16_t raw_y, int deadzone_pct, int curve, int16_t &out_x, int16_t &out_y)
{
	const int dz_pct = std::clamp(deadzone_pct, 0, 30);
	const int c = std::clamp(curve, 0, static_cast<int>(EdgeStickCurve::MaxCurve));
	if(dz_pct == 0 && c == static_cast<int>(EdgeStickCurve::Linear))
	{
		out_x = raw_x;
		out_y = raw_y;
		return;
	}
	const double nx = std::clamp(static_cast<double>(raw_x) / 32767.0, -1.0, 1.0);
	const double ny = std::clamp(static_cast<double>(raw_y) / 32767.0, -1.0, 1.0);
	const double r = std::hypot(nx, ny);
	const double dz = static_cast<double>(dz_pct) / 100.0;
	if(r <= dz || r <= 1e-6)
	{
		out_x = 0;
		out_y = 0;
		return;
	}
	const double r_clamped = std::min(r, 1.0);
	const double r_norm = (r_clamped - dz) / (1.0 - dz);
	const double r_out = EvaluateStickCurve(r_norm, c);
	const double scale = r_out / r;
	out_x = static_cast<int16_t>(std::clamp(std::lround(nx * scale * 32767.0), -32768L, 32767L));
	out_y = static_cast<int16_t>(std::clamp(std::lround(ny * scale * 32767.0), -32768L, 32767L));
}

void DualSenseEdgeInputState::SetBaseButton(uint32_t ps_btn, bool pressed)
{
	if(pressed)
		base_buttons |= ps_btn;
	else
		base_buttons &= ~ps_btn;
}

bool DualSenseEdgeInputState::SetPaddle(int paddle_index, bool pressed, const DualSenseEdgeConfig &cfg)
{
	if(paddle_index < 0 || paddle_index >= 4)
		return false;
	const int action = cfg.PaddleAction(paddle_index);
	const uint32_t ps_btn = EdgeActionToPsButton(action);
	if(ps_btn)
	{
		paddle_buttons[paddle_index] = pressed ? ps_btn : 0;
		paddle_l2[paddle_index] = false;
		paddle_r2[paddle_index] = false;
		return true;
	}
	if(action == static_cast<int>(EdgePaddleAction::L2))
	{
		paddle_buttons[paddle_index] = 0;
		paddle_l2[paddle_index] = pressed;
		paddle_r2[paddle_index] = false;
		return true;
	}
	if(action == static_cast<int>(EdgePaddleAction::R2))
	{
		paddle_buttons[paddle_index] = 0;
		paddle_l2[paddle_index] = false;
		paddle_r2[paddle_index] = pressed;
		return true;
	}
	const bool had_any = paddle_buttons[paddle_index] != 0 || paddle_l2[paddle_index] || paddle_r2[paddle_index];
	paddle_buttons[paddle_index] = 0;
	paddle_l2[paddle_index] = false;
	paddle_r2[paddle_index] = false;
	return had_any;
}

void DualSenseEdgeInputState::ClearPaddles()
{
	for(int i = 0; i < 4; i++)
	{
		paddle_buttons[i] = 0;
		paddle_l2[i] = false;
		paddle_r2[i] = false;
	}
}

void DualSenseEdgeInputState::SetRawTrigger(bool right, uint8_t raw)
{
	if(right)
		base_r2 = raw;
	else
		base_l2 = raw;
}

void DualSenseEdgeInputState::SetRawStickAxis(bool right, bool y_axis, int16_t raw)
{
	if(right)
	{
		if(y_axis)
			raw_right_y = raw;
		else
			raw_right_x = raw;
	}
	else
	{
		if(y_axis)
			raw_left_y = raw;
		else
			raw_left_x = raw;
	}
}

void DualSenseEdgeInputState::ApplyToState(ChiakiControllerState &state, const DualSenseEdgeConfig &cfg, bool apply_edge_tuning) const
{
	if(apply_edge_tuning)
	{
		state.buttons = base_buttons | paddle_buttons[0] | paddle_buttons[1] | paddle_buttons[2] | paddle_buttons[3];
		const bool force_l2 = paddle_l2[0] || paddle_l2[1] || paddle_l2[2] || paddle_l2[3];
		const bool force_r2 = paddle_r2[0] || paddle_r2[1] || paddle_r2[2] || paddle_r2[3];
		state.l2_state = force_l2 ? 255 : ApplyEdgeTriggerTransform(base_l2, cfg.trigger_deadzone, cfg.l2_trigger_max);
		state.r2_state = force_r2 ? 255 : ApplyEdgeTriggerTransform(base_r2, cfg.trigger_deadzone, cfg.r2_trigger_max);
		ApplyEdgeStickTransform(raw_left_x, raw_left_y, cfg.left_stick_deadzone, cfg.left_stick_curve, state.left_x, state.left_y);
		ApplyEdgeStickTransform(raw_right_x, raw_right_y, cfg.right_stick_deadzone, cfg.right_stick_curve, state.right_x, state.right_y);
	}
	else
	{
		state.buttons = base_buttons;
		state.l2_state = base_l2;
		state.r2_state = base_r2;
		state.left_x = raw_left_x;
		state.left_y = raw_left_y;
		state.right_x = raw_right_x;
		state.right_y = raw_right_y;
	}
}

int DualSenseAudioDevicePriority(const QString &name)
{
	if(name.contains(QLatin1String("DualSense"), Qt::CaseInsensitive))
		return 2;
#ifndef Q_OS_LINUX
	// Windows and macOS sometimes expose DualSense / DualSense Edge USB audio as "Wireless Controller".
	// Linux PipeWire/PulseAudio always includes "DualSense" and uses "Wireless Controller" for DualShock 4.
	if(name.contains(QLatin1String("Wireless Controller"), Qt::CaseInsensitive))
		return 1;
#endif
	return 0;
}

bool IsDualSenseAudioDeviceName(const QString &name)
{
	return DualSenseAudioDevicePriority(name) > 0;
}

bool DualSenseEdgeSelfTest()
{
	bool all = true;
	const auto check = [&](const char *name, bool ok) {
		CHIAKI_LOGI(NULL, "DualSense Edge selftest %s: %s", name, ok ? "PASS" : "FAIL");
		all &= ok;
	};

	// 1. Trigger stop transforms
	check("trigger full passthrough", ApplyEdgeTriggerTransform(128, 0, 100) == 128 && ApplyEdgeTriggerTransform(0, 0, 100) == 0 && ApplyEdgeTriggerTransform(255, 0, 100) == 255);
	check("trigger short stop (25%) saturates at 25%", ApplyEdgeTriggerTransform(64, 0, 25) == 255 && ApplyEdgeTriggerTransform(32, 0, 25) >= 125 && ApplyEdgeTriggerTransform(32, 0, 25) <= 132);
	check("trigger medium stop (55%) saturates at 55%", ApplyEdgeTriggerTransform(141, 0, 55) == 255 && ApplyEdgeTriggerTransform(70, 0, 55) >= 124 && ApplyEdgeTriggerTransform(70, 0, 55) <= 130);
	check("trigger deadzone zeroes low values", ApplyEdgeTriggerTransform(20, 10, 100) == 0 && ApplyEdgeTriggerTransform(255, 10, 100) == 255);
	check("trigger short stop (25%) with max deadzone (25%) still saturates", ApplyEdgeTriggerTransform(64, 25, 25) == 255 && ApplyEdgeTriggerTransform(40, 25, 25) == 0);

	// 2. Stick deadzone and response curves
	int16_t ox = 0, oy = 0;
	ApplyEdgeStickTransform(12345, -23456, 0, static_cast<int>(EdgeStickCurve::Linear), ox, oy);
	check("stick linear passthrough", ox == 12345 && oy == -23456);

	ApplyEdgeStickTransform(2000, 2000, 15, static_cast<int>(EdgeStickCurve::Linear), ox, oy);
	check("stick radial deadzone zeroes interior", ox == 0 && oy == 0);

	// Extreme negative and diagonal corners under non-linear curves (no int16_t overflow)
	ApplyEdgeStickTransform(-32768, 0, 10, static_cast<int>(EdgeStickCurve::Quick), ox, oy);
	const bool neg_edge_ok = ox <= -32760 && oy == 0;
	ApplyEdgeStickTransform(-32768, -32768, 10, static_cast<int>(EdgeStickCurve::Dynamic), ox, oy);
	const bool diag_neg_ok = ox < -20000 && oy < -20000 && ox == oy;
	ApplyEdgeStickTransform(32767, 32767, 10, static_cast<int>(EdgeStickCurve::Digital), ox, oy);
	const bool diag_pos_ok = ox > 20000 && oy > 20000 && ox == oy;
	check("stick extreme corners without overflow", neg_edge_ok && diag_neg_ok && diag_pos_ok);

	// Monotonicity and endpoints across all 6 curves
	bool curves_ok = true;
	for(int c = 0; c <= static_cast<int>(EdgeStickCurve::MaxCurve); c++)
	{
		int16_t prev = -1;
		for(int v = 0; v <= 32767; v += 2048)
		{
			ApplyEdgeStickTransform(static_cast<int16_t>(v), 0, 5, c, ox, oy);
			if(ox < prev || oy != 0)
				curves_ok = false;
			prev = ox;
		}
		ApplyEdgeStickTransform(32767, 0, 5, c, ox, oy);
		if(ox < 32760)
			curves_ok = false;
	}
	check("stick curves monotonic and reach full scale", curves_ok);

	// Quick > Linear > Precise at mid-deflection
	int16_t qx = 0, lx = 0, px = 0;
	ApplyEdgeStickTransform(16384, 0, 0, static_cast<int>(EdgeStickCurve::Quick), qx, oy);
	ApplyEdgeStickTransform(16384, 0, 0, static_cast<int>(EdgeStickCurve::Linear), lx, oy);
	ApplyEdgeStickTransform(16384, 0, 0, static_cast<int>(EdgeStickCurve::Precise), px, oy);
	check("stick curve ordering (Quick > Linear > Precise)", qx > lx && lx > px);

	// 3. Overlapping button + paddle merge
	DualSenseEdgeConfig cfg;
	cfg.paddle_rb = static_cast<int>(EdgePaddleAction::Cross);
	cfg.paddle_lb = static_cast<int>(EdgePaddleAction::R2);
	cfg.r2_trigger_max = 25;
	DualSenseEdgeInputState in;
	ChiakiControllerState st;
	chiaki_controller_state_set_idle(&st);
	in.SetBaseButton(CHIAKI_CONTROLLER_BUTTON_CROSS, true);
	in.SetPaddle(0, true, cfg);
	in.SetBaseButton(CHIAKI_CONTROLLER_BUTTON_CROSS, false);
	in.ApplyToState(st, cfg, true);
	const bool kept_while_paddle_held = (st.buttons & CHIAKI_CONTROLLER_BUTTON_CROSS) != 0;
	in.SetPaddle(0, false, cfg);
	in.ApplyToState(st, cfg, true);
	const bool released_when_both_up = (st.buttons & CHIAKI_CONTROLLER_BUTTON_CROSS) == 0;
	check("overlapping Cross + RB paddle keeps button pressed", kept_while_paddle_held && released_when_both_up);

	// Paddle mapped to R2 forces 255 even when physical R2 is 0; releasing returns physical trigger
	in.SetRawTrigger(true, 0);
	in.SetPaddle(1, true, cfg);
	in.ApplyToState(st, cfg, true);
	const bool paddle_r2_on = st.r2_state == 255;
	in.SetPaddle(1, false, cfg);
	in.SetRawTrigger(true, 64);
	in.ApplyToState(st, cfg, true);
	const bool physical_r2_scaled = st.r2_state == 255; // 64/255 = 25% -> saturated with short stop
	check("paddle R2 + physical short-stop scaling", paddle_r2_on && physical_r2_scaled);

	// ClearPaddles releases stuck paddle buttons on live remapping
	in.SetPaddle(0, true, cfg);
	in.ClearPaddles();
	in.ApplyToState(st, cfg, true);
	check("ClearPaddles prevents stuck buttons on live remap", st.buttons == 0);

	// 4. Audio device name matching and priority for DualSense and DualSense Edge
	const int p_ds = DualSenseAudioDevicePriority(QStringLiteral("Speakers (DualSense Wireless Controller)"));
	const int p_edge = DualSenseAudioDevicePriority(QStringLiteral("Speakers (DualSense Edge Wireless Controller)"));
	const int p_wc = DualSenseAudioDevicePriority(QStringLiteral("Headphones (Wireless Controller)"));
	const int p_other = DualSenseAudioDevicePriority(QStringLiteral("Speakers (Realtek High Definition Audio)"));
#ifdef Q_OS_LINUX
	check("USB audio device matching (Linux DualSense only)", p_ds == 2 && p_edge == 2 && p_wc == 0 && p_other == 0);
#else
	check("USB audio device matching and priority", p_ds == 2 && p_edge == 2 && p_wc == 1 && p_other == 0 && p_edge > p_wc);
#endif

	return all;
}

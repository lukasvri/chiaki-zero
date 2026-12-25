// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// DualSense Edge (VID 0x054C, PID 0x0DF2) support: back paddles (LB/RB), Fn buttons (Fn-L/Fn-R),
// physical L2/R2 trigger-stop range scaling, radial stick deadzones and response curves, and
// USB haptics audio device matching. Pure logic with no SDL/Qt window dependency so
// DualSenseEdgeSelfTest() can verify every path deterministically.
#pragma once

#include <chiaki/controller.h>

#include <QString>

#include <cstdint>

enum class EdgePaddleAction : int
{
	None = 0, // Let the controller's onboard hardware profile handle this button
	Cross = 1,
	Circle = 2,
	Square = 3,
	Triangle = 4,
	DpadLeft = 5,
	DpadRight = 6,
	DpadUp = 7,
	DpadDown = 8,
	L1 = 9,
	R1 = 10,
	L3 = 11,
	R3 = 12,
	Options = 13,
	Create = 14,
	Touchpad = 15,
	Ps = 16,
	L2 = 17,
	R2 = 18,
	ToggleMicMute = 19,
	ToggleStreamMenu = 20,
	ToggleStats = 21,
	TogglePictureFilters = 22,
	MaxAction = 22,
};

enum class EdgeStickCurve : int
{
	Linear = 0,  // Default 1:1 response
	Quick = 1,   // Faster initial response
	Precise = 2, // Finer control near center
	Steady = 3,  // Gentle S-curve dampening micro-movements
	Digital = 4, // Reaches max output quickly for snappy movement
	Dynamic = 5, // Fine center with steep outer ramp
	MaxCurve = 5,
};

// SDL2/SDL3 HIDAPI PS5 DualSense Edge paddle indices (from SDL_hidapi_ps5.c / SDL_gamecontroller.c):
//   0 = SDL_CONTROLLER_BUTTON_PADDLE1 (b20, 0x80) -> Right Back Paddle (RB)
//   1 = SDL_CONTROLLER_BUTTON_PADDLE2 (b19, 0x40) -> Left Back Paddle (LB)
//   2 = SDL_CONTROLLER_BUTTON_PADDLE3 (b18, 0x20) -> Right Fn Button (Fn-R)
//   3 = SDL_CONTROLLER_BUTTON_PADDLE4 (b17, 0x10) -> Left Fn Button (Fn-L)
struct DualSenseEdgeConfig
{
	int paddle_rb = 0;
	int paddle_lb = 0;
	int paddle_fn_r = 0;
	int paddle_fn_l = 0;
	int l2_trigger_max = 100; // 10..100 % (Full=100, Medium stop=55, Short stop=25)
	int r2_trigger_max = 100; // 10..100 %
	int trigger_deadzone = 0; // 0..25 %
	int left_stick_deadzone = 0;  // 0..30 %
	int left_stick_curve = 0;     // EdgeStickCurve
	int right_stick_deadzone = 0; // 0..30 %
	int right_stick_curve = 0;    // EdgeStickCurve

	int PaddleAction(int paddle_index) const
	{
		switch(paddle_index)
		{
			case 0: return paddle_rb;
			case 1: return paddle_lb;
			case 2: return paddle_fn_r;
			case 3: return paddle_fn_l;
			default: return 0;
		}
	}

	bool HasCustomTuning() const
	{
		return paddle_rb != 0 || paddle_lb != 0 || paddle_fn_r != 0 || paddle_fn_l != 0
			|| l2_trigger_max != 100 || r2_trigger_max != 100 || trigger_deadzone != 0
			|| left_stick_deadzone != 0 || left_stick_curve != 0
			|| right_stick_deadzone != 0 || right_stick_curve != 0;
	}

	bool operator==(const DualSenseEdgeConfig &o) const
	{
		return paddle_rb == o.paddle_rb && paddle_lb == o.paddle_lb
			&& paddle_fn_r == o.paddle_fn_r && paddle_fn_l == o.paddle_fn_l
			&& l2_trigger_max == o.l2_trigger_max && r2_trigger_max == o.r2_trigger_max
			&& trigger_deadzone == o.trigger_deadzone
			&& left_stick_deadzone == o.left_stick_deadzone && left_stick_curve == o.left_stick_curve
			&& right_stick_deadzone == o.right_stick_deadzone && right_stick_curve == o.right_stick_curve;
	}
	bool operator!=(const DualSenseEdgeConfig &o) const { return !(*this == o); }

	static DualSenseEdgeConfig Clamped(DualSenseEdgeConfig cfg);
};

// Tracks base controller buttons/axes separately from DualSense Edge paddle overrides so releasing
// a physical button while a paddle mapped to the same button is held never drops the input.
struct DualSenseEdgeInputState
{
	uint32_t base_buttons = 0;
	uint32_t paddle_buttons[4] = { 0, 0, 0, 0 };
	uint8_t base_l2 = 0;
	uint8_t base_r2 = 0;
	bool paddle_l2[4] = { false, false, false, false };
	bool paddle_r2[4] = { false, false, false, false };
	int16_t raw_left_x = 0;
	int16_t raw_left_y = 0;
	int16_t raw_right_x = 0;
	int16_t raw_right_y = 0;

	void SetBaseButton(uint32_t ps_btn, bool pressed);
	// Updates the paddle's virtual PS button/trigger contribution. Returns true if it affected
	// the PlayStation controller state (i.e. mapped to a PS button or L2/R2).
	bool SetPaddle(int paddle_index, bool pressed, const DualSenseEdgeConfig &cfg);
	void ClearPaddles();
	void SetRawTrigger(bool right, uint8_t raw);
	void SetRawStickAxis(bool right, bool y_axis, int16_t raw);
	void ApplyToState(ChiakiControllerState &state, const DualSenseEdgeConfig &cfg, bool apply_edge_tuning) const;
};

uint32_t EdgeActionToPsButton(int action);
bool EdgeActionIsAppAction(int action);
uint8_t ApplyEdgeTriggerTransform(uint8_t raw, int deadzone_pct, int max_pct);
void ApplyEdgeStickTransform(int16_t raw_x, int16_t raw_y, int deadzone_pct, int curve, int16_t &out_x, int16_t &out_y);
bool IsDualSenseAudioDeviceName(const QString &name);
// Match priority for USB haptics audio endpoints: 2 = explicit DualSense / DualSense Edge,
// 1 = generic "Wireless Controller" fallback (non-Linux only), 0 = not a match.
int DualSenseAudioDevicePriority(const QString &name);
bool DualSenseEdgeSelfTest();

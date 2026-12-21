// SPDX-License-Identifier: MIT
// EdgeDir1440: directional edge-directed sharpening and stair-step smoothing for 1080p to 1440p streaming.
//
// Unlike isotropic sharpeners (RCAS, Clarity1440), EdgeDir1440 estimates the local edge direction across
// four orientations (horizontal, vertical, +45 deg, -45 deg):
// - Gently blends along the edge direction to reduce 1080p -> 1440p diagonal stair-stepping (jaggies).
// - Sharpens cleanly across the edge direction to boost crispness without amplifying diagonal aliasing.
// - Flat-area noise gate and strict 3x3 RGB overshoot clamp keep skies and smooth surfaces clean.
//
// The SHARPNESS define below is replaced at load time from the sharpness setting (0 % loads no hook).
//!HOOK OUTPUT
//!BIND HOOKED
//!DESC EdgeDir1440 directional sharpen and edge smoothing (output, clamped)

#define OVERSHOOT 0.03
#define SHARPNESS 0.0 // 0.0 = strongest (100 %), each +1.0 halves strength (replaced at load time)

float ed_luma(vec3 c)
{
	return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

vec4 hook()
{
	vec4 ec = HOOKED_texOff(vec2( 0.0,  0.0));
	vec3 e  = ec.rgb;
	vec3 a  = HOOKED_texOff(vec2(-1.0, -1.0)).rgb;
	vec3 b  = HOOKED_texOff(vec2( 0.0, -1.0)).rgb;
	vec3 c  = HOOKED_texOff(vec2( 1.0, -1.0)).rgb;
	vec3 d  = HOOKED_texOff(vec2(-1.0,  0.0)).rgb;
	vec3 f  = HOOKED_texOff(vec2( 1.0,  0.0)).rgb;
	vec3 g  = HOOKED_texOff(vec2(-1.0,  1.0)).rgb;
	vec3 h  = HOOKED_texOff(vec2( 0.0,  1.0)).rgb;
	vec3 i  = HOOKED_texOff(vec2( 1.0,  1.0)).rgb;

	float eL = ed_luma(e);
	float aL = ed_luma(a), bL = ed_luma(b), cL = ed_luma(c);
	float dL = ed_luma(d), fL = ed_luma(f);
	float gL = ed_luma(g), hL = ed_luma(h), iL = ed_luma(i);

	// 4 directional gradients (small = along edge, large = across edge)
	float gH  = abs(dL - fL);           // horizontal variation
	float gV  = abs(bL - hL);           // vertical variation
	float gD1 = abs(aL - iL);           // main diagonal (\) variation
	float gD2 = abs(cL - gL);           // anti-diagonal (/) variation

	// Pair averages along each axis
	float avgH  = 0.5 * (dL + fL);
	float avgV  = 0.5 * (bL + hL);
	float avgD1 = 0.5 * (aL + iL);
	float avgD2 = 0.5 * (cL + gL);

	// Directional weights: stronger sharpening across steep axes, subtle smoothing along flat edge axis
	float eps = 0.002;
	float wH  = 1.0 / (gH  + eps);
	float wV  = 1.0 / (gV  + eps);
	float wD1 = 1.0 / (gD1 + eps);
	float wD2 = 1.0 / (gD2 + eps);
	float wSum = wH + wV + wD1 + wD2;

	// Along-edge smooth target (follows the quietest direction)
	float alongL = (wH * avgH + wV * avgV + wD1 * avgD1 + wD2 * avgD2) / wSum;
	// Across-edge reference (orthogonal / steepest gradient directions)
	float acrossL = (gH * avgH + gV * avgV + gD1 * avgD1 + gD2 * avgD2) / max(gH + gV + gD1 + gD2, eps);

	float mnL = min(eL, min(min(min(bL, dL), min(fL, hL)), min(min(aL, cL), min(gL, iL))));
	float mxL = max(eL, max(max(max(bL, dL), max(fL, hL)), max(max(aL, cL), max(gL, iL))));
	float range = mxL - mnL;
	float gate = smoothstep(0.015, 0.055, range);

	// Anisotropy (0 = isotropic texture, 1 = strong directional edge)
	float gMax = max(max(gH, gV), max(gD1, gD2));
	float gMin = min(min(gH, gV), min(gD1, gD2));
	float aniso = clamp((gMax - gMin) / max(gMax, 1e-4), 0.0, 1.0);

	float strength = 0.85 * exp2(-SHARPNESS);
	// Sharpen across the edge + lightly smooth stair-steps along directional edges,
	// with dark-luma rolloff and luma-preserving scaling to prevent color shifts in motion.
	float dark_gate = smoothstep(0.02, 0.12, eL);
	float sharpen_delta = (eL - acrossL) * strength;
	float smooth_delta  = (alongL - eL) * (0.18 * aniso * strength);
	float delta = (sharpen_delta + smooth_delta) * gate * dark_gate;
	vec3 pix = e * (1.0 + delta / max(eL, 0.10));

	vec3 mn = min(e, min(min(min(b, d), min(f, h)), min(min(a, c), min(g, i))));
	vec3 mx = max(e, max(max(max(b, d), max(f, h)), max(max(a, c), max(g, i))));
	vec3 m = OVERSHOOT * (mx - mn);
	pix = clamp(pix, mn - m, mx + m);

	return vec4(max(pix, 0.0), ec.a);
}

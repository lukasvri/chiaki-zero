// SPDX-License-Identifier: MIT
// Clarity1440: dual-radius inverse-sharpness-weighted detail recovery for 1080p -> 1440p (1.333x) streaming.
//
// Why this differs from 5-tap RCAS at 1.333x:
// - RCAS samples +-1 output pixel (= 0.75 source pixel at 1080p -> 1440p), so it only sees the interpolated
//   slope between adjacent 1080p pixels and tends to oversharpen hard edges while leaving soft textures blurry.
// - Clarity1440 uses a 9-tap dual-radius kernel (inner +-1 px + 4 hardware-bilinear outer diagonals at
//   +-1.5 px = ~1.125 source pixels) with inverse-sharpness weighting: it backs off on already-sharp
//   high-contrast edges (HUD, silhouettes) and focuses detail recovery on soft 1080p textures (foliage,
//   asphalt, distant geometry).
// - A flat-area + dark-luma gate keeps dark skies and smooth surfaces clean, luma-preserving scaling avoids
//   hue/saturation shifts, and a local RGB overshoot clamp prevents ringing halos.
//
// The SHARPNESS define below is replaced at load time from the sharpness setting (0 % loads no hook).
//!HOOK OUTPUT
//!BIND HOOKED
//!DESC Clarity1440 adaptive detail (output, clamped)

#define OVERSHOOT 0.03
#define SHARPNESS 0.0 // 0.0 = strongest (100 %), each +1.0 halves strength (replaced at load time)

float c1440_luma(vec3 c)
{
	return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

vec4 hook()
{
	vec4 ec = HOOKED_texOff(vec2( 0.0,  0.0));
	vec3 e  = ec.rgb;

	// Inner ring (+-1 output px)
	vec3 b  = HOOKED_texOff(vec2( 0.0, -1.0)).rgb;
	vec3 d  = HOOKED_texOff(vec2(-1.0,  0.0)).rgb;
	vec3 f  = HOOKED_texOff(vec2( 1.0,  0.0)).rgb;
	vec3 h  = HOOKED_texOff(vec2( 0.0,  1.0)).rgb;

	// Hardware-bilinear outer diagonal taps (+-1.5 output px = ~1.125 source pixels):
	// replaces 8 outer scalar taps with 4 bilinear taps for ~30% lower bandwidth and isotropic mid-frequency blur.
	vec3 q0 = HOOKED_texOff(vec2(-1.5, -1.5)).rgb;
	vec3 q1 = HOOKED_texOff(vec2( 1.5, -1.5)).rgb;
	vec3 q2 = HOOKED_texOff(vec2(-1.5,  1.5)).rgb;
	vec3 q3 = HOOKED_texOff(vec2( 1.5,  1.5)).rgb;

	float eL  = c1440_luma(e);
	float bL  = c1440_luma(b),  dL  = c1440_luma(d),  fL  = c1440_luma(f),  hL  = c1440_luma(h);
	float q0L = c1440_luma(q0), q1L = c1440_luma(q1), q2L = c1440_luma(q2), q3L = c1440_luma(q3);

	// Dual-scale high-pass: weighted toward 1080p-scale detail to avoid foliage shimmer in camera motion
	float d_fine = eL - 0.25 * (bL + dL + fL + hL);
	float d_mid  = eL - 0.25 * (q0L + q1L + q2L + q3L);
	float detail = 0.35 * d_fine + 0.65 * d_mid;

	// Inverse-sharpness curve: back off on already-sharp high-contrast edges (HUD/text),
	// focus boost on soft/blurry 1080p textures.
	float edge_grad = max(max(abs(bL - hL), abs(dL - fL)), max(abs(q0L - q3L), abs(q1L - q2L)));
	float soft_weight = 1.0 / (1.0 + edge_grad * 4.5);

	// Flat-area noise gate + dark-luma rolloff (keeps 8-bit dark skies and shadows clean)
	float mnL = min(eL, min(min(bL, dL), min(fL, hL)));
	float mxL = max(eL, max(max(bL, dL), max(fL, hL)));
	float gate = smoothstep(0.015, 0.055, mxL - mnL) * smoothstep(0.02, 0.12, eL);

	// Slider-controlled strength: 50 % (SHARPNESS=1.0) -> 0.45, 100 % (SHARPNESS=0.0) -> 0.90
	// Apply as luma-preserving scale to avoid hue/saturation shifts on vivid colors.
	float strength = 0.90 * exp2(-SHARPNESS);
	float delta = detail * strength * soft_weight * gate;
	vec3 pix = e * (1.0 + delta / max(eL, 0.10));

	// Strict local RGB overshoot clamp to prevent halos next to hard edges
	vec3 mn = min(e, min(min(min(b, d), min(f, h)), min(min(q0, q1), min(q2, q3))));
	vec3 mx = max(e, max(max(max(b, d), max(f, h)), max(max(q0, q1), max(q2, q3))));
	vec3 m = OVERSHOOT * (mx - mn);
	pix = clamp(pix, mn - m, mx + m);

	return vec4(max(pix, 0.0), ec.a);
}

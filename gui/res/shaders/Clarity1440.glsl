// SPDX-License-Identifier: MIT
// Clarity1440: dual-radius inverse-sharpness-weighted detail recovery for 1080p -> 1440p (1.333x) streaming.
//
// Why this differs from 5-tap RCAS at 1.333x:
// - RCAS samples +-1 output pixel (= 0.75 source pixel at 1080p -> 1440p), so it only sees the interpolated
//   slope between adjacent 1080p pixels and tends to oversharpen hard edges while leaving soft textures blurry.
// - Clarity1440 uses a 13-tap dual-radius diamond kernel (inner +-1 px + outer diagonals and +-2 px = 1.5
//   source pixels) with inverse-sharpness weighting: it backs off on already-sharp high-contrast edges (HUD,
//   silhouettes) and focuses detail recovery on soft 1080p textures (foliage, asphalt, distant geometry).
// - A flat-area luma gate keeps dark skies and smooth surfaces clean, and a strict 3x3 RGB overshoot clamp
//   prevents ringing halos.
//
// The SHARPNESS define below is replaced at load time from the sharpness setting (0 % loads no hook).
//!HOOK OUTPUT
//!BIND HOOKED
//!DESC Clarity1440 adaptive detail (output, clamped)

#define OVERSHOOT 0.04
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

	// Diagonals (+-1, +-1 output px)
	vec3 a  = HOOKED_texOff(vec2(-1.0, -1.0)).rgb;
	vec3 c  = HOOKED_texOff(vec2( 1.0, -1.0)).rgb;
	vec3 g  = HOOKED_texOff(vec2(-1.0,  1.0)).rgb;
	vec3 i  = HOOKED_texOff(vec2( 1.0,  1.0)).rgb;

	// Outer ring (+-2 output px = 1.5 source pixels at 1080p -> 1440p)
	vec3 b2 = HOOKED_texOff(vec2( 0.0, -2.0)).rgb;
	vec3 d2 = HOOKED_texOff(vec2(-2.0,  0.0)).rgb;
	vec3 f2 = HOOKED_texOff(vec2( 2.0,  0.0)).rgb;
	vec3 h2 = HOOKED_texOff(vec2( 0.0,  2.0)).rgb;

	float eL  = c1440_luma(e);
	float bL  = c1440_luma(b),  dL  = c1440_luma(d),  fL  = c1440_luma(f),  hL  = c1440_luma(h);
	float aL  = c1440_luma(a),  cL  = c1440_luma(c),  gL  = c1440_luma(g),  iL  = c1440_luma(i);
	float b2L = c1440_luma(b2), d2L = c1440_luma(d2), f2L = c1440_luma(f2), h2L = c1440_luma(h2);

	// Dual-scale high-pass: fine edge crispness + 1080p-scale texture clarity
	float d_fine = eL - 0.25 * (bL + dL + fL + hL);
	float d_mid  = eL - 0.125 * (aL + cL + gL + iL + b2L + d2L + f2L + h2L);
	float detail = 0.45 * d_fine + 0.55 * d_mid;

	// Inverse-sharpness curve: back off on already-sharp high-contrast edges (HUD/text),
	// focus boost on soft/blurry 1080p textures.
	float edge_grad = max(max(abs(bL - hL), abs(dL - fL)), max(abs(aL - iL), abs(cL - gL)));
	float soft_weight = 1.0 / (1.0 + edge_grad * 4.5);

	// Flat-area noise gate across 3x3 neighbourhood
	float mnL = min(eL, min(min(min(bL, dL), min(fL, hL)), min(min(aL, cL), min(gL, iL))));
	float mxL = max(eL, max(max(max(bL, dL), max(fL, hL)), max(max(aL, cL), max(gL, iL))));
	float gate = smoothstep(0.015, 0.055, mxL - mnL);

	// Slider-controlled strength: 50 % (SHARPNESS=1.0) -> 0.45, 100 % (SHARPNESS=0.0) -> 0.90
	float strength = 0.90 * exp2(-SHARPNESS);
	vec3 pix = e + vec3(detail * strength * soft_weight * gate);

	// Strict 3x3 RGB overshoot clamp to prevent halos next to hard edges
	vec3 mn = min(e, min(min(min(b, d), min(f, h)), min(min(a, c), min(g, i))));
	vec3 mx = max(e, max(max(max(b, d), max(f, h)), max(max(a, c), max(g, i))));
	vec3 m = OVERSHOOT * (mx - mn);
	pix = clamp(pix, mn - m, mx + m);

	return vec4(clamp(pix, 0.0, 1.0), ec.a);
}

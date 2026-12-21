// SPDX-License-Identifier: MIT
// SSimSR: 2-pass structural similarity (SSIM) variance-guided detail recovery for 1080p to 1440p streaming.
//
// Pass 1 computes local luma mean and variance on a half-resolution grid (fast, ~0.15 ms).
// Pass 2 restores structural micro-contrast (Y - mu) weighted by local standard deviation so soft
// upscaled textures gain clarity while high-contrast edges and flat codec areas stay clean.
//
// The SHARPNESS define below is replaced at load time from the sharpness setting (0 % loads no hook).

//!HOOK OUTPUT
//!BIND HOOKED
//!SAVE SSIM_STATS
//!WIDTH HOOKED.w 2 /
//!HEIGHT HOOKED.h 2 /
//!COMPONENTS 2
//!DESC SSimSR local mean and variance

float ssim_luma(vec3 c)
{
	return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

vec4 hook()
{
	// 3x3 Gaussian-weighted mean and second moment in output pixel space
	float w0 = 0.25;
	float w1 = 0.125;
	float w2 = 0.0625;

	float c00 = ssim_luma(HOOKED_texOff(vec2(-1.0, -1.0)).rgb);
	float c10 = ssim_luma(HOOKED_texOff(vec2( 0.0, -1.0)).rgb);
	float c20 = ssim_luma(HOOKED_texOff(vec2( 1.0, -1.0)).rgb);
	float c01 = ssim_luma(HOOKED_texOff(vec2(-1.0,  0.0)).rgb);
	float c11 = ssim_luma(HOOKED_texOff(vec2( 0.0,  0.0)).rgb);
	float c21 = ssim_luma(HOOKED_texOff(vec2( 1.0,  0.0)).rgb);
	float c02 = ssim_luma(HOOKED_texOff(vec2(-1.0,  1.0)).rgb);
	float c12 = ssim_luma(HOOKED_texOff(vec2( 0.0,  1.0)).rgb);
	float c22 = ssim_luma(HOOKED_texOff(vec2( 1.0,  1.0)).rgb);

	float mu = w0 * c11 + w1 * (c10 + c01 + c21 + c12) + w2 * (c00 + c20 + c02 + c22);
	float m2 = w0 * (c11 * c11)
	         + w1 * (c10 * c10 + c01 * c01 + c21 * c21 + c12 * c12)
	         + w2 * (c00 * c00 + c20 * c20 + c02 * c02 + c22 * c22);
	float var = max(m2 - mu * mu, 0.0);
	return vec4(mu, sqrt(var), 0.0, 1.0);
}

//!HOOK OUTPUT
//!BIND HOOKED
//!BIND SSIM_STATS
//!DESC SSimSR structural detail recovery (output, clamped)

#define OVERSHOOT 0.03
#define SHARPNESS 0.0 // 0.0 = strongest (100 %), each +1.0 halves strength (replaced at load time)

float ssim_luma2(vec3 c)
{
	return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

vec4 hook()
{
	vec4 ec = HOOKED_texOff(vec2(0.0, 0.0));
	vec3 e = ec.rgb;
	vec3 b = HOOKED_texOff(vec2( 0.0, -1.0)).rgb;
	vec3 d = HOOKED_texOff(vec2(-1.0,  0.0)).rgb;
	vec3 f = HOOKED_texOff(vec2( 1.0,  0.0)).rgb;
	vec3 h = HOOKED_texOff(vec2( 0.0,  1.0)).rgb;

	vec2 st = SSIM_STATS_tex(SSIM_STATS_pos).xy;
	float mu = st.x;
	float sigma = st.y;
	float eL = ssim_luma2(e);

	// Structural contrast relative to local mean, damped on already-strong edges (high sigma),
	// gated out on flat codec surfaces and dark skies, and applied with luma-preserving scaling.
	float gate = smoothstep(0.008, 0.032, sigma) * smoothstep(0.02, 0.12, eL);
	float damp = 1.0 / (1.0 + sigma * 6.0);
	float strength = 1.10 * exp2(-SHARPNESS);
	float delta = (eL - mu) * strength * damp * gate;

	vec3 pix = e * (1.0 + delta / max(eL, 0.10));
	vec3 mn = min(e, min(min(b, d), min(f, h)));
	vec3 mx = max(e, max(max(b, d), max(f, h)));
	vec3 m = OVERSHOOT * (mx - mn);
	pix = clamp(pix, mn - m, mx + m);

	return vec4(max(pix, 0.0), ec.a);
}

// SPDX-License-Identifier: MIT
// ZeroBP-1440: Phase-Compensated Real-Time Back-Projection Super-Resolution for 1080p -> 1440p gaming.
//
// How ZeroBP-1440 differs from standard sharpeners (RCAS, CAS, Clarity1440):
// 1. Pass 1 (LINEAR): forces linear-light scaling and captures exact pre-scaled 1080p perceptual luma
//    (ZBP_SRC = sqrt(linear_luma)) in the exact same color space as SCALED (works for Fast, Balanced,
//    Best, SDR, and HDR alike).
// 2. Pass 2 (SCALED): downsamples the upscaled image back onto the exact 1080p grid using 4 hardware
//    bilinear taps (+-0.25 * ZBP_SRC_pt, exact area box for any upscale ratio) and stores the signed
//    physical residual (encoded around 0.5 so both FP16 and UNORM FBOs preserve negative values).
// 3. Pass 3 (SCALED): combines the physical back-projection residual with rational phase-compensated
//    MTF detail, applied with luma-preserving RGB scaling in linear light, dark-luma rolloff, and a
//    tight local RGB overshoot clamp (HDR-safe).
// 4. Pass 4 (OUTPUT, only when not upscaling): lightweight 9-tap MTF detail pass for 1:1 playback.
//
// The SHARPNESS define is replaced at load time from the Sharpness slider (0 % loads no hook).

//!HOOK LINEAR
//!BIND HOOKED
//!SAVE ZBP_SRC
//!COMPONENTS 1
//!WHEN OUTPUT.w MAIN.w > OUTPUT.h MAIN.h > *
//!DESC ZeroBP-1440 pass 1 (capture 1080p linear source luma)

vec4 hook()
{
	vec3 c = max(HOOKED_tex(HOOKED_pos).rgb, 0.0);
	float y = sqrt(dot(c, vec3(0.2126, 0.7152, 0.0722)));
	return vec4(y, 0.0, 0.0, 1.0);
}

//!HOOK SCALED
//!BIND HOOKED
//!BIND ZBP_SRC
//!WIDTH ZBP_SRC.w
//!HEIGHT ZBP_SRC.h
//!SAVE ZBP_ERR
//!COMPONENTS 1
//!WHEN OUTPUT.w MAIN.w > OUTPUT.h MAIN.h > *
//!DESC ZeroBP-1440 pass 2 (exact 1080p back-projection residual)

float zbp_pluma2(vec3 c)
{
	return sqrt(max(dot(c, vec3(0.2126, 0.7152, 0.0722)), 0.0));
}

vec4 hook()
{
	// Four bilinear taps at +-0.25 source px = exact area box footprint for any upscale ratio
	// (0.25 / 1920 == 0.3333 / 2560 at 1080p -> 1440p).
	vec2 o = vec2(0.25) * ZBP_SRC_pt;
	float p0 = zbp_pluma2(HOOKED_tex(HOOKED_pos + vec2(-o.x, -o.y)).rgb);
	float p1 = zbp_pluma2(HOOKED_tex(HOOKED_pos + vec2( o.x, -o.y)).rgb);
	float p2 = zbp_pluma2(HOOKED_tex(HOOKED_pos + vec2(-o.x,  o.y)).rgb);
	float p3 = zbp_pluma2(HOOKED_tex(HOOKED_pos + vec2( o.x,  o.y)).rgb);
	float predL = 0.25 * (p0 + p1 + p2 + p3);
	float trueL = ZBP_SRC_tex(ZBP_SRC_pos).x;
	// Encode signed residual in [0, 1] so negative halo-cancelling residuals survive even UNORM FBOs.
	float encoded = 0.5 + 0.5 * clamp(trueL - predL, -1.0, 1.0);
	return vec4(encoded, 0.0, 0.0, 1.0);
}

//!HOOK SCALED
//!BIND HOOKED
//!BIND ZBP_ERR
//!WHEN OUTPUT.w MAIN.w > OUTPUT.h MAIN.h > *
//!DESC ZeroBP-1440 pass 3 (phase-compensated back-projection + MTF detail)

#define OVERSHOOT 0.025
#define SHARPNESS 0.0 // 0.0 = strongest (100 %), each +1.0 halves strength (replaced at load time)

float zbp_pluma3(vec3 c)
{
	return sqrt(max(dot(c, vec3(0.2126, 0.7152, 0.0722)), 0.0));
}

vec4 hook()
{
	vec4 ec = HOOKED_texOff(vec2( 0.0,  0.0));
	vec3 e  = max(ec.rgb, 0.0);

	vec3 b  = max(HOOKED_texOff(vec2( 0.0, -1.0)).rgb, 0.0);
	vec3 d  = max(HOOKED_texOff(vec2(-1.0,  0.0)).rgb, 0.0);
	vec3 f  = max(HOOKED_texOff(vec2( 1.0,  0.0)).rgb, 0.0);
	vec3 h  = max(HOOKED_texOff(vec2( 0.0,  1.0)).rgb, 0.0);

	vec3 q0 = max(HOOKED_texOff(vec2(-1.25, -1.25)).rgb, 0.0);
	vec3 q1 = max(HOOKED_texOff(vec2( 1.25, -1.25)).rgb, 0.0);
	vec3 q2 = max(HOOKED_texOff(vec2(-1.25,  1.25)).rgb, 0.0);
	vec3 q3 = max(HOOKED_texOff(vec2( 1.25,  1.25)).rgb, 0.0);

	float eL  = zbp_pluma3(e);
	float bL  = zbp_pluma3(b),  dL  = zbp_pluma3(d),  fL  = zbp_pluma3(f),  hL  = zbp_pluma3(h);
	float q0L = zbp_pluma3(q0), q1L = zbp_pluma3(q1), q2L = zbp_pluma3(q2), q3L = zbp_pluma3(q3);

	// Subpixel phase on the source -> output lattice: 0 at source pixel center, 1 halfway between.
	vec2 fp = fract(ZBP_ERR_pos * ZBP_ERR_size - 0.5);
	vec2 ph = 4.0 * fp * (1.0 - fp);
	float phaseBlur = 0.5 * (ph.x + ph.y);

	// Decode exact signed back-projection residual + phase-compensated MTF detail (both perceptual luma).
	float bpErr = (ZBP_ERR_tex(ZBP_ERR_pos).x - 0.5) * 2.0;
	float gauss = 0.24 * eL + 0.12 * (bL + dL + fL + hL) + 0.07 * (q0L + q1L + q2L + q3L);
	float mtfDetail = (eL - gauss) * (0.75 + 0.55 * phaseBlur);

	float eg = max(max(abs(bL - hL), abs(dL - fL)), max(abs(q0L - q3L), abs(q1L - q2L)));
	float sw = 1.0 / (1.0 + eg * 2.5);
	float mnL = min(eL, min(min(bL, dL), min(fL, hL)));
	float mxL = max(eL, max(max(bL, dL), max(fL, hL)));
	float darkGate = smoothstep(0.02, 0.12, eL);
	float flatGate = smoothstep(0.012, 0.045, mxL - mnL);

	// Smoothly ramp both back-projection and MTF detail with the Sharpness slider.
	float strength = exp2(-SHARPNESS);
	float bpGain   = 1.15 * clamp(strength * 1.4, 0.0, 1.0);
	float delta    = (bpErr * bpGain + mtfDetail * 0.70 * strength * sw * flatGate) * darkGate;
	// eL is perceptual (sqrt of linear luma), so linear RGB scales by (new_eL / eL)^2.
	float pScale   = max(1.0 + delta / max(eL, 0.10), 0.0);
	vec3 pix       = e * (pScale * pScale);

	vec3 mn = min(e, min(min(min(b, d), min(f, h)), min(min(q0, q1), min(q2, q3))));
	vec3 mx = max(e, max(max(max(b, d), max(f, h)), max(max(q0, q1), max(q2, q3))));
	vec3 m  = OVERSHOOT * (mx - mn);
	pix = clamp(pix, mn - m, mx + m);

	return vec4(max(pix, 0.0), ec.a);
}

//!HOOK OUTPUT
//!BIND HOOKED
//!WHEN OUTPUT.w MAIN.w > OUTPUT.h MAIN.h > * !
//!DESC ZeroBP-1440 fallback (1:1 MTF detail pass when not upscaling)

#define OVERSHOOT 0.02
#define SHARPNESS 0.0 // 0.0 = strongest (100 %), each +1.0 halves strength (replaced at load time)

float zbp_luma4(vec3 c)
{
	return dot(c, vec3(0.2126, 0.7152, 0.0722));
}

vec4 hook()
{
	vec4 ec = HOOKED_texOff(vec2( 0.0,  0.0));
	vec3 e  = ec.rgb;
	vec3 b  = HOOKED_texOff(vec2( 0.0, -1.0)).rgb;
	vec3 d  = HOOKED_texOff(vec2(-1.0,  0.0)).rgb;
	vec3 f  = HOOKED_texOff(vec2( 1.0,  0.0)).rgb;
	vec3 h  = HOOKED_texOff(vec2( 0.0,  1.0)).rgb;
	vec3 q0 = HOOKED_texOff(vec2(-1.25, -1.25)).rgb;
	vec3 q1 = HOOKED_texOff(vec2( 1.25, -1.25)).rgb;
	vec3 q2 = HOOKED_texOff(vec2(-1.25,  1.25)).rgb;
	vec3 q3 = HOOKED_texOff(vec2( 1.25,  1.25)).rgb;

	float eL  = zbp_luma4(e);
	float bL  = zbp_luma4(b),  dL  = zbp_luma4(d),  fL  = zbp_luma4(f),  hL  = zbp_luma4(h);
	float q0L = zbp_luma4(q0), q1L = zbp_luma4(q1), q2L = zbp_luma4(q2), q3L = zbp_luma4(q3);

	float gauss  = 0.24 * eL + 0.12 * (bL + dL + fL + hL) + 0.07 * (q0L + q1L + q2L + q3L);
	float detail = eL - gauss;
	float eg = max(max(abs(bL - hL), abs(dL - fL)), max(abs(q0L - q3L), abs(q1L - q2L)));
	float sw = 1.0 / (1.0 + eg * 3.0);
	float mnL = min(eL, min(min(bL, dL), min(fL, hL)));
	float mxL = max(eL, max(max(bL, dL), max(fL, hL)));
	float gate = smoothstep(0.014, 0.048, mxL - mnL) * smoothstep(0.02, 0.12, eL);

	float strength = 1.15 * exp2(-SHARPNESS);
	float delta = detail * strength * sw * gate;
	vec3 pix = e * (1.0 + delta / max(eL, 0.10));

	vec3 mn = min(e, min(min(min(b, d), min(f, h)), min(min(q0, q1), min(q2, q3))));
	vec3 mx = max(e, max(max(max(b, d), max(f, h)), max(max(q0, q1), max(q2, q3))));
	vec3 m  = OVERSHOOT * (mx - mn);
	pix = clamp(pix, mn - m, mx + m);

	return vec4(max(pix, 0.0), ec.a);
}

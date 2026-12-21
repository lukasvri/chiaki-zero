// SPDX-License-Identifier: MIT
// ZeroWave-43 (AA-Safe): Exact 4:3 Rational Back-Projection + Edge-Width-Gated Super-Resolution.
//
// Designed for real-time 1080p -> 1440p PS5 gaming in libplacebo (Vulkan / D3D11 / OpenGL, SDR + HDR):
// 1. Pass 1 (LINEAR): captures 1080p source in perceptual sqrt(linear_rgb) + perceptual luma.
// 2. Three Exact Adjoint IBP stages (each: 1080p area-box residual -> 1080p edge-aware bilateral
//    preconditioner with 8-bit noise deadzone -> 1440p exact 2x2 area-overlap bilateral H^T).
// 3. Two Edge-Width-Gated Monotonic Shock passes between IBP stages: measures 2-pixel edge span along
//    the Scharr normal so blurred 1080p edges sharpen cleanly while crisp 1-pixel anti-aliased PS5
//    HUD text and icons stay smooth and natural.
// 4. Final OUTPUT fallback pass (only when not upscaling): lightweight 1:1 MTF detail pass. It must stay the last
//    pass: ZeroWaveNativeShader() (gui/src/picturelogic.cpp) cuts it out to run it alone at 1:1.
//
// The SHARPNESS define is replaced at load time from the Sharpness slider (0 % loads no hook).

//!HOOK LINEAR
//!BIND HOOKED
//!SAVE ZW_SRC
//!COMPONENTS 4
//!WHEN OUTPUT.w MAIN.w > OUTPUT.h MAIN.h > *
//!DESC ZeroWave-43 pass 1 (capture 1080p perceptual linear source)

vec4 hook()
{
	vec3 p = sqrt(max(HOOKED_tex(HOOKED_pos).rgb, 0.0));
	float y = dot(p, vec3(0.2126, 0.7152, 0.0722));
	return vec4(p, y);
}

// ==================== IBP Stage 1 (gain 1.30, sigma 0.14, precond 0.24) ====================

//!HOOK SCALED
//!BIND HOOKED
//!BIND ZW_SRC
//!WIDTH ZW_SRC.w
//!HEIGHT ZW_SRC.h
//!SAVE ZW_ERR
//!COMPONENTS 4
//!WHEN OUTPUT.w MAIN.w > OUTPUT.h MAIN.h > *
//!DESC ZeroWave-43 pass 2 (IBP1 exact area-box residual)

vec4 hook()
{
	vec2 o = vec2(0.25) * ZW_SRC_pt;
	vec3 p0 = sqrt(max(HOOKED_tex(HOOKED_pos + vec2(-o.x, -o.y)).rgb, 0.0));
	vec3 p1 = sqrt(max(HOOKED_tex(HOOKED_pos + vec2( o.x, -o.y)).rgb, 0.0));
	vec3 p2 = sqrt(max(HOOKED_tex(HOOKED_pos + vec2(-o.x,  o.y)).rgb, 0.0));
	vec3 p3 = sqrt(max(HOOKED_tex(HOOKED_pos + vec2( o.x,  o.y)).rgb, 0.0));
	vec3 pred = 0.25 * (p0 + p1 + p2 + p3);
	vec3 err = ZW_SRC_tex(ZW_SRC_pos).rgb - pred;
	float predL = dot(pred, vec3(0.2126, 0.7152, 0.0722));
	return vec4(0.5 + 0.5 * clamp(err, -1.0, 1.0), predL);
}

//!HOOK SCALED
//!BIND ZW_ERR
//!BIND ZW_SRC
//!WIDTH ZW_SRC.w
//!HEIGHT ZW_SRC.h
//!SAVE ZW_PRE
//!COMPONENTS 4
//!WHEN OUTPUT.w MAIN.w > OUTPUT.h MAIN.h > *
//!DESC ZeroWave-43 pass 3 (IBP1 edge-aware bilateral preconditioner)

vec4 hook()
{
	vec4 ec = ZW_ERR_texOff(vec2( 0.0,  0.0));
	vec3 errC = (ec.rgb - 0.5) * 2.0;
	float errMag = max(abs(errC.r), max(abs(errC.g), abs(errC.b)));
	float dGate = smoothstep(0.0025, 0.0075, errMag);
	if (dGate < 0.001)
		return vec4(0.5, 0.5, 0.5, ec.a);

	float cL = ZW_SRC_texOff(vec2( 0.0,  0.0)).a;
	float lL = ZW_SRC_texOff(vec2(-1.0,  0.0)).a;
	float lR = ZW_SRC_texOff(vec2( 1.0,  0.0)).a;
	float lU = ZW_SRC_texOff(vec2( 0.0, -1.0)).a;
	float lD = ZW_SRC_texOff(vec2( 0.0,  1.0)).a;

	vec3 eL = (ZW_ERR_texOff(vec2(-1.0,  0.0)).rgb - 0.5) * 2.0;
	vec3 eR = (ZW_ERR_texOff(vec2( 1.0,  0.0)).rgb - 0.5) * 2.0;
	vec3 eU = (ZW_ERR_texOff(vec2( 0.0, -1.0)).rgb - 0.5) * 2.0;
	vec3 eD = (ZW_ERR_texOff(vec2( 0.0,  1.0)).rgb - 0.5) * 2.0;

	const float k = 0.24;
	const float inv2Sig2 = 1.0 / (2.0 * 0.18 * 0.18);
	float wL = k * exp(-(cL - lL) * (cL - lL) * inv2Sig2);
	float wR = k * exp(-(cL - lR) * (cL - lR) * inv2Sig2);
	float wU = k * exp(-(cL - lU) * (cL - lU) * inv2Sig2);
	float wD = k * exp(-(cL - lD) * (cL - lD) * inv2Sig2);

	vec3 pre = ((1.0 + wL + wR + wU + wD) * errC - (eL * wL + eR * wR + eU * wU + eD * wD)) * dGate;
	return vec4(0.5 + 0.5 * clamp(pre, -1.0, 1.0), ec.a);
}

//!HOOK SCALED
//!BIND HOOKED
//!BIND ZW_PRE
//!WHEN OUTPUT.w MAIN.w > OUTPUT.h MAIN.h > *
//!DESC ZeroWave-43 pass 4 (IBP1 exact 2x2 bilateral adjoint projection)

#define SHARPNESS 0.0

vec4 hook()
{
	vec4 ec = HOOKED_tex(HOOKED_pos);
	vec3 e = sqrt(max(ec.rgb, 0.0));
	float eL = dot(e, vec3(0.2126, 0.7152, 0.0722));
	float darkGate = smoothstep(0.035, 0.095, eL);
	if (darkGate < 0.001)
		return ec;

	vec2 px = floor(HOOKED_pos * HOOKED_size);
	vec2 ratio = ZW_PRE_size / HOOKED_size;
	vec2 s0 = px * ratio;
	vec2 s1 = (px + 1.0) * ratio;
	vec2 i0 = floor(s0);
	vec2 i1 = i0 + 1.0;
	vec2 wa0 = min(i1, s1) - s0;
	vec2 wa1 = max(s1 - i1, 0.0);

	vec2 mnUV = 0.5 * ZW_PRE_pt;
	vec2 mxUV = 1.0 - mnUV;
	vec2 uv0 = clamp((i0 + 0.5) * ZW_PRE_pt, mnUV, mxUV);
	vec2 uv1 = clamp((i1 + 0.5) * ZW_PRE_pt, mnUV, mxUV);

	vec4 t00 = ZW_PRE_tex(vec2(uv0.x, uv0.y));
	vec4 t10 = ZW_PRE_tex(vec2(uv1.x, uv0.y));
	vec4 t01 = ZW_PRE_tex(vec2(uv0.x, uv1.y));
	vec4 t11 = ZW_PRE_tex(vec2(uv1.x, uv1.y));

	const float inv2Sig2 = 1.0 / (2.0 * 0.14 * 0.14);
	float w00 = wa0.x * wa0.y * (exp(-(eL - t00.a) * (eL - t00.a) * inv2Sig2) + 0.01);
	float w10 = wa1.x * wa0.y * (exp(-(eL - t10.a) * (eL - t10.a) * inv2Sig2) + 0.01);
	float w01 = wa0.x * wa1.y * (exp(-(eL - t01.a) * (eL - t01.a) * inv2Sig2) + 0.01);
	float w11 = wa1.x * wa1.y * (exp(-(eL - t11.a) * (eL - t11.a) * inv2Sig2) + 0.01);

	vec3 err = ((t00.rgb - 0.5) * w00 + (t10.rgb - 0.5) * w10 + (t01.rgb - 0.5) * w01 + (t11.rgb - 0.5) * w11) * 2.0;
	float wsum = max(w00 + w10 + w01 + w11, 1e-6);
	float gain = 1.30 * clamp(exp2(-SHARPNESS) * 1.15, 0.0, 1.0);
	vec3 pNew = max(e + (err / wsum) * gain * darkGate, 0.0);
	return vec4(pNew * pNew, ec.a);
}

// ==================== Width-Gated Monotonic Shock 1 (amt 0.48) ====================

//!HOOK SCALED
//!BIND HOOKED
//!BIND ZW_SRC
//!WHEN OUTPUT.w MAIN.w > OUTPUT.h MAIN.h > *
//!DESC ZeroWave-43 pass 5 (edge-width-gated monotonic shock 1)

#define SHARPNESS 0.0

vec3 zw_p1(vec2 pos)
{
	return sqrt(max(HOOKED_tex(pos).rgb, 0.0));
}

float zw_l1(vec3 p)
{
	return dot(p, vec3(0.2126, 0.7152, 0.0722));
}

vec4 hook()
{
	vec4 ec = HOOKED_tex(HOOKED_pos);
	vec3 e = sqrt(max(ec.rgb, 0.0));
	float eL = zw_l1(e);
	float darkGate = smoothstep(0.03, 0.09, eL);
	if (darkGate < 0.001)
		return ec;

	float lTL = zw_l1(sqrt(max(HOOKED_texOff(vec2(-1.0, -1.0)).rgb, 0.0)));
	float lT  = zw_l1(sqrt(max(HOOKED_texOff(vec2( 0.0, -1.0)).rgb, 0.0)));
	float lTR = zw_l1(sqrt(max(HOOKED_texOff(vec2( 1.0, -1.0)).rgb, 0.0)));
	float lL  = zw_l1(sqrt(max(HOOKED_texOff(vec2(-1.0,  0.0)).rgb, 0.0)));
	float lR  = zw_l1(sqrt(max(HOOKED_texOff(vec2( 1.0,  0.0)).rgb, 0.0)));
	float lBL = zw_l1(sqrt(max(HOOKED_texOff(vec2(-1.0,  1.0)).rgb, 0.0)));
	float lB  = zw_l1(sqrt(max(HOOKED_texOff(vec2( 0.0,  1.0)).rgb, 0.0)));
	float lBR = zw_l1(sqrt(max(HOOKED_texOff(vec2( 1.0,  1.0)).rgb, 0.0)));

	float gx = (3.0 * lTR + 10.0 * lR + 3.0 * lBR) - (3.0 * lTL + 10.0 * lL + 3.0 * lBL);
	float gy = (3.0 * lBL + 10.0 * lB + 3.0 * lBR) - (3.0 * lTL + 10.0 * lT + 3.0 * lTR);
	float gMag = length(vec2(gx, gy));
	if (gMag < 0.06)
		return ec;

	vec2 n = vec2(gx, gy) / gMag;
	vec2 t = vec2(-n.y, n.x);
	vec3 pN1 = zw_p1(HOOKED_pos + n * HOOKED_pt);
	vec3 pN2 = zw_p1(HOOKED_pos - n * HOOKED_pt);
	float lN1 = zw_l1(pN1);
	float lN2 = zw_l1(pN2);

	if ((eL - lN1) * (eL - lN2) >= 0.0)
		return ec;

	// Edge-width gate: crisp 1px anti-aliased PS5 HUD edges have span1/span2 ~ 1.0 and stay untouched.
	float lF1 = zw_l1(zw_p1(HOOKED_pos + 2.0 * n * HOOKED_pt));
	float lF2 = zw_l1(zw_p1(HOOKED_pos - 2.0 * n * HOOKED_pt));
	float span1 = abs(lN1 - lN2);
	float span2 = abs(lF1 - lF2);
	float widthGate = smoothstep(0.96, 0.72, span1 / max(span2, 1e-4));

	vec3 pT1 = zw_p1(HOOKED_pos + t * HOOKED_pt);
	vec3 pT2 = zw_p1(HOOKED_pos - t * HOOKED_pt);
	float gradT = abs(zw_l1(pT1) - zw_l1(pT2));
	float coh = clamp((span1 - gradT) / max(span1 + gradT, 1e-4), 0.0, 1.0);
	float contrastGate = smoothstep(0.24, 0.50, span1);
	float gate = widthGate * smoothstep(0.14, 0.44, coh) * contrastGate * darkGate;

	float iEtaEta = lN1 + lN2 - 2.0 * eL;
	float amt = 0.48 * exp2(-SHARPNESS);
	float stepV = clamp(-tanh(iEtaEta * 16.0) * amt * gate, -0.65, 0.65);
	vec3 target = (stepV >= 0.0) ? ((lN1 > lN2) ? pN1 : pN2) : ((lN1 < lN2) ? pN1 : pN2);
	vec3 r = mix(e, target, abs(stepV));

	if (coh > 0.70) {
		float a = 0.04 * exp2(-SHARPNESS) * smoothstep(0.70, 0.92, coh) * contrastGate;
		r = mix(r, 0.5 * (pT1 + pT2), a);
	}
	r = max(r, 0.0);
	return vec4(r * r, ec.a);
}

// ==================== IBP Stage 2 (gain 1.22, sigma 0.10, precond 0.20) ====================

//!HOOK SCALED
//!BIND HOOKED
//!BIND ZW_SRC
//!WIDTH ZW_SRC.w
//!HEIGHT ZW_SRC.h
//!SAVE ZW_ERR
//!COMPONENTS 4
//!WHEN OUTPUT.w MAIN.w > OUTPUT.h MAIN.h > *
//!DESC ZeroWave-43 pass 6 (IBP2 exact area-box residual)

vec4 hook()
{
	vec2 o = vec2(0.25) * ZW_SRC_pt;
	vec3 p0 = sqrt(max(HOOKED_tex(HOOKED_pos + vec2(-o.x, -o.y)).rgb, 0.0));
	vec3 p1 = sqrt(max(HOOKED_tex(HOOKED_pos + vec2( o.x, -o.y)).rgb, 0.0));
	vec3 p2 = sqrt(max(HOOKED_tex(HOOKED_pos + vec2(-o.x,  o.y)).rgb, 0.0));
	vec3 p3 = sqrt(max(HOOKED_tex(HOOKED_pos + vec2( o.x,  o.y)).rgb, 0.0));
	vec3 pred = 0.25 * (p0 + p1 + p2 + p3);
	vec3 err = ZW_SRC_tex(ZW_SRC_pos).rgb - pred;
	float predL = dot(pred, vec3(0.2126, 0.7152, 0.0722));
	return vec4(0.5 + 0.5 * clamp(err, -1.0, 1.0), predL);
}

//!HOOK SCALED
//!BIND ZW_ERR
//!BIND ZW_SRC
//!WIDTH ZW_SRC.w
//!HEIGHT ZW_SRC.h
//!SAVE ZW_PRE
//!COMPONENTS 4
//!WHEN OUTPUT.w MAIN.w > OUTPUT.h MAIN.h > *
//!DESC ZeroWave-43 pass 7 (IBP2 edge-aware bilateral preconditioner)

vec4 hook()
{
	vec4 ec = ZW_ERR_texOff(vec2( 0.0,  0.0));
	vec3 errC = (ec.rgb - 0.5) * 2.0;
	float errMag = max(abs(errC.r), max(abs(errC.g), abs(errC.b)));
	float dGate = smoothstep(0.0025, 0.0075, errMag);
	if (dGate < 0.001)
		return vec4(0.5, 0.5, 0.5, ec.a);

	float cL = ZW_SRC_texOff(vec2( 0.0,  0.0)).a;
	float lL = ZW_SRC_texOff(vec2(-1.0,  0.0)).a;
	float lR = ZW_SRC_texOff(vec2( 1.0,  0.0)).a;
	float lU = ZW_SRC_texOff(vec2( 0.0, -1.0)).a;
	float lD = ZW_SRC_texOff(vec2( 0.0,  1.0)).a;

	vec3 eL = (ZW_ERR_texOff(vec2(-1.0,  0.0)).rgb - 0.5) * 2.0;
	vec3 eR = (ZW_ERR_texOff(vec2( 1.0,  0.0)).rgb - 0.5) * 2.0;
	vec3 eU = (ZW_ERR_texOff(vec2( 0.0, -1.0)).rgb - 0.5) * 2.0;
	vec3 eD = (ZW_ERR_texOff(vec2( 0.0,  1.0)).rgb - 0.5) * 2.0;

	const float k = 0.20;
	const float inv2Sig2 = 1.0 / (2.0 * 0.15 * 0.15);
	float wL = k * exp(-(cL - lL) * (cL - lL) * inv2Sig2);
	float wR = k * exp(-(cL - lR) * (cL - lR) * inv2Sig2);
	float wU = k * exp(-(cL - lU) * (cL - lU) * inv2Sig2);
	float wD = k * exp(-(cL - lD) * (cL - lD) * inv2Sig2);

	vec3 pre = ((1.0 + wL + wR + wU + wD) * errC - (eL * wL + eR * wR + eU * wU + eD * wD)) * dGate;
	return vec4(0.5 + 0.5 * clamp(pre, -1.0, 1.0), ec.a);
}

//!HOOK SCALED
//!BIND HOOKED
//!BIND ZW_PRE
//!WHEN OUTPUT.w MAIN.w > OUTPUT.h MAIN.h > *
//!DESC ZeroWave-43 pass 8 (IBP2 exact 2x2 bilateral adjoint projection)

#define SHARPNESS 0.0

vec4 hook()
{
	vec4 ec = HOOKED_tex(HOOKED_pos);
	vec3 e = sqrt(max(ec.rgb, 0.0));
	float eL = dot(e, vec3(0.2126, 0.7152, 0.0722));
	float darkGate = smoothstep(0.035, 0.095, eL);
	if (darkGate < 0.001)
		return ec;

	vec2 px = floor(HOOKED_pos * HOOKED_size);
	vec2 ratio = ZW_PRE_size / HOOKED_size;
	vec2 s0 = px * ratio;
	vec2 s1 = (px + 1.0) * ratio;
	vec2 i0 = floor(s0);
	vec2 i1 = i0 + 1.0;
	vec2 wa0 = min(i1, s1) - s0;
	vec2 wa1 = max(s1 - i1, 0.0);

	vec2 mnUV = 0.5 * ZW_PRE_pt;
	vec2 mxUV = 1.0 - mnUV;
	vec2 uv0 = clamp((i0 + 0.5) * ZW_PRE_pt, mnUV, mxUV);
	vec2 uv1 = clamp((i1 + 0.5) * ZW_PRE_pt, mnUV, mxUV);

	vec4 t00 = ZW_PRE_tex(vec2(uv0.x, uv0.y));
	vec4 t10 = ZW_PRE_tex(vec2(uv1.x, uv0.y));
	vec4 t01 = ZW_PRE_tex(vec2(uv0.x, uv1.y));
	vec4 t11 = ZW_PRE_tex(vec2(uv1.x, uv1.y));

	const float inv2Sig2 = 1.0 / (2.0 * 0.10 * 0.10);
	float w00 = wa0.x * wa0.y * (exp(-(eL - t00.a) * (eL - t00.a) * inv2Sig2) + 0.01);
	float w10 = wa1.x * wa0.y * (exp(-(eL - t10.a) * (eL - t10.a) * inv2Sig2) + 0.01);
	float w01 = wa0.x * wa1.y * (exp(-(eL - t01.a) * (eL - t01.a) * inv2Sig2) + 0.01);
	float w11 = wa1.x * wa1.y * (exp(-(eL - t11.a) * (eL - t11.a) * inv2Sig2) + 0.01);

	vec3 err = ((t00.rgb - 0.5) * w00 + (t10.rgb - 0.5) * w10 + (t01.rgb - 0.5) * w01 + (t11.rgb - 0.5) * w11) * 2.0;
	float wsum = max(w00 + w10 + w01 + w11, 1e-6);
	float gain = 1.22 * clamp(exp2(-SHARPNESS) * 1.15, 0.0, 1.0);
	vec3 pNew = max(e + (err / wsum) * gain * darkGate, 0.0);
	return vec4(pNew * pNew, ec.a);
}

// ==================== Width-Gated Monotonic Shock 2 (amt 0.36) ====================

//!HOOK SCALED
//!BIND HOOKED
//!BIND ZW_SRC
//!WHEN OUTPUT.w MAIN.w > OUTPUT.h MAIN.h > *
//!DESC ZeroWave-43 pass 9 (edge-width-gated monotonic shock 2)

#define SHARPNESS 0.0

vec3 zw_p2(vec2 pos)
{
	return sqrt(max(HOOKED_tex(pos).rgb, 0.0));
}

float zw_l2(vec3 p)
{
	return dot(p, vec3(0.2126, 0.7152, 0.0722));
}

vec4 hook()
{
	vec4 ec = HOOKED_tex(HOOKED_pos);
	vec3 e = sqrt(max(ec.rgb, 0.0));
	float eL = zw_l2(e);
	float darkGate = smoothstep(0.03, 0.09, eL);
	if (darkGate < 0.001)
		return ec;

	float lTL = zw_l2(sqrt(max(HOOKED_texOff(vec2(-1.0, -1.0)).rgb, 0.0)));
	float lT  = zw_l2(sqrt(max(HOOKED_texOff(vec2( 0.0, -1.0)).rgb, 0.0)));
	float lTR = zw_l2(sqrt(max(HOOKED_texOff(vec2( 1.0, -1.0)).rgb, 0.0)));
	float lL  = zw_l2(sqrt(max(HOOKED_texOff(vec2(-1.0,  0.0)).rgb, 0.0)));
	float lR  = zw_l2(sqrt(max(HOOKED_texOff(vec2( 1.0,  0.0)).rgb, 0.0)));
	float lBL = zw_l2(sqrt(max(HOOKED_texOff(vec2(-1.0,  1.0)).rgb, 0.0)));
	float lB  = zw_l2(sqrt(max(HOOKED_texOff(vec2( 0.0,  1.0)).rgb, 0.0)));
	float lBR = zw_l2(sqrt(max(HOOKED_texOff(vec2( 1.0,  1.0)).rgb, 0.0)));

	float gx = (3.0 * lTR + 10.0 * lR + 3.0 * lBR) - (3.0 * lTL + 10.0 * lL + 3.0 * lBL);
	float gy = (3.0 * lBL + 10.0 * lB + 3.0 * lBR) - (3.0 * lTL + 10.0 * lT + 3.0 * lTR);
	float gMag = length(vec2(gx, gy));
	if (gMag < 0.06)
		return ec;

	vec2 n = vec2(gx, gy) / gMag;
	vec2 t = vec2(-n.y, n.x);
	vec3 pN1 = zw_p2(HOOKED_pos + n * HOOKED_pt);
	vec3 pN2 = zw_p2(HOOKED_pos - n * HOOKED_pt);
	float lN1 = zw_l2(pN1);
	float lN2 = zw_l2(pN2);

	if ((eL - lN1) * (eL - lN2) >= 0.0)
		return ec;

	float lF1 = zw_l2(zw_p2(HOOKED_pos + 2.0 * n * HOOKED_pt));
	float lF2 = zw_l2(zw_p2(HOOKED_pos - 2.0 * n * HOOKED_pt));
	float span1 = abs(lN1 - lN2);
	float span2 = abs(lF1 - lF2);
	float widthGate = smoothstep(0.96, 0.72, span1 / max(span2, 1e-4));

	vec3 pT1 = zw_p2(HOOKED_pos + t * HOOKED_pt);
	vec3 pT2 = zw_p2(HOOKED_pos - t * HOOKED_pt);
	float gradT = abs(zw_l2(pT1) - zw_l2(pT2));
	float coh = clamp((span1 - gradT) / max(span1 + gradT, 1e-4), 0.0, 1.0);
	float contrastGate = smoothstep(0.26, 0.52, span1);
	float gate = widthGate * smoothstep(0.14, 0.44, coh) * contrastGate * darkGate;

	float iEtaEta = lN1 + lN2 - 2.0 * eL;
	float amt = 0.36 * exp2(-SHARPNESS);
	float stepV = clamp(-tanh(iEtaEta * 16.0) * amt * gate, -0.65, 0.65);
	vec3 target = (stepV >= 0.0) ? ((lN1 > lN2) ? pN1 : pN2) : ((lN1 < lN2) ? pN1 : pN2);
	vec3 r = mix(e, target, abs(stepV));

	if (coh > 0.70) {
		float a = 0.04 * exp2(-SHARPNESS) * smoothstep(0.70, 0.92, coh) * contrastGate;
		r = mix(r, 0.5 * (pT1 + pT2), a);
	}
	r = max(r, 0.0);
	return vec4(r * r, ec.a);
}

// ==================== IBP Stage 3 (final exact lock: gain 1.15, sigma 0.08, precond 0.16) ====================

//!HOOK SCALED
//!BIND HOOKED
//!BIND ZW_SRC
//!WIDTH ZW_SRC.w
//!HEIGHT ZW_SRC.h
//!SAVE ZW_ERR
//!COMPONENTS 4
//!WHEN OUTPUT.w MAIN.w > OUTPUT.h MAIN.h > *
//!DESC ZeroWave-43 pass 10 (IBP3 exact area-box residual)

vec4 hook()
{
	vec2 o = vec2(0.25) * ZW_SRC_pt;
	vec3 p0 = sqrt(max(HOOKED_tex(HOOKED_pos + vec2(-o.x, -o.y)).rgb, 0.0));
	vec3 p1 = sqrt(max(HOOKED_tex(HOOKED_pos + vec2( o.x, -o.y)).rgb, 0.0));
	vec3 p2 = sqrt(max(HOOKED_tex(HOOKED_pos + vec2(-o.x,  o.y)).rgb, 0.0));
	vec3 p3 = sqrt(max(HOOKED_tex(HOOKED_pos + vec2( o.x,  o.y)).rgb, 0.0));
	vec3 pred = 0.25 * (p0 + p1 + p2 + p3);
	vec3 err = ZW_SRC_tex(ZW_SRC_pos).rgb - pred;
	float predL = dot(pred, vec3(0.2126, 0.7152, 0.0722));
	return vec4(0.5 + 0.5 * clamp(err, -1.0, 1.0), predL);
}

//!HOOK SCALED
//!BIND ZW_ERR
//!BIND ZW_SRC
//!WIDTH ZW_SRC.w
//!HEIGHT ZW_SRC.h
//!SAVE ZW_PRE
//!COMPONENTS 4
//!WHEN OUTPUT.w MAIN.w > OUTPUT.h MAIN.h > *
//!DESC ZeroWave-43 pass 11 (IBP3 edge-aware bilateral preconditioner)

vec4 hook()
{
	vec4 ec = ZW_ERR_texOff(vec2( 0.0,  0.0));
	vec3 errC = (ec.rgb - 0.5) * 2.0;
	float errMag = max(abs(errC.r), max(abs(errC.g), abs(errC.b)));
	float dGate = smoothstep(0.0025, 0.0075, errMag);
	if (dGate < 0.001)
		return vec4(0.5, 0.5, 0.5, ec.a);

	float cL = ZW_SRC_texOff(vec2( 0.0,  0.0)).a;
	float lL = ZW_SRC_texOff(vec2(-1.0,  0.0)).a;
	float lR = ZW_SRC_texOff(vec2( 1.0,  0.0)).a;
	float lU = ZW_SRC_texOff(vec2( 0.0, -1.0)).a;
	float lD = ZW_SRC_texOff(vec2( 0.0,  1.0)).a;

	vec3 eL = (ZW_ERR_texOff(vec2(-1.0,  0.0)).rgb - 0.5) * 2.0;
	vec3 eR = (ZW_ERR_texOff(vec2( 1.0,  0.0)).rgb - 0.5) * 2.0;
	vec3 eU = (ZW_ERR_texOff(vec2( 0.0, -1.0)).rgb - 0.5) * 2.0;
	vec3 eD = (ZW_ERR_texOff(vec2( 0.0,  1.0)).rgb - 0.5) * 2.0;

	const float k = 0.16;
	const float inv2Sig2 = 1.0 / (2.0 * 0.14 * 0.14);
	float wL = k * exp(-(cL - lL) * (cL - lL) * inv2Sig2);
	float wR = k * exp(-(cL - lR) * (cL - lR) * inv2Sig2);
	float wU = k * exp(-(cL - lU) * (cL - lU) * inv2Sig2);
	float wD = k * exp(-(cL - lD) * (cL - lD) * inv2Sig2);

	vec3 pre = ((1.0 + wL + wR + wU + wD) * errC - (eL * wL + eR * wR + eU * wU + eD * wD)) * dGate;
	return vec4(0.5 + 0.5 * clamp(pre, -1.0, 1.0), ec.a);
}

//!HOOK SCALED
//!BIND HOOKED
//!BIND ZW_PRE
//!WHEN OUTPUT.w MAIN.w > OUTPUT.h MAIN.h > *
//!DESC ZeroWave-43 pass 12 (IBP3 final exact 2x2 bilateral lock)

#define SHARPNESS 0.0

vec4 hook()
{
	vec4 ec = HOOKED_tex(HOOKED_pos);
	vec3 e = sqrt(max(ec.rgb, 0.0));
	float eL = dot(e, vec3(0.2126, 0.7152, 0.0722));
	float darkGate = smoothstep(0.035, 0.095, eL);
	if (darkGate < 0.001)
		return ec;

	vec2 px = floor(HOOKED_pos * HOOKED_size);
	vec2 ratio = ZW_PRE_size / HOOKED_size;
	vec2 s0 = px * ratio;
	vec2 s1 = (px + 1.0) * ratio;
	vec2 i0 = floor(s0);
	vec2 i1 = i0 + 1.0;
	vec2 wa0 = min(i1, s1) - s0;
	vec2 wa1 = max(s1 - i1, 0.0);

	vec2 mnUV = 0.5 * ZW_PRE_pt;
	vec2 mxUV = 1.0 - mnUV;
	vec2 uv0 = clamp((i0 + 0.5) * ZW_PRE_pt, mnUV, mxUV);
	vec2 uv1 = clamp((i1 + 0.5) * ZW_PRE_pt, mnUV, mxUV);

	vec4 t00 = ZW_PRE_tex(vec2(uv0.x, uv0.y));
	vec4 t10 = ZW_PRE_tex(vec2(uv1.x, uv0.y));
	vec4 t01 = ZW_PRE_tex(vec2(uv0.x, uv1.y));
	vec4 t11 = ZW_PRE_tex(vec2(uv1.x, uv1.y));

	const float inv2Sig2 = 1.0 / (2.0 * 0.08 * 0.08);
	float w00 = wa0.x * wa0.y * (exp(-(eL - t00.a) * (eL - t00.a) * inv2Sig2) + 0.01);
	float w10 = wa1.x * wa0.y * (exp(-(eL - t10.a) * (eL - t10.a) * inv2Sig2) + 0.01);
	float w01 = wa0.x * wa1.y * (exp(-(eL - t01.a) * (eL - t01.a) * inv2Sig2) + 0.01);
	float w11 = wa1.x * wa1.y * (exp(-(eL - t11.a) * (eL - t11.a) * inv2Sig2) + 0.01);

	vec3 err = ((t00.rgb - 0.5) * w00 + (t10.rgb - 0.5) * w10 + (t01.rgb - 0.5) * w01 + (t11.rgb - 0.5) * w11) * 2.0;
	float wsum = max(w00 + w10 + w01 + w11, 1e-6);
	float gain = 1.15 * clamp(exp2(-SHARPNESS) * 1.15, 0.0, 1.0);
	vec3 pNew = max(e + (err / wsum) * gain * darkGate, 0.0);
	return vec4(pNew * pNew, ec.a);
}

// ==================== 1:1 Playback Fallback (not upscaling) ====================

//!HOOK OUTPUT
//!BIND HOOKED
//!WHEN OUTPUT.w MAIN.w > OUTPUT.h MAIN.h > * !
//!DESC ZeroWave-43 fallback (1:1 MTF detail pass when not upscaling)

#define OVERSHOOT 0.02
#define SHARPNESS 0.0

float zw_luma_out(vec3 c)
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

	float eL  = zw_luma_out(e);
	float bL  = zw_luma_out(b),  dL  = zw_luma_out(d),  fL  = zw_luma_out(f),  hL  = zw_luma_out(h);
	float q0L = zw_luma_out(q0), q1L = zw_luma_out(q1), q2L = zw_luma_out(q2), q3L = zw_luma_out(q3);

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

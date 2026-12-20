// MIT License
//
// Copyright (c) 2023 João Chrisóstomo
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

// SPDX-License-Identifier: MIT
// Based on CfL_Prediction.glsl by Artoriuz (MIT), https://github.com/Artoriuz/glsl-chroma-from-luma-prediction
// Modified for this fork (modifications under the same MIT licence, LICENSES/MIT.txt): reduced to two
// passes (one 1-2-1 horizontal luma low-pass at the chroma sample positions with a left-sited chroma shift),
// 12-tap regression only (the 8-tap fits and the smoothing pass were removed).
//
// Chroma from luma: 4:2:0 chroma upsampling guided by the full-resolution luma. Used by the Balanced and
// Best presets. In offline tests against a true 1440p reference it improved Cb/Cr by about 1.3-1.7 dB with
// luma unchanged, at roughly 0.25-0.6 ms of GPU time.
// SHIFT_X -0.5: the stream's chroma is left-sited (MPEG-2/H.264/HEVC default).
// Pass 1: luma low-passed and sampled at the chroma sample positions (LUMA_LR, chroma size).
// Pass 2: per luma pixel, 12-tap cubic spatial base + local linear regression C = alpha * L + beta over the
// same 12 chroma taps, mixed by the local luma/chroma correlation.

//!HOOK CHROMA
//!BIND HOOKED
//!BIND LUMA
//!SAVE LUMA_LR
//!WIDTH CHROMA.w
//!HEIGHT CHROMA.h
//!WHEN CHROMA.w LUMA.w <
//!COMPONENTS 1
//!DESC CfL luma downsample

#define SHIFT_X -0.5
#define SHIFT_Y 0.0

vec4 hook()
{
	vec2 p = LUMA_pos + vec2(SHIFT_X, SHIFT_Y) * LUMA_pt;
	// Two bilinear taps at +-0.5 px are algebraically identical to the 0.25/0.5/0.25 3-tap filter.
	float l = 0.5 * LUMA_tex(p - vec2(0.5 * LUMA_pt.x, 0.0)).x + 0.5 * LUMA_tex(p + vec2(0.5 * LUMA_pt.x, 0.0)).x;
	return vec4(l, 0.0, 0.0, 1.0);
}

//!HOOK CHROMA
//!BIND HOOKED
//!BIND LUMA
//!BIND LUMA_LR
//!WIDTH LUMA.w
//!HEIGHT LUMA.h
//!OFFSET ALIGN
//!WHEN CHROMA.w LUMA.w <
//!COMPONENTS 2
//!DESC CfL chroma upsample

#define CSHIFT_X 0.0
#define CSHIFT_Y 0.0
#define MIXMAX 0.8

float keys(float x)
{
	const float a = -0.75;
	x = abs(x);
	if (x < 1.0) return ((a + 2.0) * x - (a + 3.0)) * x * x + 1.0;
	if (x < 2.0) return ((a * x - 5.0 * a) * x + 8.0 * a) * x - 4.0 * a;
	return 0.0;
}

vec4 hook()
{
	vec2 pc = HOOKED_pos * HOOKED_size - 0.5 + vec2(CSHIFT_X, CSHIFT_Y);
	vec2 f = floor(pc), fr = pc - f;
	const ivec2 O[12] = ivec2[12](ivec2(0,-1), ivec2(1,-1), ivec2(-1,0), ivec2(0,0), ivec2(1,0), ivec2(2,0),
	                              ivec2(-1,1), ivec2(0,1), ivec2(1,1), ivec2(2,1), ivec2(0,2), ivec2(1,2));
	vec2 C[12]; float L[12];
	vec2 S = vec2(0.0); float wsum = 0.0;
	vec2 mC = vec2(0.0); float mL = 0.0, minL = 1e9, maxL = -1e9;
	for (int k = 0; k < 12; k++) {
		vec2 q = (f + vec2(O[k]) + 0.5) * HOOKED_pt;
		C[k] = HOOKED_tex(q).xy;
		L[k] = LUMA_LR_tex(q).x;
		float w = keys(min(length(vec2(O[k]) - fr), 2.0));
		S += w * C[k]; wsum += w;
		mC += C[k]; mL += L[k];
		minL = min(minL, L[k]); maxL = max(maxL, L[k]);
	}
	S /= wsum;
	vec2 cmin = min(min(C[3], C[4]), min(C[7], C[8]));
	vec2 cmax = max(max(C[3], C[4]), max(C[7], C[8]));
	S = mix(S, clamp(S, cmin, cmax), 0.8);
	mC /= 12.0; mL /= 12.0;
	float vL = 0.0; vec2 vC = vec2(0.0), cov = vec2(0.0);
	for (int k = 0; k < 12; k++) {
		float dl = L[k] - mL; vec2 dc = C[k] - mC;
		vL += dl * dl; vC += dc * dc; cov += dl * dc;
	}
	float Y0 = LUMA_tex(LUMA_pos).x;
	vec2 alpha = cov / max(vL, 1e-6);
	vec2 P = alpha * (Y0 - mL) + mC;
	vec2 corr = clamp(abs(cov) / max(sqrt(vL * vC), 1e-6), 0.0, 1.0);
	vec2 mixw = MIXMAX * corr * corr * corr * corr;
	float ext = max(max(Y0 - maxL, minL - Y0), 0.0) / max(maxL - minL, 1e-6);
	mixw *= clamp((8.0 - ext) / 4.0, 0.0, 1.0);
	return vec4(clamp(mix(S, P, mixw), 0.0, 1.0), 0.0, 1.0);
}

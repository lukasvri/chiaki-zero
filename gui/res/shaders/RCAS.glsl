// Copyright (c) 2021 Advanced Micro Devices, Inc. All rights reserved.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.

// SPDX-License-Identifier: MIT
// RCAS pass from AMD FidelityFX FSR v1.0.2 (FsrRcasF in ffx_fsr1.h; see also FSR.glsl, the mpv port by
// agyild). Modified for this fork: RGB output hook, edge gate and overshoot clamp. The modifications are
// released under the same MIT licence (LICENSES/MIT.txt).
//
// RCAS: robust contrast adaptive sharpening on the final output image, after the normal scaler.
// The SHARPNESS define below is replaced at load time from the sharpness setting (0 % loads no hook).
// Edge gate (smoothstep 0.02..0.06 on the local luma range): keeps edge sharpening but reduces how much
// flat-area codec noise is boosted. Overshoot clamp: limits halos next to hard edges.
//!HOOK OUTPUT
//!BIND HOOKED
//!DESC RCAS sharpen (output, clamped)

#define OVERSHOOT 0.05 // no overshoot past the local 4-neighbour range (+5 %); about -30 % halo in offline tests
#define SHARPNESS 0.0 // 0.0 = strongest, each +1.0 halves the sharpening (replaced at load time)
#define RCAS_LIMIT (0.25 - (1.0 / 16.0))

float rcas_luma(vec3 c) { return c.b * 0.5 + (c.r * 0.5 + c.g); }

vec4 hook()
{
	vec3 b = HOOKED_texOff(vec2( 0.0, -1.0)).rgb;
	vec3 d = HOOKED_texOff(vec2(-1.0,  0.0)).rgb;
	vec4 ec = HOOKED_texOff(vec2(0.0, 0.0));
	vec3 e = ec.rgb;
	vec3 f = HOOKED_texOff(vec2( 1.0,  0.0)).rgb;
	vec3 h = HOOKED_texOff(vec2( 0.0,  1.0)).rgb;

	vec3 mn4 = min(min(b, d), min(f, h));
	vec3 mx4 = max(max(b, d), max(f, h));
	vec3 hitMin = min(mn4, e) / (4.0 * mx4 + 1e-6);
	vec3 hitMax = (1.0 - max(mx4, e)) / (4.0 * mn4 - 4.0 - 1e-6);
	vec3 lobeRGB = max(-hitMin, hitMax);
	float lobe = max(-RCAS_LIMIT, min(max(lobeRGB.r, max(lobeRGB.g, lobeRGB.b)), 0.0)) * exp2(-SHARPNESS);

	// Less sharpening where the area is noisy (compression noise, film grain).
	float bL = rcas_luma(b), dL = rcas_luma(d), eL = rcas_luma(e), fL = rcas_luma(f), hL = rcas_luma(h);
	float nz = 0.25 * (bL + dL + fL + hL) - eL;
	float range = max(max(max(bL, dL), max(eL, fL)), hL) - min(min(min(bL, dL), min(eL, fL)), hL);
	nz = clamp(abs(nz) / max(range, 1e-6), 0.0, 1.0);
	lobe *= -0.5 * nz + 1.0;
	// Edge gate: little sharpening where local contrast is low (flat areas, where it only lifts codec noise)
	lobe *= smoothstep(0.02, 0.06, range);

	vec3 pix = (lobe * (b + d + f + h) + e) / (4.0 * lobe + 1.0);
	// Overshoot clamp: RCAS's lobe limit only keeps the result inside [0,1], so next to a step it pushes dark
	// pixels below the local minimum (and bright ones above the maximum): a halo. Keep it inside the
	// 4-neighbour range plus OVERSHOOT of that range. Steeper in-between edge pixels (the sharpening) stay.
	if (OVERSHOOT >= 0.0) {
		vec3 mn = min(mn4, e);
		vec3 mx = max(mx4, e);
		vec3 m = OVERSHOOT * (mx - mn);
		pix = clamp(pix, mn - m, mx + m);
	}
	return vec4(clamp(pix, 0.0, 1.0), ec.a);
}

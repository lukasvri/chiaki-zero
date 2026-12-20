// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Frame interpolation ("Smooth 30 -> 60"), see frameinterp.h.
#include "frameinterp.h"

#ifdef _WIN32
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <cstring>
#include <cstdio>
#include <string>
#include <chrono>
#include <thread>
#include <mutex>
#include <cstdlib>

#ifdef FRAMEINTERP_WITH_FFMPEG
extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
#include <libavutil/hwcontext_d3d11va.h>
}
#endif

namespace {

const char *kHlsl = R"HLSL(
cbuffer Params : register(b0)
{
	int2 gDst;       // dispatch domain (pixels or blocks)
	int2 gSrc;       // level size in pixels
	int2 gPrevGrid;  // coarser / own vector grid size
	float gScale;    // full-res pixels per level pixel
	float gStep;     // refinement step in level pixels
	int gRadius;     // refinement radius in steps
	float gLambda;   // smoothness weight (per level pixel of deviation)
	int gEnabled;
	int gForce;
	float2 gFull;    // full-res luma size
	float2 gT;       // reliability thresholds on the per-pixel matching error
	int2 gOut;       // upscaled output size (temporal upscaler)
	float gAlpha;    // history weight of the temporal upscaler
	float gSharp;    // sharpening amount 0..1
};
cbuffer Args : register(b1) { uint4 gTmpl[8]; };

SamplerState gLin : register(s0);

Texture2D<float> tA : register(t0);
Texture2D<float> tB : register(t1);
Texture2D<float2> tV : register(t2);
Texture2D<float2> tUVA : register(t3);
Texture2D<float2> tUVB : register(t4);
Texture2D<float4> tVP : register(t5);
Texture2D<float2> tVM : register(t6);
Texture2D<float> tHist : register(t7);
Texture2D<float> tMask : register(t8);

RWTexture2D<float> uOut : register(u0);
RWByteAddressBuffer uState : register(u1);
RWByteAddressBuffer uArgs : register(u2);
RWTexture2D<float2> uV : register(u3);
RWTexture2D<float4> uVP : register(u4);
RWTexture2D<float2> uOutUV : register(u5);
RWTexture2D<float> uHist : register(u6);

// ---- pyramid ---------------------------------------------------------------------------
[numthreads(8, 8, 1)]
void CSDown(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)gDst)) return;
	int2 s = int2(id.xy) * 2;
	int2 m = gSrc - 1;
	float v = tA[min(s, m)] + tA[min(s + int2(1, 0), m)] + tA[min(s + int2(0, 1), m)] + tA[min(s + int2(1, 1), m)];
	uOut[id.xy] = v * 0.25;
}

groupshared uint gsCnt;
groupshared uint gsSum;

// First pyramid level plus repeat detection against the previous input picture.
[numthreads(8, 8, 1)]
void CSDownDiff(uint3 id : SV_DispatchThreadID, uint gi : SV_GroupIndex)
{
	if (gi == 0) { gsCnt = 0; gsSum = 0; }
	GroupMemoryBarrierWithGroupSync();
	if (all(id.xy < (uint2)gDst)) {
		int2 s = int2(id.xy) * 2;
		int2 m = gSrc - 1;
		float acc = 0, sum = 0;
		uint cnt = 0;
		[unroll] for (int k = 0; k < 4; k++) {
			int2 o = min(s + int2(k & 1, k >> 1), m);
			float c = tA[o];
			float d = abs(c - tB[o]);
			acc += c;
			sum += d;
			cnt += d > (3.5 / 255.0) ? 1u : 0u;
		}
		uOut[id.xy] = acc * 0.25;
		InterlockedAdd(gsCnt, cnt);
		InterlockedAdd(gsSum, (uint)(sum * 255.0 + 0.5));
	}
	GroupMemoryBarrierWithGroupSync();
	if (gi == 0) {
		uint o;
		uState.InterlockedAdd(0, gsSum, o);
		uState.InterlockedAdd(4, gsCnt, o);
	}
}

// ---- decision (1 thread) ----------------------------------------------------------------
// state: 0 sad acc, 4 changed acc, 8 repeat history, 12 interpolate now, 16 frames, 20 repeats,
// 24 interpolated, 28 cuts, 32 active, 36 last changed, 40 last sad
[numthreads(1, 1, 1)]
void CSDecide(uint3 id : SV_DispatchThreadID)
{
	uint sum = uState.Load(0);
	uint cnt = uState.Load(4);
	uint hist = uState.Load(8);
	float n = gFull.x * gFull.y;
	float changed = cnt / n;
	float mad = sum / n;
	// Repeats are not always bit-exact: during motion the encoder refines the repeated picture
	// (mad 0.2..0.8), which overlaps with real changes in near-static scenes. So a frame counts
	// as a repeat when it is near-exact, or far smaller than the change before it.
	float prevMad = asfloat(uState.Load(44));
	bool rep = (changed < 0.006 && mad < 0.12) || (mad < 1.5 && mad < 0.2 * prevMad);
	uState.Store(44, asuint(mad));
	bool cut = mad > 40.0;
	bool prevRep = (hist & 1u) != 0;
	bool prev2Rep = (hist & 2u) != 0;
	hist = (hist << 1) | (rep ? 1u : 0u);
	uint r = countbits(hist & 0xFFFFu);
	bool active = r >= 4 || gForce != 0;
	bool doFlow = active && !rep && prevRep && !prev2Rep && !cut;
	bool doI = gEnabled != 0 && doFlow;
	// Temporal upscaler: is there a motion field from this displayed picture to the previous one?
	// New picture: interpolated output moves by v from the last shown picture, a plain new picture by 2v.
	// The repeat after it: v when the in-between picture was shown before it, otherwise no motion.
	bool prevFlow = uState.Load(48) != 0;
	uint tValid = 0;
	float tScale = 0;
	if (doFlow) { tValid = 1; tScale = doI ? 1.0 : 2.0; }
	else if (rep && prevFlow) { tValid = 1; tScale = gEnabled != 0 ? 1.0 : 0.0; }
	else if (rep && !cut) { tValid = 1; tScale = 0.0; }
	uState.Store(48, doFlow ? 1u : 0u);
	uState.Store(52, tValid);
	uState.Store(56, asuint(tScale));
	uState.Store(8, hist);
	uState.Store(12, doI ? 1u : 0u);
	uState.Store(16, uState.Load(16) + 1);
	uState.Store(20, uState.Load(20) + (rep ? 1u : 0u));
	uState.Store(24, uState.Load(24) + (doI ? 1u : 0u));
	uState.Store(28, uState.Load(28) + (cut ? 1u : 0u));
	uState.Store(32, active ? 1u : 0u);
	uState.Store(36, cnt);
	uState.Store(40, sum);
	uState.Store(0, 0);
	uState.Store(4, 0);
	[unroll] for (int i = 0; i < 8; i++)
		uArgs.Store3(i * 12, doFlow ? gTmpl[i].xyz : uint3(0, 1, 1));
}

// ---- hierarchical symmetric block matching ---------------------------------------------
// v is the half motion: the midpoint picture at p shows A(p - v) == B(p + v).
float BlockCost(float2 org, float2 v)
{
	float2 inv = 1.0 / float2(gSrc);
	float s = 0;
	[unroll] for (int y = 0; y < 8; y++)
	[unroll] for (int x = 0; x < 8; x++) {
		float2 p = org + float2(x, y) + 0.5;
		s += abs(tA.SampleLevel(gLin, (p - v) * inv, 0) - tB.SampleLevel(gLin, (p + v) * inv, 0));
	}
	return s * (1.0 / 64.0);
}

[numthreads(8, 8, 1)]
void CSSearch(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)gDst)) return;
	float2 org = float2(id.xy) * 8.0;
	float2 pred = 0, best = 0;
	float bestCost;
	if (gPrevGrid.x > 0) {
		int2 c = int2(id.xy) / 2;
		int2 m = gPrevGrid - 1;
		pred = tVM[min(c, m)] / gScale;
		best = pred;
		bestCost = BlockCost(org, pred);
		[loop] for (int k = 0; k < 10; k++) {
			float2 v = 0;
			if (k < 9) v = tV[clamp(c + int2(k % 3 - 1, k / 3 - 1), 0, m)] / gScale;
			float cost = BlockCost(org, v) + gLambda * length(v - pred);
			if (cost < bestCost) { bestCost = cost; best = v; }
		}
	} else {
		bestCost = BlockCost(org, 0);
	}
	float2 center = best;
	[loop] for (int dy = -gRadius; dy <= gRadius; dy++)
	[loop] for (int dx = -gRadius; dx <= gRadius; dx++) {
		if (dx == 0 && dy == 0) continue;
		float2 v = center + float2(dx, dy) * gStep;
		float cost = BlockCost(org, v) + gLambda * length(v - pred);
		if (cost < bestCost) { bestCost = cost; best = v; }
	}
	uV[id.xy] = best * gScale;
}

// Coarsest level: exhaustive search, one thread group per block, one thread per candidate.
groupshared uint gsBest;
[numthreads(17, 17, 1)]
void CSSearchCoarse(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID, uint gi : SV_GroupIndex)
{
	if (gi == 0) gsBest = 0xFFFFFFFFu;
	GroupMemoryBarrierWithGroupSync();
	float2 org = float2(gid.xy) * 8.0;
	float2 v = float2(int2(tid.xy) - 8);
	float cost = BlockCost(org, v) + gLambda * length(v);
	uint key = (min((uint)(cost * 2097152.0), 0x7FFFFFu) << 9) | gi;
	InterlockedMin(gsBest, key);
	GroupMemoryBarrierWithGroupSync();
	if (gi == (gsBest & 511u))
		uV[gid.xy] = v * gScale;
}

// Finer levels: one thread group per block. Phase 1 scores the propagated candidates (3x3 coarse
// neighbours, zero, coarse median), phase 2 refines around the winner, one thread per candidate.
groupshared uint gsKey1;
groupshared uint gsKey2;
groupshared float2 gsCand[11];
uint CostKey(float cost, uint idx) { return (min((uint)(cost * 2097152.0), 0x7FFFFFFu) << 5) | idx; }

[numthreads(32, 1, 1)]
void CSSearchRefine(uint3 gid : SV_GroupID, uint gi : SV_GroupIndex)
{
	int2 bid = int2(gid.xy);
	float2 org = float2(bid) * 8.0;
	int2 c = bid / 2;
	int2 m = gPrevGrid - 1;
	float2 pred = tVM[min(c, m)] / gScale;
	if (gi == 0) { gsKey1 = 0xFFFFFFFFu; gsKey2 = 0xFFFFFFFFu; }
	float2 v = pred;
	if (gi < 9) v = tV[clamp(c + int2(int(gi % 3) - 1, int(gi / 3) - 1), 0, m)] / gScale;
	else if (gi == 9) v = 0;
	if (gi < 11) gsCand[gi] = v;
	GroupMemoryBarrierWithGroupSync();
	if (gi < 11) {
		uint o;
		InterlockedMin(gsKey1, CostKey(BlockCost(org, v) + gLambda * length(v - pred), gi), o);
	}
	GroupMemoryBarrierWithGroupSync();
	float2 center = gsCand[gsKey1 & 31u];
	int side = 2 * gRadius + 1;
	if ((int)gi < side * side) {
		float2 w = center + float2(int(gi) % side - gRadius, int(gi) / side - gRadius) * gStep;
		uint o;
		InterlockedMin(gsKey2, CostKey(BlockCost(org, w) + gLambda * length(w - pred), gi), o);
	}
	GroupMemoryBarrierWithGroupSync();
	if (gi == 0) {
		int k = int(gsKey2 & 31u);
		uV[bid] = (center + float2(k % side - gRadius, k / side - gRadius) * gStep) * gScale;
	}
}

// Vector median of the 3x3 neighbourhood (keeps real vectors, removes outliers).
[numthreads(8, 8, 1)]
void CSMedian(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)gDst)) return;
	float2 v[9];
	[unroll] for (int k = 0; k < 9; k++)
		v[k] = tV[clamp(int2(id.xy) + int2(k % 3 - 1, k / 3 - 1), 0, gDst - 1)];
	float bestD = 1e30;
	float2 best = v[4];
	[unroll] for (int i = 0; i < 9; i++) {
		float d = 0;
		[unroll] for (int j = 0; j < 9; j++) d += length(v[i] - v[j]);
		if (d < bestD) { bestD = d; best = v[i]; }
	}
	uV[id.xy] = best;
}

// ---- per-pixel vector selection at half resolution ---------------------------------------
float PixCost(float2 p, float2 v)
{
	float2 inv = 1.0 / float2(gSrc);
	float s = 0;
	[unroll] for (int y = -1; y <= 1; y++)
	[unroll] for (int x = -1; x <= 1; x++) {
		float2 q = p + float2(x, y);
		s += abs(tA.SampleLevel(gLin, (q - v) * inv, 0) - tB.SampleLevel(gLin, (q + v) * inv, 0));
	}
	return s * (1.0 / 9.0);
}

[numthreads(8, 8, 1)]
void CSSelect(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)gDst)) return;
	float2 p = float2(id.xy) + 0.5;
	int2 b = int2(id.xy) / 8;
	int2 m = gPrevGrid - 1;
	float2 pred = tVM[min(b, m)];
	float2 best = pred;
	float bestErr = PixCost(p, pred / gScale);
	float bestCost = bestErr;
	[loop] for (int k = 0; k < 10; k++) {
		float2 v = 0;
		if (k < 9) v = tV[clamp(b + int2(k % 3 - 1, k / 3 - 1), 0, m)];
		float err = PixCost(p, v / gScale);
		float cost = err + gLambda * length(v - pred) / gScale;
		if (cost < bestCost) { bestCost = cost; bestErr = err; best = v; }
	}
	uVP[id.xy] = float4(best, bestErr, 0);
}

// ---- unreliable-area mask (half resolution) ----------------------------------------------
// Where the two warped pictures disagree at full resolution the vector is wrong (thin or repeating
// detail, occlusion, motion-blur differences). Those areas get the real new picture instead; the mask
// is grown and blurred so the switch is soft (no torn edges).
[numthreads(8, 8, 1)]
void CSConsist(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)gDst)) return;
	int2 q = int2(id.xy);
	float4 m = tVP[q];
	float2 v = m.xy;
	float2 invY = 1.0 / gFull;
	float dis = 0;
	[unroll] for (int k = 0; k < 4; k++) {
		float2 c = float2(q * 2 + int2(k & 1, k >> 1)) + 0.5;
		float2 pa = c - v, pb = c + v;
		float a = tA.SampleLevel(gLin, pa * invY, 0);
		float b = tB.SampleLevel(gLin, pb * invY, 0);
		dis = max(dis, abs(a - b));
		if (any(pa < 0) || any(pb < 0) || any(pa > gFull) || any(pb > gFull)) dis = 1;
	}
	float w = max(saturate((m.z - gT.x) / (gT.y - gT.x)), saturate((dis - 0.035) / 0.06));
	uOut[q] = w;
}

// Separable-free 5x5 max (grow), then 5x5 box (soften); gRadius selects the operation.
[numthreads(8, 8, 1)]
void CSMaskFilter(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)gDst)) return;
	int2 q = int2(id.xy);
	float acc = 0;
	[unroll] for (int y = -2; y <= 2; y++)
	[unroll] for (int x = -2; x <= 2; x++) {
		float v = tA[clamp(q + int2(x, y), 0, gDst - 1)];
		acc = gRadius == 0 ? max(acc, v) : acc + v;
	}
	uOut[q] = gRadius == 0 ? acc : acc / 25.0;
}

// ---- output -----------------------------------------------------------------------------
// One thread per chroma sample: writes 2x2 luma + 1 chroma. Passes B through when not interpolating.
[numthreads(8, 8, 1)]
void CSCompose(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)gDst)) return;
	int2 q = int2(id.xy);
	if (uState.Load(12) == 0) {
		[unroll] for (int k = 0; k < 4; k++) {
			int2 p = q * 2 + int2(k & 1, k >> 1);
			uOut[p] = tB[p];
		}
		uOutUV[q] = tUVB[q];
		return;
	}
	float4 m = tVP[q];
	float2 v = m.xy;
	float2 invY = 1.0 / gFull;
	float w = tMask.SampleLevel(gLin, (float2(q) + 0.5) * 2.0 * invY, 0);
	[unroll] for (int k = 0; k < 4; k++) {
		int2 p = q * 2 + int2(k & 1, k >> 1);
		float2 c = float2(p) + 0.5;
		float a = tA.SampleLevel(gLin, (c - v) * invY, 0);
		float b = tB.SampleLevel(gLin, (c + v) * invY, 0);
		float wp = tMask.SampleLevel(gLin, c * invY, 0);
		uOut[p] = lerp((a + b) * 0.5, tB[p], wp);
	}
	float2 invC = 2.0 / gFull;
	float2 cc = float2(q) + 0.5;
	float2 vc = v * 0.5;
	float2 ua = tUVA.SampleLevel(gLin, (cc - vc) * invC, 0);
	float2 ub = tUVB.SampleLevel(gLin, (cc + vc) * invC, 0);
	uOutUV[q] = lerp((ua + ub) * 0.5, tUVB[q], w);
}

// ---- temporal upscaler ------------------------------------------------------------------
// Catmull-Rom (sharp bicubic) sample; pos in texel units (texel centres at +0.5).
float CatmullR(Texture2D<float> t, float2 pos, int2 size)
{
	float2 q = pos - 0.5;
	float2 i = floor(q);
	float2 f = q - i;
	float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
	float2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
	float2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
	float2 w3 = f * f * (-0.5 + 0.5 * f);
	float wx[4] = {w0.x, w1.x, w2.x, w3.x};
	float wy[4] = {w0.y, w1.y, w2.y, w3.y};
	int2 b = int2(i) - 1;
	int2 m = size - 1;
	float s = 0;
	[unroll] for (int y = 0; y < 4; y++) {
		float r = 0;
		[unroll] for (int x = 0; x < 4; x++)
			r += wx[x] * t[clamp(b + int2(x, y), 0, m)];
		s += wy[y] * r;
	}
	return s;
}

// Measured on GTA captures (720p -> 1080p against the original): estimated motion is not exact
// enough for accumulation, so this loses to plain spatial upscaling (34 vs 41 dB). Kept, but off.
// One thread per output luma pixel. tB = picture to show (input resolution), tHist = previous output.
// The previous output is moved along the motion field, clamped to the range of the current
// neighbourhood (no ghosting) and blended with a sharp spatial upscale of the current picture.
[numthreads(8, 8, 1)]
void CSTsr(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)gOut)) return;
	int2 inSize = int2(gFull);
	float2 ratio = gFull / float2(gOut);
	float2 x = float2(id.xy) + 0.5;
	float2 s = x * ratio;
	float c = CatmullR(tB, s, inSize);
	int2 si = clamp(int2(floor(s)), 0, inSize - 1);
	float mn = 1, mx = 0;
	[unroll] for (int k = 0; k < 9; k++) {
		float v = tB[clamp(si + int2(k % 3 - 1, k / 3 - 1), 0, inSize - 1)];
		mn = min(mn, v);
		mx = max(mx, v);
	}
	c = clamp(c, mn, mx); // no Catmull-Rom overshoot halos
	float alpha = 0;
	float h = c;
	if (uState.Load(52) != 0) {
		float ts = asfloat(uState.Load(56));
		int2 vpSize = inSize / 2;
		float4 m = tVP[clamp(int2(s * 0.5), 0, vpSize - 1)];
		float2 mv = ts > 0 ? m.xy * ts : float2(0, 0);
		float2 hx = x - mv / ratio;
		if (all(hx >= 0) && all(hx < float2(gOut))) {
			h = CatmullR(tHist, hx, gOut);
			float rel = ts > 0 ? 1.0 - saturate((m.z - gT.x) / (gT.y - gT.x)) : 1.0;
			alpha = gAlpha * rel;
		}
	}
	h = clamp(h, mn, mx);
	uHist[id.xy] = lerp(c, h, alpha);
}

// Chroma: bilinear upscale of the picture to show.
[numthreads(8, 8, 1)]
void CSUpUV(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)(gOut / 2))) return;
	float2 uv = (float2(id.xy) + 0.5) / float2(gOut / 2);
	uOutUV[id.xy] = tUVB.SampleLevel(gLin, uv, 0);
}

// Contrast-adaptive sharpening of the upscaled luma (like RCAS), tA = upscaled luma.
[numthreads(8, 8, 1)]
void CSSharpen(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= (uint2)gOut)) return;
	int2 p = int2(id.xy);
	int2 m = gOut - 1;
	float c = tA[p];
	float n = tA[clamp(p + int2(0, -1), 0, m)];
	float so = tA[clamp(p + int2(0, 1), 0, m)];
	float e = tA[clamp(p + int2(1, 0), 0, m)];
	float wv = tA[clamp(p + int2(-1, 0), 0, m)];
	float mn = min(c, min(min(n, so), min(e, wv)));
	float mx = max(c, max(max(n, so), max(e, wv)));
	float amp = sqrt(saturate(min(mn, 1.0 - mx) / max(mx, 1e-4)));
	float wgt = -amp * lerp(0.0, 0.2, gSharp);
	uOut[p] = saturate((c + wgt * (n + so + e + wv)) / (1.0 + 4.0 * wgt));
}
)HLSL";

template <typename T> void safe_release(T *&p)
{
	if (p) { p->Release(); p = nullptr; }
}

struct Tex {
	ID3D11Texture2D *t = nullptr;
	ID3D11ShaderResourceView *s = nullptr;
	ID3D11UnorderedAccessView *u = nullptr;
	void release() { safe_release(s); safe_release(u); safe_release(t); }
};

struct Params {
	int dst[2];
	int src[2];
	int prev_grid[2];
	float scale;
	float step;
	int radius;
	float lambda;
	int enabled;
	int force;
	float full[2];
	float t[2];
	int out[2];
	float alpha;
	float sharp;
};
static_assert(sizeof(Params) % 16 == 0, "cbuffer size");

enum Pass { PassSearch3, PassMedian3, PassSearch2, PassMedian2, PassSearch1, PassMedian1, PassSelect, PassCount };

typedef HRESULT(WINAPI *D3DCompileFn)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO *, ID3DInclude *, LPCSTR, LPCSTR,
	UINT, UINT, ID3DBlob **, ID3DBlob **);

} // namespace

struct FrameInterp::Impl
{
	std::mutex mutex;
	bool enabled = false;
	bool force = false;
	bool failed = false;
	std::string error;

	ID3D11Device *dev = nullptr;
	ID3D11DeviceContext *ctx = nullptr;
	int w = 0, h = 0;
	int lw[4] = {}, lh[4] = {};     // level sizes, [0] = full
	int gw[4] = {}, gh[4] = {};     // vector grid sizes per level (1..3)

	ID3D11ComputeShader *cs_down = nullptr, *cs_down_diff = nullptr, *cs_decide = nullptr, *cs_search = nullptr,
		*cs_median = nullptr, *cs_select = nullptr, *cs_compose = nullptr, *cs_search_coarse = nullptr, *cs_search_refine = nullptr, *cs_consist = nullptr, *cs_maskf = nullptr;
	ID3D11SamplerState *sampler = nullptr;
	ID3D11Buffer *cb_params = nullptr, *cb_args = nullptr;

	ID3D11Texture2D *cur = nullptr, *prev = nullptr; // NV12 copies with shader access
	ID3D11ShaderResourceView *cur_y = nullptr, *cur_uv = nullptr, *prev_y = nullptr, *prev_uv = nullptr;
	Tex lvl_cur[4], lvl_prev[4];   // luma pyramid, index 1..3
	Tex v_raw[4], v_med[4];        // vector grids, index 1..3
	Tex vp;                        // per half-res pixel: vector, error
	Tex mask[2];                   // unreliable-area mask, half resolution
	Tex out_y, out_uv;
	ID3D11Texture2D *stage_y = nullptr, *stage_uv = nullptr;
	// temporal upscaler
	int up_w = 0, up_h = 0;          // requested output size (0 = off)
	int ow = 0, oh = 0;              // output size of the current resources
	float tsr_alpha = 0.85f;
	float tsr_sharp = 0.35f;
	Tex hist[2], up_y, up_uv;
	int hist_idx = 0;
	ID3D11Texture2D *stage_up_y = nullptr, *stage_up_uv = nullptr;
	ID3D11ComputeShader *cs_tsr = nullptr, *cs_upuv = nullptr, *cs_sharpen = nullptr;
	bool Upscaling() const { return ow > 0 && (ow != w || oh != h); }
	ID3D11Buffer *state = nullptr, *state_stage = nullptr, *args = nullptr;
	ID3D11UnorderedAccessView *state_uav = nullptr, *args_uav = nullptr;
	ID3D11Query *q_disjoint = nullptr, *q_t0 = nullptr, *q_t1 = nullptr;
	ID3D11Query *q_stage[12] = {};
	int n_stage = 0;
	bool profile = getenv("FRAMEINTERP_PROFILE") != nullptr;
	std::string profile_text;
	void Mark()
	{
		if (profile && n_stage < 12 && q_stage[n_stage])
			ctx->End(q_stage[n_stage++]);
	}

	FrameInterpStats stats;
	double last_gpu_ms = 0.0;
	bool frame_seen = false;

	void ReleaseSized()
	{
		safe_release(cur_y); safe_release(cur_uv); safe_release(prev_y); safe_release(prev_uv);
		safe_release(cur); safe_release(prev);
		for (int i = 0; i < 4; i++) { lvl_cur[i].release(); lvl_prev[i].release(); v_raw[i].release(); v_med[i].release(); }
		vp.release(); out_y.release(); out_uv.release(); mask[0].release(); mask[1].release();
		hist[0].release(); hist[1].release(); up_y.release(); up_uv.release();
		safe_release(stage_up_y); safe_release(stage_up_uv);
		ow = oh = 0;
		safe_release(stage_y); safe_release(stage_uv);
		w = h = 0;
	}

	void ReleaseAll()
	{
		ReleaseSized();
		safe_release(cs_down); safe_release(cs_down_diff); safe_release(cs_decide); safe_release(cs_search);
		safe_release(cs_median); safe_release(cs_select); safe_release(cs_compose); safe_release(cs_search_coarse); safe_release(cs_search_refine); safe_release(cs_consist); safe_release(cs_maskf);
		safe_release(cs_tsr); safe_release(cs_upuv); safe_release(cs_sharpen);
		safe_release(sampler); safe_release(cb_params); safe_release(cb_args);
		safe_release(state_uav); safe_release(args_uav);
		safe_release(state); safe_release(state_stage); safe_release(args);
		safe_release(q_disjoint); safe_release(q_t0); safe_release(q_t1);
		for (auto &q : q_stage) safe_release(q);
		safe_release(ctx); safe_release(dev);
	}

	bool Fail(const char *what, HRESULT hr)
	{
		char buf[256];
		snprintf(buf, sizeof(buf), "%s failed (hr=0x%08lx)", what, static_cast<unsigned long>(hr));
		error = buf;
		failed = true;
		ReleaseAll();
		return false;
	}

	bool MakeTex(Tex &t, DXGI_FORMAT fmt, int tw, int th, bool uav, const char *what)
	{
		D3D11_TEXTURE2D_DESC d = {};
		d.Width = tw; d.Height = th; d.MipLevels = 1; d.ArraySize = 1; d.Format = fmt;
		d.SampleDesc.Count = 1; d.Usage = D3D11_USAGE_DEFAULT;
		d.BindFlags = D3D11_BIND_SHADER_RESOURCE | (uav ? D3D11_BIND_UNORDERED_ACCESS : 0);
		HRESULT hr = dev->CreateTexture2D(&d, nullptr, &t.t);
		if (FAILED(hr)) return Fail(what, hr);
		if (FAILED(hr = dev->CreateShaderResourceView(t.t, nullptr, &t.s))) return Fail(what, hr);
		if (uav && FAILED(hr = dev->CreateUnorderedAccessView(t.t, nullptr, &t.u))) return Fail(what, hr);
		return true;
	}

	bool InitDevice(ID3D11Device *d, ID3D11DeviceContext *c)
	{
		dev = d; dev->AddRef();
		ctx = c; ctx->AddRef();

		HMODULE mod = LoadLibraryA("d3dcompiler_47.dll");
		auto compile = mod ? reinterpret_cast<D3DCompileFn>(GetProcAddress(mod, "D3DCompile")) : nullptr;
		if (!compile) return Fail("loading d3dcompiler_47.dll", E_FAIL);
		struct { const char *entry; ID3D11ComputeShader **out; } shaders[] = {
			{"CSDown", &cs_down}, {"CSDownDiff", &cs_down_diff}, {"CSDecide", &cs_decide}, {"CSSearch", &cs_search},
			{"CSMedian", &cs_median}, {"CSSelect", &cs_select}, {"CSCompose", &cs_compose},
			{"CSSearchCoarse", &cs_search_coarse}, {"CSSearchRefine", &cs_search_refine}, {"CSConsist", &cs_consist}, {"CSMaskFilter", &cs_maskf},
			{"CSTsr", &cs_tsr}, {"CSUpUV", &cs_upuv}, {"CSSharpen", &cs_sharpen},
		};
		for (auto &s : shaders) {
			ID3DBlob *code = nullptr, *errs = nullptr;
			HRESULT hr = compile(kHlsl, strlen(kHlsl), "frameinterp.hlsl", nullptr, nullptr, s.entry, "cs_5_0",
				D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errs);
			if (FAILED(hr)) {
				error = std::string("shader ") + s.entry + ": "
					+ (errs ? std::string(static_cast<const char *>(errs->GetBufferPointer()), errs->GetBufferSize()) : "?");
				safe_release(errs);
				failed = true;
				ReleaseAll();
				return false;
			}
			safe_release(errs);
			hr = dev->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, s.out);
			code->Release();
			if (FAILED(hr)) return Fail("CreateComputeShader", hr);
		}

		D3D11_SAMPLER_DESC sd = {};
		sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
		sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
		sd.MaxLOD = D3D11_FLOAT32_MAX;
		HRESULT hr = dev->CreateSamplerState(&sd, &sampler);
		if (FAILED(hr)) return Fail("CreateSamplerState", hr);

		D3D11_BUFFER_DESC bd = {};
		bd.ByteWidth = sizeof(Params);
		bd.Usage = D3D11_USAGE_DEFAULT;
		bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
		if (FAILED(hr = dev->CreateBuffer(&bd, nullptr, &cb_params))) return Fail("CreateBuffer(params)", hr);
		bd.ByteWidth = 8 * 16;
		if (FAILED(hr = dev->CreateBuffer(&bd, nullptr, &cb_args))) return Fail("CreateBuffer(args template)", hr);

		D3D11_BUFFER_DESC sb = {};
		sb.ByteWidth = 64;
		sb.Usage = D3D11_USAGE_DEFAULT;
		sb.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
		sb.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
		uint32_t zeros[24] = {};
		D3D11_SUBRESOURCE_DATA init = {zeros, 0, 0};
		if (FAILED(hr = dev->CreateBuffer(&sb, &init, &state))) return Fail("CreateBuffer(state)", hr);
		sb.ByteWidth = 8 * 12;
		sb.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS | D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS;
		if (FAILED(hr = dev->CreateBuffer(&sb, &init, &args))) return Fail("CreateBuffer(args)", hr);
		D3D11_UNORDERED_ACCESS_VIEW_DESC ud = {};
		ud.Format = DXGI_FORMAT_R32_TYPELESS;
		ud.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
		ud.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
		ud.Buffer.NumElements = 16;
		if (FAILED(hr = dev->CreateUnorderedAccessView(state, &ud, &state_uav))) return Fail("UAV(state)", hr);
		ud.Buffer.NumElements = 24;
		if (FAILED(hr = dev->CreateUnorderedAccessView(args, &ud, &args_uav))) return Fail("UAV(args)", hr);
		D3D11_BUFFER_DESC st = {};
		st.ByteWidth = 64;
		st.Usage = D3D11_USAGE_STAGING;
		st.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		if (FAILED(hr = dev->CreateBuffer(&st, nullptr, &state_stage))) return Fail("CreateBuffer(state staging)", hr);

		D3D11_QUERY_DESC qd = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
		dev->CreateQuery(&qd, &q_disjoint);
		qd.Query = D3D11_QUERY_TIMESTAMP;
		dev->CreateQuery(&qd, &q_t0);
		dev->CreateQuery(&qd, &q_t1);
		for (auto &q : q_stage) dev->CreateQuery(&qd, &q);
		return true;
	}

	bool InitSize(int width, int height, int out_w, int out_h)
	{
		ReleaseSized();
		HRESULT hr;
		D3D11_TEXTURE2D_DESC d = {};
		d.Width = width; d.Height = height; d.MipLevels = 1; d.ArraySize = 1; d.Format = DXGI_FORMAT_NV12;
		d.SampleDesc.Count = 1; d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		if (FAILED(hr = dev->CreateTexture2D(&d, nullptr, &cur))) return Fail("CreateTexture2D(NV12 cur)", hr);
		if (FAILED(hr = dev->CreateTexture2D(&d, nullptr, &prev))) return Fail("CreateTexture2D(NV12 prev)", hr);
		D3D11_SHADER_RESOURCE_VIEW_DESC sv = {};
		sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
		sv.Texture2D.MipLevels = 1;
		sv.Format = DXGI_FORMAT_R8_UNORM;
		if (FAILED(hr = dev->CreateShaderResourceView(cur, &sv, &cur_y))) return Fail("SRV(luma)", hr);
		if (FAILED(hr = dev->CreateShaderResourceView(prev, &sv, &prev_y))) return Fail("SRV(luma)", hr);
		sv.Format = DXGI_FORMAT_R8G8_UNORM;
		if (FAILED(hr = dev->CreateShaderResourceView(cur, &sv, &cur_uv))) return Fail("SRV(chroma)", hr);
		if (FAILED(hr = dev->CreateShaderResourceView(prev, &sv, &prev_uv))) return Fail("SRV(chroma)", hr);

		lw[0] = width; lh[0] = height;
		for (int l = 1; l <= 3; l++) {
			lw[l] = (lw[l - 1] + 1) / 2;
			lh[l] = (lh[l - 1] + 1) / 2;
			gw[l] = (lw[l] + 7) / 8;
			gh[l] = (lh[l] + 7) / 8;
			if (!MakeTex(lvl_cur[l], DXGI_FORMAT_R16_FLOAT, lw[l], lh[l], true, "pyramid")) return false;
			if (!MakeTex(lvl_prev[l], DXGI_FORMAT_R16_FLOAT, lw[l], lh[l], false, "pyramid")) return false;
			if (!MakeTex(v_raw[l], DXGI_FORMAT_R16G16_FLOAT, gw[l], gh[l], true, "vectors")) return false;
			if (!MakeTex(v_med[l], DXGI_FORMAT_R16G16_FLOAT, gw[l], gh[l], true, "vectors")) return false;
		}
		if (!MakeTex(vp, DXGI_FORMAT_R16G16B16A16_FLOAT, lw[1], lh[1], true, "pixel vectors")) return false;
		for (auto &t : mask)
			if (!MakeTex(t, DXGI_FORMAT_R16_FLOAT, lw[1], lh[1], true, "mask")) return false;
		if (!MakeTex(out_y, DXGI_FORMAT_R8_UNORM, width, height, true, "output luma")) return false;
		if (!MakeTex(out_uv, DXGI_FORMAT_R8G8_UNORM, width / 2, height / 2, true, "output chroma")) return false;

		D3D11_TEXTURE2D_DESC s = {};
		s.Width = width; s.Height = height; s.MipLevels = 1; s.ArraySize = 1; s.Format = DXGI_FORMAT_R8_UNORM;
		s.SampleDesc.Count = 1; s.Usage = D3D11_USAGE_STAGING; s.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		if (FAILED(hr = dev->CreateTexture2D(&s, nullptr, &stage_y))) return Fail("staging luma", hr);
		s.Width = width / 2; s.Height = height / 2; s.Format = DXGI_FORMAT_R8G8_UNORM;
		if (FAILED(hr = dev->CreateTexture2D(&s, nullptr, &stage_uv))) return Fail("staging chroma", hr);

		// Indirect dispatch sizes (groups of 8x8) for the passes that only run when interpolating.
		uint32_t tmpl[8][4] = {};
		auto groups = [](int n) { return static_cast<uint32_t>((n + 7) / 8); };
		auto set = [&](int pass, int dw, int dh) { tmpl[pass][0] = groups(dw); tmpl[pass][1] = groups(dh); tmpl[pass][2] = 1; };
		tmpl[PassSearch3][0] = gw[3]; tmpl[PassSearch3][1] = gh[3]; tmpl[PassSearch3][2] = 1; // one group per block
		set(PassMedian3, gw[3], gh[3]);
		tmpl[PassSearch2][0] = gw[2]; tmpl[PassSearch2][1] = gh[2]; tmpl[PassSearch2][2] = 1;
		tmpl[PassSearch1][0] = gw[1]; tmpl[PassSearch1][1] = gh[1]; tmpl[PassSearch1][2] = 1;
		set(PassMedian2, gw[2], gh[2]);
		set(PassMedian1, gw[1], gh[1]);
		set(PassSelect, lw[1], lh[1]);
		ctx->UpdateSubresource(cb_args, 0, nullptr, tmpl, 0, 0);

		if (out_w > 0 && (out_w != width || out_h != height)) {
			for (auto &t : hist)
				if (!MakeTex(t, DXGI_FORMAT_R16_FLOAT, out_w, out_h, true, "history")) return false;
			if (!MakeTex(up_y, DXGI_FORMAT_R8_UNORM, out_w, out_h, true, "upscaled luma")) return false;
			if (!MakeTex(up_uv, DXGI_FORMAT_R8G8_UNORM, out_w / 2, out_h / 2, true, "upscaled chroma")) return false;
			s.Width = out_w; s.Height = out_h; s.Format = DXGI_FORMAT_R8_UNORM;
			if (FAILED(hr = dev->CreateTexture2D(&s, nullptr, &stage_up_y))) return Fail("staging upscaled luma", hr);
			s.Width = out_w / 2; s.Height = out_h / 2; s.Format = DXGI_FORMAT_R8G8_UNORM;
			if (FAILED(hr = dev->CreateTexture2D(&s, nullptr, &stage_up_uv))) return Fail("staging upscaled chroma", hr);
			ow = out_w; oh = out_h;
		} else {
			ow = width; oh = height;
		}
		w = width; h = height;
		frame_seen = false;
		return true;
	}

	void Run(Params p, ID3D11ComputeShader *cs, std::initializer_list<ID3D11ShaderResourceView *> srvs,
		std::initializer_list<ID3D11UnorderedAccessView *> uavs, int pass_or_minus1, int gx = 0, int gy = 0)
	{
		ID3D11UnorderedAccessView *nu[7] = {};
		ctx->CSSetUnorderedAccessViews(0, 7, nu, nullptr);
		ID3D11ShaderResourceView *sv[9] = {};
		int i = 0;
		for (auto *s : srvs) sv[i++] = s;
		ctx->CSSetShaderResources(0, 9, sv);
		ID3D11UnorderedAccessView *uv[7] = {};
		i = 0;
		for (auto *u : uavs) uv[i++] = u;
		ctx->CSSetUnorderedAccessViews(0, 7, uv, nullptr);
		ctx->UpdateSubresource(cb_params, 0, nullptr, &p, 0, 0);
		ctx->CSSetShader(cs, nullptr, 0);
		if (pass_or_minus1 >= 0)
			ctx->DispatchIndirect(args, pass_or_minus1 * 12);
		else
			ctx->Dispatch((gx + 7) / 8, (gy + 7) / 8, 1);
	}

	Params Base() const
	{
		Params p = {};
		p.enabled = enabled ? 1 : 0;
		p.force = force ? 1 : 0;
		p.full[0] = static_cast<float>(w);
		p.full[1] = static_cast<float>(h);
		p.t[0] = 0.035f;
		p.t[1] = 0.09f;
		p.out[0] = ow;
		p.out[1] = oh;
		p.alpha = tsr_alpha;
		p.sharp = tsr_sharp;
		return p;
	}

	void Submit()
	{
		ID3D11Buffer *cbs[2] = {cb_params, cb_args};
		ctx->CSSetConstantBuffers(0, 2, cbs);
		ctx->CSSetSamplers(0, 1, &sampler);

		// Pyramid of the new picture + repeat detection.
		Params p = Base();
		p.dst[0] = lw[1]; p.dst[1] = lh[1]; p.src[0] = lw[0]; p.src[1] = lh[0];
		Run(p, cs_down_diff, {cur_y, prev_y}, {lvl_cur[1].u, state_uav}, -1, lw[1], lh[1]);
		for (int l = 2; l <= 3; l++) {
			p.dst[0] = lw[l]; p.dst[1] = lh[l]; p.src[0] = lw[l - 1]; p.src[1] = lh[l - 1];
			Run(p, cs_down, {lvl_cur[l - 1].s}, {lvl_cur[l].u}, -1, lw[l], lh[l]);
		}
		Run(Base(), cs_decide, {}, {nullptr, state_uav, args_uav}, -1, 1, 1);
		Mark(); // pyramid+decide

		// Motion search, coarse to fine (indirect: zero groups unless this frame gets interpolated).
		const int search_pass[4] = {0, PassSearch1, PassSearch2, PassSearch3};
		const int median_pass[4] = {0, PassMedian1, PassMedian2, PassMedian3};
		for (int l = 3; l >= 1; l--) {
			Params s = Base();
			s.dst[0] = gw[l]; s.dst[1] = gh[l];
			s.src[0] = lw[l]; s.src[1] = lh[l];
			s.scale = static_cast<float>(1 << l);
			if (l == 3) {
				s.prev_grid[0] = 0; s.prev_grid[1] = 0;
				s.step = 1.0f; s.radius = 8; s.lambda = 0.002f;
			} else {
				s.prev_grid[0] = gw[l + 1]; s.prev_grid[1] = gh[l + 1];
				s.step = l == 1 ? 0.5f : 1.0f; s.radius = l == 1 ? 2 : 1; s.lambda = 0.004f;
			}
			ID3D11ShaderResourceView *coarse = l == 3 ? nullptr : v_raw[l + 1].s;
			ID3D11ShaderResourceView *coarse_med = l == 3 ? nullptr : v_med[l + 1].s;
			Run(s, l == 3 ? cs_search_coarse : cs_search_refine, {lvl_prev[l].s, lvl_cur[l].s, coarse, nullptr, nullptr, nullptr, coarse_med},
				{nullptr, nullptr, nullptr, v_raw[l].u}, search_pass[l]);
			Params m = Base();
			m.dst[0] = gw[l]; m.dst[1] = gh[l];
			Run(m, cs_median, {nullptr, nullptr, v_raw[l].s}, {nullptr, nullptr, nullptr, v_med[l].u}, median_pass[l]);
			Mark(); // level l
		}
		Params sel = Base();
		sel.dst[0] = lw[1]; sel.dst[1] = lh[1];
		sel.src[0] = lw[1]; sel.src[1] = lh[1];
		sel.prev_grid[0] = gw[1]; sel.prev_grid[1] = gh[1];
		sel.scale = 2.0f; sel.lambda = 0.004f;
		Run(sel, cs_select, {lvl_prev[1].s, lvl_cur[1].s, v_raw[1].s, nullptr, nullptr, nullptr, v_med[1].s},
			{nullptr, nullptr, nullptr, nullptr, vp.u}, PassSelect);
		// Mask passes (indirect like the search: only when a new picture gets vectors).
		Params mk = Base();
		mk.dst[0] = lw[1]; mk.dst[1] = lh[1];
		Run(mk, cs_consist, {prev_y, cur_y, nullptr, nullptr, nullptr, vp.s}, {mask[0].u}, PassSelect);
		mk.radius = 0;
		Run(mk, cs_maskf, {mask[0].s}, {mask[1].u}, PassSelect);
		mk.radius = 1;
		Run(mk, cs_maskf, {mask[1].s}, {mask[0].u}, PassSelect);
		Mark(); // select + mask

		Params c = Base();
		c.dst[0] = w / 2; c.dst[1] = h / 2;
		Run(c, cs_compose, {prev_y, cur_y, nullptr, prev_uv, cur_uv, vp.s, nullptr, nullptr, mask[0].s},
			{out_y.u, state_uav, nullptr, nullptr, nullptr, out_uv.u}, -1, w / 2, h / 2);
		Mark(); // compose

		if (Upscaling()) {
			Tex &hn = hist[hist_idx], &ho = hist[hist_idx ^ 1];
			Params t = Base();
			Run(t, cs_tsr, {nullptr, out_y.s, nullptr, nullptr, nullptr, vp.s, nullptr, ho.s},
				{nullptr, state_uav, nullptr, nullptr, nullptr, nullptr, hn.u}, -1, ow, oh);
			Run(t, cs_upuv, {nullptr, nullptr, nullptr, nullptr, out_uv.s}, {nullptr, nullptr, nullptr, nullptr, nullptr, up_uv.u},
				-1, ow / 2, oh / 2);
			Run(t, cs_sharpen, {hn.s}, {up_y.u}, -1, ow, oh);
			hist_idx ^= 1;
			Mark(); // upscale
		}

		ID3D11UnorderedAccessView *nu[7] = {};
		ctx->CSSetUnorderedAccessViews(0, 7, nu, nullptr);
		ID3D11ShaderResourceView *ns[9] = {};
		ctx->CSSetShaderResources(0, 9, ns);

		// History for the next frame.
		ctx->CopyResource(prev, cur);
		for (int l = 1; l <= 3; l++)
			ctx->CopyResource(lvl_prev[l].t, lvl_cur[l].t);
	}
};

FrameInterp::FrameInterp() : impl(new Impl) {}

FrameInterp::~FrameInterp()
{
	impl->ReleaseAll();
}

void FrameInterp::SetEnabled(bool enabled)
{
	std::lock_guard<std::mutex> l(impl->mutex);
	impl->enabled = enabled;
}

bool FrameInterp::Enabled() const
{
	std::lock_guard<std::mutex> l(impl->mutex);
	return (impl->enabled || impl->up_w > 0) && !impl->failed;
}

void FrameInterp::SetUpscale(int out_w, int out_h)
{
	std::lock_guard<std::mutex> l(impl->mutex);
	impl->up_w = out_w > 0 ? (out_w & ~1) : 0;
	impl->up_h = out_h > 0 ? (out_h & ~1) : 0;
}

void FrameInterp::SetTemporalParams(float history_weight, float sharpen)
{
	std::lock_guard<std::mutex> l(impl->mutex);
	impl->tsr_alpha = history_weight;
	impl->tsr_sharp = sharpen;
}

bool FrameInterp::InterpolationEnabled() const
{
	std::lock_guard<std::mutex> l(impl->mutex);
	return impl->enabled && !impl->failed;
}

void FrameInterp::OutputSize(int in_w, int in_h, int *out_w, int *out_h) const
{
	std::lock_guard<std::mutex> l(impl->mutex);
	if (impl->up_w > 0 && impl->up_h > 0 && (impl->up_w != in_w || impl->up_h != in_h)) {
		*out_w = impl->up_w;
		*out_h = impl->up_h;
	} else {
		*out_w = in_w;
		*out_h = in_h;
	}
}

void FrameInterp::SetForce(bool force)
{
	std::lock_guard<std::mutex> l(impl->mutex);
	impl->force = force;
}

const char *FrameInterp::ProfileText() const
{
	return impl->profile_text.c_str();
}

const char *FrameInterp::LastError() const
{
	return impl->error.c_str();
}

void FrameInterp::Reset()
{
	std::lock_guard<std::mutex> l(impl->mutex);
	impl->ReleaseAll();
	impl->failed = false;
	impl->error.clear();
	impl->stats = FrameInterpStats();
}

FrameInterpStats FrameInterp::Stats() const
{
	std::lock_guard<std::mutex> l(impl->mutex);
	return impl->stats;
}

double FrameInterp::LastGpuMs() const
{
	std::lock_guard<std::mutex> l(impl->mutex);
	return impl->last_gpu_ms;
}

bool FrameInterp::ProcessTexture(ID3D11Device *dev, ID3D11DeviceContext *ctx, ID3D11Texture2D *tex, unsigned slice,
	int width, int height, uint8_t *outY, int pitchY, uint8_t *outUV, int pitchUV, LockFn lock, LockFn unlock, void *lock_ctx)
{
	std::lock_guard<std::mutex> guard(impl->mutex);
	Impl *d = impl.get();
	if (d->failed || width < 64 || height < 64 || (width & 1) || (height & 1))
		return false;
	struct Locker {
		LockFn l, u; void *c; bool held = false;
		void lock() { if (l && !held) l(c); held = true; }
		void unlock() { if (u && held) u(c); held = false; }
		~Locker() { unlock(); }
	} locker{lock, unlock, lock_ctx};

	locker.lock();
	if (d->dev != dev) {
		d->ReleaseAll();
		if (!d->InitDevice(dev, ctx))
			return false;
	}
	int want_w = width, want_h = height;
	if (d->up_w > 0 && d->up_h > 0) { want_w = d->up_w; want_h = d->up_h; }
	if (d->w != width || d->h != height || d->ow != want_w || d->oh != want_h) {
		if (!d->InitSize(width, height, want_w, want_h))
			return false;
	}
	const bool up = d->Upscaling();
	ID3D11Texture2D *rb_y = up ? d->stage_up_y : d->stage_y;
	ID3D11Texture2D *rb_uv = up ? d->stage_up_uv : d->stage_uv;
	const int out_w = d->ow, out_h = d->oh;

	const auto t_start = std::chrono::steady_clock::now();
	if (d->q_disjoint) {
		d->ctx->Begin(d->q_disjoint);
		d->ctx->End(d->q_t0);
	}
	D3D11_BOX box = {0, 0, 0, static_cast<UINT>(width), static_cast<UINT>(height), 1};
	D3D11_TEXTURE2D_DESC td;
	tex->GetDesc(&td);
	d->ctx->CopySubresourceRegion(d->cur, 0, 0, 0, 0, tex, D3D11CalcSubresource(0, slice, td.MipLevels),
		(td.Width == static_cast<UINT>(width) && td.Height == static_cast<UINT>(height)) ? nullptr : &box);
	d->n_stage = 0;
	d->Mark(); // after input copy
	d->Submit();
	d->ctx->CopyResource(rb_y, up ? d->up_y.t : d->out_y.t);
	d->ctx->CopyResource(rb_uv, up ? d->up_uv.t : d->out_uv.t);
	d->ctx->CopyResource(d->state_stage, d->state);
	if (d->q_disjoint) {
		d->ctx->End(d->q_t1);
		d->ctx->End(d->q_disjoint);
	}
	d->ctx->Flush();

	// Wait for the GPU without holding the context lock (the decoder shares it).
	D3D11_MAPPED_SUBRESOURCE my = {};
	HRESULT hr;
	for (;;) {
		hr = d->ctx->Map(rb_y, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &my);
		if (hr != DXGI_ERROR_WAS_STILL_DRAWING)
			break;
		locker.unlock();
		if (std::chrono::steady_clock::now() - t_start > std::chrono::milliseconds(200)) {
			d->error = "GPU timeout";
			return false;
		}
		SwitchToThread();
		locker.lock();
	}
	if (FAILED(hr))
		return d->Fail("Map(luma)", hr);
	for (int y = 0; y < out_h; y++)
		memcpy(outY + static_cast<size_t>(y) * pitchY, static_cast<const uint8_t *>(my.pData) + static_cast<size_t>(y) * my.RowPitch, out_w);
	d->ctx->Unmap(rb_y, 0);
	D3D11_MAPPED_SUBRESOURCE mc = {};
	if (FAILED(hr = d->ctx->Map(rb_uv, 0, D3D11_MAP_READ, 0, &mc)))
		return d->Fail("Map(chroma)", hr);
	for (int y = 0; y < out_h / 2; y++)
		memcpy(outUV + static_cast<size_t>(y) * pitchUV, static_cast<const uint8_t *>(mc.pData) + static_cast<size_t>(y) * mc.RowPitch, out_w);
	d->ctx->Unmap(rb_uv, 0);
	D3D11_MAPPED_SUBRESOURCE ms = {};
	if (SUCCEEDED(d->ctx->Map(d->state_stage, 0, D3D11_MAP_READ, 0, &ms))) {
		const uint32_t *s = static_cast<const uint32_t *>(ms.pData);
		d->stats.last_interpolated = s[3] != 0;
		d->stats.last_repeat = (s[2] & 1u) != 0;
		d->stats.frames = s[4];
		d->stats.repeats = s[5];
		d->stats.interpolated = s[6];
		d->stats.cuts = s[7];
		d->stats.active = s[8] != 0;
		d->stats.last_changed = s[9];
		d->stats.last_sad = s[10];
		d->ctx->Unmap(d->state_stage, 0);
	}
	if (d->q_disjoint) {
		D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj = {};
		UINT64 t0 = 0, t1 = 0;
		if (d->ctx->GetData(d->q_disjoint, &dj, sizeof(dj), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK
			&& d->ctx->GetData(d->q_t0, &t0, sizeof(t0), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK
			&& d->ctx->GetData(d->q_t1, &t1, sizeof(t1), D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK
			&& !dj.Disjoint && dj.Frequency)
			d->last_gpu_ms = static_cast<double>(t1 - t0) * 1000.0 / static_cast<double>(dj.Frequency);
		if (d->profile && dj.Frequency) {
			d->profile_text.clear();
			UINT64 last = t0;
			for (int i = 0; i < d->n_stage; i++) {
				UINT64 t = 0;
				if (d->ctx->GetData(d->q_stage[i], &t, sizeof(t), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) break;
				char b[32];
				snprintf(b, sizeof(b), "%.2f ", static_cast<double>(t - last) * 1000.0 / static_cast<double>(dj.Frequency));
				d->profile_text += b;
				last = t;
			}
		}
	}
	return true;
}

#ifdef FRAMEINTERP_WITH_FFMPEG
static void ff_lock(void *p)
{
	auto *dc = static_cast<AVD3D11VADeviceContext *>(p);
	dc->lock(dc->lock_ctx);
}

static void ff_unlock(void *p)
{
	auto *dc = static_cast<AVD3D11VADeviceContext *>(p);
	dc->unlock(dc->lock_ctx);
}

bool FrameInterp::Process(const AVFrame *in, AVFrame **out)
{
	*out = nullptr;
	if (!Enabled() || !in || in->format != AV_PIX_FMT_D3D11 || !in->hw_frames_ctx || !in->data[0])
		return false;
	auto *frames_ctx = reinterpret_cast<AVHWFramesContext *>(in->hw_frames_ctx->data);
	if (frames_ctx->sw_format != AV_PIX_FMT_NV12)
		return false;
	auto *dev_ctx = reinterpret_cast<AVD3D11VADeviceContext *>(frames_ctx->device_ctx->hwctx);
	AVFrame *dst = av_frame_alloc();
	if (!dst)
		return false;
	dst->format = AV_PIX_FMT_NV12;
	OutputSize(in->width, in->height, &dst->width, &dst->height);
	if (av_frame_get_buffer(dst, 64) < 0) {
		av_frame_free(&dst);
		return false;
	}
	auto *tex = reinterpret_cast<ID3D11Texture2D *>(in->data[0]);
	const unsigned slice = static_cast<unsigned>(reinterpret_cast<intptr_t>(in->data[1]));
	if (!ProcessTexture(dev_ctx->device, dev_ctx->device_context, tex, slice, in->width, in->height,
			dst->data[0], dst->linesize[0], dst->data[1], dst->linesize[1], ff_lock, ff_unlock, dev_ctx)) {
		av_frame_free(&dst);
		return false;
	}
	av_frame_copy_props(dst, in);
	dst->sample_aspect_ratio = in->sample_aspect_ratio;
	*out = dst;
	return true;
}
#endif

#endif

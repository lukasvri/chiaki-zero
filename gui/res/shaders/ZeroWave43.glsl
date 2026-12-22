// SPDX-License-Identifier: MIT
// ZeroWave-43: one-pass steerable reconstruction kernel, trained on real game video.
//
// 1. Pass 1 (LINEAR): captures the source luma in gamma 2.4, or in PQ for HDR10, and red and blue minus that luma.
// 2. Pass 2 (LINEAR): local edge direction (structure tensor) of each source pixel, and how much fine detail there is.
// 3. Pass 3 (SCALED): rebuilds the luma of each output pixel from the 6x6 nearest source pixels. The weight of a source pixel
//    depends on its distance |dx|,|dy| (tables, smooth between the entries, so any ratio works), on the local edge
//    direction and on what the picture looks like there:
//    weight = k0.x*K0 + k0.y*t1*K1 + k0.z*t2*sign(dx*dy)*K2 + k0.w*K3      ZW_K, all 6x6 pixels
//           + k1.x*K4 + k1.y*c4*K5 + k1.z*s4*sign(dx*dy)*K6 + k1.w*t1*K7   ZW_K1, the 4x4 nearest pixels
//    t1 = horizontal against vertical gradient, t2 = diagonal gradient, c4 and s4 = the same for twice the angle.
//    The amounts k0 and k1 come from a small network (9 measurements, 8 tanh units) that sees gradient, contrast and
//    brightness of the same 6x6 pixels, so grain, coding noise, texture and edges each get a kernel that suits them.
//    Tables and network are one least squares fit against 1080p frames of ten games (with 15 % more fine detail) and of
//    three grainy films, scaled down 4:3 and 2:1 in six ways from sharp to soft (bicubic, Lanczos, area, bilinear, blurred,
//    and a soft picture that should stay soft), HEVC coded at 10 to 50 Mbps and not coded.
//    The tables hold half floats (rgba16hf), which are uploaded as they are. For rgba16f libplacebo compiles a compute
//    shader on Vulkan first, a stall of a quarter of a second.
//    A part of what goes past the 2x2 nearest source pixels is taken back (anti-ringing; the network says how much), and
//    all of it where they are dark: on black the kernel would leave a grey outline around bright text.
//    The colours come from the normal scaler (in HDR10 from the source, see ZW_PQ below), and follow the brightness: a pixel
//    that gets brighter or darker keeps its saturation, except where the pixels around it show that this colour gets weaker
//    when it gets brighter (red or blue on light grey). They are also sharpened a little, but never past the colours around
//    them, so grey stays grey.
// 4. Final OUTPUT fallback pass (only when not upscaling): lightweight 1:1 MTF detail pass. It must stay the last
//    pass: ZeroWaveNativeShader() (gui/src/picturelogic.cpp) cuts it out to run it alone at 1:1.
//
// The SHARPNESS define is replaced at load time from the Sharpness slider (0 % loads no hook). 1.0 (50 %) is the
// trained result. Lower strengths go evenly towards the plain scaler. Higher ones, up to 0.0 (100 %, as in this file), make
// fine detail stronger, but strong edges, coding noise and film grain hardly at all.
// scripts/zerowave made the tables and the network (fit.py writes them into this file) and measures the result.

//!TEXTURE ZW_K
//!SIZE 12 12
//!FORMAT rgba16hf
//!FILTER LINEAR
003c000089a000bcaa3a3ab85bb6bab6b33138b342b8353554b366bb83b6f53888b700bc22b4033ab0b7afb9f8ac463697b191b5cb2ffdadc425d331602ec8b2012f0231052740b519305825f1aaeeb43b2c329c7daf58b10fac66abc820a22daa3a3a385bb6bab6ab38000079ba09a107318ab100bc8b3439b2e5b822bbb93882b5d1baf6b5453851b544bad129fb3492b1aeb59c302928152a9c2b2a3408b29b2e302ded2413b4f82d253077a68db31a29fd26e0b333af7ca647acb4afdb28b331383342b8353507318a3100bc8b345ba50000c0bb2b38b9aeb7b7c8bb8d345bb070ba90b46e3029b122ba96248a2836aba7b67234fbafeb221a26d33425aee5262a29ce98b7ace8260629c6b01aaea91d5324d3b175a8309612a683b016a554b3663b83b6f53839b2e53822bbb938b9aeb737c8bb8d3481af0000dfb8b83161a415b7e1aaedafa42a0ab69731e2b3ae25cfb15c3421b1af9db1a9f931d3ad48a82f27deadd3226e1c4a2851b178a7b0a3bc1fa9b10a273fa8212326aa1c9488b7003c22b4033a82b5d13af6b545385bb0703a90b46e3061a41537e1aaedafe22d0000ae32fbb3e62fe6af28350fb4882a4fb1de3163ae33aaae22df2921296aac402431ac212ee6a6e73030ac5029bfa6e82c05a5dc2957a01f28a3a968acb0b7af39f8ac463651b5443ad129fb3429b1223a96248a28a42a0a369731e2b3e62fe62f28350fb4422b0000dc348bb24c2c0bae6d2cb4b0d1a84e296b28112cfca8ea2c9fad4a2cfda5692cd0a62d2360a83b2c429cc029f823342c85252dac97b19135cb2ffdad92b1ae359c30292836aba7367234fbafae25cf315c3421b1882a4f31de3163ae4c2c0b2e6d2cb4b0f02300008b2aedac4820822e0a96faabcaa49d2cd5aadd242ca67b28f0ae28265ea2382c2e30899d72a45a28a7213528c425d3b1602ec8b2152a9cab2a3408b2eb221aa6d33425aeaf9db129f931d3ad33aaaea2df292129d1a84ea96b28112c482082ae0a96faab14a80000eb28bca16fa77e286b24f5a1458c6824bf2965a6c596b629d12a10a5b5a881228ba2c822012f02b1052740b59b2e30aded2413b4e5262aa9ce98b7ac48a82fa7deadd3226aac40a431ac212efca8eaac9fad4a2ccaa49dacd5aadd246fa77ea86b24f5a10ea90000cf981324849bc0a41ba6b9a37919b4233da876a806aa040b0fa63228193058a5f1aaeeb4f82d25b077a68db3e82606a9c6b01aae6e1c4aa851b178a7e6a6e7b030ac5029fda569acd0a62d232ca67ba8f0ae2826458c68a4bf2965a6849bc0241ba6b9a355a200005f286791e69f9fa33aab85a5a0a070a064ac169d3b2c321c7daf58b11a29fda6e0b333afa91d53a4d3b175a8b0a3bc9fa9b10a27bfa6e8ac05a5dc2960a83bac429cc0295ea238ac2e30899dc596b6a9d12a10a57919b4a33da876a8e69f9f233aab85a541a6000092a75424a80e6622bba615a90fac662bc820a22d7ca6472cb4afdb283096122683b016a53fa821a326aa1c9457a01fa8a3a968acf82334ac85252dac72a45aa8a7213528b5a881a28ba2c82206aa048b0fa63228a0a0702064ac169da80e66a2bba615a906a800005328479f

//!TEXTURE ZW_K1
//!SIZE 12 12
//!FORMAT rgba16hf
//!FILTER LINEAR
922c3ebb00000000fdb97230552cde3a42ab2dae4a3435af0b33bf3251364f3bdf35143abf35763b003c8e99d936153acb38d9309c34da3700000000000000000000000000000000000000000000000000000000000000000000000000000000fdb9723055acdebaf9baf93b00000000c3b4293997b0aeaf182e993a313a0038b434003c6c3b003c44386f350139393acc363732003cd1350000000000000000000000000000000000000000000000000000000000000000000000000000000042ab2dae4ab4352fc3b429399730ae2f40b4c0b000000000342cda33c638a938ad2f94aae03b423b2d3601b860388f3b92335a28c83bcb38000000000000000000000000000000000000000000000000000000000000000000000000000000000b33bf3251b64fbb182e993a31ba00b8342cda33c6b8a9b8f429073700000000bea717b28836c839a59e15b8a4383737e02530b49437013300000000000000000000000000000000000000000000000000000000000000000000000000000000df35143abfb576bbb434003c6cbb00bcad2f94aae0bb42bbbea717b288b6c8b920b367b1000000008cb289b73a33302677b051afe8312f2900000000000000000000000000000000000000000000000000000000000000000000000000000000003c8e99d9b615ba44386f3501b939ba2d3601b860b88fbba59e15b8a4b837b78cb289b73ab330a64f9aa8b8000000004eb09da593b1822f00000000000000000000000000000000000000000000000000000000000000000000000000000000cb38d9309cb4dab7cc36373200bcd1b592335a28c8bbcbb8e02530b494b701b377b051afe8b12fa94eb09da5933182af04a6fdac0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000

//!HOOK LINEAR
//!BIND HOOKED
//!SAVE ZW_SRC
//!COMPONENTS 4
//!WHEN OUTPUT.w MAIN.w > OUTPUT.h MAIN.h > *
//!DESC ZeroWave-43 pass 1 (capture source luma)

// linearize() and delinearize() come from libplacebo and are the curve of the video. Its largest value is 1.0 for SDR, about 5 for HLG
// and 49 for PQ (10000 nits). PQ stays in its own curve here, with SDR white at 1.0: where it is dark, a small step in gamma 2.4 is
// a large one in PQ. HLG is close enough to gamma 2.4 and measured no gain.
#define ZW_PQ (linearize(vec4(1.0)).r > 10.0)
#define ZW_WHITE delinearize(vec4(1.0)).r
vec3 zw_enc(vec3 c) { return ZW_PQ ? delinearize(vec4(c, 1.0)).rgb / ZW_WHITE : pow(max(c, 0.0), vec3(1.0 / 2.4)); }

vec4 hook()
{
	vec3 c = zw_enc(HOOKED_tex(HOOKED_pos).rgb);
	float y = dot(c, vec3(0.2126, 0.7152, 0.0722));
	return vec4(y, c.r - y, c.b - y, 1.0);
}

//!HOOK LINEAR
//!BIND ZW_SRC
//!SAVE ZW_DIR
//!COMPONENTS 4
//!WHEN OUTPUT.w MAIN.w > OUTPUT.h MAIN.h > *
//!DESC ZeroWave-43 pass 2 (edge direction and detail)

#define L(x, y) ZW_SRC_texOff(vec2(x, y)).r

vec4 hook()
{
	// Central differences around each of the 3x3 nearest pixels, binomial weights. 21 reads, the 5x5 corners are not used.
	float a1 = L(-1.0, -2.0), a2 = L(0.0, -2.0), a3 = L(1.0, -2.0);
	float b0 = L(-2.0, -1.0), b1 = L(-1.0, -1.0), b2 = L(0.0, -1.0), b3 = L(1.0, -1.0), b4 = L(2.0, -1.0);
	float c0 = L(-2.0,  0.0), c1 = L(-1.0,  0.0), c2 = L(0.0,  0.0), c3 = L(1.0,  0.0), c4 = L(2.0,  0.0);
	float d0 = L(-2.0,  1.0), d1 = L(-1.0,  1.0), d2 = L(0.0,  1.0), d3 = L(1.0,  1.0), d4 = L(2.0,  1.0);
	float e1 = L(-1.0,  2.0), e2 = L(0.0,  2.0), e3 = L(1.0,  2.0);
	vec3 gx0 = vec3(b2 - b0, b3 - b1, b4 - b2), gy0 = vec3(c1 - a1, c2 - a2, c3 - a3);
	vec3 gx1 = vec3(c2 - c0, c3 - c1, c4 - c2), gy1 = vec3(d1 - b1, d2 - b2, d3 - b3);
	vec3 gx2 = vec3(d2 - d0, d3 - d1, d4 - d2), gy2 = vec3(e1 - c1, e2 - c2, e3 - c3);
	const vec3 w = vec3(0.25, 0.5, 0.25);
	float xx = 0.25 * dot(gx0 * gx0, w) + 0.5 * dot(gx1 * gx1, w) + 0.25 * dot(gx2 * gx2, w);
	float yy = 0.25 * dot(gy0 * gy0, w) + 0.5 * dot(gy1 * gy1, w) + 0.25 * dot(gy2 * gy2, w);
	float xy = 0.25 * dot(gx0 * gy0, w) + 0.5 * dot(gx1 * gy1, w) + 0.25 * dot(gx2 * gy2, w);
	// Second differences: high against the gradients in texture, grain and thin lines, low on a smooth edge
	vec3 l0 = vec3(a1 + b0 + b2 + c1, a2 + b1 + b3 + c2, a3 + b2 + b4 + c3) - 4.0 * vec3(b1, b2, b3);
	vec3 l1 = vec3(b1 + c0 + c2 + d1, b2 + c1 + c3 + d2, b3 + c2 + c4 + d3) - 4.0 * vec3(c1, c2, c3);
	vec3 l2 = vec3(c1 + d0 + d2 + e1, c2 + d1 + d3 + e2, c3 + d2 + d4 + e3) - 4.0 * vec3(d1, d2, d3);
	float ll = 0.25 * dot(l0 * l0, w) + 0.5 * dot(l1 * l1, w) + 0.25 * dot(l2 * l2, w);
	return vec4(xx, yy, xy, ll);
}

//!HOOK SCALED
//!BIND HOOKED
//!BIND ZW_SRC
//!BIND ZW_DIR
//!BIND ZW_K
//!BIND ZW_K1
//!WHEN OUTPUT.w MAIN.w > OUTPUT.h MAIN.h > *
//!DESC ZeroWave-43 pass 3 (steerable reconstruction kernel)

// linearize() and delinearize() come from libplacebo and are the curve of the video. Its largest value is 1.0 for SDR, about 5 for HLG
// and 49 for PQ (10000 nits). PQ stays in its own curve here, with SDR white at 1.0: where it is dark, a small step in gamma 2.4 is
// a large one in PQ. HLG is close enough to gamma 2.4 and measured no gain.
#define ZW_PQ (linearize(vec4(1.0)).r > 10.0)
#define ZW_WHITE delinearize(vec4(1.0)).r
vec3 zw_enc(vec3 c) { return ZW_PQ ? delinearize(vec4(c, 1.0)).rgb / ZW_WHITE : pow(max(c, 0.0), vec3(1.0 / 2.4)); }
vec3 zw_dec(vec3 c) { return ZW_PQ ? linearize(vec4(max(c, 0.0) * ZW_WHITE, 1.0)).rgb : pow(max(c, 0.0), vec3(2.4)); }

#define SHARPNESS 0.0
#define EXTRA 4.5  // how much of the correction 100 % adds once more where there is fine detail
#define COLOR(o) (ZW_PQ ? ZW_SRC_tex((src + (o)) * ZW_SRC_pt).rgb : zw_near(HOOKED_tex(HOOKED_pos + (o) / input_size).rgb))
vec3 zw_near(vec3 c) { c = zw_enc(c); float y = dot(c, vec3(0.2126, 0.7152, 0.0722)); return vec3(y, c.r - y, c.b - y); }
#define LIMIT 0.04  // the largest step it can add, so that single bright pixels do not stand out
#define EDGE 0.05  // gradient (sqrt of the energy in ZW_DIR) where only half of that is added

// The source pixels o, o+(1,0), o+(0,1), o+(1,1) (relative to the pixel up and left of the output pixel)
#ifdef ZW_SRC_gather
#define QUAD(o) ZW_SRC_gather(base + ((o) + 0.5) * ZW_SRC_pt, 0).wzxy
#else
#define QUAD(o) vec4(ZW_SRC_tex(base + (o) * ZW_SRC_pt).r, ZW_SRC_tex(base + ((o) + vec2(1.0, 0.0)) * ZW_SRC_pt).r, \
	ZW_SRC_tex(base + ((o) + vec2(0.0, 1.0)) * ZW_SRC_pt).r, ZW_SRC_tex(base + ((o) + vec2(1.0, 1.0)) * ZW_SRC_pt).r)
#endif

vec4 hook()
{
	const vec3 Y = vec3(0.2126, 0.7152, 0.0722);
	vec4 ec = HOOKED_tex(HOOKED_pos);
	vec3 e = zw_enc(ec.rgb);
	float eL = dot(e, Y);
	vec2 c = e.rb - eL;

	// Zoomed in, the picture on screen starts and ends between two source pixels, so ZW_SRC is a little larger than it
	vec2 src = HOOKED_pos * input_size + tex_offset;
	vec2 sp = src - 0.5;
	vec2 ip = floor(sp);
	vec2 f = sp - ip;
	vec2 base = (ip + 0.5) * ZW_SRC_pt;

	vec4 t = ZW_DIR_tex(src * ZW_SRC_pt);
	float en = t.x + t.y;
	vec2 dir = vec2(t.x - t.y, 2.0 * t.z) / (en + 2.17e-3);

	// The 6x6 nearest source pixels, and of those the 4x4 nearest: mid and the ring r0, r1, r2 around it
	vec4 q0 = QUAD(vec2(-2.0, -2.0)), q1 = QUAD(vec2(0.0, -2.0)), q2 = QUAD(vec2(2.0, -2.0));
	vec4 q3 = QUAD(vec2(-2.0,  0.0)), mid = QUAD(vec2(0.0,  0.0)), q5 = QUAD(vec2(2.0,  0.0));
	vec4 q6 = QUAD(vec2(-2.0,  2.0)), q7 = QUAD(vec2(0.0,  2.0)), q8 = QUAD(vec2(2.0,  2.0));
	vec4 r0 = vec4(q0.w, q1.zw, q2.z), r1 = vec4(q3.yw, q5.xz), r2 = vec4(q6.y, q7.xy, q8.x);

	// Smallest and largest of the 2x2 (lo, hi), 4x4 and 6x6 nearest pixels
#define MIN4(v) min(min(v.x, v.y), min(v.z, v.w))
#define MAX4(v) max(max(v.x, v.y), max(v.z, v.w))
	float lo = MIN4(mid), hi = MAX4(mid);
	vec4 mn = min(min(r0, r1), min(r2, mid)), mx = max(max(r0, r1), max(r2, mid));
	float lo4 = MIN4(mn), hi4 = MAX4(mx);
	mn = min(min(min(mn, q0), min(q1, q2)), min(min(q3, q5), min(min(q6, q7), q8)));
	mx = max(max(max(mx, q0), max(q1, q2)), max(max(q3, q5), max(max(q6, q7), q8)));
	float lo6 = MIN4(mn), hi6 = MAX4(mx);

	// A hook on LINEAR makes libplacebo scale HDR in linear light, which rings and shifts the colours. So e is made again from the
	// source: the colour bilinear from the four nearest pixels, the brightness Catmull-Rom (5 reads) with anti-ringing as in Best.
	if (ZW_PQ) {
		vec2 wa = f * (-0.5 + f * (1.0 - 0.5 * f)), wd = f * f * (-0.5 + 0.5 * f), wc = f * (0.5 + f * (2.0 - 1.5 * f)), wm = 1.0 - wa - wd;
		vec2 pa = base - ZW_SRC_pt, pm = base + wc / wm * ZW_SRC_pt, pd = base + 2.0 * ZW_SRC_pt;
		vec3 a = vec3(ZW_SRC_tex(vec2(pm.x, pa.y)).r, ZW_SRC_tex(vec2(pa.x, pm.y)).r, ZW_SRC_tex(pm).r);
		vec2 b = vec2(ZW_SRC_tex(vec2(pd.x, pm.y)).r, ZW_SRC_tex(vec2(pm.x, pd.y)).r);
		vec3 ka = vec3(wm.x * wa.y, wa.x * wm.y, wm.x * wm.y);
		vec2 kb = vec2(wd.x * wm.y, wm.x * wd.y);
		eL = (dot(a, ka) + dot(b, kb)) / (ka.x + ka.y + ka.z + kb.x + kb.y);
		eL = mix(eL, clamp(eL, lo, hi), 0.65);
		c = ZW_SRC_tex(src * ZW_SRC_pt).yz;
	}

	// The network, numbers from fit.py. m: brightness, u: gradients, second differences, contrast in 2x2 and 4x4,
	// v: contrast in 6x6, a line or dot (2x2 against 4x4), a corner, how clear the edge direction is
	const mat4 U0 = mat4(0.1489095, -0.4357229, -0.5386771, -0.2534466, -0.3926905, -0.0545066, 0.269132, 0.4202366, -0.2877375, 0.04652114, 0.2143357, 0.2407651, -0.003776144, 0.2458582, -0.4225708, -0.001744306);
	const mat4 V0 = mat4(0.4511728, 0.3365127, 0.4649261, -0.3693368, 0.04164566, -0.0373454, -0.1461697, -0.01770618, 0.02220153, -0.009663965, 0.007671534, -0.01238533, 0.05803495, -0.1114847, -0.01377625, 0.1072802);
	const vec4 M0 = vec4(0.7054111, 0.4102639, 0.6586249, -0.5652622);
	const vec4 C0 = vec4(-1.000363, 0.1682535, -0.1895322, 0.4736865);
	const mat4 U1 = mat4(-0.222618, -0.4542926, -0.5492371, -0.288185, 0.4110105, 0.2679573, -0.4059505, 0.3416915, -0.03807525, -0.1780391, 0.1021793, -0.1037863, -0.4469821, 0.1262138, 0.7599081, 0.09651866);
	const mat4 V1 = mat4(-0.3352418, 0.2915785, 0.08800183, 0.1648853, 0.6807211, -0.0203759, 0.0373446, -0.02197395, 0.01198278, -0.03864206, 0.004616418, -0.01990404, 0.02749674, 0.1669755, -1.567344, -0.2853307);
	const vec4 M1 = vec4(-0.07722944, 0.4571014, 0.5036608, 0.1385975);
	const vec4 C1 = vec4(0.07597969, -0.2602675, 0.9716747, 1.93678);
	const vec4 P0 = vec4(1.082168, 0.9761731, 0.3532619, 0.4818687);
	const mat4 Q0 = mat4(-0.8432355, -0.3619928, -0.02309089, -0.6488932, 0.05072805, 0.01848222, -0.5067947, -0.0210306, 0.2746764, 0.01349754, -0.07202074, 0.05426559, -0.877889, -0.2218008, 0.1019693, -0.9348434);
	const mat4 R0 = mat4(0.1667338, 0.2777246, -0.1538737, -0.003404018, -1.607138, -0.2540865, 0.6855551, -0.01397946, 0.2471951, -0.01361695, -0.002599334, -0.02120354, 1.982659, -0.3184259, -0.3177437, -0.1559766);
	const vec4 P1 = vec4(0.5583751, -0.1561452, 0.04504529, 0.5898308);
	const mat4 Q1 = mat4(0.2203978, -0.4541359, -0.3926922, 0.08749169, 0.07144028, 0.04075975, -0.08212982, 0.1029986, -0.04088238, 0.04224451, -0.0004217937, 0.06269338, 0.3288988, -0.5233087, -0.3602776, 0.2485193);
	const mat4 R1 = mat4(0.0001067407, -0.04327393, -0.08746569, 0.1321515, 0.2313054, -0.03159774, 0.3958851, -0.2376783, -0.05148654, -0.01331182, -0.08142488, -0.06929006, -0.3185579, 0.03168533, -0.2673448, -0.1435812);
	const vec4 B0 = vec4(-0.3947071, 4.378748, -2.536541, 0.9908745);
	const vec4 B1 = vec4(0.1570326, -5.293063, -0.08944932, -4.966319);
	const float B2 = 7.630701;
	float m = dot(mid, vec4(0.25));
	vec4 u = vec4(0.0, 0.0, hi - lo, hi4 - lo4);
	vec3 a = vec3(hi6 - lo6, 3.0 * m - 0.25 * dot(r0 + r1 + r2, vec4(1.0)), mid.x + mid.w - mid.y - mid.z);
	u = log2(u * u + vec4(en, t.w, 0.0, 0.0) + 1e-4);
	vec4 v = vec4(log2(a * a + 1e-4), length(dir));
	vec4 h0 = tanh(U0 * u + V0 * v + M0 * m + C0);
	vec4 h1 = tanh(U1 * u + V1 * v + M1 * m + C1);
	vec4 k0 = (P0 + Q0 * h0 + R0 * h1) * vec4(1.0, dir, 1.0);
	vec4 k1 = (P1 + Q1 * h0 + R1 * h1) * vec4(1.0, dir.x * dir.x - dir.y * dir.y, 2.0 * dir.x * dir.y, dir.x);
	float back = 1.0 / (1.0 + exp(-(B2 + dot(h0, B0) + dot(h1, B1))));

	// w: the weights of four source pixels. BLOCK adds 2x2 pixels with the first tables, NEAR + ADD four of the 4x4 nearest with
	// the second. The f are 0 to 1, so the 6x6 pixels lie at -2 to 3.
	float mean = 0.0, wsum = 0.0, sum = 0.0;
	vec4 w;
#define WEIGHT(K, k, dx, dy) dot(textureLod(K, abs(vec2(dx, dy)) / 3.0, 0.0), k * vec4(1.0, 1.0, sign((dx) * (dy)), 1.0))
#define ADD(q) wsum += dot(w, vec4(1.0)); sum += dot(q, w);
#define BLOCK(q, X, Y) \
	w = vec4(WEIGHT(ZW_K, k0, X - f.x, Y - f.y), WEIGHT(ZW_K, k0, X + 1.0 - f.x, Y - f.y), \
		WEIGHT(ZW_K, k0, X - f.x, Y + 1.0 - f.y), WEIGHT(ZW_K, k0, X + 1.0 - f.x, Y + 1.0 - f.y)); \
	mean += dot(q, vec4(1.0)); ADD(q)
	BLOCK(q0, -2.0, -2.0) BLOCK(q1,  0.0, -2.0) BLOCK(q2, 2.0, -2.0)
	BLOCK(q3, -2.0,  0.0) BLOCK(mid, 0.0,  0.0) BLOCK(q5, 2.0,  0.0)
	BLOCK(q6, -2.0,  2.0) BLOCK(q7,  0.0,  2.0) BLOCK(q8, 2.0,  2.0)
#define NEAR(x0, y0, x1, y1, x2, y2, x3, y3) w = vec4(WEIGHT(ZW_K1, k1, x0 - f.x, y0 - f.y), WEIGHT(ZW_K1, k1, x1 - f.x, y1 - f.y), \
	WEIGHT(ZW_K1, k1, x2 - f.x, y2 - f.y), WEIGHT(ZW_K1, k1, x3 - f.x, y3 - f.y));
	NEAR(-1.0, -1.0, 0.0, -1.0, 1.0, -1.0, 2.0, -1.0) ADD(r0)
	NEAR(-1.0,  0.0, -1.0, 1.0, 2.0,  0.0, 2.0,  1.0) ADD(r1)
	NEAR(-1.0,  2.0, 0.0,  2.0, 1.0,  2.0, 2.0,  2.0) ADD(r2)
	NEAR( 0.0,  0.0, 1.0,  0.0, 0.0,  1.0, 1.0,  1.0) ADD(mid)
	float r = sum + (1.0 - wsum) * mean / 36.0;

	// s: 0 at 0 %, 1 at 50 % (the trained result), 2 at 100 %. Above 50 % only fine detail gets more of the correction x: strong
	// edges would overshoot, and corrections that are tiny, by themselves or for the gradient, are mostly noise.
	float s = 2.0 - SHARPNESS, x = r - eL, x2 = x * x;
	float extra = EXTRA * x2 / (x2 + 2.5e-5 + 0.015 * en) / (1.0 + en / (EDGE * EDGE));
	extra /= 1.0 + abs(x) * extra / LIMIT;
	r = eL + x * (min(s, 1.0) + max(s - 1.0, 0.0) * extra);
	// Anti-ringing comes after that, so that it also holds back what is added above 50 %
	r = mix(r, clamp(r, lo, hi), mix(1.0, back, smoothstep(0.03, 0.15, hi)));

	// Colour: c = (red, blue) minus the brightness, here and 1.5 source pixels away in the four corners
	vec3 n0 = COLOR(vec2(-1.5, -1.5)), n1 = COLOR(vec2(1.5, -1.5)), n2 = COLOR(vec2(-1.5, 1.5)), n3 = COLOR(vec2(1.5, 1.5));
	vec4 l = vec4(n0.x, n1.x, n2.x, n3.x);
	vec2 c0 = n0.yz, c1 = n1.yz, c2 = n2.yz, c3 = n3.yz;
	vec2 cmin = min(c, min(min(c0, c1), min(c2, c3))), cmax = max(c, max(max(c0, c1), max(c2, c3)));
	// Below 0 where the colour gets weaker when it gets brighter: then it does not follow the brightness
	l -= 0.25 * dot(l, vec4(1.0));
	float slope = eL * dot(l, vec4(dot(c0, c), dot(c1, c), dot(c2, c), dot(c3, c))) / ((dot(l, l) + 0.002) * (dot(c, c) + 1e-4));
	float follow = mix(1.0, clamp(r / max(eL, 0.02), 0.8, 1.25), clamp(1.0 + 2.0 * slope, 0.0, 1.0));
	// Sharpen, but not coding noise. Not more above 50 %: it only adds colour noise there.
	vec2 dc = c - 0.25 * (c0 + c1 + c2 + c3);
	c += 0.35 * min(s, 1.0) * smoothstep(0.006, 0.024, max(abs(dc.x), abs(dc.y))) * dc;
	c = clamp(c, cmin, cmax) * follow;
	// Green is what is left, so the brightness is r whatever happened to the colour
	vec3 o = r + vec3(c.x, -(0.2126 * c.x + 0.0722 * c.y) / 0.7152, c.y);
	return vec4(zw_dec(o), ec.a);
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

// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "picturelogic.h"
#include "restartenv.h"

#include <chiaki/log.h>

#include <QCoreApplication>
#include <QFile>

#include <libplacebo/colorspace.h>
#include <libplacebo/dummy.h>
#include <libplacebo/shaders/custom.h>

#include <algorithm>
#include <cstdio>

bool RefreshFits(unsigned int hz, unsigned int fps)
{
	return fps > 0 && hz > 1 && (hz % fps == 0 || (hz + 1) % fps == 0);
}

unsigned int BestRefreshHz(unsigned int cur_hz, const std::vector<unsigned int> &modes, unsigned int fps)
{
	if (RefreshFits(cur_hz, fps))
		return cur_hz;
	unsigned int best = 0;
	for (unsigned int hz : modes) {
		if (RefreshFits(hz, fps) && hz <= cur_hz && hz > best)
			best = hz;
	}
	return best;
}

QuickHoldAction AfterQuickHoldFailure(bool timed_out, bool device_lost, int failures, int64_t failing_us)
{
	if (device_lost)
		return QuickHoldAction::DeviceLost;
	if (failures >= 3 && failing_us >= 3000000)
		return QuickHoldAction::GiveUp;
	return timed_out ? QuickHoldAction::WaitAgain : QuickHoldAction::Rebuild;
}

VulkanStartupPlan PlanVulkanStartup(bool pending, int failures)
{
	if (!pending)
		return { true, false, failures };
	if (failures < 1)
		return { true, true, failures + 1 };
	return { false, false, 0 };
}

QString VideoPathText(const VideoPathState &s)
{
	const auto tr = [](const char *text) { return QCoreApplication::translate("QmlBackend", text); };
	// Measured: at least half of the frames, so a single one that found no free slot does not change the text
	const auto measured = [&s](int count, bool plan) { return s.frames > 0 ? count * 2 >= s.frames : plan; };
	const bool zero_copy = measured(s.gpu_frames, s.zero_copy);
	if (s.decoder.isEmpty())
		return tr("Software decode");
	if (s.decoder == QLatin1String("vulkan"))
		return zero_copy ? tr("Vulkan video decode, zero copy") : tr("Vulkan video decode, CPU copy");
	if (s.decoder == QLatin1String("d3d11va")) {
		if (measured(s.smooth_frames, s.smooth && !s.hdr)) // Smooth takes 8-bit frames only (FrameInterp::Process)
			return tr("Direct3D 11 + Smooth 30→60 (own GPU copy)");
		if (measured(s.vpp_frames, s.vpp))
			return tr("Direct3D 11 + Intel VSR / noise reduction (own GPU copy)");
		// The bridge takes 8-bit frames only (D3D11VkBridge::Submit)
		const bool hdr_refused = s.zero_copy && s.hdr;
		if (zero_copy && !(hdr_refused && s.frames == 0))
			return tr("Direct3D 11 + D3D11→Vulkan bridge (zero copy)");
		if (hdr_refused)
			return tr("Direct3D 11, CPU copy (%1)").arg(QStringLiteral("HDR"));
		return tr("Direct3D 11, CPU copy (%1)").arg(s.cpu_reason.isEmpty() ? tr("bridge not available") : s.cpu_reason);
	}
	if (s.decoder == QLatin1String("cuda"))
		return tr("NVIDIA CUDA decode");
	return tr("Hardware decode (%1)").arg(s.decoder);
}

// Scale factors this close to 1 are 1 for libplacebo too: the sizes are floats from an aspect ratio fit
static bool Enlarged(float src, float dst) { return dst / src > 1.0f + 1e-6f; }
static bool Shrunk(float src, float dst) { return dst / src < 1.0f - 1e-6f; }

DetailFilter PlannedDetailFilter(bool zerowave_wanted, int sharpness_pct)
{
	return DetailFilterFor(zerowave_wanted, sharpness_pct, true, 1.0f, 1.0f, 2.0f, 2.0f);
}

DetailFilter DetailFilterFor(bool zerowave_wanted, int sharpness_pct, bool sdr_converted, float src_w, float src_h, float dst_w, float dst_h)
{
	if (sharpness_pct <= 0)
		return DetailFilter::None;
	if (!zerowave_wanted)
		return DetailFilter::Rcas;
	// The same rule as the //!WHEN lines of ZeroWave43.glsl
	const bool wider = Enlarged(src_w, dst_w), higher = Enlarged(src_h, dst_h);
	if (wider && higher)
		return DetailFilter::ZeroWave;
	// The LINEAR stage of the whole file does more than prepare passes that will not run: it makes libplacebo scale
	// HDR in linear light, and it clips colours below black (at coloured edges) before the filter reads them. The
	// pass alone gives the same picture only when nothing is stretched and the colour conversion clips them too.
	return wider || higher || !sdr_converted ? DetailFilter::ZeroWaveWhole : DetailFilter::ZeroWaveNative;
}

QString DetailFilterLabel(DetailFilter filter)
{
	switch (filter) {
	case DetailFilter::None: return QStringLiteral("none");
	case DetailFilter::Rcas: return QStringLiteral("RCAS");
	case DetailFilter::ZeroWave: return QStringLiteral("ZeroWave-43");
	case DetailFilter::ZeroWaveNative:
	case DetailFilter::ZeroWaveWhole: break;
	}
	return QStringLiteral("ZeroWave 1:1 detail");
}

QString ZeroWaveNativeShader(const QString &zerowave)
{
	const qsizetype start = zerowave.lastIndexOf(QLatin1String("//!HOOK "));
	if (start < 0)
		return QString();
	QString pass = zerowave.mid(start);
	if (!pass.startsWith(QLatin1String("//!HOOK OUTPUT\n")))
		return QString();
	// Its condition is "not enlarged", which the caller has checked already
	const qsizetype when = pass.indexOf(QLatin1String("//!WHEN "));
	if (when >= 0)
		pass.remove(when, pass.indexOf(QLatin1Char('\n'), when) + 1 - when);
	return pass;
}

ScaleDirection ScaleDirectionFor(float src_w, float src_h, float dst_w, float dst_h)
{
	if (Shrunk(src_w, dst_w) || Shrunk(src_h, dst_h))
		return ScaleDirection::Down;
	return Enlarged(src_w, dst_w) || Enlarged(src_h, dst_h) ? ScaleDirection::Up : ScaleDirection::None;
}

int TargetPeakFor(int stored_nits, const struct pl_color_space *frame)
{
	return frame && pl_color_space_is_hdr(frame) ? stored_nits : 0;
}

static bool RefreshSelfTest()
{
	struct Case { unsigned int cur; std::vector<unsigned int> modes; unsigned int fps, want; };
	const Case cases[] = {
		{ 239, { 60, 120, 239 }, 60, 239 },
		{ 119, { 60, 119 }, 60, 119 },
		{ 59, { 59 }, 60, 59 },
		{ 59, { 59 }, 30, 59 },
		{ 143, { 60, 119, 143 }, 60, 119 },
		{ 143, { 60, 119, 120, 143 }, 60, 120 },
		{ 144, { 60, 120, 144 }, 60, 120 },
		{ 165, { 60, 120, 165 }, 60, 120 },
		{ 75, { 60, 75 }, 60, 60 },
		{ 100, { 60, 100, 120 }, 60, 60 }, // never above the current rate
		{ 50, { 50 }, 60, 0 },
		{ 61, { 61 }, 60, 0 },
	};
	bool all = true;
	for (const Case &c : cases) {
		const unsigned int got = BestRefreshHz(c.cur, c.modes, c.fps);
		const bool ok = got == c.want;
		all = all && ok;
		CHIAKI_LOGI(NULL, "Picture selftest refresh %u Hz at %u fps -> %u Hz: %s", c.cur, c.fps, got, ok ? "PASS" : "FAIL");
	}
	return all;
}

static bool QuickHoldSelfTest()
{
	struct Case { const char *name; bool timed_out, device_lost; int failures; int64_t failing_us; QuickHoldAction want; };
	const Case cases[] = {
		{ "first refusal", false, false, 1, 0, QuickHoldAction::Rebuild },
		{ "first timeout", true, false, 1, 5000000, QuickHoldAction::WaitAgain },
		{ "second timeout", true, false, 2, 10000000, QuickHoldAction::WaitAgain },
		{ "third timeout", true, false, 3, 15000000, QuickHoldAction::GiveUp },
		{ "device lost", false, true, 1, 0, QuickHoldAction::DeviceLost },
		{ "device lost during a wait", true, true, 1, 2000000, QuickHoldAction::DeviceLost },
		{ "device lost on the third", true, true, 3, 15000000, QuickHoldAction::DeviceLost },
		{ "three quick refusals", false, false, 3, 20000, QuickHoldAction::Rebuild },
		{ "quick refusals for 3 s", false, false, 90, 3000000, QuickHoldAction::GiveUp },
	};
	bool all = true;
	for (const Case &c : cases) {
		const bool ok = AfterQuickHoldFailure(c.timed_out, c.device_lost, c.failures, c.failing_us) == c.want;
		all = all && ok;
		CHIAKI_LOGI(NULL, "Picture selftest texture hold, %s: %s", c.name, ok ? "PASS" : "FAIL");
	}
	return all;
}

// Plays runs of the app against the rule. Steps: 's' start, 'm' the menu is up (clears the marker, not the
// count), 'v' a stream starts (sets the marker), 'V' it has shown video for 15 s (clears both), 'q' normal
// exit, 'x' the process dies.
static bool VulkanStartupSelfTest()
{
	struct Case { const char *name; const char *steps; bool want_vulkan, want_notice; };
	const Case cases[] = {
		{ "clean starts", "smq s", true, false },
		{ "one unclean start", "sx s", true, true },
		{ "two unclean starts", "sx sx s", false, false },
		{ "one death at stream start", "smvx s", true, true },
		{ "menu works, every stream dies", "smvx smvx s", false, false },
		{ "menu works in between", "smvx smq smvx s", false, false },
		{ "a good stream in between", "smvx smvVq smvx s", true, true },
		{ "start after the second chance", "sx smq s", true, false },
		{ "OpenGL is not left again", "sx sx smq s", false, false },
	};
	bool all = true;
	for (const Case &c : cases) {
		bool vulkan = true, pending = false, notice = false;
		int failures = 0;
		for (const char *step = c.steps; *step; step++) {
			if (*step == 's')
				notice = false;
			if (!vulkan)
				continue;
			switch (*step) {
			case 's': {
				const VulkanStartupPlan plan = PlanVulkanStartup(pending, failures);
				vulkan = pending = plan.use_vulkan;
				notice = plan.second_chance;
				failures = plan.failures;
				break;
			}
			case 'v': pending = true; break;
			case 'V': failures = 0; [[fallthrough]];
			case 'm':
			case 'q': pending = false; break;
			}
		}
		const bool ok = vulkan == c.want_vulkan && notice == c.want_notice;
		all = all && ok;
		CHIAKI_LOGI(NULL, "Picture selftest Vulkan start, %s: %s", c.name, ok ? "PASS" : "FAIL");
	}
	return all;
}

static bool VideoPathSelfTest()
{
	const QString d3d11 = QStringLiteral("d3d11va"), vulkan = QStringLiteral("vulkan");
	struct Case { const char *name; VideoPathState s; const char *want, *not_want; };
	const Case cases[] = {
		// decoder, smooth, vpp, zero_copy, hdr, cpu_reason, frames, gpu_frames, smooth_frames, vpp_frames
		{ "bridge, plan", { d3d11, false, false, true, false, {}, 0, 0 }, "zero copy", "CPU" },
		{ "bridge, all frames", { d3d11, false, false, true, false, {}, 60, 60 }, "zero copy", "CPU" },
		{ "bridge, one frame missed", { d3d11, false, false, true, false, "no free slot", 60, 59 }, "zero copy", "CPU" },
		{ "bridge, HDR plan", { d3d11, false, false, true, true, {}, 0, 0 }, "CPU copy (HDR)", "zero copy" },
		{ "bridge, HDR", { d3d11, false, false, true, true, "not NV12", 60, 0 }, "CPU copy (HDR)", "zero copy" },
		{ "bridge failed its check", { d3d11, false, false, true, false, "self-check failed", 60, 0 }, "CPU copy (self-check failed)", "zero copy" },
		{ "bridge off", { d3d11, false, false, false, false, "turned off", 0, 0 }, "CPU copy (turned off)", "zero copy" },
		{ "bridge off, HDR", { d3d11, false, false, false, true, "turned off", 60, 0 }, "CPU copy (turned off)", "zero copy" },
		{ "no bridge, no reason", { d3d11, false, false, false, false, {}, 60, 0 }, "CPU copy (bridge not available)", "zero copy" },
		{ "Vulkan, plan", { vulkan, false, false, true, false, {}, 0, 0 }, "zero copy", "CPU" },
		{ "Vulkan, HDR", { vulkan, false, false, true, true, {}, 60, 60 }, "zero copy", "CPU" },
		{ "Vulkan, zero copy off", { vulkan, false, false, false, false, {}, 0, 0 }, "CPU copy", "zero copy" },
		{ "Vulkan, mapping failed", { vulkan, false, false, true, false, {}, 60, 0 }, "CPU copy", "zero copy" },
		{ "Smooth, plan", { d3d11, true, false, true, false, {}, 0, 0 }, "Smooth", "zero copy" },
		{ "Smooth", { d3d11, true, false, true, false, {}, 60, 0, 60, 0 }, "Smooth", "zero copy" },
		{ "Smooth, HDR plan", { d3d11, true, false, false, true, {}, 0, 0 }, "CPU copy", "Smooth" },
		{ "Smooth, HDR", { d3d11, true, false, false, true, "bridge unavailable", 60, 0 }, "CPU copy (bridge unavailable)", "Smooth" },
		{ "Smooth, bypassed by Ctrl+R", { d3d11, true, false, false, false, "another device", 60, 0 }, "CPU copy (another device)", "Smooth" },
		{ "Smooth, bypassed, over the bridge", { d3d11, true, false, false, false, {}, 60, 60 }, "zero copy", "Smooth" },
		{ "Smooth, HDR, with Intel VPP", { d3d11, true, true, false, true, {}, 60, 0, 0, 60 }, "Intel VSR", "Smooth" },
		{ "Intel VPP, plan", { d3d11, false, true, true, false, {}, 0, 0 }, "Intel VSR", "zero copy" },
		{ "Intel VPP", { d3d11, false, true, true, false, {}, 60, 0, 0, 60 }, "Intel VSR", "zero copy" },
		{ "Intel VPP, failed", { d3d11, false, true, false, false, "another device", 60, 0, 0, 1 }, "CPU copy (another device)", "Intel VSR" },
		{ "software", { {}, false, false, false, false, {}, 60, 0 }, "Software", "zero copy" },
	};
	bool all = true;
	for (const Case &c : cases) {
		const QString text = VideoPathText(c.s);
		const bool ok = text.contains(QLatin1String(c.want)) && !text.contains(QLatin1String(c.not_want));
		all = all && ok;
		CHIAKI_LOGI(NULL, "Picture selftest video path, %s: %s (%s)", c.name, ok ? "PASS" : "FAIL", qPrintable(text));
	}
	return all;
}

// Whether libplacebo accepts a shader file. Its dummy GPU needs no graphics driver. It knows only texture formats that are
// uploaded as they are: "rgba16f" is missing, for which Vulkan would first have to compile a compute shader.
static bool ShaderParses(const QString &shader)
{
	struct pl_log_params log_params = {};
	log_params.log_cb = pl_log_simple;
	log_params.log_priv = stderr;
	log_params.log_level = PL_LOG_WARN;
	pl_log log = pl_log_create(PL_API_VER, &log_params);
	pl_gpu gpu = pl_gpu_dummy_create(log, nullptr);
	const QByteArray text = shader.toUtf8();
	const struct pl_hook *hook = gpu ? pl_mpv_user_shader_parse(gpu, text.constData(), static_cast<size_t>(text.size())) : nullptr;
	const bool ok = hook != nullptr;
	pl_mpv_user_shader_destroy(&hook);
	pl_gpu_dummy_destroy(&gpu);
	pl_log_destroy(&log);
	return ok;
}

static bool DetailFilterSelfTest()
{
	using D = DetailFilter;
	using S = ScaleDirection;
	struct Case { const char *name; bool zerowave; int pct; bool sdr; float sw, sh, dw, dh; D want; S want_dir; };
	const Case cases[] = {
		{ "1440p", true, 50, true, 1920, 1080, 2560, 1440, D::ZeroWave, S::Up },
		{ "4K", true, 50, true, 1920, 1080, 3840, 2160, D::ZeroWave, S::Up },
		{ "RCAS, 1440p", false, 50, true, 1920, 1080, 2560, 1440, D::Rcas, S::Up },
		{ "RCAS, 1080p", false, 50, true, 1920, 1080, 1920, 1080, D::Rcas, S::None },
		{ "sharpness 0", true, 0, true, 1920, 1080, 1920, 1080, D::None, S::None },
		{ "1080p", true, 50, true, 1920, 1080, 1920, 1080, D::ZeroWaveNative, S::None },
		{ "1080p with float noise", true, 50, true, 1920, 1080, 1920, 1080.0001f, D::ZeroWaveNative, S::None },
		{ "smaller window", true, 50, true, 1920, 1080, 1280, 720, D::ZeroWaveNative, S::Down },
		{ "one line larger", true, 50, true, 1920, 1080, 1921.8f, 1081, D::ZeroWave, S::Up },
		{ "HDR, 1440p", true, 50, false, 1920, 1080, 2560, 1440, D::ZeroWave, S::Up },
		{ "HDR or unconverted SDR, 1080p", true, 50, false, 1920, 1080, 1920, 1080, D::ZeroWaveWhole, S::None },
		{ "HDR or unconverted SDR, smaller window", true, 50, false, 1920, 1080, 1280, 720, D::ZeroWaveWhole, S::Down },
		{ "stretched to 16:10", true, 50, true, 1920, 1080, 1920, 1200, D::ZeroWaveWhole, S::Up },
		{ "wider and lower", true, 50, true, 1920, 1080, 2560, 720, D::ZeroWaveWhole, S::Down },
	};
	bool all = true;
	for (const Case &c : cases) {
		const D got = DetailFilterFor(c.zerowave, c.pct, c.sdr, c.sw, c.sh, c.dw, c.dh);
		const bool ok = got == c.want && ScaleDirectionFor(c.sw, c.sh, c.dw, c.dh) == c.want_dir;
		all = all && ok;
		CHIAKI_LOGI(NULL, "Picture selftest detail filter, %s: %s (%s)", c.name, ok ? "PASS" : "FAIL", qPrintable(DetailFilterLabel(got)));
	}

	struct Plan { const char *name; bool zerowave; int pct; D want; };
	const Plan plans[] = {
		{ "ZeroWave", true, 50, D::ZeroWave },
		{ "RCAS", false, 50, D::Rcas },
		{ "sharpness 0", true, 0, D::None },
		{ "RCAS, sharpness 0", false, 0, D::None },
	};
	for (const Plan &p : plans) {
		const bool ok = PlannedDetailFilter(p.zerowave, p.pct) == p.want;
		all = all && ok;
		CHIAKI_LOGI(NULL, "Picture selftest detail filter plan, %s: %s", p.name, ok ? "PASS" : "FAIL");
	}

	// Only the labels of the whole chain may say that it runs
	const QString full = DetailFilterLabel(D::ZeroWave);
	const bool label_ok = DetailFilterLabel(D::ZeroWaveNative) != full && DetailFilterLabel(D::ZeroWaveWhole) != full;
	CHIAKI_LOGI(NULL, "Picture selftest detail filter, label at 1:1: %s", label_ok ? "PASS" : "FAIL");

	QFile file(QStringLiteral(":/shaders/ZeroWave43.glsl"));
	QString zerowave;
	if (file.open(QIODevice::ReadOnly | QIODevice::Text))
		zerowave = QString::fromUtf8(file.readAll());
	const QString native = ZeroWaveNativeShader(zerowave);
	const bool shader_ok = native.count(QLatin1String("//!HOOK ")) == 1 && native.contains(QLatin1String("//!HOOK OUTPUT\n"))
		&& !native.contains(QLatin1String("//!WHEN")) && native.count(QLatin1String("#define SHARPNESS ")) == 1
		&& !native.contains(QLatin1String("//!TEXTURE"))
		&& zerowave.contains(native.mid(native.indexOf(QLatin1String("//!DESC")))) && ZeroWaveNativeShader(QString()).isEmpty();
	CHIAKI_LOGI(NULL, "Picture selftest detail filter, 1:1 shader is one output pass: %s", shader_ok ? "PASS" : "FAIL");

	// DetailFilterFor repeats this rule: the last pass runs when the picture is not enlarged, the others when it is
	const QStringList passes = zerowave.split(QStringLiteral("//!HOOK ")).mid(1);
	const QString enlarged = QStringLiteral("//!WHEN OUTPUT.w MAIN.w > OUTPUT.h MAIN.h > *");
	bool when_ok = passes.size() >= 2;
	for (qsizetype i = 0; i < passes.size(); i++)
		when_ok = when_ok && passes[i].contains(enlarged + (i + 1 < passes.size() ? QStringLiteral("\n") : QStringLiteral(" !\n")));
	CHIAKI_LOGI(NULL, "Picture selftest detail filter, ZeroWave passes run at the right size: %s", when_ok ? "PASS" : "FAIL");

	// Zoomed in, the picture on screen starts between two source pixels. Without the offset the kernel puts the brightness
	// up to a pixel beside the colours.
	const bool zoom_ok = zerowave.contains(QLatin1String("HOOKED_pos * input_size + tex_offset"));
	CHIAKI_LOGI(NULL, "Picture selftest detail filter, ZeroWave follows the zoom: %s", zoom_ok ? "PASS" : "FAIL");

	// 0.0 is the slider at 100 %, where the render code can use the file as it is
	const qsizetype strengths = zerowave.count(QLatin1String("#define SHARPNESS "));
	const bool strength_ok = strengths >= 2 && zerowave.count(QLatin1String("#define SHARPNESS 0.0\n")) == strengths;
	CHIAKI_LOGI(NULL, "Picture selftest detail filter, ZeroWave file has full strength: %s", strength_ok ? "PASS" : "FAIL");

	const bool parse_ok = ShaderParses(zerowave) && ShaderParses(native);
	CHIAKI_LOGI(NULL, "Picture selftest detail filter, libplacebo parses ZeroWave: %s", parse_ok ? "PASS" : "FAIL");
	return all && label_ok && shader_ok && when_ok && zoom_ok && strength_ok && parse_ok;
}

static bool TargetPeakSelfTest()
{
	bool all = true;
	for (const int stored : { 0, 400, 1000, 2000 }) {
		// White of an SDR picture has to stay white on an SDR screen, whatever is stored
		struct pl_color_space target = pl_color_space_srgb;
		target.hdr.max_luma = TargetPeakFor(stored, &pl_color_space_bt709);
		float white[3] = { 1.0f, 1.0f, 1.0f };
		pl_color_delinearize(&target, white);
		const bool ok = white[0] > 0.99f && TargetPeakFor(stored, nullptr) == 0
			&& TargetPeakFor(stored, &pl_color_space_hdr10) == stored;
		all = all && ok;
		CHIAKI_LOGI(NULL, "Picture selftest HDR brightness %d is only for HDR (SDR white %.2f): %s", stored, white[0], ok ? "PASS" : "FAIL");
	}
	return all;
}

static bool RestartEnvironmentSelfTest()
{
	const char *const one_run[] = { "CHIAKI_FORCE_VULKAN_FALLBACK", "CHIAKI_FORCE_VULKAN_FALLBACK_REASON", "CHIAKI_DECODER_FALLBACK_NOTICE" };
	for (const char *name : one_run)
		qputenv(name, "1");
	qputenv("CHIAKI_PICTURE_SELFTEST", "kept");
	const QProcessEnvironment env = RestartEnvironment();
	bool ok = env.value(QStringLiteral("CHIAKI_PICTURE_SELFTEST")) == QLatin1String("kept");
	qunsetenv("CHIAKI_PICTURE_SELFTEST");
	for (const char *name : one_run) {
		ok = ok && !env.contains(QLatin1String(name));
		qunsetenv(name);
	}
	CHIAKI_LOGI(NULL, "Picture selftest restart without one-run variables: %s", ok ? "PASS" : "FAIL");
	return ok;
}

int64_t OverlayWaitUs(int64_t now_us, int64_t last_frame_us, int64_t last_picture_us, bool menu_open)
{
	if (!last_frame_us || now_us - last_frame_us > 250000)
		return 0; // no video, or it stands still: the overlay moves on its own
	const int64_t longest = menu_open ? 20000 : 50000;
	return std::max<int64_t>(0, std::max(last_frame_us, last_picture_us) + longest - now_us);
}

static bool OverlayWaitSelfTest()
{
	const struct { const char *name; int64_t now, frame, picture; bool menu; int64_t want; } cases[] = {
		{ "no video yet", 5000000, 0, 4999000, false, 0 },
		{ "just after a video frame", 5000000, 4995000, 4995000, false, 45000 },
		{ "just after a video frame, menu open", 5000000, 4995000, 4995000, true, 15000 },
		{ "50 ms without a video frame", 5000000, 4950000, 4950000, false, 0 },
		{ "drawn without one a moment ago", 5000000, 4940000, 4990000, false, 40000 },
		{ "the video stands still", 5000000, 4700000, 4999000, false, 0 },
	};
	bool all = true;
	for (const auto &c : cases) {
		const int64_t got = OverlayWaitUs(c.now, c.frame, c.picture, c.menu);
		const bool ok = got == c.want;
		all = all && ok;
		CHIAKI_LOGI(NULL, "Picture selftest overlay waits, %s: %s (%d ms)", c.name, ok ? "PASS" : "FAIL", static_cast<int>(got / 1000));
	}
	return all;
}

bool PictureSelfTest()
{
	bool all = true;
	all &= OverlayWaitSelfTest();
	all &= RefreshSelfTest();
	all &= QuickHoldSelfTest();
	all &= VulkanStartupSelfTest();
	all &= VideoPathSelfTest();
	all &= DetailFilterSelfTest();
	all &= TargetPeakSelfTest();
	all &= RestartEnvironmentSelfTest();
	return all;
}

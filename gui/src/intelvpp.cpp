// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Intel driver video post-processing for d3d11va frames (VSR + noise reduction).
// Uses the same D3D11 video processor extension calls as Chromium and Kodi.
#include "intelvpp.h"

#ifdef Q_OS_WIN

#include <d3d11_1.h>
#include <dxgi1_6.h>
#include <vector>
#include <cstring>

#include <QLoggingCategory>
#include <QMutex>
#include <QThread>
#include <QDateTime>
#include <QElapsedTimer>

extern "C" {
#include <libavutil/hwcontext.h>
#include <libavutil/hwcontext_d3d11va.h>
#include <libavutil/imgutils.h>
#include <libavutil/pixdesc.h>
}

Q_DECLARE_LOGGING_CATEGORY(chiakiGui);

static const GUID GUID_INTEL_VPE = {0xedd1d4b9, 0x8659, 0x4cbc, {0xa4, 0xd6, 0x98, 0x31, 0xa2, 0x16, 0x3a, 0xc3}};
struct IntelVpeExt { UINT function; void *param; };
enum : UINT {
	INTEL_VPE_FN_VERSION = 0x01,
	INTEL_VPE_FN_MODE = 0x20,
	INTEL_VPE_FN_SCALING = 0x37,
};

// Below this upscale factor the driver does not run VSR (measured on Arc 140T: 1.33x = no effect, 1.5x = active).
static constexpr double VSR_MIN_FACTOR = 1.45;

template <typename T> static void safe_release(T *&p) { if (p) { p->Release(); p = nullptr; } }

struct IntelVpp::Impl
{
	QMutex mutex;
	IntelVppConfig cfg;
	bool cfg_dirty = true;
	bool failed = false;
	bool logged_setup = false;

	ID3D11Device *device = nullptr;
	ID3D11DeviceContext *ctx = nullptr;
	ID3D11VideoDevice *vdev = nullptr;
	ID3D11VideoContext *vctx = nullptr;
	ID3D11VideoProcessorEnumerator *venum = nullptr;
	ID3D11VideoProcessor *vp = nullptr;
	ID3D11Texture2D *out_tex = nullptr;
	ID3D11Texture2D *staging = nullptr;
	ID3D11VideoProcessorOutputView *out_view = nullptr;
	ID3D11Texture2D *in_tex = nullptr;
	std::vector<ID3D11VideoProcessorInputView *> in_views;

	int in_w = 0, in_h = 0, out_w = 0, out_h = 0;
	bool vsr = false;
	int nr_level = 0;
	int ee_level = 0;
	DXGI_FORMAT fmt = DXGI_FORMAT_UNKNOWN;
	AVColorSpace colorspace = AVCOL_SPC_UNSPECIFIED;
	AVColorTransferCharacteristic trc = AVCOL_TRC_UNSPECIFIED;
	AVColorRange range = AVCOL_RANGE_UNSPECIFIED;

	void ReleaseProcessor()
	{
		for (auto &v : in_views)
			safe_release(v);
		in_views.clear();
		safe_release(in_tex);
		safe_release(out_view);
		safe_release(staging);
		safe_release(out_tex);
		safe_release(vp);
		safe_release(venum);
		in_w = in_h = out_w = out_h = 0;
	}

	void ReleaseAll()
	{
		ReleaseProcessor();
		safe_release(vctx);
		safe_release(vdev);
		safe_release(ctx);
		safe_release(device);
	}
};

IntelVpp::IntelVpp() : d(new Impl) {}

IntelVpp::~IntelVpp()
{
	d->ReleaseAll();
	delete d;
}

bool IntelVpp::IntelAdapterPresent()
{
	IDXGIFactory1 *factory = nullptr;
	if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(&factory))))
		return false;
	bool intel = false;
	IDXGIAdapter1 *adapter = nullptr;
	if (SUCCEEDED(factory->EnumAdapters1(0, &adapter))) {
		DXGI_ADAPTER_DESC1 desc;
		if (SUCCEEDED(adapter->GetDesc1(&desc)))
			intel = desc.VendorId == 0x8086;
		adapter->Release();
	}
	factory->Release();
	return intel;
}

void IntelVpp::SetConfig(const IntelVppConfig &config)
{
	QMutexLocker locker(&d->mutex);
	d->cfg = config;
	d->cfg_dirty = true;
	d->failed = false;
	d->logged_setup = false;
}

bool IntelVpp::Enabled() const
{
	QMutexLocker locker(&d->mutex);
	return !d->failed && (d->cfg.vsr_mode != IntelVsrMode::Off || d->cfg.denoise_percent > 0 || d->cfg.sharpen_percent > 0);
}

void IntelVpp::Reset()
{
	QMutexLocker locker(&d->mutex);
	d->ReleaseAll();
	d->cfg_dirty = true;
	d->failed = false;
	d->logged_setup = false;
}

static DXGI_COLOR_SPACE_TYPE dxgi_color_space(const AVFrame *f)
{
	const bool full = f->color_range == AVCOL_RANGE_JPEG;
	if (f->color_trc == AVCOL_TRC_SMPTE2084)
		return DXGI_COLOR_SPACE_YCBCR_STUDIO_G2084_LEFT_P2020;
	if (f->color_trc == AVCOL_TRC_ARIB_STD_B67)
		return DXGI_COLOR_SPACE_YCBCR_STUDIO_GHLG_TOPLEFT_P2020;
	if (f->colorspace == AVCOL_SPC_BT2020_NCL || f->colorspace == AVCOL_SPC_BT2020_CL)
		return full ? DXGI_COLOR_SPACE_YCBCR_FULL_G22_LEFT_P2020 : DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P2020;
	if (f->colorspace == AVCOL_SPC_BT470BG || f->colorspace == AVCOL_SPC_SMPTE170M)
		return full ? DXGI_COLOR_SPACE_YCBCR_FULL_G22_LEFT_P601 : DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P601;
	return full ? DXGI_COLOR_SPACE_YCBCR_FULL_G22_LEFT_P709 : DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P709;
}

bool IntelVpp::Process(const AVFrame *in, AVFrame **out)
{
	*out = nullptr;
	if (!in || in->format != AV_PIX_FMT_D3D11 || !in->hw_frames_ctx || !in->data[0])
		return false;

	QMutexLocker locker(&d->mutex);
	if (d->failed)
		return false;
	const IntelVppConfig cfg = d->cfg;
	if (cfg.vsr_mode == IntelVsrMode::Off && cfg.denoise_percent <= 0 && cfg.sharpen_percent <= 0)
		return false;

	auto *frames_ctx = reinterpret_cast<AVHWFramesContext *>(in->hw_frames_ctx->data);
	auto *dev_ctx = reinterpret_cast<AVD3D11VADeviceContext *>(frames_ctx->device_ctx->hwctx);
	DXGI_FORMAT fmt;
	int bytes_per_sample;
	AVPixelFormat sw_format;
	switch (frames_ctx->sw_format) {
	case AV_PIX_FMT_NV12: fmt = DXGI_FORMAT_NV12; bytes_per_sample = 1; sw_format = AV_PIX_FMT_NV12; break;
	case AV_PIX_FMT_P010: fmt = DXGI_FORMAT_P010; bytes_per_sample = 2; sw_format = AV_PIX_FMT_P010; break;
	default: return false;
	}

	auto fail = [&](const char *what, HRESULT hr) {
		qCWarning(chiakiGui) << "Intel VPP disabled:" << what << "failed, hr =" << Qt::hex << static_cast<quint32>(hr);
		d->ReleaseAll();
		d->failed = true;
		return false;
	};

	// Pick output size and processing for this frame.
	const int src_w = in->width, src_h = in->height;
	int out_w = src_w, out_h = src_h;
	bool vsr = false;
	if (cfg.vsr_mode == IntelVsrMode::Always2x) {
		out_w = src_w * 2;
		out_h = src_h * 2;
		vsr = true;
	} else if (cfg.vsr_mode == IntelVsrMode::Auto && cfg.display_height > 0
			&& cfg.display_height >= src_h * VSR_MIN_FACTOR) {
		out_h = cfg.display_height;
		out_w = static_cast<int>(static_cast<qint64>(src_w) * out_h / src_h);
		if (cfg.display_width > 0 && out_w > cfg.display_width) {
			out_w = cfg.display_width;
			out_h = static_cast<int>(static_cast<qint64>(src_h) * out_w / src_w);
		}
		vsr = true;
	} else if (cfg.vsr_mode != IntelVsrMode::Off && cfg.sharpen_percent > 0 && cfg.display_height > src_h) {
		// Too small a step for VSR (e.g. 1080p -> 1440p): let the driver's scaler go to display size, so the
		// sharpening below lands on screen pixels instead of being softened again by a later upscale.
		out_h = cfg.display_height;
		out_w = static_cast<int>(static_cast<qint64>(src_w) * out_h / src_h);
		if (cfg.display_width > 0 && out_w > cfg.display_width) {
			out_w = cfg.display_width;
			out_h = static_cast<int>(static_cast<qint64>(src_h) * out_w / src_w);
		}
	}
	out_w = qMin(out_w & ~1, 8192);
	out_h = qMin(out_h & ~1, 8192);
	// The driver ignores noise reduction while VSR runs (VSR does its own artifact cleanup).
	const bool want_nr = !vsr && cfg.denoise_percent > 0;
	const bool want_ee = !vsr && cfg.sharpen_percent > 0;
	if (!vsr && !want_nr && !want_ee)
		return false;

	// (Re)acquire the device when the decoder's device changes.
	if (d->device != dev_ctx->device) {
		d->ReleaseAll();
		d->device = dev_ctx->device; d->device->AddRef();
		d->ctx = dev_ctx->device_context; d->ctx->AddRef();
		d->vdev = dev_ctx->video_device; d->vdev->AddRef();
		d->vctx = dev_ctx->video_context; d->vctx->AddRef();
		d->cfg_dirty = true;
	}

	const bool rebuild = d->cfg_dirty || !d->vp || d->in_w != src_w || d->in_h != src_h || d->out_w != out_w
		|| d->out_h != out_h || d->fmt != fmt || d->vsr != vsr || d->colorspace != in->colorspace
		|| d->trc != in->color_trc || d->range != in->color_range;
	if (rebuild) {
		d->ReleaseProcessor();
		HRESULT hr;
		D3D11_VIDEO_PROCESSOR_CONTENT_DESC cd = {};
		cd.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
		cd.InputFrameRate = {60, 1};
		cd.InputWidth = src_w;
		cd.InputHeight = src_h;
		cd.OutputFrameRate = {60, 1};
		cd.OutputWidth = out_w;
		cd.OutputHeight = out_h;
		cd.Usage = D3D11_VIDEO_USAGE_OPTIMAL_QUALITY;
		if (FAILED(hr = d->vdev->CreateVideoProcessorEnumerator(&cd, &d->venum)))
			return fail("CreateVideoProcessorEnumerator", hr);
		UINT fmt_flags = 0;
		if (FAILED(hr = d->venum->CheckVideoProcessorFormat(fmt, &fmt_flags)))
			return fail("CheckVideoProcessorFormat", hr);
		const UINT need = D3D11_VIDEO_PROCESSOR_FORMAT_SUPPORT_INPUT | D3D11_VIDEO_PROCESSOR_FORMAT_SUPPORT_OUTPUT;
		if ((fmt_flags & need) != need)
			return fail("format support", E_NOTIMPL);

		d->nr_level = 0;
		if (want_nr) {
			D3D11_VIDEO_PROCESSOR_CAPS caps = {};
			D3D11_VIDEO_PROCESSOR_FILTER_RANGE nr_range = {};
			if (SUCCEEDED(d->venum->GetVideoProcessorCaps(&caps))
				&& (caps.FilterCaps & D3D11_VIDEO_PROCESSOR_FILTER_CAPS_NOISE_REDUCTION)
				&& SUCCEEDED(d->venum->GetVideoProcessorFilterRange(D3D11_VIDEO_PROCESSOR_FILTER_NOISE_REDUCTION, &nr_range))) {
				const int pct = qBound(0, cfg.denoise_percent, 100);
				d->nr_level = nr_range.Minimum + (nr_range.Maximum - nr_range.Minimum) * pct / 100;
			}
		}
		d->ee_level = 0;
		if (want_ee) {
			D3D11_VIDEO_PROCESSOR_CAPS caps = {};
			D3D11_VIDEO_PROCESSOR_FILTER_RANGE ee_range = {};
			if (SUCCEEDED(d->venum->GetVideoProcessorCaps(&caps))
				&& (caps.FilterCaps & D3D11_VIDEO_PROCESSOR_FILTER_CAPS_EDGE_ENHANCEMENT)
				&& SUCCEEDED(d->venum->GetVideoProcessorFilterRange(D3D11_VIDEO_PROCESSOR_FILTER_EDGE_ENHANCEMENT, &ee_range))) {
				const int pct = qBound(0, cfg.sharpen_percent, 100);
				d->ee_level = ee_range.Minimum + (ee_range.Maximum - ee_range.Minimum) * pct / 100;
			}
		}
		if (!vsr && d->nr_level <= 0 && d->ee_level <= 0 && out_w == src_w && out_h == src_h) {
			qCInfo(chiakiGui) << "Intel VPP: driver has no noise reduction or sharpening, nothing to do";
			d->ReleaseProcessor();
			d->failed = true;
			return false;
		}

		if (FAILED(hr = d->vdev->CreateVideoProcessor(d->venum, 0, &d->vp)))
			return fail("CreateVideoProcessor", hr);

		D3D11_TEXTURE2D_DESC td = {};
		td.Width = out_w;
		td.Height = out_h;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = fmt;
		td.SampleDesc.Count = 1;
		td.Usage = D3D11_USAGE_DEFAULT;
		td.BindFlags = D3D11_BIND_RENDER_TARGET;
		if (FAILED(hr = d->device->CreateTexture2D(&td, nullptr, &d->out_tex)))
			return fail("CreateTexture2D(output)", hr);
		td.Usage = D3D11_USAGE_STAGING;
		td.BindFlags = 0;
		td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		if (FAILED(hr = d->device->CreateTexture2D(&td, nullptr, &d->staging)))
			return fail("CreateTexture2D(staging)", hr);

		D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC ovd = {};
		ovd.ViewDimension = D3D11_VPOV_DIMENSION_TEXTURE2D;
		if (FAILED(hr = d->vdev->CreateVideoProcessorOutputView(d->out_tex, d->venum, &ovd, &d->out_view)))
			return fail("CreateVideoProcessorOutputView", hr);

		dev_ctx->lock(dev_ctx->lock_ctx);
		RECT src_rect = {0, 0, src_w, src_h};
		RECT dst_rect = {0, 0, out_w, out_h};
		d->vctx->VideoProcessorSetStreamFrameFormat(d->vp, 0, D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE);
		d->vctx->VideoProcessorSetStreamSourceRect(d->vp, 0, TRUE, &src_rect);
		d->vctx->VideoProcessorSetStreamDestRect(d->vp, 0, TRUE, &dst_rect);
		d->vctx->VideoProcessorSetOutputTargetRect(d->vp, TRUE, &dst_rect);
		d->vctx->VideoProcessorSetStreamAutoProcessingMode(d->vp, 0, FALSE);

		// Same colour space in and out, so the processor never converts colours.
		ID3D11VideoContext1 *vctx1 = nullptr;
		if (SUCCEEDED(d->vctx->QueryInterface(__uuidof(ID3D11VideoContext1), reinterpret_cast<void **>(&vctx1)))) {
			const DXGI_COLOR_SPACE_TYPE cs = dxgi_color_space(in);
			vctx1->VideoProcessorSetStreamColorSpace1(d->vp, 0, cs);
			vctx1->VideoProcessorSetOutputColorSpace1(d->vp, cs);
			vctx1->Release();
		} else {
			D3D11_VIDEO_PROCESSOR_COLOR_SPACE cs = {};
			cs.YCbCr_Matrix = (in->colorspace == AVCOL_SPC_BT470BG || in->colorspace == AVCOL_SPC_SMPTE170M) ? 0 : 1;
			cs.Nominal_Range = in->color_range == AVCOL_RANGE_JPEG ? D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_0_255
				: D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_16_235;
			d->vctx->VideoProcessorSetStreamColorSpace(d->vp, 0, &cs);
			d->vctx->VideoProcessorSetOutputColorSpace(d->vp, &cs);
		}

		if (vsr) {
			UINT param = 0;
			IntelVpeExt ext = {0, &param};
			ext.function = INTEL_VPE_FN_VERSION; param = 3;
			HRESULT h1 = d->vctx->VideoProcessorSetOutputExtension(d->vp, &GUID_INTEL_VPE, sizeof(ext), &ext);
			ext.function = INTEL_VPE_FN_MODE; param = 1;
			HRESULT h2 = d->vctx->VideoProcessorSetOutputExtension(d->vp, &GUID_INTEL_VPE, sizeof(ext), &ext);
			ext.function = INTEL_VPE_FN_SCALING; param = 2;
			HRESULT h3 = d->vctx->VideoProcessorSetStreamExtension(d->vp, 0, &GUID_INTEL_VPE, sizeof(ext), &ext);
			if (FAILED(h1) || FAILED(h2) || FAILED(h3)) {
				dev_ctx->unlock(dev_ctx->lock_ctx);
				return fail("Intel VSR extension", FAILED(h1) ? h1 : FAILED(h2) ? h2 : h3);
			}
		}
		if (d->nr_level > 0)
			d->vctx->VideoProcessorSetStreamFilter(d->vp, 0, D3D11_VIDEO_PROCESSOR_FILTER_NOISE_REDUCTION, TRUE, d->nr_level);
		if (d->ee_level > 0)
			d->vctx->VideoProcessorSetStreamFilter(d->vp, 0, D3D11_VIDEO_PROCESSOR_FILTER_EDGE_ENHANCEMENT, TRUE, d->ee_level);
		dev_ctx->unlock(dev_ctx->lock_ctx);

		d->in_w = src_w; d->in_h = src_h; d->out_w = out_w; d->out_h = out_h;
		d->fmt = fmt; d->vsr = vsr; d->colorspace = in->colorspace; d->trc = in->color_trc; d->range = in->color_range;
		d->cfg_dirty = false;
		if (!d->logged_setup) {
			d->logged_setup = true;
			qCInfo(chiakiGui).nospace() << "Intel VPP: " << src_w << "x" << src_h << " -> " << out_w << "x" << out_h
				<< " " << av_get_pix_fmt_name(sw_format) << (vsr ? " VSR on" : " VSR off")
				<< " noise reduction " << d->nr_level << " sharpening " << d->ee_level;
		}
	}

	// Input view for this decoder surface (one per array slice of the decoder pool texture).
	auto *tex = reinterpret_cast<ID3D11Texture2D *>(in->data[0]);
	const UINT slice = static_cast<UINT>(reinterpret_cast<intptr_t>(in->data[1]));
	if (d->in_tex != tex) {
		for (auto &v : d->in_views)
			safe_release(v);
		d->in_views.clear();
		safe_release(d->in_tex);
		d->in_tex = tex;
		d->in_tex->AddRef();
	}
	if (slice >= d->in_views.size())
		d->in_views.resize(slice + 1, nullptr);
	if (!d->in_views[slice]) {
		D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC ivd = {};
		ivd.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
		ivd.Texture2D.ArraySlice = slice;
		HRESULT hr = d->vdev->CreateVideoProcessorInputView(tex, d->venum, &ivd, &d->in_views[slice]);
		if (FAILED(hr))
			return fail("CreateVideoProcessorInputView", hr);
	}

	AVFrame *dst = av_frame_alloc();
	if (!dst)
		return false;
	dst->format = sw_format;
	dst->width = out_w;
	dst->height = out_h;
	if (av_frame_get_buffer(dst, 64) < 0) {
		av_frame_free(&dst);
		return false;
	}

	D3D11_VIDEO_PROCESSOR_STREAM stream = {};
	stream.Enable = TRUE;
	stream.pInputSurface = d->in_views[slice];
	QElapsedTimer stage_timer;
	stage_timer.start();
	dev_ctx->lock(dev_ctx->lock_ctx);
	HRESULT hr = d->vctx->VideoProcessorBlt(d->vp, d->out_view, 0, 1, &stream);
	if (SUCCEEDED(hr)) {
		d->ctx->CopyResource(d->staging, d->out_tex);
		d->ctx->Flush();
	}
	dev_ctx->unlock(dev_ctx->lock_ctx);
	if (FAILED(hr)) {
		av_frame_free(&dst);
		return fail("VideoProcessorBlt", hr);
	}

	// Wait for the GPU. Spin with yields instead of sleeping: a Windows sleep rounds up to the timer
	// period (up to 15.6 ms), which measured as ~8 ms average added latency. The work itself is ~0.2 ms.
	D3D11_MAPPED_SUBRESOURCE map = {};
	const qint64 wait_start = QDateTime::currentMSecsSinceEpoch();
	for (;;) {
		dev_ctx->lock(dev_ctx->lock_ctx);
		hr = d->ctx->Map(d->staging, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &map);
		if (hr != DXGI_ERROR_WAS_STILL_DRAWING)
			break;
		dev_ctx->unlock(dev_ctx->lock_ctx);
		if (QDateTime::currentMSecsSinceEpoch() - wait_start > 100) { // something is badly wrong
			av_frame_free(&dst);
			return false;
		}
		SwitchToThread();
	}
	if (FAILED(hr)) {
		dev_ctx->unlock(dev_ctx->lock_ctx);
		av_frame_free(&dst);
		return fail("Map", hr);
	}
	const qint64 gpu_ns = stage_timer.nsecsElapsed();
	const uint8_t *src = static_cast<const uint8_t *>(map.pData);
	const int row_bytes = out_w * bytes_per_sample;
	av_image_copy_plane(dst->data[0], dst->linesize[0], src, map.RowPitch, row_bytes, out_h);
	av_image_copy_plane(dst->data[1], dst->linesize[1], src + static_cast<size_t>(map.RowPitch) * out_h, map.RowPitch,
		row_bytes, out_h / 2);
	d->ctx->Unmap(d->staging, 0);
	dev_ctx->unlock(dev_ctx->lock_ctx);
	{
		// Stage breakdown, logged every 300 frames: GPU processing+wait vs. CPU copy out of the staging texture.
		static qint64 sum_gpu = 0, sum_copy = 0;
		static int n = 0;
		sum_gpu += gpu_ns;
		sum_copy += stage_timer.nsecsElapsed() - gpu_ns;
		if (++n == 300) {
			qCInfo(chiakiGui).nospace() << "[latency] intel_vpp gpu+wait_ms=" << QString::number(sum_gpu / 1e6 / n, 'f', 2)
				<< " readback_copy_ms=" << QString::number(sum_copy / 1e6 / n, 'f', 2)
				<< " out=" << out_w << "x" << out_h;
			sum_gpu = sum_copy = 0;
			n = 0;
		}
	}

	av_frame_copy_props(dst, in);
	dst->sample_aspect_ratio = in->sample_aspect_ratio;
	*out = dst;
	return true;
}

#endif

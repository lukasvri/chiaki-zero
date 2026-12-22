
#include <chiaki/ffmpegdecoder.h>
#include <chiaki/time.h>
#include <libavcodec/avcodec.h>
#include <libavutil/pixdesc.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>

static enum AVCodecID chiaki_codec_av_codec_id(ChiakiCodec codec)
{
	switch(codec)
	{
		case CHIAKI_CODEC_H265:
		case CHIAKI_CODEC_H265_HDR:
			return AV_CODEC_ID_H265;
		default:
			return AV_CODEC_ID_H264;
	}
}

static double chiaki_ffmpeg_decoder_default_frame_duration_us(unsigned int max_fps)
{
	double fps = max_fps > 0 ? (double)max_fps : 60.0;
	if(fps <= 0.0)
		fps = 60.0;
	return 1000000.0 / fps;
}

CHIAKI_EXPORT ChiakiErrorCode chiaki_ffmpeg_decoder_init(ChiakiFfmpegDecoder *decoder, ChiakiLog *log,
		ChiakiCodec codec, unsigned int max_fps, const char *hw_decoder_name, AVBufferRef *hw_device_ctx,
		ChiakiFfmpegFrameAvailable frame_available_cb, void *frame_available_cb_user)
{
	ChiakiErrorCode err = chiaki_mutex_init(&decoder->mutex, false);
	if(err != CHIAKI_ERR_SUCCESS)
		return err;
	chiaki_mutex_lock(&decoder->mutex);
	decoder->log = log;
	decoder->frame_available_cb = frame_available_cb;
	decoder->frame_available_cb_user = frame_available_cb_user;
	decoder->hdr_enabled = codec == CHIAKI_CODEC_H265_HDR;
	decoder->frames_lost = 0;
	decoder->frame_recovered = false;
	decoder->held_count = 0;
	decoder->held_bursts = 0;
	decoder->packet = NULL;
	decoder->spare_frame = NULL;
	decoder->synthetic_packet_pts = 0;
	decoder->synthetic_framerate = (AVRational){max_fps > 0 ? (int)max_fps : 60, 1};
	decoder->synthetic_time_base = (AVRational){1, 1000000};
	decoder->synthetic_frame_duration_us = chiaki_ffmpeg_decoder_default_frame_duration_us(max_fps);
	decoder->synthetic_candidate_duration_us = decoder->synthetic_frame_duration_us;
	decoder->synthetic_last_sample_time_us = 0;
	decoder->synthetic_candidate_count = 0;
	decoder->synthetic_interrupted = false;
	decoder->content_size_ema = 0.0;
	decoder->content_win_start_us = 0;
	decoder->content_frames = 0;
	decoder->content_tiny = 0;

	decoder->hw_device_ctx = hw_device_ctx ? av_buffer_ref(hw_device_ctx) : NULL;
	decoder->hw_pix_fmt = AV_PIX_FMT_NONE;

#if LIBAVCODEC_VERSION_INT < AV_VERSION_INT(58, 10, 100)
	avcodec_register_all();
#endif
	enum AVCodecID av_codec = chiaki_codec_av_codec_id(codec);
	decoder->av_codec = avcodec_find_decoder(av_codec);
	if(!decoder->av_codec)
	{
		CHIAKI_LOGE(log, "%s Codec not available", chiaki_codec_name(codec));
		goto error_mutex;
	}

	decoder->codec_context = avcodec_alloc_context3(decoder->av_codec);
	if(!decoder->codec_context)
	{
		CHIAKI_LOGE(log, "Failed to alloc codec context");
		goto error_mutex;
	}

	if(hw_decoder_name)
	{
		CHIAKI_LOGI(log, "Trying to use hardware decoder \"%s\"", hw_decoder_name);
		enum AVHWDeviceType type = av_hwdevice_find_type_by_name(hw_decoder_name);
		if(type == AV_HWDEVICE_TYPE_NONE)
		{
			CHIAKI_LOGE(log, "Hardware decoder \"%s\" not found", hw_decoder_name);
			goto error_codec_context;
		}

		for(int i = 0;; i++)
		{
			const AVCodecHWConfig *config = avcodec_get_hw_config(decoder->av_codec, i);
			if(!config)
			{
				CHIAKI_LOGE(log, "avcodec_get_hw_config failed");
				goto error_codec_context;
			}
			if(config->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX && config->device_type == type)
			{
				decoder->hw_pix_fmt = config->pix_fmt;
				break;
			}
		}

		if(!decoder->hw_device_ctx && av_hwdevice_ctx_create(&decoder->hw_device_ctx, type, NULL, NULL, 0) < 0)
		{
			CHIAKI_LOGE(log, "Failed to create hwdevice context");
			goto error_codec_context;
		}
		decoder->codec_context->hw_device_ctx = av_buffer_ref(decoder->hw_device_ctx);
		decoder->codec_context->extra_hw_frames = 4; // room for the held[] frames plus the GUI's current ones
		CHIAKI_LOGI(log, "Using hardware decoder \"%s\" with pix_fmt=%s", hw_decoder_name, av_get_pix_fmt_name(decoder->hw_pix_fmt));
	}

	// Low latency: frame threading makes FFmpeg hold back one frame per thread before output,
	// which with a hardware decoder only adds delay (the GPU does the work). Hardware: one thread.
	// Software: slice threads only, which parallelise inside a frame without queueing frames.
	decoder->codec_context->flags |= AV_CODEC_FLAG_LOW_DELAY;
#ifdef AV_CODEC_FLAG_COPY_OPAQUE
	decoder->codec_context->flags |= AV_CODEC_FLAG_COPY_OPAQUE; // carries packet submit time to the frame
#endif
	// CHIAKI_DEFAULT_THREADS=1 keeps FFmpeg's default threading, for A/B latency comparisons.
	if(!getenv("CHIAKI_DEFAULT_THREADS"))
	{
		if(hw_decoder_name)
			decoder->codec_context->thread_count = 1;
		else
			decoder->codec_context->thread_type = FF_THREAD_SLICE;
	}

	decoder->codec_context->framerate = decoder->synthetic_framerate;
	decoder->codec_context->pkt_timebase = decoder->synthetic_time_base;
	decoder->codec_context->time_base = decoder->synthetic_time_base;

	if(avcodec_open2(decoder->codec_context, decoder->av_codec, NULL) < 0)
	{
		CHIAKI_LOGE(log, "Failed to open codec context");
		goto error_codec_context;
	}
	decoder->packet = av_packet_alloc();
	decoder->spare_frame = av_frame_alloc();
	if(!decoder->packet || !decoder->spare_frame)
	{
		CHIAKI_LOGE(log, "Failed to allocate reusable AVPacket/AVFrame");
		av_packet_free(&decoder->packet);
		av_frame_free(&decoder->spare_frame);
		goto error_codec_context;
	}
	chiaki_mutex_unlock(&decoder->mutex);
	return CHIAKI_ERR_SUCCESS;
error_codec_context:
	if(decoder->hw_device_ctx)
		av_buffer_unref(&decoder->hw_device_ctx);
	avcodec_free_context(&decoder->codec_context);
error_mutex:
	chiaki_mutex_unlock(&decoder->mutex);
	chiaki_mutex_fini(&decoder->mutex);
	return CHIAKI_ERR_UNKNOWN;
}

CHIAKI_EXPORT void chiaki_ffmpeg_decoder_fini(ChiakiFfmpegDecoder *decoder)
{
	chiaki_mutex_lock(&decoder->mutex);
	for(int i = 0; i < decoder->held_count; i++)
		av_frame_free(&decoder->held[i]);
	decoder->held_count = 0;
	av_packet_free(&decoder->packet);
	av_frame_free(&decoder->spare_frame);
	avcodec_free_context(&decoder->codec_context);
	if(decoder->hw_device_ctx)
		av_buffer_unref(&decoder->hw_device_ctx);
	chiaki_mutex_unlock(&decoder->mutex);
	chiaki_mutex_fini(&decoder->mutex);
}

// Keeps a decoded frame for the GUI. When full, the oldest is dropped (counted as lost) so the
// delay stays at most a few frames.
static void held_push(ChiakiFfmpegDecoder *decoder, AVFrame *frame)
{
	const int cap = (int)(sizeof(decoder->held) / sizeof(decoder->held[0]));
	if(decoder->held_count == cap)
	{
		av_frame_free(&decoder->held[0]);
		memmove(&decoder->held[0], &decoder->held[1], sizeof(decoder->held[0]) * (cap - 1));
		decoder->held_count--;
		decoder->frames_lost++;
	}
	decoder->held[decoder->held_count++] = frame;
}

static AVFrame *held_pop(ChiakiFfmpegDecoder *decoder)
{
	if(!decoder->held_count)
		return NULL;
	AVFrame *frame = decoder->held[0];
	memmove(&decoder->held[0], &decoder->held[1], sizeof(decoder->held[0]) * (decoder->held_count - 1));
	decoder->held_count--;
	return frame;
}

CHIAKI_EXPORT bool chiaki_ffmpeg_decoder_video_sample_cb(uint8_t *buf, size_t buf_size, int32_t frames_lost, bool frame_recovered, void *user)
{
	ChiakiFfmpegDecoder *decoder = user;

	chiaki_mutex_lock(&decoder->mutex);
	const uint64_t now_us = chiaki_time_now_monotonic_us();
	{
		const double size = (double)buf_size;
		if(!decoder->content_win_start_us)
			decoder->content_win_start_us = now_us;
		if(decoder->content_size_ema <= 0.0)
			decoder->content_size_ema = size;
		const bool tiny = size < decoder->content_size_ema * 0.12;
		if(!tiny)
			decoder->content_size_ema = decoder->content_size_ema * 0.95 + size * 0.05;
		decoder->content_frames++;
		if(tiny)
			decoder->content_tiny++;
		const uint64_t win_us = now_us - decoder->content_win_start_us;
		if(win_us >= 5000000)
		{
			const double secs = win_us / 1e6;
			CHIAKI_LOGI(decoder->log, "[content] stream_fps=%.1f repeat_frames=%u game_fps~%.1f avg_frame_kb=%.1f",
				decoder->content_frames / secs, decoder->content_tiny,
				(decoder->content_frames - decoder->content_tiny) / secs, decoder->content_size_ema / 1024.0);
			decoder->content_win_start_us = now_us;
			decoder->content_frames = 0;
			decoder->content_tiny = 0;
		}
	}
	decoder->frames_lost += frames_lost;
	decoder->frame_recovered = frame_recovered;
	if(decoder->synthetic_interrupted)
	{
		decoder->synthetic_interrupted = false;
		if(decoder->synthetic_last_sample_time_us)
			decoder->synthetic_packet_pts += now_us - decoder->synthetic_last_sample_time_us;
	}
	if(decoder->synthetic_last_sample_time_us)
	{
		double observed_duration_us = (double)(now_us - decoder->synthetic_last_sample_time_us);
		int64_t delivered_frames = (int64_t)frames_lost + 1;
		double default_duration_us = chiaki_ffmpeg_decoder_default_frame_duration_us((unsigned int)decoder->synthetic_framerate.num);
		if(delivered_frames > 1)
			observed_duration_us /= (double)delivered_frames;
		if(observed_duration_us < default_duration_us)
			observed_duration_us = default_duration_us;
		else if(observed_duration_us > 1000000.0 / 15.0)
			observed_duration_us = 1000000.0 / 15.0;

		double candidate_diff = decoder->synthetic_candidate_duration_us > 0.0
			? fabs(observed_duration_us - decoder->synthetic_candidate_duration_us) / decoder->synthetic_candidate_duration_us
			: 1.0;
		double current_diff = decoder->synthetic_frame_duration_us > 0.0
			? fabs(observed_duration_us - decoder->synthetic_frame_duration_us) / decoder->synthetic_frame_duration_us
			: 1.0;
		if(current_diff >= 0.20)
		{
			if(candidate_diff <= 0.10)
				decoder->synthetic_candidate_count++;
			else
			{
				decoder->synthetic_candidate_duration_us = observed_duration_us;
				decoder->synthetic_candidate_count = 1;
			}
			if(decoder->synthetic_candidate_count >= 3)
			{
				decoder->synthetic_frame_duration_us = decoder->synthetic_candidate_duration_us;
				decoder->synthetic_candidate_count = 0;
			}
		}
		else
		{
			decoder->synthetic_candidate_duration_us = decoder->synthetic_frame_duration_us;
			decoder->synthetic_candidate_count = 0;
		}
	}
	decoder->synthetic_last_sample_time_us = now_us;

	int64_t synthetic_duration_pts = (int64_t)(decoder->synthetic_frame_duration_us + 0.5);
	if(synthetic_duration_pts < 1)
		synthetic_duration_pts = 1;
	if(frames_lost > 0)
		decoder->synthetic_packet_pts += synthetic_duration_pts * (int64_t)frames_lost;

	AVPacket *packet = decoder->packet;
	av_packet_unref(packet);
	packet->data = buf;
	packet->size = buf_size;
	packet->pts = decoder->synthetic_packet_pts;
	packet->dts = decoder->synthetic_packet_pts;
	packet->duration = synthetic_duration_pts;
#ifdef AV_CODEC_FLAG_COPY_OPAQUE
	// Only the low pointer-width bits survive on 32-bit builds; the reader subtracts modulo pointer width.
	packet->opaque = (void *)(uintptr_t)now_us;
#endif
#if LIBAVCODEC_VERSION_INT >= AV_VERSION_INT(59, 8, 100)
	packet->time_base = decoder->synthetic_time_base;
#endif
	decoder->synthetic_packet_pts += synthetic_duration_pts;
	int r;
send_packet:
	r = avcodec_send_packet(decoder->codec_context, packet);
	if(r != 0)
	{
		if(r == AVERROR(EAGAIN))
		{
			// The previous frame is decoded but the GUI thread has not taken it yet: keep it.
			AVFrame *frame = av_frame_alloc();
			if(!frame)
			{
				CHIAKI_LOGE(decoder->log, "Failed to alloc AVFrame");
				goto hell;
			}
			r = avcodec_receive_frame(decoder->codec_context, frame);
			if(r != 0)
			{
				av_frame_free(&frame);
				CHIAKI_LOGE(decoder->log, "Failed to pull frame from full codec buffer");
				goto hell;
			}
			held_push(decoder, frame);
			if((++decoder->held_bursts & 63) == 1)
				CHIAKI_LOGI(decoder->log, "[decode] burst: kept decoded frame for the GUI (%u so far)", decoder->held_bursts);
			goto send_packet;
		}
		else
		{
			char errbuf[128];
			av_make_error_string(errbuf, sizeof(errbuf), r);
			CHIAKI_LOGE(decoder->log, "Failed to push frame: %s", errbuf);
			goto hell;
		}
	}
	av_packet_unref(packet);
	chiaki_mutex_unlock(&decoder->mutex);
	decoder->frame_available_cb(decoder, decoder->frame_available_cb_user);
	return true;
hell:
	av_packet_unref(packet);
	chiaki_mutex_unlock(&decoder->mutex);
	return false;
}

CHIAKI_EXPORT void chiaki_ffmpeg_decoder_stream_interrupted(ChiakiFfmpegDecoder *decoder)
{
	chiaki_mutex_lock(&decoder->mutex);
	decoder->synthetic_interrupted = true;
	chiaki_mutex_unlock(&decoder->mutex);
}

CHIAKI_EXPORT ChiakiFfmpegFrame chiaki_ffmpeg_decoder_pull_frame(ChiakiFfmpegDecoder *decoder, int32_t *frames_lost)
{
	chiaki_mutex_lock(&decoder->mutex);
	double synthetic_duration = decoder->synthetic_frame_duration_us / 1000000.0;
	// Take every frame the codec has ready into held[] and return the oldest; if more are
	// waiting, the frame-available callback fires again after unlock so none is skipped.
	while(true)
	{
		if(!decoder->spare_frame)
		{
			decoder->spare_frame = av_frame_alloc();
			if(!decoder->spare_frame)
				break;
		}
		int r = avcodec_receive_frame(decoder->codec_context, decoder->spare_frame);
		if(r)
		{
			if(r != AVERROR(EAGAIN))
				CHIAKI_LOGE(decoder->log, "Decoding with FFMPEG failed");
			av_frame_unref(decoder->spare_frame);
			break;
		}
		held_push(decoder, decoder->spare_frame);
		decoder->spare_frame = NULL;
	}
	AVFrame *frame = held_pop(decoder);
	const bool more_frames = decoder->held_count > 0;
	*frames_lost = decoder->frames_lost;
	bool recovered = false;
	if(frame && decoder->frame_recovered)
	{
		recovered = true;
		decoder->frame_recovered = false;
		frame->decode_error_flags |= 1;
	}
	decoder->frames_lost = 0;
	AVRational pkt_timebase = decoder->codec_context->pkt_timebase;
	AVRational ctx_timebase = decoder->codec_context->time_base;
	AVRational framerate = decoder->codec_context->framerate;
	chiaki_mutex_unlock(&decoder->mutex);
	if(more_frames)
		decoder->frame_available_cb(decoder, decoder->frame_available_cb_user);

	ChiakiFfmpegFrame frame_plus_stats = {};
	frame_plus_stats.frame = frame;
	frame_plus_stats.recovered = recovered;
	if(frame)
	{
#ifdef AV_CODEC_FLAG_COPY_OPAQUE
		// Modular difference at pointer width: exact on 64-bit, wrap-safe on 32-bit for latencies under ~71 minutes.
		uintptr_t submitted_us = (uintptr_t)frame->opaque;
		if(submitted_us)
			frame_plus_stats.decode_latency_us = (int64_t)(uintptr_t)((uintptr_t)chiaki_time_now_monotonic_us() - submitted_us);
#endif
		chiaki_ffmpeg_frame_get_timing(
			frame,
			pkt_timebase,
			ctx_timebase,
			framerate,
			&frame_plus_stats.pts,
			&frame_plus_stats.duration);
		if(frame->duration <= 0)
			frame_plus_stats.duration = synthetic_duration;
	}

	return frame_plus_stats;
}

CHIAKI_EXPORT void chiaki_ffmpeg_frame_get_timing(
	AVFrame *frame,
	AVRational pkt_timebase,
	AVRational ctx_timebase,
	AVRational framerate,
	double *out_pts,
	double *out_duration)
{
	AVRational time_base = pkt_timebase;
	if(time_base.num <= 0 || time_base.den <= 0)
		time_base = ctx_timebase;
	if(time_base.num <= 0 || time_base.den <= 0)
		time_base = (AVRational){1, 1000000};

	int64_t best_effort_pts = frame->best_effort_timestamp;
	int64_t raw_pts = frame->pts;
	int64_t pts = best_effort_pts;
	if(pts == AV_NOPTS_VALUE)
		pts = raw_pts;
	if(pts == AV_NOPTS_VALUE)
		pts = 0;
	*out_pts = av_q2d(time_base) * (double)pts;

	if(frame->duration > 0)
	{
		*out_duration = av_q2d(time_base) * (double)frame->duration;
		return;
	}

	double fps = (framerate.num > 0 && framerate.den > 0) ? av_q2d(framerate) : 60.0;
	if(fps <= 0.0)
		fps = 60.0;
	*out_duration = 1.0 / fps;
}

CHIAKI_EXPORT enum AVPixelFormat chiaki_ffmpeg_decoder_get_pixel_format(ChiakiFfmpegDecoder *decoder)
{
	if (decoder->hw_device_ctx) {
		return decoder->hdr_enabled
			? AV_PIX_FMT_P010LE
			: AV_PIX_FMT_NV12;
	} else {
		return decoder->hdr_enabled
			? AV_PIX_FMT_YUV420P10LE
			: AV_PIX_FMT_YUV420P;
	}
}

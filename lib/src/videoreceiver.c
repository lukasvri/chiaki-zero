// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <chiaki/videoreceiver.h>
#include <chiaki/time.h>
#include <chiaki/launchspec.h>
#include "../include/chiaki/session.h"
#include "qpdiag.h"

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>
#include <math.h>
#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#include <sys/types.h>
#include <fcntl.h>
#include <unistd.h>
#endif

// While waiting for a requested IDR frame, request it again this often, in case the request
// or the IDR frame itself was lost; otherwise the picture would stay frozen
#define VIDEO_IDR_RETRY_INTERVAL_MS 1000

static ChiakiErrorCode chiaki_video_receiver_flush_frame(ChiakiVideoReceiver *video_receiver);

// [netframe] stats: how long each video frame takes to arrive (first to last packet), the gap
// between frame starts (network jitter), frame sizes and failed frames, logged every 5 s.
#define NETFRAME_MAX 1024
static struct {
	uint64_t frame_start_us, last_start_us, last_log_us;
	uint32_t assemble_us[NETFRAME_MAX]; int n_assemble;
	uint32_t gap_us[NETFRAME_MAX]; int n_gap;
	uint64_t bytes; uint32_t max_bytes; int fails;
} netframe;

static int netframe_cmp(const void *a, const void *b)
{
	uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
	return x < y ? -1 : x > y;
}

static void netframe_start(void)
{
	uint64_t now = chiaki_time_now_monotonic_us();
	if(netframe.last_start_us && netframe.n_gap < NETFRAME_MAX && now - netframe.last_start_us < 1000000)
		netframe.gap_us[netframe.n_gap++] = (uint32_t)(now - netframe.last_start_us);
	netframe.last_start_us = now;
	netframe.frame_start_us = now;
}

static void netframe_done(ChiakiVideoReceiver *video_receiver, size_t frame_size, bool ok)
{
	uint64_t now = chiaki_time_now_monotonic_us();
	if(!ok)
		netframe.fails++;
	else if(netframe.frame_start_us && netframe.n_assemble < NETFRAME_MAX)
	{
		netframe.assemble_us[netframe.n_assemble++] = (uint32_t)(now - netframe.frame_start_us);
		netframe.bytes += frame_size;
		if(frame_size > netframe.max_bytes)
			netframe.max_bytes = (uint32_t)frame_size;
	}
	netframe.frame_start_us = 0;
	if(!netframe.last_log_us)
		netframe.last_log_us = now;
	if(now - netframe.last_log_us < 5000000 || netframe.n_assemble == 0)
		return;
	netframe.last_log_us = now;
	int na = netframe.n_assemble, ng = netframe.n_gap;
	qsort(netframe.assemble_us, na, sizeof(uint32_t), netframe_cmp);
	qsort(netframe.gap_us, ng, sizeof(uint32_t), netframe_cmp);
	double asum = 0, gsum = 0, gsq = 0;
	int late = 0;
	for(int i = 0; i < na; i++) asum += netframe.assemble_us[i];
	for(int i = 0; i < ng; i++) { gsum += netframe.gap_us[i]; gsq += (double)netframe.gap_us[i] * netframe.gap_us[i]; if(netframe.gap_us[i] > 25000) late++; }
	double gavg = ng ? gsum / ng : 0;
	double gsd = ng ? gsq / ng - gavg * gavg : 0;
	gsd = gsd > 0 ? sqrt(gsd) : 0;
	CHIAKI_LOGI(video_receiver->log, "[netframe] n=%d assemble_ms=%.2f/%.2f/%.2f gap_ms=%.2f sd=%.2f p95=%.2f max=%.2f late25=%d kb_avg=%.1f kb_max=%.1f fails=%d",
		na, asum / na / 1000.0, netframe.assemble_us[(int)(na * 0.95) < na ? (int)(na * 0.95) : na - 1] / 1000.0, netframe.assemble_us[na - 1] / 1000.0,
		gavg / 1000.0, gsd / 1000.0, ng ? netframe.gap_us[(int)(ng * 0.95) < ng ? (int)(ng * 0.95) : ng - 1] / 1000.0 : 0.0, ng ? netframe.gap_us[ng - 1] / 1000.0 : 0.0,
		late, netframe.bytes / 1024.0 / na, netframe.max_bytes / 1024.0, netframe.fails);
	netframe.n_assemble = netframe.n_gap = netframe.fails = 0;
	netframe.bytes = 0;
	netframe.max_bytes = 0;
}

// [qp] stats: slice QP / frame type of every access unit (see qpdiag.h), logged every 5 s.
// Runs on the takion receive thread; only the first slice header of each frame is read.
static struct {
	QpDiag *qd;
	uint64_t last_log_us;
} qpstat;

static void qpstat_frame(ChiakiVideoReceiver *video_receiver, const uint8_t *frame, size_t frame_size)
{
	if(!qpstat.qd)
		return;
	qpdiag_account(qpstat.qd, frame, frame_size);
	uint64_t now = chiaki_time_now_monotonic_us();
	if(!qpstat.last_log_us)
		qpstat.last_log_us = now;
	if(now - qpstat.last_log_us < 5000000)
		return;
	qpstat.last_log_us = now;
	char line[256];
	if(qpdiag_report(qpstat.qd, line, sizeof(line)))
		CHIAKI_LOGI(video_receiver->log, "[qp] %s", line);
}

// Optional elementary stream dump for offline analysis (CHIAKI_EXP_DUMP_ES=1 in chiaki_exp.txt):
// the stream header and every access unit exactly as given to the decoder, to
// %TEMP%\remoteplay_dump\stream-<timestamp>.hevc/.h264 ($TMPDIR/remoteplay_dump, mode 0700, on POSIX). Off by default.
#define ES_DUMP_MAX_BYTES (2ULL * 1024 * 1024 * 1024)
#define ES_DUMP_BUF_SIZE (8 * 1024 * 1024)
static struct {
	FILE *f;
	char *buf;
	uint64_t bytes;
	bool capped;
} esdump;

static void es_dump_open(ChiakiVideoReceiver *video_receiver)
{
	const char *v = chiaki_exp_get("CHIAKI_EXP_DUMP_ES");
	if(esdump.f || !v || strcmp(v, "1") != 0)
		return;
#ifdef _WIN32
	const char *tmp = getenv("TEMP");
	if(!tmp || !*tmp)
		tmp = getenv("TMP");
	if(!tmp || !*tmp)
		return;
	const char sep = '\\';
#else
	// POSIX: TMPDIR first (per-user on macOS, Termux), then the Windows-style names, then /tmp.
	const char *tmp = getenv("TMPDIR");
	if(!tmp || !*tmp)
		tmp = getenv("TEMP");
	if(!tmp || !*tmp)
		tmp = getenv("TMP");
	if(!tmp || !*tmp)
		tmp = "/tmp";
	const char sep = '/';
#endif
	char dir[512], path[600], stamp[32];
	snprintf(dir, sizeof(dir), "%s%cremoteplay_dump", tmp, sep);
#ifdef _WIN32
	_mkdir(dir);
#else
	mkdir(dir, 0700);
	// The directory may live in a shared, world-writable temp dir: only use it if it is a real directory
	// (not a symlink) that belongs to this user.
	struct stat dir_st;
	if(lstat(dir, &dir_st) != 0 || !S_ISDIR(dir_st.st_mode)
#ifndef __SWITCH__
		|| dir_st.st_uid != getuid()
#endif
		)
	{
		CHIAKI_LOGW(video_receiver->log, "[esdump] %s is not a private directory, not dumping", dir);
		return;
	}
#endif
	time_t t = time(NULL);
	struct tm tm_buf;
#ifdef _WIN32
	struct tm *tm = localtime_s(&tm_buf, &t) == 0 ? &tm_buf : NULL;
#else
	struct tm *tm = localtime_r(&t, &tm_buf);
#endif
	if(!tm || !strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", tm))
		snprintf(stamp, sizeof(stamp), "%lld", (long long)t);
	snprintf(path, sizeof(path), "%s%cstream-%s.%s", dir, sep, stamp,
		chiaki_codec_is_h265(video_receiver->session->connect_info.video_profile.codec) ? "hevc" : "h264");
#ifdef _WIN32
	esdump.f = fopen(path, "wb");
#else
	{
		// Never follow a planted symlink or reuse an existing file.
		int flags = O_WRONLY | O_CREAT | O_EXCL;
#ifdef O_NOFOLLOW
		flags |= O_NOFOLLOW;
#endif
#ifdef O_CLOEXEC
		flags |= O_CLOEXEC;
#endif
		int fd = open(path, flags, 0600);
		esdump.f = fd >= 0 ? fdopen(fd, "wb") : NULL;
		if(fd >= 0 && !esdump.f)
			close(fd);
	}
#endif
	if(!esdump.f)
	{
		CHIAKI_LOGW(video_receiver->log, "[esdump] could not open %s", path);
		return;
	}
	esdump.buf = malloc(ES_DUMP_BUF_SIZE);
	if(esdump.buf)
		setvbuf(esdump.f, esdump.buf, _IOFBF, ES_DUMP_BUF_SIZE);
	esdump.bytes = 0;
	esdump.capped = false;
	CHIAKI_LOGI(video_receiver->log, "[esdump] writing elementary stream to %s (cap %llu MB)", path, (unsigned long long)(ES_DUMP_MAX_BYTES >> 20));
}

static void es_dump_write(ChiakiVideoReceiver *video_receiver, const uint8_t *data, size_t size)
{
	if(!esdump.f || esdump.capped || !data || !size)
		return;
	if(esdump.bytes + size > ES_DUMP_MAX_BYTES)
	{
		esdump.capped = true;
		fflush(esdump.f);
		CHIAKI_LOGW(video_receiver->log, "[esdump] size cap reached after %llu bytes, no longer writing", (unsigned long long)esdump.bytes);
		return;
	}
	if(fwrite(data, 1, size, esdump.f) != size)
	{
		esdump.capped = true;
		CHIAKI_LOGW(video_receiver->log, "[esdump] write failed after %llu bytes, no longer writing", (unsigned long long)esdump.bytes);
		return;
	}
	esdump.bytes += size;
}

static void es_dump_close(ChiakiVideoReceiver *video_receiver)
{
	if(!esdump.f)
		return;
	fclose(esdump.f);
	free(esdump.buf);
	CHIAKI_LOGI(video_receiver->log, "[esdump] closed, %llu bytes written", (unsigned long long)esdump.bytes);
	esdump.f = NULL;
	esdump.buf = NULL;
}

static void add_ref_frame(ChiakiVideoReceiver *video_receiver, int32_t frame)
{
	if(video_receiver->reference_frames[0] != -1)
	{
		memmove(&video_receiver->reference_frames[1], &video_receiver->reference_frames[0], sizeof(int32_t) * 15);
		video_receiver->reference_frames[0] = frame;
		return;
	}
	for(int i=15; i>=0; i--)
	{
		if(video_receiver->reference_frames[i] == -1)
		{
			video_receiver->reference_frames[i] = frame;
			return;
		}
	}
}

static bool have_ref_frame(ChiakiVideoReceiver *video_receiver, int32_t frame)
{
	for(int i=0; i<16; i++)
		if(video_receiver->reference_frames[i] == frame)
			return true;
	return false;
}

// Send CORRUPTFRAME(start, end) unless exactly this range was already sent since the last complete frame.
// A failed FEC flush reports [prev_complete+1 .. cur] immediately, and the start of the next frame then computed
// the same range again and sent it a second time in the same millisecond. The range meaning is unchanged.
static ChiakiErrorCode send_corrupt_once(ChiakiVideoReceiver *video_receiver, ChiakiSeqNum16 start, ChiakiSeqNum16 end)
{
	if(video_receiver->corrupt_last_start == (int32_t)start && video_receiver->corrupt_last_end == (int32_t)end)
	{
		CHIAKI_LOGV(video_receiver->log, "Corrupt frame(s) %d to %d already reported, not sending again", (int)start, (int)end);
		return CHIAKI_ERR_SUCCESS;
	}
	ChiakiErrorCode err = stream_connection_send_corrupt_frame(&video_receiver->session->stream_connection, start, end);
	if(err == CHIAKI_ERR_SUCCESS)
	{
		video_receiver->corrupt_last_start = start;
		video_receiver->corrupt_last_end = end;
	}
	return err;
}

CHIAKI_EXPORT void chiaki_video_receiver_init(ChiakiVideoReceiver *video_receiver, struct chiaki_session_t *session, ChiakiPacketStats *packet_stats)
{
	video_receiver->session = session;
	video_receiver->log = session->log;
	memset(video_receiver->profiles, 0, sizeof(video_receiver->profiles));
	video_receiver->profiles_count = 0;
	video_receiver->profile_cur = -1;

	video_receiver->frame_index_cur = -1;
	video_receiver->frame_index_prev = -1;
	video_receiver->frame_index_prev_complete = 0;

	chiaki_frame_processor_init(&video_receiver->frame_processor, video_receiver->log);
	video_receiver->packet_stats = packet_stats;

	video_receiver->frames_lost = 0;
	video_receiver->frames_lost_total = 0;
	memset(video_receiver->reference_frames, -1, sizeof(video_receiver->reference_frames));
	chiaki_bitstream_init(&video_receiver->bitstream, video_receiver->log, video_receiver->session->connect_info.video_profile.codec);
	chiaki_mutex_init(&video_receiver->waiting_for_idr_mutex, false);
	video_receiver->waiting_for_idr = false;
	video_receiver->idr_request_last_ms = 0;
	video_receiver->corrupt_last_start = -1;
	video_receiver->corrupt_last_end = -1;
	chiaki_mutex_init(&video_receiver->frames_lost_mutex, false);

	qpdiag_free(qpstat.qd);
	qpstat.qd = qpdiag_new(chiaki_codec_is_h265(video_receiver->session->connect_info.video_profile.codec));
	qpstat.last_log_us = 0;
}

CHIAKI_EXPORT void chiaki_video_receiver_fini(ChiakiVideoReceiver *video_receiver)
{
	for(size_t i=0; i<video_receiver->profiles_count; i++)
		free(video_receiver->profiles[i].header);
	chiaki_mutex_fini(&video_receiver->waiting_for_idr_mutex);
	chiaki_mutex_fini(&video_receiver->frames_lost_mutex);
	chiaki_frame_processor_fini(&video_receiver->frame_processor);
	es_dump_close(video_receiver);
	qpdiag_free(qpstat.qd);
	qpstat.qd = NULL;
}

CHIAKI_EXPORT void chiaki_video_receiver_set_waiting_for_idr(ChiakiVideoReceiver *video_receiver, bool waiting_for_idr)
{
	chiaki_mutex_lock(&video_receiver->waiting_for_idr_mutex);
	video_receiver->waiting_for_idr = waiting_for_idr;
	if(waiting_for_idr)
		video_receiver->idr_request_last_ms = chiaki_time_now_monotonic_ms();
	chiaki_mutex_unlock(&video_receiver->waiting_for_idr_mutex);
}

/**
 * While waiting for an IDR frame, request it again once VIDEO_IDR_RETRY_INTERVAL_MS has passed
 * since it was last requested.
 */
static void video_receiver_retry_idr_request(ChiakiVideoReceiver *video_receiver)
{
	chiaki_mutex_lock(&video_receiver->waiting_for_idr_mutex);
	uint64_t now_ms = chiaki_time_now_monotonic_ms();
	bool due = video_receiver->waiting_for_idr
		&& now_ms - video_receiver->idr_request_last_ms >= VIDEO_IDR_RETRY_INTERVAL_MS;
	if(due)
		video_receiver->idr_request_last_ms = now_ms;
	chiaki_mutex_unlock(&video_receiver->waiting_for_idr_mutex);
	if(!due)
		return;

	ChiakiErrorCode err = stream_connection_send_idr_request(&video_receiver->session->stream_connection);
	if(err == CHIAKI_ERR_SUCCESS)
		CHIAKI_LOGI(video_receiver->log, "Still waiting for IDR frame, requested it again");
	else
		CHIAKI_LOGW(video_receiver->log, "Still waiting for IDR frame and the request could not be sent again: %s", chiaki_error_string(err));
}

CHIAKI_EXPORT bool chiaki_video_receiver_get_waiting_for_idr(ChiakiVideoReceiver *video_receiver)
{
	bool waiting_for_idr;
	chiaki_mutex_lock(&video_receiver->waiting_for_idr_mutex);
	waiting_for_idr = video_receiver->waiting_for_idr;
	chiaki_mutex_unlock(&video_receiver->waiting_for_idr_mutex);
	return waiting_for_idr;
}

CHIAKI_EXPORT int32_t chiaki_video_receiver_get_frames_lost_total(ChiakiVideoReceiver *video_receiver)
{
	int32_t total;
	chiaki_mutex_lock(&video_receiver->frames_lost_mutex);
	total = video_receiver->frames_lost_total;
	chiaki_mutex_unlock(&video_receiver->frames_lost_mutex);
	return total;
}

CHIAKI_EXPORT void chiaki_video_receiver_stream_info(ChiakiVideoReceiver *video_receiver, ChiakiVideoProfile *profiles, size_t profiles_count)
{
	if(video_receiver->profiles_count > 0)
	{
		CHIAKI_LOGE(video_receiver->log, "Video Receiver profiles already set");
		return;
	}

	memcpy(video_receiver->profiles, profiles, profiles_count * sizeof(ChiakiVideoProfile));
	video_receiver->profiles_count = profiles_count;

	CHIAKI_LOGI(video_receiver->log, "Video Profiles: console returned %zu profile(s)", video_receiver->profiles_count);
	for(size_t i=0; i<video_receiver->profiles_count; i++)
	{
		ChiakiVideoProfile *profile = &video_receiver->profiles[i];
		CHIAKI_LOGI(video_receiver->log, "  %zu: %ux%u", i, profile->width, profile->height);
		//chiaki_log_hexdump(video_receiver->log, CHIAKI_LOG_DEBUG, profile->header, profile->header_sz);
	}
	es_dump_open(video_receiver);
}

// Logs the encoder level from the SPS in the stream header (H.264 or HEVC), e.g. to see whether the
// console caps the stream at level 4.1 (HEVC Main tier 4.1 allows at most 20 Mbit/s).
static void log_sps_level(ChiakiLog *log, const uint8_t *buf, size_t sz)
{
	for(size_t i = 0; i + 4 < sz; i++)
	{
		if(buf[i] != 0 || buf[i + 1] != 0 || buf[i + 2] != 1)
			continue;
		const uint8_t *nal = buf + i + 3;
		size_t nal_max = sz - (i + 3);
		// copy without emulation prevention bytes (00 00 03)
		uint8_t rbsp[32];
		size_t n = 0, zeros = 0;
		for(size_t k = 0; k < nal_max && n < sizeof(rbsp); k++)
		{
			if(zeros >= 2 && nal[k] == 3) { zeros = 0; continue; }
			zeros = nal[k] == 0 ? zeros + 1 : 0;
			rbsp[n++] = nal[k];
		}
		if(n >= 4 && (rbsp[0] & 0x1f) == 7) // H.264 SPS: profile_idc, constraints, level_idc
		{
			CHIAKI_LOGI(log, "[netquality] stream SPS: H.264 profile_idc=%u level=%u.%u",
				rbsp[1], rbsp[3] / 10, rbsp[3] % 10);
			return;
		}
		if(n >= 15 && ((rbsp[0] >> 1) & 0x3f) == 33) // HEVC SPS
		{
			// rbsp[2]: vps id(4) max_sub_layers(3) nesting(1); rbsp[3]: profile_space(2) tier(1) profile_idc(5);
			// 4 bytes compat flags, 6 bytes constraint flags, then general_level_idc (= level * 30)
			const unsigned tier = (rbsp[3] >> 5) & 1;
			const unsigned profile_idc = rbsp[3] & 0x1f;
			const unsigned level_idc = rbsp[14];
			CHIAKI_LOGI(log, "[netquality] stream SPS: HEVC profile_idc=%u tier=%s level=%u.%u",
				profile_idc, tier ? "High" : "Main", level_idc / 30, (level_idc % 30) / 3);
			return;
		}
	}
	CHIAKI_LOGI(log, "[netquality] stream SPS: not found in %zu byte header", sz);
}

CHIAKI_EXPORT void chiaki_video_receiver_av_packet(ChiakiVideoReceiver *video_receiver, ChiakiTakionAVPacket *packet)
{
	// old frame?
	ChiakiSeqNum16 frame_index = packet->frame_index;
	ChiakiErrorCode err = CHIAKI_ERR_SUCCESS;
	if(video_receiver->frame_index_cur >= 0
		&& chiaki_seq_num_16_lt(frame_index, (ChiakiSeqNum16)video_receiver->frame_index_cur))
	{
		CHIAKI_LOGW(video_receiver->log, "Video Receiver received old frame packet");
		return;
	}

	// check adaptive stream index
	if(video_receiver->profile_cur < 0 || video_receiver->profile_cur != packet->adaptive_stream_index)
	{
		if(packet->adaptive_stream_index >= video_receiver->profiles_count)
		{
			CHIAKI_LOGE(video_receiver->log, "Packet has invalid adaptive stream index %u >= %u",
					(unsigned int)packet->adaptive_stream_index,
					(unsigned int)video_receiver->profiles_count);
			return;
		}
		video_receiver->profile_cur = packet->adaptive_stream_index;

		ChiakiVideoProfile *profile = video_receiver->profiles + video_receiver->profile_cur;
		CHIAKI_LOGI(video_receiver->log, "Switched to profile %d, resolution: %ux%u", video_receiver->profile_cur, profile->width, profile->height);
		if(profile->header && profile->header_sz)
			log_sps_level(video_receiver->log, profile->header, profile->header_sz);
		if(profile->header && profile->header_sz)
		{
			qpstat_frame(video_receiver, profile->header, profile->header_sz); // stores the parameter sets
			es_dump_write(video_receiver, profile->header, profile->header_sz);
		}
		if(video_receiver->session->video_sample_cb)
			video_receiver->session->video_sample_cb(profile->header, profile->header_sz, 0, false, video_receiver->session->video_sample_cb_user);
		if(!chiaki_bitstream_header(&video_receiver->bitstream, profile->header, profile->header_sz))
			CHIAKI_LOGW(video_receiver->log, "Failed to parse video header");
	}

	// next frame?
	if(video_receiver->frame_index_cur < 0 ||
		chiaki_seq_num_16_gt(frame_index, (ChiakiSeqNum16)video_receiver->frame_index_cur))
	{
		if(video_receiver->packet_stats)
			chiaki_frame_processor_report_packet_stats(&video_receiver->frame_processor, video_receiver->packet_stats);

		// last frame not flushed yet?
		if(video_receiver->frame_index_cur >= 0 && video_receiver->frame_index_prev != video_receiver->frame_index_cur)
			err = chiaki_video_receiver_flush_frame(video_receiver);

		if(err != CHIAKI_ERR_SUCCESS)
			CHIAKI_LOGW(video_receiver->log, "Video receiver could not flush frame.");

		ChiakiSeqNum16 next_frame_expected = (ChiakiSeqNum16)(video_receiver->frame_index_prev_complete + 1);
		if(chiaki_seq_num_16_gt(frame_index, next_frame_expected)
			&& !(frame_index == 1 && video_receiver->frame_index_cur < 0)) // ok for frame 1
		{
			CHIAKI_LOGW(video_receiver->log, "Detected missing or corrupt frame(s) from %d to %d", next_frame_expected, (int)frame_index);
			err = send_corrupt_once(video_receiver, next_frame_expected, (ChiakiSeqNum16)(frame_index - 1));
			if(err != CHIAKI_ERR_SUCCESS)
				CHIAKI_LOGW(video_receiver->log, "Error sending corrupt frame.");
		}

		video_receiver->frame_index_cur = frame_index;
		netframe_start();
		err = chiaki_frame_processor_alloc_frame(&video_receiver->frame_processor, packet);
		if(err != CHIAKI_ERR_SUCCESS)
		{
			CHIAKI_LOGW(video_receiver->log, "Video receiver could not allocate frame for packet.");
			video_receiver->frame_index_prev = frame_index; // nothing to flush
			chiaki_mutex_lock(&video_receiver->frames_lost_mutex);
			video_receiver->frames_lost++;
			video_receiver->frames_lost_total++;
			chiaki_mutex_unlock(&video_receiver->frames_lost_mutex);
			return;
		}
	}

	err = chiaki_frame_processor_put_unit(&video_receiver->frame_processor, packet);
	if(err != CHIAKI_ERR_SUCCESS)
		CHIAKI_LOGW(video_receiver->log, "Video receiver could not put unit.");

	// if we are currently building up a frame
	if(video_receiver->frame_index_cur != video_receiver->frame_index_prev)
	{
		// if we already have enough for the whole frame, flush it already
		if(chiaki_frame_processor_flush_possible(&video_receiver->frame_processor) || packet->unit_index == packet->units_in_frame_total - 1)
			err = chiaki_video_receiver_flush_frame(video_receiver);
		if(err != CHIAKI_ERR_SUCCESS)
			CHIAKI_LOGW(video_receiver->log, "Video receiver could not flush frame.");
	}
}

static ChiakiErrorCode chiaki_video_receiver_flush_frame(ChiakiVideoReceiver *video_receiver)
{
	uint8_t *frame;
	size_t frame_size = 0;
	ChiakiFrameProcessorFlushResult flush_result = chiaki_frame_processor_flush(&video_receiver->frame_processor, &frame, &frame_size);
	netframe_done(video_receiver, frame_size, flush_result != CHIAKI_FRAME_PROCESSOR_FLUSH_RESULT_FAILED && flush_result != CHIAKI_FRAME_PROCESSOR_FLUSH_RESULT_FEC_FAILED);

	if(flush_result == CHIAKI_FRAME_PROCESSOR_FLUSH_RESULT_FAILED
		|| flush_result == CHIAKI_FRAME_PROCESSOR_FLUSH_RESULT_FEC_FAILED)
	{
		if (flush_result == CHIAKI_FRAME_PROCESSOR_FLUSH_RESULT_FEC_FAILED)
		{
			ChiakiSeqNum16 next_frame_expected = (ChiakiSeqNum16)(video_receiver->frame_index_prev_complete + 1);
			send_corrupt_once(video_receiver, next_frame_expected, (ChiakiSeqNum16)video_receiver->frame_index_cur);
			const bool idr_mode = video_receiver->session->connect_info.enable_idr_on_fec_failure;
			bool idr_request_sent = false;
			if(idr_mode)
			{
				bool waiting_for_idr = chiaki_video_receiver_get_waiting_for_idr(video_receiver);
				idr_request_sent = waiting_for_idr;
				if(!waiting_for_idr)
				{
					ChiakiErrorCode err = stream_connection_send_idr_request(&video_receiver->session->stream_connection);
					idr_request_sent = err == CHIAKI_ERR_SUCCESS;
					if(err == CHIAKI_ERR_SUCCESS)
					{
						chiaki_video_receiver_set_waiting_for_idr(video_receiver, true);
						CHIAKI_LOGI(video_receiver->log, "FEC failed, waiting for IDR frame");
					}
					else
					{
						CHIAKI_LOGW(video_receiver->log, "FEC failed and IDR request could not be sent: %s", chiaki_error_string(err));
					}
				}
				else
				{
					CHIAKI_LOGW(video_receiver->log, "Video FEC failure, already waiting for requested IDR");
					video_receiver_retry_idr_request(video_receiver);
				}
			}
			// In both modes: the app counts these for the adaptive bitrate.
			ChiakiEvent event = { 0 };
			event.type = CHIAKI_EVENT_VIDEO_FEC_FAILURE;
			event.video_fec_failure.frame_index = video_receiver->frame_index_cur;
			event.video_fec_failure.idr_mode = idr_mode;
			event.video_fec_failure.idr_request_sent = idr_request_sent;
			chiaki_session_send_event(video_receiver->session, &event);
		int32_t lost = video_receiver->frame_index_cur - next_frame_expected + 1;
		chiaki_mutex_lock(&video_receiver->frames_lost_mutex);
		video_receiver->frames_lost += lost;
		video_receiver->frames_lost_total += lost;
		chiaki_mutex_unlock(&video_receiver->frames_lost_mutex);
		video_receiver->frame_index_prev = video_receiver->frame_index_cur;
	}
		CHIAKI_LOGW(video_receiver->log, "Failed to complete frame %d", (int)video_receiver->frame_index_cur);
		return CHIAKI_ERR_UNKNOWN;
	}

	bool succ = flush_result != CHIAKI_FRAME_PROCESSOR_FLUSH_RESULT_FEC_FAILED;
	bool recovered = false;

	qpstat_frame(video_receiver, frame, frame_size);

	ChiakiBitstreamSlice slice;
	if(chiaki_bitstream_slice(&video_receiver->bitstream, frame, frame_size, &slice))
	{
		if(chiaki_video_receiver_get_waiting_for_idr(video_receiver))
		{
			if(slice.slice_type == CHIAKI_BITSTREAM_SLICE_I)
			{
				chiaki_video_receiver_set_waiting_for_idr(video_receiver, false);
				CHIAKI_LOGI(video_receiver->log, "Received IDR frame, resuming decode");
			}
			else
			{
				CHIAKI_LOGV(video_receiver->log, "Skipping P-frame %d while waiting for IDR", (int)video_receiver->frame_index_cur);
				video_receiver_retry_idr_request(video_receiver);
				video_receiver->frame_index_prev = video_receiver->frame_index_cur;
				return CHIAKI_ERR_SUCCESS;
			}
		}

		if(slice.slice_type == CHIAKI_BITSTREAM_SLICE_P)
		{
			ChiakiSeqNum16 ref_frame_index = video_receiver->frame_index_cur - slice.reference_frame - 1;
			if(slice.reference_frame != 0xff && !have_ref_frame(video_receiver, ref_frame_index))
			{
				for(unsigned i=slice.reference_frame+1; i<16; i++)
				{
					ChiakiSeqNum16 ref_frame_index_new = video_receiver->frame_index_cur - i - 1;
					if(have_ref_frame(video_receiver, ref_frame_index_new))
					{
						if(chiaki_bitstream_slice_set_reference_frame(&video_receiver->bitstream, frame, frame_size, i))
						{
							recovered = true;
							CHIAKI_LOGW(video_receiver->log, "Missing reference frame %d for decoding frame %d -> changed to %d", (int)ref_frame_index, (int)video_receiver->frame_index_cur, (int)ref_frame_index_new);
						}
						break;
					}
				}
				if(!recovered)
				{
					succ = false;
					chiaki_mutex_lock(&video_receiver->frames_lost_mutex);
					video_receiver->frames_lost++;
					video_receiver->frames_lost_total++;
					chiaki_mutex_unlock(&video_receiver->frames_lost_mutex);
					CHIAKI_LOGW(video_receiver->log, "Missing reference frame %d for decoding frame %d", (int)ref_frame_index, (int)video_receiver->frame_index_cur);
				}
			}
		}
	}

	if(succ && video_receiver->session->video_sample_cb)
	{
		es_dump_write(video_receiver, frame, frame_size);
		int32_t lost = video_receiver->frames_lost;
		bool cb_succ = video_receiver->session->video_sample_cb(frame, frame_size, lost, recovered, video_receiver->session->video_sample_cb_user);
		if(lost != 0)
		{
			chiaki_mutex_lock(&video_receiver->frames_lost_mutex);
			video_receiver->frames_lost = 0;
			chiaki_mutex_unlock(&video_receiver->frames_lost_mutex);
		}
		if(!cb_succ)
		{
			succ = false;
			CHIAKI_LOGW(video_receiver->log, "Video callback did not process frame successfully.");
		}
		else
		{
			add_ref_frame(video_receiver, video_receiver->frame_index_cur);
			CHIAKI_LOGV(video_receiver->log, "Added reference %c frame %d", slice.slice_type == CHIAKI_BITSTREAM_SLICE_I ? 'I' : 'P', (int)video_receiver->frame_index_cur);
		}
	}

	video_receiver->frame_index_prev = video_receiver->frame_index_cur;

	if(succ)
	{
		video_receiver->frame_index_prev_complete = video_receiver->frame_index_cur;
		// new reference point: a later loss with the same range as an earlier one must be reported again
		video_receiver->corrupt_last_start = -1;
		video_receiver->corrupt_last_end = -1;
	}

	return CHIAKI_ERR_SUCCESS;
}

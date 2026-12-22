// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_TAKIONVIDEOQUEUE_H
#define CHIAKI_TAKIONVIDEOQUEUE_H

#include "common.h"
#include "log.h"
#include "seqnum.h"
#include "reorderqueue.h"

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Reorder queue for Takion video packets.
 *
 * Packets are handed to the callback in packet order. When a packet is missing, later packets are held until the
 * hole fills or a timeout passes, so plain network reordering never reaches the video receiver.
 *
 * FEC-aware early release (default): the receiver places units by unit_index, so while the head is a gap,
 * queued packets of the gap's own frame are handed over at once (Rule A; the frame's last unit only when the frame
 * can then be rebuilt). If the frame of the gap already has enough units to be rebuilt, its missing packets are
 * skipped as soon as the next frame could be completed and the gap has waited 2 ms (Rule B). Frames still reach
 * the callback in frame order.
 * legacy = true restores the plain in-order queue with the timeout.
 *
 * Known differences from the plain queue under reordering only (no loss):
 * - Rule A: a source unit that is late inside its frame lets the receiver rebuild the frame through FEC
 *   ("attempting FEC" / "FEC successful" log lines) instead of waiting for it; the late unit is still counted.
 *   So in fec-aware mode those log lines do not prove a packet was lost.
 * - Rule B: a packet of an already rebuildable frame that is more than 2 ms late and arrives after the next frame
 *   is complete is dropped as too old, so it counts as lost in the stats reported to the console.
 *
 * Only one thread (the Takion thread) may use a queue.
 */

struct chiaki_takion_av_packet_t;
typedef void (*ChiakiTakionVideoQueueCb)(struct chiaki_takion_av_packet_t *packet, void *user);

typedef struct chiaki_takion_video_queue_t
{
	ChiakiLog *log;
	ChiakiTakionVideoQueueCb cb;
	void *cb_user;
	bool legacy;

	ChiakiReorderQueue queue;
	bool initialized;
	int64_t head_wait_start_us;
	uint64_t head_wait_seq_num;
	int64_t last_accept_us; // when the last packet arrived that was not older than the queue

	// frame of the last packet handed to cb (frames are handed over in order)
	bool frame_valid;
	ChiakiSeqNum16 frame_index;
	ChiakiSeqNum16 frame_start; // packet_index of unit 0
	uint16_t frame_units_total;
	uint16_t frame_units_source;
	uint16_t frame_units_delivered;

	// Rule B is ready except for its grace time and may run from this time on (0 = not pending)
	int64_t rebuildable_skip_at_us;

	// a frame that became rebuildable through packets handed over ahead of order, waiting to be counted
	int64_t early_ready_us; // 0 = none
	ChiakiSeqNum16 early_ready_frame;

	// counters (totals since init)
	uint64_t dispatched_ahead; // packets handed over ahead of order (Rule A)
	uint64_t gaps_skipped_rebuildable; // gaps skipped because their frame was already rebuildable (Rule B)
	uint64_t timeouts; // gaps skipped because the reorder timeout passed
	uint64_t dropped; // packets dropped without being handed over (duplicates, too old, overflow)
	uint64_t early_releases; // frames that became decodable earlier than the plain in-order queue would allow (one Rule B skip can count both the skipped frame and the next one)
	uint64_t held_us_saved; // estimated hold time saved for those frames

	// periodic [reorder] log line
	int64_t log_last_us;
	uint64_t log_early_releases, log_held_us_saved, log_timeouts, log_skips, log_dropped;
} ChiakiTakionVideoQueue;

/**
 * No allocation, the reorder queue is created lazily by the first push.
 */
CHIAKI_EXPORT void chiaki_takion_video_queue_init(ChiakiTakionVideoQueue *q, ChiakiLog *log, ChiakiTakionVideoQueueCb cb, void *cb_user);
CHIAKI_EXPORT void chiaki_takion_video_queue_fini(ChiakiTakionVideoQueue *q);

static inline void chiaki_takion_video_queue_set_legacy(ChiakiTakionVideoQueue *q, bool legacy) { q->legacy = legacy; }

/**
 * Takes ownership of buf (packet->data must point into it or be NULL). The packet struct is copied.
 */
CHIAKI_EXPORT void chiaki_takion_video_queue_push(ChiakiTakionVideoQueue *q, struct chiaki_takion_av_packet_t *packet, uint8_t *buf, size_t buf_size, int64_t now_us);

/**
 * Hand over whatever can be handed over at now_us (call when chiaki_takion_video_queue_next_timeout_ms() has expired).
 */
CHIAKI_EXPORT void chiaki_takion_video_queue_flush(ChiakiTakionVideoQueue *q, int64_t now_us);

/**
 * @return ms until the head gap times out (0 = already), UINT64_MAX if nothing is waiting
 */
CHIAKI_EXPORT uint64_t chiaki_takion_video_queue_next_timeout_ms(ChiakiTakionVideoQueue *q, int64_t now_us);

#ifdef __cplusplus
}
#endif

#endif // CHIAKI_TAKIONVIDEOQUEUE_H

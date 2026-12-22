// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <chiaki/takionvideoqueue.h>
#include <chiaki/takion.h>

#include <stdlib.h>
#include <string.h>

// 1024 entries. A frame alone can have several hundred packets, and what does not fit is lost although it arrived.
#define VIDEO_QUEUE_SIZE_EXP 10
#define VIDEO_QUEUE_REORDER_TIMEOUT_US 16000 // ~1 frame at 60fps
#define VIDEO_QUEUE_LOG_INTERVAL_US 5000000
// Rule B only skips a gap that has been waiting this long, so a packet that is merely reordered by a little
// still fills it (and is counted as received) instead of being dropped as too old.
#define VIDEO_QUEUE_REBUILDABLE_GRACE_US 2000
// After this long without a packet in or ahead of the queue, one that looks far too old is the first after an
// outage in which the 16 bit packet index moved on by more than half its range.
#define VIDEO_QUEUE_REBASE_SILENCE_US 500000
#define VIDEO_QUEUE_REBASE_BEHIND 64 // "far too old": packets behind the queue

// skip_rebuildable_frame() results
#define RULE_B_NONE 0
#define RULE_B_SKIPPED 1 // the next slot is not part of the skipped hole: a new gap starts a fresh timeout
#define RULE_B_SKIPPED_HOLE_CONTINUES 2 // the hole runs on into the next frame: keep its timeout budget

typedef struct
{
	uint8_t *buf;
	size_t buf_size;
	ChiakiTakionAVPacket packet;
	int64_t arrived_us;
	bool dispatched; // already handed to cb ahead of order; the entry only keeps its slot
} VideoQueueEntry;

#define SEQ_GT(a, b) chiaki_seq_num_16_gt((ChiakiSeqNum16)(a), (ChiakiSeqNum16)(b))
#define SEQ_LT(a, b) chiaki_seq_num_16_lt((ChiakiSeqNum16)(a), (ChiakiSeqNum16)(b))
#define SEQ_GE(a, b) ((ChiakiSeqNum16)(a) == (ChiakiSeqNum16)(b) || SEQ_GT(a, b))

static ChiakiSeqNum16 frame_start_of(const ChiakiTakionAVPacket *p)
{
	return (ChiakiSeqNum16)(p->packet_index - p->unit_index);
}

static uint16_t source_units_of(const ChiakiTakionAVPacket *p)
{
	return p->units_in_frame_fec < p->units_in_frame_total
		? (uint16_t)(p->units_in_frame_total - p->units_in_frame_fec)
		: p->units_in_frame_total;
}

static bool is_last_unit(const ChiakiTakionAVPacket *p)
{
	return p->unit_index == p->units_in_frame_total - 1;
}

static void count_early_release(ChiakiTakionVideoQueue *q, int64_t saved_us)
{
	q->early_releases++;
	if(saved_us > 0)
		q->held_us_saved += (uint64_t)saved_us;
}

// The plain queue would hand the held packets over now, so a frame that became rebuildable early has gained the difference.
static void settle_early_ready(ChiakiTakionVideoQueue *q, const ChiakiTakionAVPacket *p, int64_t now_us)
{
	if(q->early_ready_us && p->frame_index == q->early_ready_frame)
	{
		count_early_release(q, now_us - q->early_ready_us);
		q->early_ready_us = 0;
	}
}

static void video_queue_drop(uint64_t seq_num, void *elem_user, void *cb_user)
{
	ChiakiTakionVideoQueue *q = cb_user;
	VideoQueueEntry *e = elem_user;
	if(!e->dispatched)
	{
		q->dropped++;
		CHIAKI_LOGD(q->log, "Takion dropping AV packet with index %#llx", (unsigned long long)seq_num);
	}
	free(e->buf);
	free(e);
}

static void dispatch(ChiakiTakionVideoQueue *q, VideoQueueEntry *e, int64_t now_us, bool ahead)
{
	ChiakiTakionAVPacket *p = &e->packet;
	if(!q->frame_valid || q->frame_index != p->frame_index)
	{
		q->frame_valid = true;
		q->frame_index = p->frame_index;
		q->frame_start = frame_start_of(p);
		q->frame_units_total = p->units_in_frame_total;
		q->frame_units_source = source_units_of(p);
		q->frame_units_delivered = 0;
	}
	q->frame_units_delivered++;
	if(ahead)
	{
		q->dispatched_ahead++;
		if(q->frame_units_delivered == q->frame_units_source)
		{
			// the receiver can rebuild this frame now, the plain queue would still hold it
			q->early_ready_us = now_us ? now_us : 1;
			q->early_ready_frame = p->frame_index;
		}
	}
	if(q->cb)
		q->cb(p, q->cb_user);
	free(e->buf);
	e->buf = NULL;
	p->data = NULL;
	e->dispatched = true;
}

// When the gap at the head became visible: the arrival of the first packet behind it. A gap that had to wait behind
// another one has used up that time already, so several gaps in a row don't add up to a long delay.
static int64_t head_gap_seen_us(ChiakiTakionVideoQueue *q, int64_t now_us)
{
	for(uint64_t i = 0; i < q->queue.count; i++)
	{
		uint64_t seq;
		void *user;
		if(chiaki_reorder_queue_peek(&q->queue, i, &seq, &user))
		{
			int64_t arrived_us = ((VideoQueueEntry *)user)->arrived_us;
			return arrived_us ? arrived_us : 1; // 0 = no gap
		}
	}
	return now_us;
}

// Rule A: the head is a gap. Hand over queued packets of the gap's own frame (units are placed by unit_index).
static void dispatch_ahead(ChiakiTakionVideoQueue *q, int64_t now_us)
{
	ChiakiReorderQueue *queue = &q->queue;
	for(uint64_t i = 1; i < queue->count; i++)
	{
		uint64_t seq;
		void *user;
		if(!chiaki_reorder_queue_peek(queue, i, &seq, &user))
			continue;
		VideoQueueEntry *e = user;
		if(e->dispatched)
			continue;
		ChiakiTakionAVPacket *p = &e->packet;
		if(p->unit_index >= p->units_in_frame_total)
			break; // corrupt header: just hold
		if(SEQ_GT(frame_start_of(p), queue->begin))
			break; // later frame: keep frame order (all following entries are later too)
		if(is_last_unit(p))
		{
			// the receiver flushes a frame on its last unit, so only send it if the frame can then be rebuilt
			uint16_t delivered = (q->frame_valid && q->frame_index == p->frame_index) ? q->frame_units_delivered : 0;
			if((uint32_t)delivered + 1 < source_units_of(p))
				break;
		}
		dispatch(q, e, now_us, true);
	}
}

// Could the first frame still queued be completed with what is queued now?
static bool next_frame_ready(ChiakiTakionVideoQueue *q)
{
	ChiakiReorderQueue *queue = &q->queue;
	bool have = false;
	ChiakiSeqNum16 g = 0;
	uint32_t n = 0, s = 0;
	for(uint64_t i = 0; i < queue->count; i++)
	{
		uint64_t seq;
		void *user;
		if(!chiaki_reorder_queue_peek(queue, i, &seq, &user))
			continue;
		VideoQueueEntry *e = user;
		if(e->dispatched)
			continue;
		ChiakiTakionAVPacket *p = &e->packet;
		if(!have)
		{
			have = true;
			g = p->frame_index;
			s = source_units_of(p);
		}
		else if(p->frame_index != g)
			return true;
		n++;
		if(n >= s || is_last_unit(p))
			return true;
	}
	return false;
}

// Rule B: the head gap lies in the frame being delivered and that frame already has enough units to be rebuilt.
// Skip its missing packets once the next frame could be completed and the gap has waited for the grace time.
static int skip_rebuildable_frame(ChiakiTakionVideoQueue *q, int64_t now_us)
{
	ChiakiReorderQueue *queue = &q->queue;
	q->rebuildable_skip_at_us = 0;
	if(!q->frame_valid || q->frame_units_delivered < q->frame_units_source)
		return RULE_B_NONE;
	ChiakiSeqNum16 end = (ChiakiSeqNum16)(q->frame_start + q->frame_units_total);
	if(!SEQ_GE(queue->begin, q->frame_start) || !SEQ_LT(queue->begin, end))
		return RULE_B_NONE;
	if(!next_frame_ready(q))
		return RULE_B_NONE;
	// The head wait starts when the gap is first seen (it is set later in the same flush if this is that moment).
	int64_t gap_seen_us = q->head_wait_start_us ? q->head_wait_start_us : now_us;
	if(now_us - gap_seen_us < VIDEO_QUEUE_REBUILDABLE_GRACE_US)
	{
		// everything else is ready: wake the Takion thread when the grace has passed (see next_timeout_ms)
		q->rebuildable_skip_at_us = gap_seen_us + VIDEO_QUEUE_REBUILDABLE_GRACE_US;
		return RULE_B_NONE;
	}

	// When the plain queue would release (estimate: the reorder timeout of this gap; overflow could be sooner)
	int64_t legacy_release_us = gap_seen_us + VIDEO_QUEUE_REORDER_TIMEOUT_US;

	ChiakiSeqNum16 frame_index = q->frame_index;
	if(q->early_ready_us && q->early_ready_frame == frame_index)
	{
		count_early_release(q, legacy_release_us - q->early_ready_us);
		q->early_ready_us = 0;
	}

	uint64_t missing = 0;
	bool last_missing = false;
	while(queue->count > 0 && SEQ_LT(queue->begin, end))
	{
		uint64_t seq;
		void *user;
		if(chiaki_reorder_queue_pull(queue, &seq, &user))
		{
			VideoQueueEntry *e = user;
			if(!e->dispatched)
				dispatch(q, e, now_us, false);
			free(e->buf);
			free(e);
			last_missing = false;
		}
		else
		{
			queue->begin = queue->seq_num_add(queue->begin, 1);
			queue->count--;
			missing++;
			last_missing = true;
		}
	}
	q->gaps_skipped_rebuildable++;
	count_early_release(q, legacy_release_us - now_us); // the next frame
	CHIAKI_LOGD(q->log, "Takion AV: frame %u already rebuildable, not waiting for its %llu missing packet(s)",
		(unsigned int)frame_index, (unsigned long long)missing);
	// If the skipped range ended on a missing slot, a missing new head is the same hole (e.g. a loss burst over
	// the frame boundary): the plain queue skips such a hole with one timeout, so its budget must be kept.
	return last_missing ? RULE_B_SKIPPED_HOLE_CONTINUES : RULE_B_SKIPPED;
}

static void maybe_log(ChiakiTakionVideoQueue *q, int64_t now_us)
{
	if(!q->log_last_us)
	{
		q->log_last_us = now_us ? now_us : 1;
		return;
	}
	if(now_us - q->log_last_us < VIDEO_QUEUE_LOG_INTERVAL_US)
		return;
	uint64_t early = q->early_releases - q->log_early_releases;
	uint64_t saved_us = q->held_us_saved - q->log_held_us_saved;
	uint64_t timeouts = q->timeouts - q->log_timeouts;
	uint64_t skips = q->gaps_skipped_rebuildable - q->log_skips;
	uint64_t dropped = q->dropped - q->log_dropped;
	if(early || timeouts || skips || dropped)
	{
		CHIAKI_LOGI(q->log, "[reorder] early_releases=%llu held_ms_saved=%.1f timeouts=%llu rebuildable_skips=%llu dropped=%llu"
			" (last %.1f s, mode=%s, total early=%llu saved_ms=%.1f)",
			(unsigned long long)early, (double)saved_us / 1000.0, (unsigned long long)timeouts,
			(unsigned long long)skips, (unsigned long long)dropped,
			(double)(now_us - q->log_last_us) / 1000000.0, q->legacy ? "legacy" : "fec-aware",
			(unsigned long long)q->early_releases, (double)q->held_us_saved / 1000.0);
	}
	q->log_last_us = now_us;
	q->log_early_releases = q->early_releases;
	q->log_held_us_saved = q->held_us_saved;
	q->log_timeouts = q->timeouts;
	q->log_skips = q->gaps_skipped_rebuildable;
	q->log_dropped = q->dropped;
}

CHIAKI_EXPORT void chiaki_takion_video_queue_init(ChiakiTakionVideoQueue *q, ChiakiLog *log, ChiakiTakionVideoQueueCb cb, void *cb_user)
{
	memset(q, 0, sizeof(*q));
	q->log = log;
	q->cb = cb;
	q->cb_user = cb_user;
}

CHIAKI_EXPORT void chiaki_takion_video_queue_fini(ChiakiTakionVideoQueue *q)
{
	if(q->initialized)
	{
		chiaki_reorder_queue_fini(&q->queue); // the drop cb frees the entries
		q->initialized = false;
	}
}

/**
 * Pull and dispatch all in-order entries.
 * If the head packet is missing, wait up to VIDEO_QUEUE_REORDER_TIMEOUT_US before
 * skipping it, then retry. This handles WiFi jitter without stalling on lost packets.
 * Unless legacy, packets of the gap's frame and frames that are already rebuildable are released early (see header).
 */
CHIAKI_EXPORT void chiaki_takion_video_queue_flush(ChiakiTakionVideoQueue *q, int64_t now_us)
{
	if(!q->initialized)
		return;
	ChiakiReorderQueue *queue = &q->queue;
	bool made_progress = true;
	q->rebuildable_skip_at_us = 0;

	while(made_progress)
	{
		made_progress = false;

		uint64_t seq_num;
		void *user;
		while(chiaki_reorder_queue_pull(queue, &seq_num, &user))
		{
			made_progress = true;
			VideoQueueEntry *e = user;
			if(e->dispatched)
				settle_early_ready(q, &e->packet, now_us);
			else
				dispatch(q, e, now_us, false);
			free(e->buf);
			free(e);
		}

		if(made_progress)
			q->head_wait_start_us = 0;

		if(queue->count == 0)
			break;

		if(!q->legacy)
		{
			dispatch_ahead(q, now_us);
			int skip = skip_rebuildable_frame(q, now_us);
			if(skip != RULE_B_NONE)
			{
				if(skip == RULE_B_SKIPPED)
					q->head_wait_start_us = 0;
				// RULE_B_SKIPPED_HOLE_CONTINUES: keep head_wait_start_us. If the new head is missing, the
				// "same loss burst" check below tracks it with the old budget; if it is filled, the pull resets the wait.
				made_progress = true;
				continue;
			}
		}

		if(q->head_wait_start_us != 0 && queue->begin != q->head_wait_seq_num)
		{
			if(queue->seq_num_gt(queue->begin, q->head_wait_seq_num))
			{
				// The missing head advanced within the same loss burst. Keep the
				// original timeout budget but track the new missing sequence.
				q->head_wait_seq_num = queue->begin;
			}
			else
			{
				// A genuinely new gap appeared; start a fresh timeout window.
				q->head_wait_start_us = now_us;
				q->head_wait_seq_num = queue->begin;
				break;
			}
		}

		// Head slot is missing (packet lost or not yet arrived)
		if(q->head_wait_start_us == 0)
		{
			q->head_wait_start_us = head_gap_seen_us(q, now_us);
			q->head_wait_seq_num = queue->begin;
		}

		if(now_us - q->head_wait_start_us <= VIDEO_QUEUE_REORDER_TIMEOUT_US)
			break;

		// Timeout exceeded: skip directly to the first buffered packet so startup
		// and burst reordering only pay a single timeout.
		uint64_t skipped = 0;
		while(skipped < queue->count)
		{
			uint64_t seq_num_peek;
			void *entry_user;
			if(chiaki_reorder_queue_peek(queue, skipped, &seq_num_peek, &entry_user))
				break;
			skipped++;
		}
		if(skipped >= queue->count)
			break;

		CHIAKI_LOGD(q->log, "Takion AV reorder timeout: skipping %llu missing packet(s) before %#llx",
			(unsigned long long)skipped,
			(unsigned long long)queue->seq_num_add(queue->begin, skipped));
		queue->begin = queue->seq_num_add(queue->begin, skipped);
		queue->count -= skipped;
		q->timeouts++;
		q->head_wait_start_us = 0;
		made_progress = true;
	}

	maybe_log(q, now_us);
}

/**
 * Whether packet can only be explained by a long outage, not by a delay (see VIDEO_QUEUE_REBASE_SILENCE_US).
 */
static bool outage_ended(ChiakiTakionVideoQueue *q, const ChiakiTakionAVPacket *packet, int64_t now_us)
{
	return (ChiakiSeqNum16)(q->queue.begin - packet->packet_index) > VIDEO_QUEUE_REBASE_BEHIND
		&& now_us - q->last_accept_us >= VIDEO_QUEUE_REBASE_SILENCE_US;
}

CHIAKI_EXPORT void chiaki_takion_video_queue_push(ChiakiTakionVideoQueue *q, ChiakiTakionAVPacket *packet, uint8_t *buf, size_t buf_size, int64_t now_us)
{
	if(!q->initialized || SEQ_GE(packet->packet_index, q->queue.begin))
		q->last_accept_us = now_us;
	else if(outage_ended(q, packet, now_us))
	{
		CHIAKI_LOGI(q->log, "Takion AV: video continues at packet %#x after %lld ms without any, expected %#x",
			(unsigned int)packet->packet_index, (long long)((now_us - q->last_accept_us) / 1000), (unsigned int)q->queue.begin);
		// start again with this packet, below
		chiaki_takion_video_queue_fini(q);
		q->frame_valid = false;
		q->rebuildable_skip_at_us = 0;
		q->early_ready_us = 0;
		q->last_accept_us = now_us;
	}

	if(!q->initialized)
	{
		ChiakiSeqNum16 queue_begin = packet->packet_index;
		if(packet->unit_index > 0)
			queue_begin = (ChiakiSeqNum16)(packet->packet_index - packet->unit_index);
		if(chiaki_reorder_queue_init_16(&q->queue, VIDEO_QUEUE_SIZE_EXP, queue_begin) != CHIAKI_ERR_SUCCESS)
		{
			// Fallback: dispatch immediately without reordering
			if(q->cb)
				q->cb(packet, q->cb_user);
			free(buf);
			return;
		}
		chiaki_reorder_queue_set_drop_strategy(&q->queue, CHIAKI_REORDER_QUEUE_DROP_STRATEGY_BEGIN);
		chiaki_reorder_queue_set_drop_cb(&q->queue, video_queue_drop, q);
		q->initialized = true;
		q->head_wait_start_us = 0;
		q->head_wait_seq_num = queue_begin;
	}

	VideoQueueEntry *e = malloc(sizeof(VideoQueueEntry));
	if(!e)
	{
		free(buf);
		return;
	}
	e->buf = buf;
	e->buf_size = buf_size;
	e->packet = *packet;
	e->arrived_us = now_us;
	e->dispatched = false;

	chiaki_reorder_queue_push(&q->queue, packet->packet_index, e);
	chiaki_takion_video_queue_flush(q, now_us);
}

CHIAKI_EXPORT uint64_t chiaki_takion_video_queue_next_timeout_ms(ChiakiTakionVideoQueue *q, int64_t now_us)
{
	if(!q->initialized || q->head_wait_start_us == 0)
		return UINT64_MAX;
	int64_t remaining_us = VIDEO_QUEUE_REORDER_TIMEOUT_US - (now_us - q->head_wait_start_us);
	if(remaining_us <= 0)
		return 0;
	uint64_t ms = (uint64_t)((remaining_us + 999) / 1000);
	if(!q->legacy && q->rebuildable_skip_at_us)
	{
		// Rule B is only waiting for its grace time
		int64_t grace_remaining_us = q->rebuildable_skip_at_us - now_us;
		if(grace_remaining_us <= 0)
			return 0;
		uint64_t grace_ms = (uint64_t)((grace_remaining_us + 999) / 1000);
		if(grace_ms < ms)
			ms = grace_ms;
	}
	return ms;
}

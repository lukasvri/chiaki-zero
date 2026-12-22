// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Tests for the Takion video reorder queue (lib/src/takionvideoqueue.c) with a fake clock.
// The callback feeds a receiver model that follows chiaki_video_receiver_av_packet() (videoreceiver.c)
// and uses a real ChiakiFrameProcessor, so FEC results and rebuilt bytes are checked too.

#include <munit.h>

#include <chiaki/takionvideoqueue.h>
#include <chiaki/takion.h>
#include <chiaki/frameprocessor.h>
#include <chiaki/fec.h>

#include "test_log.h"

#include <stdlib.h>
#include <string.h>

#define UNIT_SIZE 64
#define PAYLOAD_SIZE (UNIT_SIZE - 2)
#define MAX_ARR 1024
#define MAX_EV 64
#define TIMEOUT_WAKE_US 16001 // the queue releases a gap once more than 16000 us have passed

#define RES_OK CHIAKI_FRAME_PROCESSOR_FLUSH_RESULT_SUCCESS
#define RES_FEC CHIAKI_FRAME_PROCESSOR_FLUSH_RESULT_FEC_SUCCESS
#define RES_FAIL CHIAKI_FRAME_PROCESSOR_FLUSH_RESULT_FEC_FAILED

typedef struct
{
	int S, R;
	int pi0, fi0;
	int64_t interval, spacing;
	int frames;
} Cfg;

typedef struct
{
	int64_t t;
	int k, u;
	int ord;
} Arr;

typedef struct
{
	int frame;
	int64_t t;
	int result;
	bool data_ok;
} FlushEv;

typedef struct
{
	Cfg c;
	uint8_t *frame_units[8]; // per frame: (S+R) * UNIT_SIZE, FEC units included
	Arr arr[MAX_ARR];
	int n;
	int next;

	// receiver model
	ChiakiFrameProcessor fp;
	int32_t cur, prev;
	FlushEv ev[MAX_EV];
	int nev;
	int old;
	int64_t now;
	uint64_t stats_recv, stats_exp;
	uint16_t order[MAX_ARR];
	int norder;
	uint8_t seen[65536];

	ChiakiTakionVideoQueue q;
	bool started;
} Sim;

static uint32_t xorshift(uint32_t *s)
{
	uint32_t x = *s;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	*s = x;
	return x;
}

static int total_units(const Cfg *c) { return c->S + c->R; }

static Sim *sim_new(const Cfg *c)
{
	Sim *s = calloc(1, sizeof(Sim));
	munit_assert_not_null(s);
	s->c = *c;
	munit_assert_int(c->frames, <=, 8);
	int total = total_units(c);
	for(int k = 0; k < c->frames; k++)
	{
		uint8_t *buf = calloc((size_t)total, UNIT_SIZE);
		munit_assert_not_null(buf);
		uint32_t seed = (uint32_t)(k * 7919 + c->pi0 * 31 + c->S * 131 + 1);
		for(int u = 0; u < c->S; u++)
		{
			uint8_t *unit = buf + u * UNIT_SIZE;
			unit[0] = 0; unit[1] = 0; // padding (big endian) = 0
			for(int i = 2; i < UNIT_SIZE; i++)
				unit[i] = (uint8_t)xorshift(&seed);
		}
		munit_assert_int(chiaki_fec_encode(buf, UNIT_SIZE, UNIT_SIZE, (unsigned)c->S, (unsigned)c->R), ==, CHIAKI_ERR_SUCCESS);
		s->frame_units[k] = buf;
	}
	for(int k = 0; k < c->frames; k++)
		for(int u = 0; u < total; u++)
		{
			munit_assert_int(s->n, <, MAX_ARR);
			Arr *a = &s->arr[s->n];
			a->t = 1000 + k * c->interval + u * c->spacing;
			a->k = k;
			a->u = u;
			a->ord = s->n;
			s->n++;
		}
	s->cur = -1;
	s->prev = -1;
	return s;
}

static Arr *find_arr(Sim *s, int k, int u)
{
	for(int i = 0; i < s->n; i++)
		if(s->arr[i].k == k && s->arr[i].u == u)
			return &s->arr[i];
	munit_error("arrival not found");
	return NULL;
}

static void lose(Sim *s, int k, int u)
{
	Arr *a = find_arr(s, k, u);
	*a = s->arr[--s->n];
}

static void shift(Sim *s, int k, int u, int64_t dt)
{
	find_arr(s, k, u)->t += dt;
}

static void dup_arr(Sim *s, int k, int u, int64_t dt)
{
	munit_assert_int(s->n, <, MAX_ARR);
	Arr a = *find_arr(s, k, u);
	a.t += dt;
	a.ord = MAX_ARR + s->n;
	s->arr[s->n++] = a;
}

static void sort_arr(Sim *s)
{
	// stable insertion sort by time, then original order
	for(int i = 1; i < s->n; i++)
	{
		Arr a = s->arr[i];
		int j = i - 1;
		while(j >= 0 && (s->arr[j].t > a.t || (s->arr[j].t == a.t && s->arr[j].ord > a.ord)))
		{
			s->arr[j + 1] = s->arr[j];
			j--;
		}
		s->arr[j + 1] = a;
	}
}

static void recv_flush(Sim *s)
{
	uint8_t *frame = NULL;
	size_t frame_size = 0;
	ChiakiFrameProcessorFlushResult res = chiaki_frame_processor_flush(&s->fp, &frame, &frame_size);
	munit_assert_int(s->nev, <, MAX_EV);
	FlushEv *e = &s->ev[s->nev++];
	e->frame = s->cur;
	e->t = s->now;
	e->result = (int)res;
	e->data_ok = false;
	if(res == RES_OK || res == RES_FEC)
	{
		int k = (ChiakiSeqNum16)(s->cur - s->c.fi0);
		munit_assert_int(k, <, s->c.frames);
		if(frame_size == (size_t)s->c.S * PAYLOAD_SIZE)
		{
			bool ok = true;
			for(int u = 0; u < s->c.S && ok; u++)
				ok = memcmp(frame + u * PAYLOAD_SIZE, s->frame_units[k] + u * UNIT_SIZE + 2, PAYLOAD_SIZE) == 0;
			e->data_ok = ok;
		}
	}
	s->prev = s->cur;
}

// Same rules as chiaki_video_receiver_av_packet()
static void recv_cb(ChiakiTakionAVPacket *p, void *user)
{
	Sim *s = user;
	munit_assert_not_null(p->data);
	munit_assert_int(s->norder, <, MAX_ARR);
	s->order[s->norder++] = p->packet_index;
	munit_assert_int(s->seen[p->packet_index], ==, 0); // each packet reaches the receiver at most once
	s->seen[p->packet_index] = 1;

	ChiakiSeqNum16 frame_index = p->frame_index;
	if(s->cur >= 0 && chiaki_seq_num_16_lt(frame_index, (ChiakiSeqNum16)s->cur))
	{
		s->old++;
		return;
	}
	if(s->cur < 0 || chiaki_seq_num_16_gt(frame_index, (ChiakiSeqNum16)s->cur))
	{
		if(s->cur >= 0)
		{
			s->stats_recv += s->fp.units_source_received + s->fp.units_fec_received;
			s->stats_exp += s->fp.units_source_expected + s->fp.units_fec_expected;
			if(s->prev != s->cur)
				recv_flush(s);
		}
		s->cur = frame_index;
		munit_assert_int(chiaki_frame_processor_alloc_frame(&s->fp, p), ==, CHIAKI_ERR_SUCCESS);
	}
	munit_assert_int(chiaki_frame_processor_put_unit(&s->fp, p), ==, CHIAKI_ERR_SUCCESS);
	if(s->cur != s->prev && (chiaki_frame_processor_flush_possible(&s->fp) || p->unit_index == p->units_in_frame_total - 1))
		recv_flush(s);
}

static void sim_start(Sim *s, bool legacy)
{
	sort_arr(s);
	chiaki_frame_processor_init(&s->fp, get_test_log());
	chiaki_takion_video_queue_init(&s->q, get_test_log(), recv_cb, s);
	chiaki_takion_video_queue_set_legacy(&s->q, legacy);
	s->started = true;
}

static void push_arr(Sim *s, const Arr *a)
{
	const Cfg *c = &s->c;
	int total = total_units(c);
	ChiakiTakionAVPacket p;
	memset(&p, 0, sizeof(p));
	p.is_video = true;
	p.packet_index = (ChiakiSeqNum16)(c->pi0 + a->k * total + a->u);
	p.frame_index = (ChiakiSeqNum16)(c->fi0 + a->k);
	p.unit_index = (ChiakiSeqNum16)a->u;
	p.units_in_frame_total = (uint16_t)total;
	p.units_in_frame_fec = (uint16_t)c->R;
	uint8_t *buf = malloc(UNIT_SIZE);
	munit_assert_not_null(buf);
	memcpy(buf, s->frame_units[a->k] + a->u * UNIT_SIZE, UNIT_SIZE);
	p.data = buf;
	p.data_size = UNIT_SIZE;
	s->now = a->t;
	chiaki_takion_video_queue_push(&s->q, &p, buf, UNIT_SIZE, a->t);
}

// Next time the Takion thread would wake up for the queue: the head gap times out, or Rule B's grace has passed.
static int64_t sim_wake_at(Sim *s)
{
	if(!s->q.initialized || !s->q.head_wait_start_us)
		return INT64_MAX;
	int64_t t = s->q.head_wait_start_us + TIMEOUT_WAKE_US;
	if(s->q.rebuildable_skip_at_us && s->q.rebuildable_skip_at_us < t)
		t = s->q.rebuildable_skip_at_us;
	return t;
}

// Process arrivals up to t_stop and emulate the Takion thread waking up when the queue asks for it.
static void sim_advance(Sim *s, int64_t t_stop)
{
	while(true)
	{
		bool has_arr = s->next < s->n && s->arr[s->next].t <= t_stop;
		int64_t t = has_arr ? s->arr[s->next].t : t_stop;
		int wakes = 0;
		int64_t tt;
		while((tt = sim_wake_at(s)) <= t)
		{
			munit_assert_int(++wakes, <, 1000); // every wake must make progress
			s->now = tt;
			chiaki_takion_video_queue_flush(&s->q, tt);
		}
		if(!has_arr)
			break;
		push_arr(s, &s->arr[s->next++]);
	}
}

static void sim_free(Sim *s)
{
	if(s->started)
	{
		chiaki_takion_video_queue_fini(&s->q);
		chiaki_frame_processor_fini(&s->fp);
	}
	for(int k = 0; k < s->c.frames; k++)
		free(s->frame_units[k]);
	free(s);
}

typedef void (*ModFn)(Sim *s);

static Sim *run(const Cfg *c, ModFn mod, bool legacy, int64_t t_end)
{
	Sim *s = sim_new(c);
	if(mod)
		mod(s);
	sim_start(s, legacy);
	sim_advance(s, t_end);
	munit_assert_int(s->old, ==, 0);
	// frames reach the receiver in order, each flushed once
	for(int i = 1; i < s->nev; i++)
		munit_assert_true(chiaki_seq_num_16_gt((ChiakiSeqNum16)s->ev[i].frame, (ChiakiSeqNum16)s->ev[i - 1].frame));
	return s;
}

static FlushEv *find_ev(Sim *s, int frame)
{
	for(int i = 0; i < s->nev; i++)
		if(s->ev[i].frame == (frame & 0xffff))
			return &s->ev[i];
	return NULL;
}

static void expect_frame(Sim *s, int frame, int64_t t, int result)
{
	FlushEv *e = find_ev(s, frame);
	if(!e)
		munit_errorf("frame %d was never flushed", frame);
	munit_assert_int64(e->t, ==, t);
	munit_assert_int(e->result, ==, result);
	if(result == RES_OK || result == RES_FEC)
		munit_assert_true(e->data_ok);
}

static const Cfg cfg_default = { .S = 10, .R = 2, .pi0 = 100, .fi0 = 1, .interval = 16667, .spacing = 100, .frames = 4 };
static const Cfg cfg_30fps_s44 = { .S = 44, .R = 1, .pi0 = 30000, .fi0 = 500, .interval = 33333, .spacing = 90, .frames = 4 };
static const Cfg cfg_30fps_s100 = { .S = 100, .R = 1, .pi0 = 30000, .fi0 = 500, .interval = 33333, .spacing = 90, .frames = 4 };

// frame labels below are frame_index values (fi0 = 1, so f2 is the second frame, k = 1)
static void mod_mid(Sim *s) { lose(s, 1, 4); }
static void mod_last(Sim *s) { lose(s, 1, 11); }
static void mod_unrec(Sim *s) { lose(s, 1, 3); lose(s, 1, 4); lose(s, 1, 11); }
static void mod_burst3(Sim *s) { for(int u = 3; u <= 5; u++) lose(s, 1, u); }
static void mod_burst4(Sim *s) { for(int u = 3; u <= 6; u++) lose(s, 1, u); }
static void mod_cross(Sim *s) { lose(s, 1, 11); lose(s, 2, 0); lose(s, 2, 1); }
static void mod_reorder_u3(Sim *s) { shift(s, 1, 3, 250); }
static void mod_last_early_r1(Sim *s) { shift(s, 1, 10, -350); }
static void mod_last_early_r2(Sim *s) { shift(s, 1, 11, -250); }
static void mod_cross_reorder(Sim *s) { shift(s, 1, 10, 250); shift(s, 1, 11, 250); }
static void mod_mid_last_late(Sim *s) { lose(s, 1, 4); shift(s, 1, 11, 250); }
static void mod_tiny_late(Sim *s) { shift(s, 1, 2, 250); }
static void mod_s44_fec(Sim *s) { lose(s, 1, 44); }
static void mod_s100_u10(Sim *s) { lose(s, 1, 10); }
static void mod_s100_u80(Sim *s) { lose(s, 1, 80); }
static void mod_u4_late(Sim *s) { shift(s, 1, 4, 800); }
static void mod_dup(Sim *s) { lose(s, 1, 4); dup_arr(s, 1, 6, 50); }
static void mod_last_late_1500(Sim *s) { shift(s, 1, 11, 1500); }
static void mod_last_late_2500(Sim *s) { shift(s, 1, 11, 2500); }
// one unbroken lost run from the tail of f2 (rebuildable) into the head of f3 (3 lost > R = 2: unrecoverable)
static void mod_burst_cross(Sim *s) { lose(s, 1, 11); for(int u = 0; u <= 2; u++) lose(s, 2, u); }

static void assert_in_order_result(Sim *s, int fi0)
{
	expect_frame(s, fi0, 1900, RES_OK);
	expect_frame(s, fi0 + 1, 18567, RES_OK);
	expect_frame(s, fi0 + 2, 35234, RES_OK);
	expect_frame(s, fi0 + 3, 51901, RES_OK);
	munit_assert_uint64(s->stats_recv, ==, 36);
	munit_assert_uint64(s->stats_exp, ==, 36);
}

static MunitResult test_in_order(const MunitParameter params[], void *user)
{
	Sim *s = run(&cfg_default, NULL, false, 80000);
	assert_in_order_result(s, 1);
	munit_assert_uint64(s->q.dispatched_ahead, ==, 0);
	munit_assert_uint64(s->q.early_releases, ==, 0);
	munit_assert_int(s->norder, ==, s->n);
	for(int i = 0; i < s->norder; i++)
		munit_assert_uint16(s->order[i], ==, (uint16_t)(100 + i));
	sim_free(s);
	return MUNIT_OK;
}

static MunitResult test_loss_mid_frame(const MunitParameter params[], void *user)
{
	Sim *s = run(&cfg_default, mod_mid, false, 80000);
	expect_frame(s, 1, 1900, RES_OK);
	expect_frame(s, 2, 18667, RES_FEC); // legacy: 34168
	expect_frame(s, 3, 35234, RES_OK);
	expect_frame(s, 4, 51901, RES_OK);
	munit_assert_uint64(s->q.dispatched_ahead, ==, 7);
	munit_assert_uint64(s->stats_recv, ==, 35);
	munit_assert_uint64(s->stats_exp, ==, 36);
	// the frame was rebuildable at 18667, the plain queue would have released it at the timeout (34168)
	munit_assert_uint64(s->q.early_releases, ==, 1);
	munit_assert_uint64(s->q.held_us_saved, ==, 34168 - 18667);
	munit_assert_uint64(s->q.timeouts, ==, 1);
	sim_free(s);

	// legacy switch restores the old timing
	s = run(&cfg_default, mod_mid, true, 80000);
	expect_frame(s, 2, 34168, RES_FEC);
	expect_frame(s, 3, 35234, RES_OK);
	munit_assert_uint64(s->q.dispatched_ahead, ==, 0);
	munit_assert_uint64(s->q.early_releases, ==, 0);
	munit_assert_uint64(s->q.timeouts, ==, 1);
	sim_free(s);
	return MUNIT_OK;
}

static MunitResult test_loss_last_unit(const MunitParameter params[], void *user)
{
	Sim *s = run(&cfg_default, mod_last, false, 80000);
	expect_frame(s, 2, 18567, RES_OK);
	// f3 could be completed at 35234, but the gap (seen at 34334) first waits the 2 ms grace
	expect_frame(s, 3, 36334, RES_OK); // legacy: 50335
	expect_frame(s, 4, 51901, RES_OK);
	munit_assert_uint64(s->q.gaps_skipped_rebuildable, ==, 1);
	munit_assert_uint64(s->q.timeouts, ==, 0);
	munit_assert_uint64(s->q.early_releases, ==, 1);
	munit_assert_uint64(s->q.held_us_saved, ==, 34334 + 16000 - 36334);
	munit_assert_uint64(s->stats_recv, ==, 35);
	munit_assert_uint64(s->stats_exp, ==, 36);
	sim_free(s);

	s = run(&cfg_default, mod_last, true, 80000);
	expect_frame(s, 3, 50335, RES_OK);
	munit_assert_uint64(s->q.gaps_skipped_rebuildable, ==, 0);
	sim_free(s);

	// 30 fps, 44 source units + 1 FEC unit, the FEC unit of frame 501 is lost
	s = run(&cfg_30fps_s44, mod_s44_fec, false, 160000);
	expect_frame(s, 501, 38203, RES_OK);
	expect_frame(s, 502, 71536, RES_OK); // legacy: 83667
	sim_free(s);
	s = run(&cfg_30fps_s44, mod_s44_fec, true, 160000);
	expect_frame(s, 502, 83667, RES_OK);
	sim_free(s);
	return MUNIT_OK;
}

static MunitResult test_unrecoverable(const MunitParameter params[], void *user)
{
	for(int legacy = 0; legacy <= 1; legacy++)
	{
		Sim *s = run(&cfg_default, mod_unrec, legacy != 0, 80000);
		expect_frame(s, 2, 50335, RES_FAIL); // identical to today
		expect_frame(s, 3, 50335, RES_OK);
		munit_assert_uint64(s->q.gaps_skipped_rebuildable, ==, 0);
		munit_assert_uint64(s->q.early_releases, ==, 0);
		munit_assert_uint64(s->stats_recv, ==, 33);
		sim_free(s);
	}
	return MUNIT_OK;
}

static MunitResult test_burst_loss(const MunitParameter params[], void *user)
{
	Cfg c4 = cfg_default;
	c4.R = 4;
	Sim *s = run(&c4, mod_burst3, false, 80000);
	expect_frame(s, 2, 18867, RES_FEC); // legacy: 34268
	expect_frame(s, 3, 35234, RES_OK);
	sim_free(s);

	s = run(&cfg_default, mod_burst4, false, 80000);
	expect_frame(s, 2, 34368, RES_FAIL); // unchanged
	expect_frame(s, 3, 35234, RES_OK);
	sim_free(s);

	s = run(&cfg_default, mod_cross, false, 80000);
	expect_frame(s, 2, 18567, RES_OK);
	expect_frame(s, 3, 36534, RES_FEC); // legacy: 50535 (ready at 35434, gap seen at 34534 + 2 ms grace)
	expect_frame(s, 4, 51901, RES_OK);
	munit_assert_uint64(s->q.gaps_skipped_rebuildable, ==, 1);
	sim_free(s);
	s = run(&cfg_default, mod_cross, true, 80000);
	expect_frame(s, 3, 50535, RES_FEC);
	sim_free(s);
	return MUNIT_OK;
}

static MunitResult test_reorder_in_frame(const MunitParameter params[], void *user)
{
	Sim *s = run(&cfg_default, mod_reorder_u3, false, 80000);
	assert_in_order_result(s, 1);
	munit_assert_uint64(s->q.dispatched_ahead, ==, 2);
	munit_assert_uint64(s->q.dropped, ==, 0);
	sim_free(s);

	// last-unit guard: S10 R1, the last (FEC) unit overtakes u7-u9. Without the guard the frame would fail.
	Cfg c1 = cfg_default;
	c1.R = 1;
	s = run(&c1, mod_last_early_r1, false, 80000);
	expect_frame(s, 2, 18467, RES_FEC);
	munit_assert_uint64(s->stats_recv, ==, 33);
	munit_assert_uint64(s->stats_exp, ==, 33);
	for(int i = 0; i < s->nev; i++)
		munit_assert_int(s->ev[i].result, !=, RES_FAIL);
	sim_free(s);

	s = run(&cfg_default, mod_last_early_r2, false, 80000);
	expect_frame(s, 2, 18517, RES_FEC);
	munit_assert_uint64(s->stats_recv, ==, 36); // u9 arrives after the FEC rebuild and is still counted
	munit_assert_uint64(s->stats_exp, ==, 36);
	sim_free(s);

	// u4 is only late (behind u11): the frame is rebuilt by FEC at u10, u4 still reaches the receiver and is counted
	s = run(&cfg_default, mod_u4_late, false, 80000);
	expect_frame(s, 2, 18667, RES_FEC);
	expect_frame(s, 3, 35234, RES_OK);
	munit_assert_uint64(s->stats_recv, ==, 36);
	munit_assert_uint64(s->stats_exp, ==, 36);
	munit_assert_uint64(s->q.dropped, ==, 0);
	munit_assert_uint64(s->q.early_releases, ==, 1);
	munit_assert_uint64(s->q.held_us_saved, ==, 200);
	sim_free(s);
	s = run(&cfg_default, mod_u4_late, true, 80000);
	expect_frame(s, 2, 18867, RES_OK);
	munit_assert_uint64(s->stats_recv, ==, 36);
	sim_free(s);
	return MUNIT_OK;
}

static MunitResult test_reorder_cross_frame(const MunitParameter params[], void *user)
{
	Cfg cb = cfg_default;
	cb.interval = 1200; // back-to-back frames
	Sim *legacy = run(&cb, mod_cross_reorder, true, 80000);
	Sim *s = run(&cb, mod_cross_reorder, false, 80000);
	munit_assert_int(s->norder, ==, legacy->norder);
	for(int i = 0; i < s->norder; i++)
		munit_assert_uint16(s->order[i], ==, legacy->order[i]);
	expect_frame(s, 1, 1900, RES_OK);
	expect_frame(s, 2, 3100, RES_OK);
	expect_frame(s, 3, 4300, RES_OK);
	expect_frame(s, 4, 5500, RES_OK);
	munit_assert_uint64(s->stats_recv, ==, 36);
	munit_assert_uint64(s->q.dropped, ==, 0);
	sim_free(s);
	sim_free(legacy);

	s = run(&cb, mod_mid_last_late, false, 80000);
	expect_frame(s, 2, 3200, RES_FEC); // legacy: 18701 for f2, f3 and f4
	expect_frame(s, 3, 4700, RES_OK); // could be completed at 4300, gap seen at 2700 + 2 ms grace
	expect_frame(s, 4, 5500, RES_OK);
	sim_free(s);
	s = run(&cb, mod_mid_last_late, true, 80000);
	expect_frame(s, 2, 18701, RES_FEC);
	expect_frame(s, 3, 18701, RES_OK);
	expect_frame(s, 4, 18701, RES_OK);
	sim_free(s);

	// tiny frames, the FEC unit of an already rebuilt frame is 250 us late: the grace lets it fill the gap, as in legacy
	Cfg ct = cfg_default;
	ct.S = 2;
	ct.R = 1;
	ct.interval = 300;
	for(int legacy_mode = 0; legacy_mode <= 1; legacy_mode++)
	{
		s = run(&ct, mod_tiny_late, legacy_mode != 0, 80000);
		expect_frame(s, 2, 1400, RES_OK);
		expect_frame(s, 3, 1750, RES_OK);
		munit_assert_uint64(s->q.dropped, ==, 0);
		munit_assert_uint64(s->q.gaps_skipped_rebuildable, ==, 0);
		munit_assert_uint64(s->stats_recv, ==, 9);
		munit_assert_uint64(s->stats_exp, ==, 9);
		sim_free(s);
	}

	// back-to-back frames, the last unit of the rebuilt f2 is 1.5 ms late (f3 can be completed before it arrives):
	// still within the grace, so it fills the gap and is counted, same as legacy
	for(int legacy_mode = 0; legacy_mode <= 1; legacy_mode++)
	{
		s = run(&cb, mod_last_late_1500, legacy_mode != 0, 80000);
		expect_frame(s, 2, 3100, RES_OK);
		expect_frame(s, 3, 4800, RES_OK);
		expect_frame(s, 4, 5500, RES_OK);
		munit_assert_uint64(s->q.dropped, ==, 0);
		munit_assert_uint64(s->q.gaps_skipped_rebuildable, ==, 0);
		munit_assert_uint64(s->stats_recv, ==, 36);
		sim_free(s);
	}

	// documented trade-off: 2.5 ms late is past the grace. f3 is released at 5400 (gap seen at 3400 + 2 ms), the late
	// unit then arrives behind the queue and is dropped, so it counts as lost (legacy: f3 and f4 at 5800, 36 counted)
	s = run(&cb, mod_last_late_2500, false, 80000);
	expect_frame(s, 2, 3100, RES_OK);
	expect_frame(s, 3, 5400, RES_OK);
	expect_frame(s, 4, 5500, RES_OK);
	munit_assert_uint64(s->q.gaps_skipped_rebuildable, ==, 1);
	munit_assert_uint64(s->q.dropped, ==, 1);
	munit_assert_uint64(s->stats_recv, ==, 35);
	munit_assert_uint64(s->stats_exp, ==, 36);
	sim_free(s);
	s = run(&cb, mod_last_late_2500, true, 80000);
	expect_frame(s, 3, 5800, RES_OK);
	expect_frame(s, 4, 5800, RES_OK);
	munit_assert_uint64(s->stats_recv, ==, 36);
	sim_free(s);
	return MUNIT_OK;
}

static MunitResult test_seq_wrap(const MunitParameter params[], void *user)
{
	Cfg cw = cfg_default;
	cw.pi0 = 65530;
	cw.fi0 = 65534;
	Sim *s = run(&cw, mod_mid, false, 80000);
	expect_frame(s, 65535, 18667, RES_FEC);
	expect_frame(s, 0, 35234, RES_OK);
	sim_free(s);

	s = run(&cw, mod_last, false, 80000);
	expect_frame(s, 65535, 18567, RES_OK);
	expect_frame(s, 0, 36334, RES_OK);
	sim_free(s);

	s = run(&cw, mod_cross, false, 80000);
	expect_frame(s, 0, 36534, RES_FEC);
	sim_free(s);

	s = run(&cw, mod_burst_cross, false, 80000);
	expect_frame(s, 0, 50635, RES_FAIL);
	expect_frame(s, 1, 51901, RES_OK);
	sim_free(s);

	s = run(&cw, mod_reorder_u3, false, 80000);
	expect_frame(s, 65534, 1900, RES_OK);
	expect_frame(s, 65535, 18567, RES_OK);
	expect_frame(s, 0, 35234, RES_OK);
	expect_frame(s, 1, 51901, RES_OK);
	munit_assert_uint64(s->stats_recv, ==, 36);
	sim_free(s);
	return MUNIT_OK;
}

static MunitResult test_queue_overflow(const MunitParameter params[], void *user)
{
	// gap early in a frame of more than 64 packets: everything behind it is handed over ahead of order
	Sim *s = run(&cfg_30fps_s100, mod_s100_u10, false, 160000);
	expect_frame(s, 501, 43333, RES_FEC);
	munit_assert_uint64(s->q.dispatched_ahead, ==, 90);
	munit_assert_uint64(s->q.dropped, ==, 0);
	sim_free(s);
	s = run(&cfg_30fps_s100, mod_s100_u10, true, 160000);
	expect_frame(s, 501, 51324, RES_FEC); // the plain queue waits for its timeout
	sim_free(s);

	// gap in the last 63 units
	s = run(&cfg_30fps_s100, mod_s100_u80, false, 160000);
	expect_frame(s, 501, 43333, RES_FEC); // legacy: 57624
	expect_frame(s, 502, 76576, RES_OK);
	sim_free(s);
	s = run(&cfg_30fps_s100, mod_s100_u80, true, 160000);
	expect_frame(s, 501, 57624, RES_FEC);
	sim_free(s);
	return MUNIT_OK;
}

static void mod_two_holes(Sim *s)
{
	for(int u = 110; u <= 119; u++)
		lose(s, 1, u);
	for(int u = 0; u <= 2; u++)
		lose(s, 2, u);
	for(int u = 60; u <= 74; u++)
		lose(s, 2, u);
}

// Two bursts of loss shortly after each other, as on a mobile or VPN connection. What arrived between them must not
// be thrown away to make room for what comes after: the frame has 18 units missing and 20 FEC units.
static MunitResult test_two_holes(const MunitParameter params[], void *user)
{
	static const Cfg cfg = { .S = 100, .R = 20, .pi0 = 100, .fi0 = 1, .interval = 16667, .spacing = 20, .frames = 5 };
	for(int legacy = 0; legacy < 2; legacy++)
	{
		Sim *s = run(&cfg, mod_two_holes, legacy, 200000);
		munit_assert_uint64(s->q.dropped, ==, 0);
		for(int frame = 1; frame <= 5; frame++)
			munit_assert_int(find_ev(s, frame)->result, ==, frame == 3 ? RES_FEC : RES_OK);
		sim_free(s);
	}
	return MUNIT_OK;
}

static void mod_many_holes(Sim *s)
{
	for(int u = 5; u < 60; u += 10)
		lose(s, 1, u);
}

// Six separate packets of one frame are lost, more than its 4 FEC units can replace. Their waits run at the same
// time, not one after another: the frames behind it must not come later than they arrive.
static MunitResult test_many_holes(const MunitParameter params[], void *user)
{
	static const Cfg cfg = { .S = 60, .R = 4, .pi0 = 100, .fi0 = 1, .interval = 16667, .spacing = 50, .frames = 5 };
	for(int legacy = 0; legacy < 2; legacy++)
	{
		Sim *s = run(&cfg, mod_many_holes, legacy, 300000);
		munit_assert_uint64(s->q.dropped, ==, 0);
		munit_assert_int(find_ev(s, 2)->result, ==, RES_FAIL);
		for(int frame = 3; frame <= 5; frame++)
		{
			FlushEv *e = find_ev(s, frame);
			munit_assert_int(e->result, ==, RES_OK);
			munit_assert_int64(e->t, <=, 1000 + (frame - 1) * cfg.interval + 63 * cfg.spacing);
		}
		sim_free(s);
	}
	return MUNIT_OK;
}

static MunitResult test_duplicate(const MunitParameter params[], void *user)
{
	Cfg c3 = cfg_default;
	c3.frames = 3;
	Sim *s = run(&c3, mod_dup, false, 80000);
	munit_assert_uint64(s->q.dropped, ==, 1);
	expect_frame(s, 2, 18667, RES_FEC);
	expect_frame(s, 3, 35234, RES_OK);
	sim_free(s);
	return MUNIT_OK;
}

// A loss run over the frame boundary: f2 is rebuildable and skipped by Rule B, but the hole continues into f3.
// The plain queue skips the whole hole with one timeout (from when the gap was first seen); the Rule B skip must
// keep that budget instead of starting a new timeout, so f3's failure and f4 are not released later than legacy.
static MunitResult test_burst_across_frames(const MunitParameter params[], void *user)
{
	Cfg cb = cfg_default;
	cb.interval = 1200; // back-to-back: f4 is queued behind f3 while f3 waits
	const Cfg *cfgs[2] = { &cfg_default, &cb };
	const int64_t t_fail[2] = { 50635, 19701 }; // gap seen at f3 u3 (34634 / 3700) + 16001
	for(int i = 0; i < 2; i++)
	{
		Sim *legacy = run(cfgs[i], mod_burst_cross, true, 80000);
		Sim *s = run(cfgs[i], mod_burst_cross, false, 80000);
		expect_frame(legacy, 3, t_fail[i], RES_FAIL);
		expect_frame(s, 3, t_fail[i], RES_FAIL);
		FlushEv *l4 = find_ev(legacy, 4), *n4 = find_ev(s, 4);
		munit_assert_not_null(l4);
		munit_assert_not_null(n4);
		munit_assert_int(n4->result, ==, RES_OK);
		munit_assert_true(n4->data_ok);
		munit_assert_int64(n4->t, <=, l4->t);
		munit_assert_uint64(s->q.gaps_skipped_rebuildable, ==, 1);
		munit_assert_uint64(s->q.timeouts, ==, 1);
		munit_assert_uint64(s->stats_recv, ==, legacy->stats_recv);
		sim_free(s);
		sim_free(legacy);
	}
	return MUNIT_OK;
}

#define OUTAGE_UNITS 12

typedef struct
{
	ChiakiTakionVideoQueue q;
	int64_t now;
	uint16_t frame_index;
	int delivered;
	uint16_t first_frame_index; // of what was delivered since delivered was 0
	uint16_t last_packet_index;
	uint16_t last_frame_index;
} OutageSim;

static void outage_cb(ChiakiTakionAVPacket *p, void *user)
{
	OutageSim *s = user;
	if(s->delivered++ == 0)
		s->first_frame_index = p->frame_index;
	s->last_packet_index = p->packet_index;
	s->last_frame_index = p->frame_index;
}

static void outage_push(OutageSim *s, uint16_t frame_index, uint16_t packet_index, uint16_t unit_index)
{
	ChiakiTakionAVPacket p;
	memset(&p, 0, sizeof(p));
	p.is_video = true;
	p.packet_index = packet_index;
	p.frame_index = frame_index;
	p.unit_index = unit_index;
	p.units_in_frame_total = OUTAGE_UNITS;
	p.units_in_frame_fec = 2;
	uint8_t *buf = malloc(1);
	munit_assert_not_null(buf);
	chiaki_takion_video_queue_push(&s->q, &p, buf, 1, s->now);
}

/** Pushes whole frames in order, the first packet being packet_index. Returns the index after the last one. */
static uint16_t outage_push_frames(OutageSim *s, uint16_t packet_index, int frames)
{
	for(int k = 0; k < frames; k++, s->frame_index++)
		for(uint16_t u = 0; u < OUTAGE_UNITS; u++, s->now += 100)
			outage_push(s, s->frame_index, packet_index++, u);
	return packet_index;
}

// The network is gone for some seconds while the console keeps sending. The 16 bit packet index has then moved on by
// any amount, also by more than half its range, where the new packets look older than the last one. The picture
// must be back with the first new frame, not when the index has come round far enough.
static MunitResult test_outage(const MunitParameter params[], void *user)
{
	static const uint16_t lost[] = { 20000, 32767, 32768, 32769, 40000, 65000, 65535 - 64 };
	for(int legacy = 0; legacy < 2; legacy++)
	{
		for(size_t i = 0; i < sizeof(lost) / sizeof(lost[0]); i++)
		{
			OutageSim s;
			memset(&s, 0, sizeof(s));
			s.now = 1000;
			chiaki_takion_video_queue_init(&s.q, get_test_log(), outage_cb, &s);
			chiaki_takion_video_queue_set_legacy(&s.q, legacy);
			uint16_t next = outage_push_frames(&s, 60000, 20);
			munit_assert_int(s.delivered, ==, 20 * OUTAGE_UNITS);

			s.now += 8000000;
			s.frame_index += 480;
			next = (uint16_t)(next + lost[i]);
			for(int k = 1; k <= 10; k++)
			{
				next = outage_push_frames(&s, next, 1);
				if(s.delivered != (20 + k) * OUTAGE_UNITS)
					munit_errorf("%s, %u packets lost: %d packets delivered after new frame %d", legacy ? "legacy" : "fec-aware",
						(unsigned int)lost[i], s.delivered - 20 * OUTAGE_UNITS, k);
			}
			munit_assert_uint16(s.last_packet_index, ==, (uint16_t)(next - 1));
			munit_assert_uint64(s.q.dropped, ==, 0);
			chiaki_takion_video_queue_fini(&s.q);
		}
	}
	return MUNIT_OK;
}

// The end of the old packets was still on the way when the network came back. They count as a sign of life, so the
// new ones are dropped until 500 ms after the last old one, but no longer. From then on every frame is complete.
static MunitResult test_outage_with_leftovers(const MunitParameter params[], void *user)
{
	for(int legacy = 0; legacy < 2; legacy++)
	{
		OutageSim s;
		memset(&s, 0, sizeof(s));
		s.now = 1000;
		chiaki_takion_video_queue_init(&s.q, get_test_log(), outage_cb, &s);
		chiaki_takion_video_queue_set_legacy(&s.q, legacy);
		uint16_t next = outage_push_frames(&s, 0, 20);
		s.now += 8000000;
		next = outage_push_frames(&s, next, 3);
		munit_assert_int(s.delivered, ==, 23 * OUTAGE_UNITS);

		s.delivered = 0;
		s.frame_index += 480;
		const uint16_t first_new = s.frame_index;
		next = (uint16_t)(next + 40000);
		for(int k = 0; k < 60; k++) // one second at 60 fps
		{
			next = outage_push_frames(&s, next, 1);
			s.now += 16667 - OUTAGE_UNITS * 100;
		}
		munit_assert_int(s.delivered, >, 0);
		const int frames_dropped = (uint16_t)(s.first_frame_index - first_new);
		munit_assert_int(frames_dropped, <=, 30); // 500 ms
		munit_assert_int(s.delivered, ==, (60 - frames_dropped) * OUTAGE_UNITS);
		munit_assert_uint16(s.last_packet_index, ==, (uint16_t)(next - 1));
		chiaki_takion_video_queue_fini(&s.q);
	}
	return MUNIT_OK;
}

// While packets arrive, an old one is just late: it is dropped and the queue stays where it is.
static MunitResult test_late_packet_dropped(const MunitParameter params[], void *user)
{
	OutageSim s;
	memset(&s, 0, sizeof(s));
	s.now = 1000;
	chiaki_takion_video_queue_init(&s.q, get_test_log(), outage_cb, &s);
	uint16_t next = outage_push_frames(&s, 0, 20);
	int delivered = s.delivered;

	s.now += 5000;
	outage_push(&s, (uint16_t)(s.frame_index - 9), (uint16_t)(next - 100), (next - 100) % OUTAGE_UNITS);
	munit_assert_int(s.delivered, ==, delivered);
	munit_assert_uint64(s.q.dropped, ==, 1);
	munit_assert_uint64(s.q.queue.begin, ==, next);

	// After a pause too, if it is only a little late
	s.now += 1000000;
	outage_push(&s, (uint16_t)(s.frame_index - 1), (uint16_t)(next - 1), OUTAGE_UNITS - 1);
	munit_assert_int(s.delivered, ==, delivered);
	munit_assert_uint64(s.q.queue.begin, ==, next);

	outage_push_frames(&s, next, 1);
	munit_assert_int(s.delivered, ==, delivered + OUTAGE_UNITS);
	chiaki_takion_video_queue_fini(&s.q);
	return MUNIT_OK;
}

static MunitResult test_timeout_api(const MunitParameter params[], void *user)
{
	ChiakiTakionVideoQueue q;
	chiaki_takion_video_queue_init(&q, get_test_log(), NULL, NULL);
	munit_assert_uint64(chiaki_takion_video_queue_next_timeout_ms(&q, 1000), ==, UINT64_MAX);
	chiaki_takion_video_queue_fini(&q); // never initialized

	Sim *s = sim_new(&cfg_default);
	mod_mid(s);
	sim_start(s, false);
	sim_advance(s, 18067);
	munit_assert_uint64(chiaki_takion_video_queue_next_timeout_ms(&s->q, 18067), ==, UINT64_MAX);
	sim_advance(s, 18167); // f2 u5 arrives, u4 is missing
	munit_assert_uint64(chiaki_takion_video_queue_next_timeout_ms(&s->q, 18167), ==, 16);
	munit_assert_uint64(chiaki_takion_video_queue_next_timeout_ms(&s->q, 18167 + 16001), ==, 0);
	sim_free(s); // entries still queued

	s = sim_new(&cfg_default);
	mod_last(s);
	sim_start(s, false);
	sim_advance(s, 34334); // f3 u0 arrives behind the missing f2 u11
	munit_assert_uint64(chiaki_takion_video_queue_next_timeout_ms(&s->q, 34334), ==, 16);
	sim_advance(s, 35234); // f3 can be completed, the gap waits for the grace (until 36334)
	munit_assert_null(find_ev(s, 3));
	munit_assert_uint64(chiaki_takion_video_queue_next_timeout_ms(&s->q, 35234), ==, 2);
	munit_assert_uint64(chiaki_takion_video_queue_next_timeout_ms(&s->q, 36334), ==, 0);
	sim_advance(s, 36334); // woken by the grace, gap skipped
	expect_frame(s, 3, 36334, RES_OK);
	munit_assert_uint64(chiaki_takion_video_queue_next_timeout_ms(&s->q, 36334), ==, UINT64_MAX);
	sim_free(s);

	// legacy: only the reorder timeout wakes the thread
	s = sim_new(&cfg_default);
	mod_last(s);
	sim_start(s, true);
	sim_advance(s, 35234);
	munit_assert_uint64(chiaki_takion_video_queue_next_timeout_ms(&s->q, 35234), ==, 16);
	sim_free(s);
	return MUNIT_OK;
}

// Random loss and reordering: compared with the legacy queue, no frame is decoded later, no frame fails that
// decodes today, frames stay in order and no packet is handed over twice.
static MunitResult test_random_vs_legacy(const MunitParameter params[], void *user)
{
	uint32_t rs = 12345;
	int earlier = 0, rescued = 0, stats_less = 0, stats_more = 0, failed_both = 0;
	for(int it = 0; it < 800; it++)
	{
		bool bursts = it >= 400; // second half: loss runs of 2-8 packets, often over a frame boundary
		Cfg c;
		c.S = 2 + (int)(xorshift(&rs) % 120);
		c.R = 1 + (int)(xorshift(&rs) % 3);
		c.pi0 = (int)(xorshift(&rs) % 65536);
		c.fi0 = (int)(xorshift(&rs) % 65536);
		c.interval = (xorshift(&rs) % 2) ? 33333 : 16667;
		c.spacing = 60 + (int64_t)(xorshift(&rs) % 60);
		c.frames = 6;
		if(xorshift(&rs) % 4 == 0)
			c.interval = (c.S + c.R) * c.spacing + (int64_t)(xorshift(&rs) % 500); // back-to-back frames
		int lossp = (int)(xorshift(&rs) % 40); // per mille

		Sim *s[2];
		for(int m = 0; m < 2; m++)
			s[m] = sim_new(&c);
		// same loss/reorder pattern for both
		int n = 0;
		int burst_left = 0;
		for(int i = 0; i < s[0]->n; i++)
		{
			Arr a = s[0]->arr[i];
			if(burst_left > 0)
			{
				burst_left--;
				continue;
			}
			if((int)(xorshift(&rs) % 1000) < lossp)
			{
				if(bursts && xorshift(&rs) % 2 == 0)
					burst_left = 1 + (int)(xorshift(&rs) % 7);
				continue;
			}
			if(xorshift(&rs) % 50 == 0)
				a.t += (int64_t)(xorshift(&rs) % 4) * c.spacing + (int64_t)(xorshift(&rs) % (uint32_t)c.spacing);
			s[0]->arr[n] = a;
			s[1]->arr[n] = a;
			n++;
		}
		s[0]->n = s[1]->n = n;
		int64_t t_end = 1000 + c.frames * c.interval + 40000;
		for(int m = 0; m < 2; m++)
		{
			sim_start(s[m], m == 0);
			sim_advance(s[m], t_end);
			munit_assert_int(s[m]->old, ==, 0);
			for(int i = 1; i < s[m]->nev; i++)
				munit_assert_true(chiaki_seq_num_16_gt((ChiakiSeqNum16)s[m]->ev[i].frame, (ChiakiSeqNum16)s[m]->ev[i - 1].frame));
			for(int i = 0; i < s[m]->nev; i++)
				if(s[m]->ev[i].result == RES_OK || s[m]->ev[i].result == RES_FEC)
					munit_assert_true(s[m]->ev[i].data_ok);
		}
		for(int i = 0; i < s[0]->nev; i++)
		{
			FlushEv *e0 = &s[0]->ev[i];
			FlushEv *e1 = find_ev(s[1], e0->frame);
			bool ok0 = e0->result == RES_OK || e0->result == RES_FEC;
			bool ok1 = e1 && (e1->result == RES_OK || e1->result == RES_FEC);
			if(ok0)
			{
				if(!ok1)
					munit_errorf("it=%d S=%d R=%d frame %d decodes in legacy mode but not in fec-aware mode", it, c.S, c.R, e0->frame);
				if(e1->t > e0->t)
					munit_errorf("it=%d S=%d R=%d frame %d later: legacy %lld new %lld", it, c.S, c.R, e0->frame,
						(long long)e0->t, (long long)e1->t);
				if(e1->t < e0->t)
					earlier++;
			}
			else if(ok1)
				rescued++;
			else if(e1)
			{
				// failed in both: the failure (corrupt report, IDR request) must not be reported later either
				failed_both++;
				if(e1->t > e0->t)
					munit_errorf("it=%d S=%d R=%d failed frame %d later: legacy %lld new %lld", it, c.S, c.R, e0->frame,
						(long long)e0->t, (long long)e1->t);
			}
		}
		if(s[1]->stats_recv < s[0]->stats_recv)
			stats_less++;
		else if(s[1]->stats_recv > s[0]->stats_recv)
			stats_more++;
		sim_free(s[0]);
		sim_free(s[1]);
	}
	munit_assert_int(earlier, >, 0);
	munit_logf(MUNIT_LOG_INFO, "frames decoded earlier: %d, rescued: %d, failed in both: %d, runs with fewer/more units counted: %d/%d",
		earlier, rescued, failed_both, stats_less, stats_more);
	// reordering here is at most ~0.6 ms, inside Rule B's grace: no delayed packet may be dropped as too old
	munit_assert_int(stats_less, ==, 0);
	return MUNIT_OK;
}

#define TEST(name, fn) { name, fn, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }

MunitTest tests_takion_video_queue[] = {
	TEST("/in_order", test_in_order),
	TEST("/loss_mid_frame", test_loss_mid_frame),
	TEST("/loss_last_unit", test_loss_last_unit),
	TEST("/unrecoverable", test_unrecoverable),
	TEST("/burst_loss", test_burst_loss),
	TEST("/reorder_in_frame", test_reorder_in_frame),
	TEST("/reorder_cross_frame", test_reorder_cross_frame),
	TEST("/seq_wrap", test_seq_wrap),
	TEST("/queue_overflow", test_queue_overflow),
	TEST("/two_holes", test_two_holes),
	TEST("/many_holes", test_many_holes),
	TEST("/duplicate", test_duplicate),
	TEST("/burst_across_frames", test_burst_across_frames),
	TEST("/outage", test_outage),
	TEST("/outage_with_leftovers", test_outage_with_leftovers),
	TEST("/late_packet_dropped", test_late_packet_dropped),
	TEST("/timeout_api", test_timeout_api),
	TEST("/random_vs_legacy", test_random_vs_legacy),
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};

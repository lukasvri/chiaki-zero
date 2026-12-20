// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <munit.h>

#include <chiaki/packetstats.h>

// Push every sequence number in [from, to] (16-bit, wrapping), skipping those for which skip() returns true.
static uint64_t push_range(ChiakiPacketStats *stats, uint32_t from, uint32_t count, bool (*skip)(ChiakiSeqNum16))
{
	uint64_t pushed = 0;
	for(uint32_t i = 0; i < count; i++)
	{
		ChiakiSeqNum16 seq = (ChiakiSeqNum16)(from + i);
		if(skip && skip(seq))
			continue;
		chiaki_packet_stats_push_seq(stats, seq);
		pushed++;
	}
	return pushed;
}

static bool skip_every_tenth(ChiakiSeqNum16 seq)
{
	return seq % 10 == 5;
}

static MunitResult test_wrap(const MunitParameter params[], void *user)
{
	ChiakiPacketStats stats;
	ChiakiErrorCode err = chiaki_packet_stats_init(&stats);
	munit_assert_int(err, ==, CHIAKI_ERR_SUCCESS);

	uint64_t received, lost;

	// 1..65000: seq_max walks up from 0 without loss.
	push_range(&stats, 1, 65000, NULL);
	chiaki_packet_stats_get(&stats, true, &received, &lost);
	munit_assert_uint64(received, ==, 65000);
	munit_assert_uint64(lost, ==, 0);

	// 65001..65535, 0..999: the interval crosses the 65535 -> 0 wrap. Before the fix the uint16 difference was
	// promoted to int and became ~2^64 lost packets (reported to the console as ~74 % loss).
	push_range(&stats, 65001, 1535, NULL);
	chiaki_packet_stats_get(&stats, true, &received, &lost);
	munit_assert_uint64(received, ==, 1535);
	munit_assert_uint64(lost, ==, 0);

	// Duplicates (more packets than the span) are not loss either.
	push_range(&stats, 1000, 100, NULL);
	push_range(&stats, 1000, 100, NULL);
	chiaki_packet_stats_get(&stats, true, &received, &lost);
	munit_assert_uint64(received, ==, 200);
	munit_assert_uint64(lost, ==, 0);

	chiaki_packet_stats_fini(&stats);
	return MUNIT_OK;
}

static MunitResult test_loss(const MunitParameter params[], void *user)
{
	ChiakiPacketStats stats;
	ChiakiErrorCode err = chiaki_packet_stats_init(&stats);
	munit_assert_int(err, ==, CHIAKI_ERR_SUCCESS);

	uint64_t received, lost;

	// 1..1000 with every tenth packet missing: 100 lost.
	uint64_t pushed = push_range(&stats, 1, 1000, skip_every_tenth);
	munit_assert_uint64(pushed, ==, 900);
	chiaki_packet_stats_get(&stats, true, &received, &lost);
	munit_assert_uint64(received, ==, 900);
	munit_assert_uint64(lost, ==, 100);

	// Move close to the wrap without loss, then lose packets across it.
	push_range(&stats, 1001, 64500, NULL); // up to 65500
	chiaki_packet_stats_get(&stats, true, &received, &lost);
	munit_assert_uint64(lost, ==, 0);

	pushed = push_range(&stats, 65501, 1000, skip_every_tenth); // 65501..65535, 0..964
	chiaki_packet_stats_get(&stats, true, &received, &lost);
	munit_assert_uint64(received, ==, pushed);
	munit_assert_uint64(lost, ==, 1000 - pushed);
	munit_assert_uint64(lost, >, 0);
	munit_assert_uint64(lost, <, 1000);

	// Generation counters are added on top.
	chiaki_packet_stats_push_generation(&stats, 7, 3);
	chiaki_packet_stats_get(&stats, false, &received, &lost);
	munit_assert_uint64(received, ==, 7);
	munit_assert_uint64(lost, ==, 3);

	chiaki_packet_stats_fini(&stats);
	return MUNIT_OK;
}

MunitTest tests_packet_stats[] = {
	{
		"/wrap",
		test_wrap,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{
		"/loss",
		test_loss,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};

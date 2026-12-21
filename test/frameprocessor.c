// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <munit.h>

#include <chiaki/frameprocessor.h>

#include "test_log.h"

#include <string.h>

#define UNIT_PAYLOAD 32
#define UNIT_SIZE (2 + UNIT_PAYLOAD)

// One video unit: two bytes of padding length (0) and a payload that names the unit.
static ChiakiErrorCode feed(ChiakiFrameProcessor *fp, bool first, uint16_t index, uint16_t total, uint16_t fec)
{
	uint8_t data[UNIT_SIZE] = { 0 };
	memset(data + 2, index & 0xff, UNIT_PAYLOAD);
	ChiakiTakionAVPacket packet = { 0 };
	packet.is_video = true;
	packet.unit_index = index;
	packet.units_in_frame_total = total;
	packet.units_in_frame_fec = fec;
	packet.data = data;
	packet.data_size = sizeof(data);
	if(first)
	{
		ChiakiErrorCode err = chiaki_frame_processor_alloc_frame(fp, &packet);
		if(err != CHIAKI_ERR_SUCCESS)
		{
			// What the video receiver does: it logs the error and goes on with put_unit and flush.
			chiaki_frame_processor_put_unit(fp, &packet);
			return err;
		}
	}
	return chiaki_frame_processor_put_unit(fp, &packet);
}

static void feed_whole_frame(ChiakiFrameProcessor *fp, uint16_t source)
{
	for(uint16_t i=0; i<source; i++)
		munit_assert_int(feed(fp, i == 0, i, source + 1, 1), ==, CHIAKI_ERR_SUCCESS);
	uint8_t *frame = NULL;
	size_t frame_size = 0;
	munit_assert_int(chiaki_frame_processor_flush(fp, &frame, &frame_size), ==, CHIAKI_FRAME_PROCESSOR_FLUSH_RESULT_SUCCESS);
	munit_assert_size(frame_size, ==, (size_t)source * UNIT_PAYLOAD);
	for(uint16_t i=0; i<source; i++)
	{
		munit_assert_uint8(frame[(size_t)i * UNIT_PAYLOAD], ==, i & 0xff);
		munit_assert_uint8(frame[(size_t)(i + 1) * UNIT_PAYLOAD - 1], ==, i & 0xff);
	}
}

static void assert_rejected_frame_is_harmless(ChiakiFrameProcessor *fp)
{
	// More units than the 11 bit unit index of the protocol can address.
	munit_assert_int(feed(fp, true, 0, 5000, 100), !=, CHIAKI_ERR_SUCCESS);
	munit_assert_int(feed(fp, false, 4999, 5000, 100), !=, CHIAKI_ERR_SUCCESS);
	uint8_t *frame = NULL;
	size_t frame_size = 0;
	munit_assert_int(chiaki_frame_processor_flush(fp, &frame, &frame_size), ==, CHIAKI_FRAME_PROCESSOR_FLUSH_RESULT_FAILED);
	munit_assert_null(frame);

	ChiakiPacketStats stats;
	munit_assert_int(chiaki_packet_stats_init(&stats), ==, CHIAKI_ERR_SUCCESS);
	chiaki_frame_processor_report_packet_stats(fp, &stats);
	uint64_t received, lost;
	chiaki_packet_stats_get(&stats, true, &received, &lost);
	munit_assert_uint64(received, ==, 0);
	munit_assert_uint64(lost, ==, 0);
	chiaki_packet_stats_fini(&stats);
}

// The very first frame is refused: there is no buffer at all yet.
static MunitResult test_oversized_first(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	ChiakiFrameProcessor fp;
	chiaki_frame_processor_init(&fp, get_test_log());
	assert_rejected_frame_is_harmless(&fp);
	feed_whole_frame(&fp, 4);
	chiaki_frame_processor_fini(&fp);
	return MUNIT_OK;
}

// A refused frame after a normal one must not be read out of the normal one's smaller buffers.
static MunitResult test_oversized_later(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	ChiakiFrameProcessor fp;
	chiaki_frame_processor_init(&fp, get_test_log());
	feed_whole_frame(&fp, 4);
	assert_rejected_frame_is_harmless(&fp);
	feed_whole_frame(&fp, 4);
	chiaki_frame_processor_fini(&fp);
	return MUNIT_OK;
}

// Frames that need more than 512 packets (high bitrate at 30 fps, small MTU) are shown.
static MunitResult test_large_frame(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	ChiakiFrameProcessor fp;
	chiaki_frame_processor_init(&fp, get_test_log());
	feed_whole_frame(&fp, 900);
	feed_whole_frame(&fp, 4);
	feed_whole_frame(&fp, 2047);
	chiaki_frame_processor_fini(&fp);
	return MUNIT_OK;
}

// Above 256 units the FEC code cannot rebuild a loss: the frame fails, nothing else happens.
static MunitResult test_large_frame_loss(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	ChiakiFrameProcessor fp;
	chiaki_frame_processor_init(&fp, get_test_log());
	const uint16_t source = 900, fec = 100;
	for(uint16_t i=0; i<source + fec; i++)
	{
		if(i != 7)
			munit_assert_int(feed(&fp, i == 0, i, source + fec, fec), ==, CHIAKI_ERR_SUCCESS);
	}
	uint8_t *frame = NULL;
	size_t frame_size = 0;
	munit_assert_int(chiaki_frame_processor_flush(&fp, &frame, &frame_size), ==, CHIAKI_FRAME_PROCESSOR_FLUSH_RESULT_FEC_FAILED);
	feed_whole_frame(&fp, 4);
	chiaki_frame_processor_fini(&fp);
	return MUNIT_OK;
}

MunitTest tests_frame_processor[] = {
	{ "/oversized_first", test_oversized_first, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/oversized_later", test_oversized_later, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/large_frame", test_large_frame, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/large_frame_loss", test_large_frame_loss, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};

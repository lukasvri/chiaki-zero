// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <munit.h>
#include <chiaki/config.h>
#include <chiaki/common.h>
#include <chiaki/launchspec.h>

extern MunitTest tests_seq_num[];
extern MunitTest tests_key_state[];
extern MunitTest tests_feedback[];
extern MunitTest tests_reorder_queue[];
extern MunitTest tests_http[];
extern MunitTest tests_base64[];
extern MunitTest tests_rpcrypt[];
extern MunitTest tests_gkcrypt[];
extern MunitTest tests_takion[];
extern MunitTest tests_takion_video_queue[];
extern MunitTest tests_fec[];
extern MunitTest tests_regist[];
extern MunitTest tests_packet_stats[];
extern MunitTest tests_launchspec[];
extern MunitTest tests_senkusha[];
extern MunitTest tests_frame_processor[];
extern MunitTest tests_session[];
extern MunitTest tests_ctrl[];
extern MunitTest tests_rudp[];
extern MunitTest tests_log[];
extern MunitTest tests_discovery[];
#ifndef CHIAKI_LIB_ENABLE_MBEDTLS
extern MunitTest tests_aia[];
#endif
extern MunitTest tests_bitstream[];
extern MunitTest tests_holepunch[];
extern MunitTest tests_stream_connection[];
extern MunitTest tests_thread[];
#if CHIAKI_LIB_ENABLE_FFMPEG_DECODER
extern MunitTest tests_ffmpegdecoder[];
#endif

static MunitSuite suites[] = {
	{
		"/frame_processor",
		tests_frame_processor,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
	{
		"/session",
		tests_session,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
	{
		"/ctrl",
		tests_ctrl,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
	{
		"/rudp",
		tests_rudp,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
	{
		"/log",
		tests_log,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
	{
		"/seq_num",
		tests_seq_num,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
	{
		"/key_state",
		tests_key_state,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
	{
		"/feedback",
		tests_feedback,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
	{
		"/reorder_queue",
		tests_reorder_queue,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
	{
		"/http",
		tests_http,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
	{
		"/base64",
		tests_base64,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
	{
		"/rpcrypt",
		tests_rpcrypt,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
	{
		"/gkcrypt",
		tests_gkcrypt,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
	{
		"/takion",
		tests_takion,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
	{
		"/takion_video_queue",
		tests_takion_video_queue,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
	{
		"/fec",
		tests_fec,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
	{
		"/regist",
		tests_regist,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
	{
		"/packet_stats",
		tests_packet_stats,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
	{
		"/launchspec",
		tests_launchspec,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
	{
		"/senkusha",
		tests_senkusha,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
#ifndef CHIAKI_LIB_ENABLE_MBEDTLS
	{
		"/aia",
		tests_aia,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
#endif
	{
		"/bitstream",
		tests_bitstream,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
	{
		"/holepunch",
		tests_holepunch,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
	{
		"/discovery",
		tests_discovery,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
	{
		"/stream_connection",
		tests_stream_connection,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
	{
		"/thread",
		tests_thread,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
#if CHIAKI_LIB_ENABLE_FFMPEG_DECODER
	{
		"/ffmpegdecoder",
		tests_ffmpegdecoder,
		NULL,
		1,
		MUNIT_SUITE_OPTION_NONE
	},
#endif
	{ NULL, NULL, NULL, 0, MUNIT_SUITE_OPTION_NONE }
};

static const MunitSuite suite_main = {
	"/chiaki",
	NULL,
	suites,
	1,
	MUNIT_SUITE_OPTION_NONE
};

int main(int argc, char *argv[])
{
	// Windows sockets
	if(chiaki_lib_init() != CHIAKI_ERR_SUCCESS)
		return 1;
	// A file that is not there, or Windows reads the experiments of the person at the PC from %APPDATA%
	chiaki_exp_set_file(CHIAKI_LIB_SOURCE_DIR "/no-experiments.txt");
	return munit_suite_main(&suite_main, NULL, argc, argv);
}

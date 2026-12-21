// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <munit.h>

#include "test_log.h"

// stream_connection_send_big() is static.
#include "../lib/src/streamconnection.c"

#include <stdlib.h>
#include <string.h>

// Minimal strict JSON validator (objects, arrays, strings, numbers, true/false/null), enough to prove that
// chiaki_launchspec_format produces a document the console can parse.
static const char *json_ws(const char *p)
{
	while(*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
		p++;
	return p;
}

static const char *json_value(const char *p, int depth);

static const char *json_string(const char *p)
{
	if(*p != '"')
		return NULL;
	p++;
	while(*p && *p != '"')
	{
		if((unsigned char)*p < 0x20)
			return NULL;
		if(*p == '\\')
		{
			p++;
			if(!*p || !strchr("\"\\/bfnrtu", *p))
				return NULL;
		}
		p++;
	}
	return *p == '"' ? p + 1 : NULL;
}

static const char *json_number(const char *p)
{
	const char *start = p;
	if(*p == '-')
		p++;
	if(*p < '0' || *p > '9')
		return NULL;
	if(*p == '0')
		p++;
	else
		while(*p >= '0' && *p <= '9')
			p++;
	if(*p == '.')
	{
		p++;
		if(*p < '0' || *p > '9')
			return NULL;
		while(*p >= '0' && *p <= '9')
			p++;
	}
	if(*p == 'e' || *p == 'E')
	{
		p++;
		if(*p == '+' || *p == '-')
			p++;
		if(*p < '0' || *p > '9')
			return NULL;
		while(*p >= '0' && *p <= '9')
			p++;
	}
	return p > start ? p : NULL;
}

static const char *json_value(const char *p, int depth)
{
	if(depth > 32)
		return NULL;
	p = json_ws(p);
	if(*p == '{' || *p == '[')
	{
		char close = *p == '{' ? '}' : ']';
		bool object = *p == '{';
		p = json_ws(p + 1);
		if(*p == close)
			return p + 1;
		while(true)
		{
			if(object)
			{
				p = json_string(json_ws(p));
				if(!p)
					return NULL;
				p = json_ws(p);
				if(*p != ':')
					return NULL;
				p++;
			}
			p = json_value(p, depth + 1);
			if(!p)
				return NULL;
			p = json_ws(p);
			if(*p == ',')
			{
				p++;
				continue;
			}
			return *p == close ? p + 1 : NULL;
		}
	}
	if(*p == '"')
		return json_string(p);
	if(!strncmp(p, "true", 4))
		return p + 4;
	if(!strncmp(p, "false", 5))
		return p + 5;
	if(!strncmp(p, "null", 4))
		return p + 4;
	return json_number(p);
}

static bool json_valid(const char *s)
{
	const char *end = json_value(s, 0);
	return end && !*json_ws(end);
}

static const char *exp_names[] = {
	"CHIAKI_EXP_MIN_BW", "CHIAKI_EXP_RTT", "CHIAKI_EXP_BW_LOSS", "CHIAKI_EXP_ENC_PROFILE", "CHIAKI_EXP_ADAPTIVE",
	"CHIAKI_EXP_MIN_FPS", "CHIAKI_EXP_MAX_FPS", "CHIAKI_EXP_WIDTH", "CHIAKI_EXP_HEIGHT", "CHIAKI_EXP_RES_LIST",
	"CHIAKI_EXP_RES_LIST_SCORE2"
};

static void clear_exps(void)
{
	for(size_t i = 0; i < sizeof(exp_names) / sizeof(exp_names[0]); i++)
		chiaki_exp_set(exp_names[i], NULL);
}

// The default checks need the stock values, so an experiment set in the environment makes them meaningless.
static bool exps_in_env(void)
{
	for(size_t i = 0; i < sizeof(exp_names) / sizeof(exp_names[0]); i++)
	{
		const char *v = getenv(exp_names[i]);
		if(v && *v)
			return true;
	}
	return false;
}

static uint8_t handshake_key[CHIAKI_HANDSHAKE_KEY_SIZE] = {
	0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff
};

static void spec_init(ChiakiLaunchSpec *spec, ChiakiTarget target, ChiakiCodec codec)
{
	memset(spec, 0, sizeof(*spec));
	spec->target = target;
	spec->mtu = 1454;
	spec->rtt = 20;
	spec->handshake_key = handshake_key;
	spec->width = 1920;
	spec->height = 1080;
	spec->max_fps = 60;
	spec->codec = codec;
	spec->bw_kbps_sent = 15000;
}

static void format_ok(ChiakiLaunchSpec *spec, char *buf, size_t buf_size)
{
	int written = chiaki_launchspec_format(buf, buf_size, spec);
	munit_assert_int(written, >, 0);
	munit_assert_size((size_t)written, ==, strlen(buf));
	if(!json_valid(buf))
		munit_errorf("launchspec is not valid JSON: %s", buf);
}

#define assert_contains(haystack, needle) do { \
		if(!strstr((haystack), (needle))) \
			munit_errorf("expected %s in %s", (needle), (haystack)); \
	} while(0)

#define assert_not_contains(haystack, needle) do { \
		if(strstr((haystack), (needle))) \
			munit_errorf("did not expect %s in %s", (needle), (haystack)); \
	} while(0)

static MunitResult test_default_ps5(const MunitParameter params[], void *user)
{
	if(exps_in_env())
		return MUNIT_SKIP;
	clear_exps();
	ChiakiLaunchSpec spec;
	spec_init(&spec, CHIAKI_TARGET_PS5_1, CHIAKI_CODEC_H265);
	char buf[2048];
	format_ok(&spec, buf, sizeof(buf));

	assert_contains(buf, "\"streamResolutions\":[{\"resolution\":{\"width\":1920,\"height\":1080},\"maxFps\":60,\"score\":10}]");
	assert_contains(buf, "\"network\":{\"bwKbpsSent\":15000,\"bwLoss\":0.001000,\"mtu\":1454,\"rtt\":20,\"ports\":[53,2053]}");
	assert_contains(buf, "\"minFps\":30,\"minBandwidth\":0,");
	assert_contains(buf, "\"videoEncoderProfile\":\"hw4.1\"");
	assert_contains(buf, "\"adaptiveStreamMode\": \"resize\"");
	assert_contains(buf, "\"videoCodec\":\"hevc\",");
	assert_contains(buf, "\"dynamicRange\":\"SDR\",");
	assert_contains(buf, "\"handshakeKey\":\"ABEiM0RVZneImaq7zN3u/w==\"}");
	return MUNIT_OK;
}

static MunitResult test_default_ps4(const MunitParameter params[], void *user)
{
	if(exps_in_env())
		return MUNIT_SKIP;
	clear_exps();
	ChiakiLaunchSpec spec;
	spec_init(&spec, CHIAKI_TARGET_PS4_10, CHIAKI_CODEC_H264);
	char buf[2048];
	format_ok(&spec, buf, sizeof(buf));

	assert_contains(buf, "\"minBandwidth\":0,");
	assert_contains(buf, "\"bwLoss\":0.001000,");
	assert_not_contains(buf, "adaptiveStreamMode");
	assert_not_contains(buf, "videoCodec");
	assert_not_contains(buf, "dynamicRange");

	// Too small a buffer fails cleanly.
	munit_assert_int(chiaki_launchspec_format(buf, 64, &spec), ==, -1);
	return MUNIT_OK;
}

static MunitResult test_bw_loss(const MunitParameter params[], void *user)
{
	if(exps_in_env())
		return MUNIT_SKIP;
	clear_exps();
	ChiakiLaunchSpec spec;
	spec_init(&spec, CHIAKI_TARGET_PS5_1, CHIAKI_CODEC_H264);
	char buf[2048];

	static const struct { const char *in; const char *out; } cases[] = {
		{ "0.01", "\"bwLoss\":0.010000," },
		{ ".5", "\"bwLoss\":0.500000," },
		{ "1", "\"bwLoss\":1.000000," },
		{ "0", "\"bwLoss\":0.000000," },
		{ "0.0000001", "\"bwLoss\":0.000000," },
		{ "abc", "\"bwLoss\":0.001000," },
		{ "0.01,\"x\":1", "\"bwLoss\":0.001000," },
		{ "1.5", "\"bwLoss\":0.001000," },
		{ "2", "\"bwLoss\":0.001000," },
		{ "-0.1", "\"bwLoss\":0.001000," },
		{ "0.1x", "\"bwLoss\":0.001000," },
		{ "1e-3", "\"bwLoss\":0.001000," },
		{ "nan", "\"bwLoss\":0.001000," },
		{ ".", "\"bwLoss\":0.001000," },
	};
	for(size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
	{
		chiaki_exp_set("CHIAKI_EXP_BW_LOSS", cases[i].in);
		format_ok(&spec, buf, sizeof(buf));
		assert_contains(buf, cases[i].out);
	}
	clear_exps();
	return MUNIT_OK;
}

static MunitResult test_exp_uint(const MunitParameter params[], void *user)
{
	if(exps_in_env())
		return MUNIT_SKIP;
	clear_exps();
	ChiakiLaunchSpec spec;
	spec_init(&spec, CHIAKI_TARGET_PS5_1, CHIAKI_CODEC_H264);
	char buf[2048];

	static const struct { const char *in; const char *out; } min_bw_cases[] = {
		{ "12000", "\"minBandwidth\":12000," },
		{ "-1", "\"minBandwidth\":0," },
		{ "5x", "\"minBandwidth\":0," },
		{ "abc", "\"minBandwidth\":0," },
		{ "4294967296", "\"minBandwidth\":0," },
		{ "99999999999999999999999", "\"minBandwidth\":0," },
		{ "4294967295", "\"minBandwidth\":4294967295," },
	};
	for(size_t i = 0; i < sizeof(min_bw_cases) / sizeof(min_bw_cases[0]); i++)
	{
		chiaki_exp_set("CHIAKI_EXP_MIN_BW", min_bw_cases[i].in);
		format_ok(&spec, buf, sizeof(buf));
		assert_contains(buf, min_bw_cases[i].out);
	}

	// A rejected value falls back to the launch spec's own value, not to 0.
	chiaki_exp_set("CHIAKI_EXP_RTT", "-5");
	format_ok(&spec, buf, sizeof(buf));
	assert_contains(buf, "\"rtt\":20,");
	chiaki_exp_set("CHIAKI_EXP_RTT", "35");
	format_ok(&spec, buf, sizeof(buf));
	assert_contains(buf, "\"rtt\":35,");

	// Strings with JSON metacharacters are not passed through.
	chiaki_exp_set("CHIAKI_EXP_ENC_PROFILE", "hw5.1\",\"x");
	format_ok(&spec, buf, sizeof(buf));
	assert_contains(buf, "\"videoEncoderProfile\":\"hw4.1\"");

	clear_exps();
	format_ok(&spec, buf, sizeof(buf));
	assert_contains(buf, "\"minBandwidth\":0,");
	assert_contains(buf, "\"rtt\":20,");
	return MUNIT_OK;
}

static MunitResult test_exp_table(const MunitParameter params[], void *user)
{
	const char *key = "CHIAKI_TEST_EXP_TABLE_KEY";
	if(getenv(key))
		return MUNIT_SKIP;
	munit_assert_null(chiaki_exp_get(key));

	chiaki_exp_set(key, "abc");
	const char *p1 = chiaki_exp_get(key);
	munit_assert_not_null(p1);
	munit_assert_string_equal(p1, "abc");

	// Setting the same value again keeps the pointer and its contents.
	chiaki_exp_set(key, "abc");
	munit_assert_ptr_equal(chiaki_exp_get(key), p1);
	munit_assert_string_equal(p1, "abc");

	// Clearing makes it unset; setting it again reuses the slot of the same key.
	chiaki_exp_set(key, NULL);
	munit_assert_null(chiaki_exp_get(key));
	chiaki_exp_set(key, "def");
	munit_assert_ptr_equal(chiaki_exp_get(key), p1);
	munit_assert_string_equal(p1, "def");

	chiaki_exp_set(key, "");
	munit_assert_null(chiaki_exp_get(key));

	// Names that do not fit are ignored instead of truncated.
	const char *long_key = "CHIAKI_TEST_EXP_A_NAME_THAT_IS_TOO_LONG";
	if(!getenv(long_key))
	{
		chiaki_exp_set(long_key, "1");
		munit_assert_null(chiaki_exp_get(long_key));
	}
	return MUNIT_OK;
}

// The launch spec is logged when it is sent, without the key at its end.
static MunitResult test_log_has_no_key(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	CollectedLog log;
	collected_log_init(&log);
	ChiakiConnectInfo info;
	memset(&info, 0, sizeof(info));
	info.ps5 = true;
	info.host = "127.0.0.1";
	ChiakiSession *session = calloc(1, sizeof(ChiakiSession));
	munit_assert_not_null(session);
	munit_assert_int(chiaki_session_init(session, &info, &log.log), ==, CHIAKI_ERR_SUCCESS);
	memcpy(session->handshake_key, handshake_key, sizeof(handshake_key));
	munit_assert_int(chiaki_ecdh_init(&session->ecdh), ==, CHIAKI_ERR_SUCCESS);
	session->mtu_in = session->mtu_out = 1454;

	// Enough of a Takion connection to refuse the message.
	ChiakiTakion *takion = &session->stream_connection.takion;
	takion->log = &log.log;
	takion->sock = CHIAKI_INVALID_SOCKET;
	chiaki_mutex_init(&takion->gkcrypt_local_mutex, true);
	chiaki_mutex_init(&takion->seq_num_local_mutex, false);
	munit_assert_int(stream_connection_send_big(&session->stream_connection), !=, CHIAKI_ERR_SUCCESS);

	munit_assert_not_null(strstr(log.text, "LaunchSpec: {"));
	munit_assert_not_null(strstr(log.text, "\"network\""));
	munit_assert_false(collected_log_reveals(&log, handshake_key, sizeof(handshake_key)));
	munit_assert_false(collected_log_reveals(&log, "ABEiM0RVZneImaq7zN3u/w", 22));

	chiaki_mutex_fini(&takion->seq_num_local_mutex);
	chiaki_mutex_fini(&takion->gkcrypt_local_mutex);
	chiaki_ecdh_fini(&session->ecdh);
	chiaki_session_fini(session);
	free(session);
	collected_log_fini(&log);
	return MUNIT_OK;
}

MunitTest tests_launchspec[] = {
	{
		"/default_ps5",
		test_default_ps5,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{
		"/default_ps4",
		test_default_ps4,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{
		"/bw_loss",
		test_bw_loss,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{
		"/exp_uint",
		test_exp_uint,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{
		"/exp_table",
		test_exp_table,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{
		"/log_has_no_key",
		test_log_has_no_key,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};

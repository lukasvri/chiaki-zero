// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

/*
 * What must never get into a log, and that the rest is still there to find a fault with.
 */

#include <munit.h>

#include "test_log.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ASSERT_HIDDEN(log, secret) munit_assert_false(collected_log_reveals(&(log), (secret), strlen(secret)))
#define ASSERT_SHOWN(log, text_part) munit_assert_not_null(strstr((log).text, (text_part)))

// Cut off after every byte: what is left must be read only up to there and reveal nothing either.
#define FOR_EVERY_LENGTH(size, text) for(size_t size = strlen(text); size > 0; size--)

static MunitResult test_http(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	static const char request[] =
		"GET /sie/ps5/rp/sess/init HTTP/1.1\r\n"
		"Host: 192.168.1.20:9295\r\n"
		"User-Agent: remoteplay Windows\r\n"
		"rp-registkey: 5ec2e7a9\r\n"
		"Rp-Version: 1.0\r\n"
		"RP-Auth:c2VjcmV0IGF1dGg=\r\n"
		"RP-New: whatever-this-is\r\n"
		"\r\n";
	CollectedLog log;
	collected_log_init(&log);
	chiaki_log_http(&log.log, CHIAKI_LOG_VERBOSE, request, strlen(request));
	ASSERT_SHOWN(log, "GET /sie/ps5/rp/sess/init HTTP/1.1");
	ASSERT_SHOWN(log, "User-Agent: remoteplay Windows");
	ASSERT_SHOWN(log, "Rp-Version: 1.0");
	ASSERT_SHOWN(log, "rp-registkey: <redacted, 8 chars>");
	ASSERT_SHOWN(log, "RP-Auth: <redacted, 16 chars>");
	ASSERT_SHOWN(log, "RP-New: <redacted, 16 chars>");
	ASSERT_HIDDEN(log, "192.168.1.20");
	ASSERT_HIDDEN(log, "5ec2e7a9");
	ASSERT_HIDDEN(log, "c2VjcmV0IGF1dGg=");
	ASSERT_HIDDEN(log, "whatever-this-is");
	collected_log_fini(&log);

	static const char response[] = "HTTP/1.1 403 Forbidden\r\nRP-Application-Reason: 80108b09\r\nRP-Nonce: AQIDBAUG\r\n\r\n";
	collected_log_init(&log);
	chiaki_log_http(&log.log, CHIAKI_LOG_VERBOSE, response, strlen(response));
	ASSERT_SHOWN(log, "HTTP/1.1 403 Forbidden");
	ASSERT_SHOWN(log, "RP-Application-Reason: 80108b09");
	ASSERT_HIDDEN(log, "AQIDBAUG");
	collected_log_fini(&log);
	return MUNIT_OK;
}

// The decrypted answer to a registration, and what it looks like after a wrong PIN
static MunitResult test_http_regist_payload(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	static const char payload[] =
		"AP-Key: wifi-password\r\n"
		"PS5-Mac: 0123456789ab\r\n"
		"PS5-RegistKey: 3565633265376139\r\n"
		"RP-KeyType: 2\r\n"
		"RP-Key: 00112233445566778899aabbccddeeff\r\n";
	CollectedLog log;
	collected_log_init(&log);
	FOR_EVERY_LENGTH(size, payload)
	{
		char *cut = malloc(size); // no terminator, so that reading past it is found
		memcpy(cut, payload, size);
		chiaki_log_http(&log.log, CHIAKI_LOG_VERBOSE, cut, size);
		free(cut);
	}
	ASSERT_SHOWN(log, "RP-KeyType: 2");
	ASSERT_SHOWN(log, "PS5-RegistKey: <redacted, 16 chars>");
	ASSERT_HIDDEN(log, "wifi");
	ASSERT_HIDDEN(log, "0123");
	ASSERT_HIDDEN(log, "3565");
	ASSERT_HIDDEN(log, "0011");
	collected_log_fini(&log);

	collected_log_init(&log);
	static const char garbage[] = "\x01\x02key: secret1\n%s%n secret2\nsecret3";
	chiaki_log_http(&log.log, CHIAKI_LOG_VERBOSE, garbage, strlen(garbage));
	chiaki_log_http(&log.log, CHIAKI_LOG_VERBOSE, NULL, 0);
	ASSERT_HIDDEN(log, "secret");
	ASSERT_SHOWN(log, "bytes>");
	collected_log_fini(&log);
	return MUNIT_OK;
}

static MunitResult test_json(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	static const char json[] =
		"{ \"dataType\": \"psn:sessionManager:created\", \"data1\": \"SECRETdata1\", \"count\": 9999123, \"ok\": true,\n"
		"  \"platform\":\"PS5\", \"accountId\": 1234567890123, \"natType\" : 2, \"list\": [\"SECRETlist\", {\"port\": 9303, \"addr\": \"10.0.0.7\"}],\n"
		"  \"url\": \"https:\\/\\/SECRETurl\", \"tail\": \"SECRET\\\\\", \"skey\": \"SECRET\\\"SECRET\", \"reqId\": 77,\n"
		"  \"type\": \"%s%n\" }";
	CollectedLog log;
	collected_log_init(&log);
	chiaki_log_json(&log.log, CHIAKI_LOG_VERBOSE, "Received %s:", json, strlen(json));
	ASSERT_SHOWN(log, "Received %s: {");
	ASSERT_SHOWN(log, "\"dataType\": \"psn:sessionManager:created\"");
	ASSERT_SHOWN(log, "\"data1\": \"<11 chars>\"");
	ASSERT_SHOWN(log, "\"count\": <7 chars>"); // not known to be harmless
	ASSERT_SHOWN(log, "\"ok\": true");
	ASSERT_SHOWN(log, "\"platform\":\"PS5\"");
	ASSERT_SHOWN(log, "\"natType\" : 2");
	ASSERT_SHOWN(log, "\"port\": 9303");
	ASSERT_SHOWN(log, "\"reqId\": 77"); // still in step after the escaped quote and backslash
	ASSERT_SHOWN(log, "\"type\": \"%s%n\"");
	ASSERT_HIDDEN(log, "SECRET");
	ASSERT_HIDDEN(log, "1234567890123");
	ASSERT_HIDDEN(log, "10.0.0.7");
	collected_log_fini(&log);

	collected_log_init(&log);
	static const char page[] = "<html>SECRET \"type\":\"SECRET\"</html>";
	chiaki_log_json(&log.log, CHIAKI_LOG_VERBOSE, "Response Body:", page, strlen(page));
	chiaki_log_json(&log.log, CHIAKI_LOG_VERBOSE, "Response Body:", NULL, 0);
	ASSERT_HIDDEN(log, "SECRET");
	collected_log_fini(&log);
	return MUNIT_OK;
}

// As PSN sends it: the message is escaped in a string, twice for a PS4, and localPeerAddr has no value.
// The WebSocket also delivers it in pieces, so every start and every end of it has to be safe.
static MunitResult test_json_nested(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	static const char *const messages[] = {
		"{\"payload\":\"ver=1.0, type=text, body={\\\"action\\\":\\\"OFFER\\\",\\\"reqId\\\":1,\\\"connRequest\\\":{\\\"sid\\\":17,"
			"\\\"skey\\\":\\\"SECRETskey==\\\",\\\"natType\\\":3,\\\"localPeerAddr\\\":,\\\"localHashedId\\\":\\\"SECREThash=\\\"}}\","
			"\"to\":[{\"accountId\":\"SECRETid\",\"platform\":\"PS5\"}]}",
		"{\"initialParams\":\"{\\\"data\\\":\\\"{\\\\\\\"data1\\\\\\\":\\\\\\\"SECRETdata1\\\\\\\",\\\\\\\"roomId\\\\\\\":0,"
			"\\\\\\\"sessionId\\\\\\\":\\\\\\\"SECRETsession\\\\\\\"}\\\"}\",\"platform\":\"PS4\"}"
	};
	CollectedLog log;
	collected_log_init(&log);
	chiaki_log_json(&log.log, CHIAKI_LOG_VERBOSE, "Message:", messages[0], strlen(messages[0]));
	ASSERT_SHOWN(log, "\\\"action\\\":\\\"OFFER\\\"");
	ASSERT_SHOWN(log, "\\\"skey\\\":\\\"<12 chars>\\\"");
	ASSERT_SHOWN(log, "\\\"natType\\\":3");
	ASSERT_SHOWN(log, "\\\"localPeerAddr\\\":,");
	ASSERT_SHOWN(log, "\"platform\":\"PS5\"");
	chiaki_log_json(&log.log, CHIAKI_LOG_VERBOSE, "Message:", messages[1], strlen(messages[1]));
	ASSERT_SHOWN(log, "\\\\\\\"roomId\\\\\\\":0");
	ASSERT_SHOWN(log, "\\\\\\\"data1\\\\\\\":\\\\\\\"<11 chars>\\\\\\\"");
	ASSERT_SHOWN(log, "\"platform\":\"PS4\"");
	ASSERT_HIDDEN(log, "SECRET");
	collected_log_fini(&log);

	collected_log_init(&log);
	for(size_t m = 0; m < 2; m++)
	{
		const size_t length = strlen(messages[m]);
		for(size_t start = 0; start < length; start++)
		{
			chiaki_log_json(&log.log, CHIAKI_LOG_VERBOSE, "Piece:", messages[m] + start, length - start);
			chiaki_log_json(&log.log, CHIAKI_LOG_VERBOSE, "Piece:", messages[m], start);
		}
	}
	ASSERT_HIDDEN(log, "SECRET"); // every secret starts with it
	ASSERT_HIDDEN(log, "skey=");
	ASSERT_HIDDEN(log, "hash=");
	ASSERT_HIDDEN(log, "Tdata1");
	ASSERT_HIDDEN(log, "Tsession");
	ASSERT_HIDDEN(log, "Tid");
	collected_log_fini(&log);
	return MUNIT_OK;
}

/** Copies a source file without comments, line breaks and the contents of strings, so that a call is found as one text. */
static char *read_code(const char *path)
{
	FILE *file = fopen(path, "rb");
	if(!file)
		munit_errorf("cannot open %s", path);
	fseek(file, 0, SEEK_END);
	const size_t size = (size_t)ftell(file);
	rewind(file);
	char *code = calloc(1, size + 1);
	munit_assert_not_null(code);
	munit_assert_size(fread(code, 1, size, file), ==, size);
	fclose(file);

	char *out = code;
	for(const char *cur = code; *cur;)
	{
		if(cur[0] == '/' && cur[1] == '/')
			cur += strcspn(cur, "\n");
		else if(cur[0] == '/' && cur[1] == '*')
		{
			const char *end = strstr(cur + 2, "*/");
			cur = end ? end + 2 : cur + strlen(cur);
		}
		else if(*cur == '"' || *cur == '\'')
		{
			const char quote = *cur++;
			while(*cur && *cur != quote)
				cur += cur[0] == '\\' && cur[1] ? 2 : 1;
			if(*cur)
				cur++;
			*out++ = quote;
			*out++ = quote;
		}
		else if(isspace((unsigned char)*cur))
		{
			cur += strspn(cur, " \t\r\n");
			*out++ = ' ';
		}
		else
			*out++ = *cur++;
	}
	*out = '\0';
	return code;
}

static bool contains_word(const char *text, size_t size, const char *word)
{
	const size_t word_size = strlen(word);
	for(size_t i = 0; i + word_size <= size; i++)
	{
		if(memcmp(text + i, word, word_size) == 0
			&& (i == 0 || !(isalnum((unsigned char)text[i - 1]) || text[i - 1] == '_'))
			&& (i + word_size == size || !(isalnum((unsigned char)text[i + word_size]) || text[i + word_size] == '_')))
			return true;
	}
	return false;
}

// Every hexdump in the library, because nothing can be taken out of one afterwards. Add one only when what it dumps
// can never hold a key, a token, an id or typed text; for HTTP and JSON there are chiaki_log_http and chiaki_log_json.
static const struct { const char *file; const char *data; } hexdumps_allowed[] = {
	{ "ctrl.c", "payload, payload_size" }, // only for the types in ctrl_message_payload_loggable
	{ "frameprocessor.c", "buf_ptr, 0x50" },
	{ "frameprocessor.c", "frame_processor->frame_buf + i*frame_processor->buf_size_per_unit, 0x50" },
	{ "regist.c", "buf, n" }, // the answer to the search
	{ "streamconnection.c", "buf, buf_size" }, // pad info: lights and rumble
	{ "streamconnection.c", "audio_header, audio_header_buf.size" },
	{ "takion.c", "buf, buf_size" }, // still open, see docs/fork/ARCHITECTURE.md
	{ "takion.c", "entry->packet_buf, entry->packet_size" },
	{ "takion.c", "mac, sizeof(mac)" },
	{ "takion.c", "mac_expected, sizeof(mac_expected)" },
	{ "holepunch.c", "request_id[responses], 5" },
	{ "holepunch.c", "response_buf + 0x4b, 5" },
	{ "holepunch.c", "response_buf + 0x44, 88 - 0x44" },
	{ "holepunch.c", "req + 0x44, 88 - 0x44" }
};

// What holds PSN messages in holepunch.c: only its length may be in a printf-like line
static const char *const holepunch_messages[] = {
	"json_object_to_json_string", "json_object_to_json_string_ext", "json_str", "json", "fixed_json", "buf", "data",
	"envelope_buf", "msg_buf", "payload_str", "session_create_json", "skey_str", "local_hashed_id_str", "custom_data1"
};

static size_t check_source(const char *dir, const char *name)
{
	char path[1024];
	snprintf(path, sizeof(path), "%s/%s", dir, name);
	char *code = read_code(path);
	size_t calls = 0;

	for(const char *call = strstr(code, "chiaki_log_hexdump"); call; call = strstr(call + 1, "chiaki_log_hexdump"))
	{
		const size_t size = strcspn(call, ";");
		const char *data = memchr(call, ',', size); // after the log
		data = data ? memchr(data + 1, ',', size - (data + 1 - call)) : NULL; // after the level
		munit_assert_not_null(data);
		data += 2;
		const size_t data_size = size - (data - call) - 1; // without the bracket
		bool allowed = false;
		for(size_t i = 0; i < sizeof(hexdumps_allowed) / sizeof(hexdumps_allowed[0]); i++)
		{
			if(strcmp(name, hexdumps_allowed[i].file) == 0 && strlen(hexdumps_allowed[i].data) == data_size
				&& memcmp(data, hexdumps_allowed[i].data, data_size) == 0)
				allowed = true;
		}
		if(!allowed)
			munit_errorf("%s has a hexdump that is not on the list: %.*s", name, (int)size, call);
		calls++;
	}

	if(strcmp(name, "holepunch.c") == 0)
	{
		for(const char *call = strstr(code, "CHIAKI_LOG"); call; call = strstr(call + 1, "CHIAKI_LOG"))
		{
			if(!call[10] || call[11] != '(') // a level, not a call
				continue;
			const size_t size = strcspn(call, ";");
			char *args = calloc(1, size + 1);
			munit_assert_not_null(args);
			memcpy(args, call, size);
			for(char *length = strstr(args, "strlen("); length; length = strstr(length + 1, "strlen("))
				memset(length + 7, ' ', strcspn(length + 7, ")"));
			for(size_t i = 0; i < sizeof(holepunch_messages) / sizeof(holepunch_messages[0]); i++)
			{
				if(contains_word(args, size, holepunch_messages[i]))
					munit_errorf("%s logs a PSN message without chiaki_log_json: %.*s", name, (int)size, call);
			}
			free(args);
			calls++;
		}
	}
	free(code);
	return calls;
}

// The parts of the library no test can reach without PSN or a console: nobody goes back to logging everything there.
static MunitResult test_sources(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	static const char *const dirs[] = { CHIAKI_LIB_SOURCE_DIR, CHIAKI_LIB_SOURCE_DIR "/remote" };
	size_t calls = 0;
	for(size_t i = 0; i < 2; i++)
	{
		DIR *dir = opendir(dirs[i]);
		if(!dir)
			munit_errorf("cannot open %s", dirs[i]);
		for(struct dirent *entry = readdir(dir); entry; entry = readdir(dir))
		{
			const size_t size = strlen(entry->d_name);
			if(size > 2 && strcmp(entry->d_name + size - 2, ".c") == 0 && strcmp(entry->d_name, "log.c") != 0)
				calls += check_source(dirs[i], entry->d_name);
		}
		closedir(dir);
	}
	munit_assert_size(calls, >, 100); // it did find the calls
	return MUNIT_OK;
}

MunitTest tests_log[] = {
	{ "/http", test_http, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/http_regist_payload", test_http_regist_payload, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/json", test_json, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/json_nested", test_json_nested, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/sources", test_sources, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};

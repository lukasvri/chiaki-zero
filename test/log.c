// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

/*
 * What must never get into a log, and that the rest is still there to find a fault with.
 */

#include <munit.h>

#include "test_log.h"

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

MunitTest tests_log[] = {
	{ "/http", test_http, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/http_regist_payload", test_http_regist_payload, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/json", test_json, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/json_nested", test_json_nested, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};

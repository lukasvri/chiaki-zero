// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <munit.h>

#include "test_log.h"

// check_candidates() is static.
#include "../lib/src/remote/holepunch.c"

#include <string.h>

/**
 * Fill the part of the stack the next call will use with a non-zero pattern,
 * so that reading an uninitialized local cannot pass by luck on a zeroed stack.
 */
#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
static void dirty_stack(void)
{
	volatile uint8_t buf[64 * 1024];
	memset((void *)buf, 0xff, sizeof(buf));
}

/**
 * The console can offer only candidates this client cannot send to: its LAN
 * address while a firewall blocks private ranges (sendto fails with EPERM), or
 * a console still waking up that knows no public address yet. Every sendto then
 * fails and check_candidates must return an error, not crash.
 */
static MunitResult test_check_candidates_all_sends_fail(const MunitParameter params[], void *user)
{
	(void)params;
	(void)user;

#ifdef _WIN32
	// The unit test runner does not initialize Winsock.
	return MUNIT_SKIP;
#else
	Session session;
	memset(&session, 0, sizeof(session));
	session.log = get_test_log();
	session.stun_random_allocation = false;
	session.ipv6_sock = CHIAKI_INVALID_SOCKET;
	session.ipv4_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	munit_assert_false(CHIAKI_SOCKET_IS_INVALID(session.ipv4_sock));

	Candidate local_candidates[2];
	memset(local_candidates, 0, sizeof(local_candidates));

	// Sending to the limited broadcast address without SO_BROADCAST fails on
	// every platform, so the request to this candidate is never sent.
	Candidate unreachable;
	memset(&unreachable, 0, sizeof(unreachable));
	unreachable.type = CANDIDATE_TYPE_LOCAL;
	strcpy(unreachable.addr, "255.255.255.255");
	unreachable.port = 9303;

	chiaki_socket_t out = CHIAKI_INVALID_SOCKET;
	Candidate out_candidate;
	memset(&out_candidate, 0, sizeof(out_candidate));

	dirty_stack();
	ChiakiErrorCode err = check_candidates(&session, local_candidates, &unreachable, 1, &out, &out_candidate);

	munit_assert_int(err, ==, CHIAKI_ERR_NETWORK);
	munit_assert_true(CHIAKI_SOCKET_IS_INVALID(out));
	// The failure path owns and closes the probing socket.
	munit_assert_true(CHIAKI_SOCKET_IS_INVALID(session.ipv4_sock));

	return MUNIT_OK;
#endif
}

// A notification comes from outside, so a percent sign in it must not be read as a printf format.
static MunitResult test_payload_with_format_characters(const MunitParameter params[], void *user)
{
	(void)params;
	(void)user;

	const char *payloads[] = {
		"body={\"action\":\"%s%s%n\",\"localPeerAddr\":,", // cut off, with the missing value that gets repaired
		"body={\"action\":\"%s%s%n\",\"localPeerAddr\":{}",
	};
	for(size_t i = 0; i < sizeof(payloads) / sizeof(payloads[0]); i++)
	{
		CollectedLog log;
		collected_log_init(&log);
		json_object *message = json_tokener_parse("{\"body\":{\"data\":{\"sessionMessage\":{}}}}");
		munit_assert_not_null(message);
		munit_assert_int(json_pointer_set(&message, "/body/data/sessionMessage/payload", json_object_new_string(payloads[i])), ==, 0);

		munit_assert_null(session_message_get_payload(&log.log, message));
		munit_assert_not_null(strstr(log.text, "%s%s%n"));

		json_object_put(message);
		collected_log_fini(&log);
	}
	return MUNIT_OK;
}

#define ASSERT_HIDDEN(log, secret) munit_assert_false(collected_log_reveals(&(log), (secret), strlen(secret)))

// The keys and account data in PSN messages stay out of the log, however broken the message is.
static MunitResult test_log_has_no_secrets(const MunitParameter params[], void *user)
{
	(void)params;
	(void)user;

	CollectedLog log;
	collected_log_init(&log);

	ConnectionRequest request;
	memset(&request, 0, sizeof(request));
	request.nat_type = 3;
	memcpy(request.skey, "SecretSessionKey", sizeof(request.skey));
	memcpy(request.local_hashed_id, "SecretLocalHashedId!", sizeof(request.local_hashed_id));
	const uint8_t mac[6] = { 0xde, 0xad, 0xbe, 0xef, 0x12, 0x34 };
	memcpy(request.default_route_mac_addr, mac, sizeof(mac));
	print_session_request(&log.log, &request);
	ASSERT_HIDDEN(log, "U2VjcmV0U2Vzc2lvbktleQ=="); // "SecretSessionKey"
	ASSERT_HIDDEN(log, "U2VjcmV0TG9jYWxIYXNoZWRJZCE="); // "SecretLocalHashedId!"
	ASSERT_HIDDEN(log, "de:ad:be:ef:12:34");
	munit_assert_not_null(strstr(log.text, "nat type 3"));

	// A message that cannot be parsed is logged at error level, with every setting
	json_object *message = json_tokener_parse("{\"body\":{\"data\":{\"sessionMessage\":{}}}}");
	munit_assert_int(json_pointer_set(&message, "/body/data/sessionMessage/payload", json_object_new_string(
			"ver=1.0, type=text, body={\"action\":\"OFFER\",\"connRequest\":{\"skey\":\"U2VjcmV0U2Vzc2lvbktleQ==\","
			"\"localPeerAddr\":,\"localHashedId\":\"U2VjcmV0TG9jYWxIYXNoZWRJZCE=")), ==, 0);
	munit_assert_null(session_message_get_payload(&log.log, message));
	json_object_put(message);
	ASSERT_HIDDEN(log, "U2VjcmV0U2Vzc2lvbktleQ==");
	ASSERT_HIDDEN(log, "U2VjcmV0TG9jYWxIYXNoZWRJZCE=");
	munit_assert_not_null(strstr(log.text, "OFFER"));

	SessionMessage *parsed = NULL;
	message = json_tokener_parse("{\"action\":\"OFFER\",\"reqId\":1,\"error\":0,"
			"\"connRequest\":{\"sid\":1,\"peerSid\":2,\"skey\":\"Not*Valid*Base64\"}}");
	munit_assert_int(session_message_parse(&log.log, message, &parsed), !=, CHIAKI_ERR_SUCCESS);
	json_object_put(message);
	ASSERT_HIDDEN(log, "Not*Valid*Base64");
	munit_assert_not_null(strstr(log.text, "Failed to decode skey"));

	collected_log_fini(&log);
	return MUNIT_OK;
}

// The session key has 16 bytes. A longer one from outside must not be written past its place in the request.
static MunitResult test_skey_size(const MunitParameter params[], void *user)
{
	(void)params;
	(void)user;

	static const struct { const char *skey; ChiakiErrorCode err; } cases[] = {
		{ "U2VjcmV0U2Vzc2lvbktleQ==", CHIAKI_ERR_SUCCESS }, // "SecretSessionKey"
		{ "U2VjcmV0U2Vzc2lvbktleSE=", CHIAKI_ERR_BUF_TOO_SMALL }, // one byte more
		{ "U2VjcmV0U2Vzc2lvbktleSEhISE=", CHIAKI_ERR_BUF_TOO_SMALL }
	};
	for(size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
	{
		char json[512];
		snprintf(json, sizeof(json), "{\"action\":\"OFFER\",\"reqId\":1,\"error\":0,\"connRequest\":{\"sid\":1,\"peerSid\":2,"
				"\"skey\":\"%s\",\"natType\":3,\"defaultRouteMacAddr\":\"\",\"localHashedId\":\"\",\"candidate\":[]}}", cases[i].skey);
		json_object *message = json_tokener_parse(json);
		munit_assert_not_null(message);
		SessionMessage *parsed = NULL;
		munit_assert_int(session_message_parse(get_test_log(), message, &parsed), ==, cases[i].err);
		json_object_put(message);
		if(cases[i].err != CHIAKI_ERR_SUCCESS)
		{
			munit_assert_null(parsed);
			continue;
		}
		munit_assert_memory_equal(16, parsed->conn_request->skey, "SecretSessionKey");
		munit_assert_uint8(parsed->conn_request->nat_type, ==, 3);
		session_message_free(parsed);
	}
	return MUNIT_OK;
}

// Only the answers to a message come without a connection request. An offer without one says nothing to connect to.
static MunitResult test_offer_without_request(const MunitParameter params[], void *user)
{
	(void)params;
	(void)user;

	Session *session = chiaki_holepunch_session_init("test", get_test_log());
	munit_assert_not_null(session);
	session->state |= SESSION_STATE_CUSTOMDATA1_RECEIVED;
	json_object *message = json_tokener_parse("{\"body\":{\"data\":{\"sessionMessage\":{}}}}");
	munit_assert_int(json_pointer_set(&message, "/body/data/sessionMessage/payload", json_object_new_string(
			"ver=1.0, type=text, body={\"action\":\"OFFER\",\"reqId\":1,\"error\":0,\"connRequest\":{}}")), ==, 0);
	Notification *notif = newNotification(NOTIFICATION_TYPE_SESSION_MESSAGE_CREATED, message, NULL, 0);
	munit_assert_not_null(notif);
	enqueueNq(session->ws_notification_queue, notif);

	munit_assert_int(chiaki_holepunch_session_punch_hole(session, CHIAKI_HOLEPUNCH_PORT_TYPE_CTRL), ==, CHIAKI_ERR_UNKNOWN);
	munit_assert_false(session->state & SESSION_STATE_CTRL_OFFER_RECEIVED);
	chiaki_holepunch_session_fini(session);
	return MUNIT_OK;
}

// An address from outside that is longer than its place is cut off and still ends.
static MunitResult test_long_candidate_address(const MunitParameter params[], void *user)
{
	(void)params;
	(void)user;

	char address[100];
	memset(address, '1', sizeof(address));
	address[sizeof(address) - 1] = '\0';
	char json[1024];
	snprintf(json, sizeof(json), "{\"action\":\"OFFER\",\"reqId\":1,\"error\":0,\"connRequest\":{\"sid\":1,\"peerSid\":2,"
			"\"skey\":\"\",\"natType\":3,\"defaultRouteMacAddr\":\"\",\"localHashedId\":\"\",\"candidate\":[{\"type\":\"LOCAL\","
			"\"addr\":\"%s\",\"mappedAddr\":\"%s\",\"port\":1,\"mappedPort\":2}]}}", address, address);
	json_object *message = json_tokener_parse(json);
	munit_assert_not_null(message);
	SessionMessage *parsed = NULL;
	dirty_stack();
	munit_assert_int(session_message_parse(get_test_log(), message, &parsed), ==, CHIAKI_ERR_SUCCESS);
	json_object_put(message);
	const Candidate *candidate = &parsed->conn_request->candidates[0];
	munit_assert_not_null(memchr(candidate->addr, '\0', sizeof(candidate->addr)));
	munit_assert_not_null(memchr(candidate->addr_mapped, '\0', sizeof(candidate->addr_mapped)));
	session_message_free(parsed);
	return MUNIT_OK;
}

MunitTest tests_holepunch[] = {
	{ "/offer_without_request", test_offer_without_request, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/long_candidate_address", test_long_candidate_address, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{
		"/check_candidates_all_sends_fail",
		test_check_candidates_all_sends_fail,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{
		"/payload_with_format_characters",
		test_payload_with_format_characters,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{
		"/log_has_no_secrets",
		test_log_has_no_secrets,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{
		"/skey_size",
		test_skey_size,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};

// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <munit.h>

#include "test_log.h"

#include <curl/curl.h>

// Stand in for PSN in the library's code below, so that nothing here reaches the internet.
static CURL *psn_easy_init(void);
static void psn_post(const char *body);
static CURLcode psn_perform(CURL *curl);
#define curl_easy_init psn_easy_init
#define curl_easy_perform psn_perform
#undef curl_easy_setopt
#define curl_easy_setopt(curl, option, value) \
	(((option) == CURLOPT_POSTFIELDS ? psn_post((const char *)(uintptr_t)(value)) : (void)0), \
	(curl_easy_setopt)(curl, option, value))

// check_candidates() is static.
#include "../lib/src/remote/holepunch.c"

#undef curl_easy_init
#undef curl_easy_perform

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

static void sleep_ms(uint64_t ms)
{
#ifdef _WIN32
	Sleep((DWORD)ms);
#else
	usleep((useconds_t)ms * 1000);
#endif
}

/** A console on this PC and the part of PSN that passes messages between it and the library. */
typedef struct
{
	Session *session;
	// PSN
	unsigned int gets, posts, handles; // requests without and with a body, and curl handles made for them
	const char *post; // the body of the next request
	uint64_t accept_ms; // how long the ACCEPT request takes
	bool request_on_accept; // the console asks once more meanwhile
	bool accept_fails; // PSN is not reached
	bool post_on_offer; // the websocket thread answers a message while the OFFER is being sent
	ChiakiErrorCode post_on_offer_err;
	// Console
	chiaki_socket_t sock;
	struct sockaddr_in client;
	bool silent;
	bool no_offer; // the router and the STUN servers did not answer, so there is no offer of ours
	uint64_t cancel_after_ms; // the player gives up
	unsigned int requests; // to send, 500 ms apart, the first when the client is heard
	ChiakiThread thread;
	ChiakiMutex mutex;
	bool stop;
	unsigned int heard, answered; // requests of the client, and answers from it
	uint64_t last_request_ms;
} FakeConsole;

static FakeConsole *psn; // of the running test

static CURL *psn_easy_init(void)
{
	if(psn)
		psn->handles++;
	return (curl_easy_init)();
}

static void psn_post(const char *body)
{
	if(psn)
		psn->post = body;
}

static void psn_notify(Session *session, NotificationType type, const char *path, const char *value)
{
	json_object *json = json_tokener_parse("{\"body\":{\"data\":{\"sessionMessage\":{},\"members\":[{}]}}}");
	munit_assert_int(json_pointer_set(&json, path, json_object_new_string(value)), ==, 0);
	Notification *notif = newNotification(type, json, NULL, 0);
	munit_assert_not_null(notif);
	chiaki_mutex_lock(&session->notif_mutex);
	enqueueNq(session->ws_notification_queue, notif);
	chiaki_cond_signal(&session->notif_cond);
	chiaki_mutex_unlock(&session->notif_mutex);
}

static void psn_message(Session *session, const char *action, int req_id, const char *request)
{
	char payload[1024];
	snprintf(payload, sizeof(payload), "ver=1.0, type=text, body={\"action\":\"%s\",\"reqId\":%d,\"error\":0,\"connRequest\":{%s}}",
			action, req_id, request);
	psn_notify(session, NOTIFICATION_TYPE_SESSION_MESSAGE_CREATED, "/body/data/sessionMessage/payload", payload);
}

static void console_send(FakeConsole *console, uint32_t type, const uint8_t *id)
{
	uint8_t packet[88] = { 0 };
	*(uint32_t *)packet = htonl(type);
	memcpy(packet + 0x4b, id, 5);
	munit_assert_int(sendto(console->sock, (CHIAKI_SOCKET_BUF_TYPE)packet, sizeof(packet), 0,
			(struct sockaddr *)&console->client, sizeof(console->client)), ==, sizeof(packet));
}

static void console_request(FakeConsole *console)
{
	static const uint8_t id[5] = { 1, 2, 3, 4, 5 };
	chiaki_mutex_lock(&console->mutex);
	console->last_request_ms = chiaki_time_now_monotonic_ms();
	chiaki_mutex_unlock(&console->mutex);
	console_send(console, MSG_TYPE_REQ, id);
}

static void *console_thread_func(void *user)
{
	FakeConsole *console = user;
	unsigned int sent = 0;
	while(true)
	{
		chiaki_mutex_lock(&console->mutex);
		const bool stop = console->stop, heard = console->heard > 0;
		const uint64_t since_request = chiaki_time_now_monotonic_ms() - console->last_request_ms;
		chiaki_mutex_unlock(&console->mutex);
		if(stop)
			return NULL;
		if(heard && sent < console->requests && (sent == 0 || since_request >= 500))
		{
			console_request(console);
			sent++;
		}

		fd_set fds;
		FD_ZERO(&fds);
		FD_SET(console->sock, &fds);
		struct timeval timeout = { 0, 10000 };
		if(select((int)console->sock + 1, &fds, NULL, NULL, &timeout) <= 0)
			continue;
		uint8_t packet[88];
		if(recv(console->sock, (CHIAKI_SOCKET_BUF_TYPE)packet, sizeof(packet), 0) != sizeof(packet))
			continue;
		const bool request = ntohl(*(uint32_t *)packet) == MSG_TYPE_REQ;
		chiaki_mutex_lock(&console->mutex);
		if(request)
			console->heard++;
		else
			console->answered++;
		chiaki_mutex_unlock(&console->mutex);
		if(request && !console->silent)
			console_send(console, MSG_TYPE_RESP, packet + 0x4b);
	}
}

static void *answer_offer_thread_func(void *user)
{
	FakeConsole *console = user;
	SessionMessage ack = { .action = SESSION_MESSAGE_ACTION_RESULT, .req_id = 77 };
	console->post_on_offer_err = http_send_session_message(console->session, &ack, true);
	return NULL;
}

static CURLcode psn_perform(CURL *curl)
{
	(void)curl;
	munit_assert_not_null(psn);
	const char *body = psn->post;
	psn->post = NULL;
	if(!body)
	{
		psn->gets++;
		return CURLE_OK;
	}
	psn->posts++;
	const char *id = strstr(body, "reqId");
	const int req_id = id ? atoi(id + strcspn(id, "0123456789")) : 0;
	if(strstr(body, "OFFER"))
	{
		if(psn->post_on_offer)
		{
			ChiakiThread thread;
			munit_assert_int(chiaki_thread_create(&thread, answer_offer_thread_func, psn), ==, CHIAKI_ERR_SUCCESS);
			chiaki_thread_join(&thread, NULL);
		}
		psn_message(psn->session, "RESULT", req_id, "");
	}
	else if(strstr(body, "ACCEPT") && psn->accept_fails)
		return CURLE_COULDNT_CONNECT;
	else if(strstr(body, "ACCEPT"))
	{
		if(psn->request_on_accept)
			console_request(psn);
		if(psn->accept_ms)
			sleep_ms(psn->accept_ms);
		psn_message(psn->session, "RESULT", req_id, "");
		psn_message(psn->session, "ACCEPT", 51, "");
	}
	return CURLE_OK;
}

static chiaki_socket_t loopback_socket(struct sockaddr_in *addr)
{
	chiaki_socket_t sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	munit_assert_false(CHIAKI_SOCKET_IS_INVALID(sock));
	memset(addr, 0, sizeof(*addr));
	addr->sin_family = AF_INET;
	addr->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	munit_assert_int(bind(sock, (struct sockaddr *)addr, sizeof(*addr)), ==, 0);
	socklen_t len = sizeof(*addr);
	munit_assert_int(getsockname(sock, (struct sockaddr *)addr, &len), ==, 0);
	return sock;
}

static void fake_console_init(FakeConsole *console, ChiakiLog *log)
{
	memset(console, 0, sizeof(*console));
	console->requests = 2;
	psn = console;
	console->session = chiaki_holepunch_session_init("test", log);
	munit_assert_not_null(console->session);
	console->session->state |= SESSION_STATE_CUSTOMDATA1_RECEIVED;
	munit_assert_int(chiaki_mutex_init(&console->mutex, false), ==, CHIAKI_ERR_SUCCESS);
}

static void fake_console_fini(FakeConsole *console)
{
	chiaki_holepunch_session_fini(console->session);
	chiaki_mutex_fini(&console->mutex);
	psn = NULL;
}

static void *cancel_thread_func(void *user)
{
	FakeConsole *console = user;
	sleep_ms(console->cancel_after_ms);
	chiaki_holepunch_main_thread_cancel(console->session, false);
	return NULL;
}

/** Runs the hole punching the way it goes after holepunch_session_create_offer(). @return how long it took, in ms */
static uint64_t fake_console_punch(FakeConsole *console, ChiakiHolepunchPortType port, ChiakiErrorCode expected)
{
	Session *session = console->session;
	struct sockaddr_in addr;
	console->sock = loopback_socket(&addr);
	console->stop = false;
	console->heard = console->answered = 0;
	session->ipv4_sock = loopback_socket(&console->client);

	session->local_candidates = calloc(2, sizeof(Candidate));
	session->our_offer_msg = calloc(1, sizeof(SessionMessage));
	session->our_offer_msg->action = SESSION_MESSAGE_ACTION_OFFER;
	session->our_offer_msg->conn_request = calloc(1, sizeof(ConnectionRequest));
	session->our_offer_msg->conn_request->num_candidates = 1;
	session->our_offer_msg->conn_request->candidates = calloc(1, sizeof(Candidate));
	strcpy(session->our_offer_msg->conn_request->candidates[0].addr, "127.0.0.1");
	strcpy(session->our_offer_msg->conn_request->candidates[0].addr_mapped, "0.0.0.0");

	char request[512];
	snprintf(request, sizeof(request), "\"sid\":1,\"peerSid\":2,\"skey\":\"\",\"natType\":3,\"defaultRouteMacAddr\":\"\","
			"\"localHashedId\":\"\",\"candidate\":[{\"type\":\"LOCAL\",\"addr\":\"127.0.0.1\",\"mappedAddr\":\"0.0.0.0\","
			"\"port\":%d,\"mappedPort\":0}]", ntohs(addr.sin_port));
	psn_message(session, "OFFER", 50, request);

	if(console->no_offer)
	{
		session_message_free(session->our_offer_msg);
		session->our_offer_msg = NULL;
	}
	ChiakiThread cancel_thread;
	if(console->cancel_after_ms)
		munit_assert_int(chiaki_thread_create(&cancel_thread, cancel_thread_func, console), ==, CHIAKI_ERR_SUCCESS);

	munit_assert_int(chiaki_thread_create(&console->thread, console_thread_func, console), ==, CHIAKI_ERR_SUCCESS);
	const uint64_t start = chiaki_time_now_monotonic_ms();
	const ChiakiErrorCode err = chiaki_holepunch_session_punch_hole(session, port);
	const uint64_t took = chiaki_time_now_monotonic_ms() - start;
	if(console->cancel_after_ms)
		chiaki_thread_join(&cancel_thread, NULL);
	sleep_ms(50); // for the last answer to arrive
	chiaki_mutex_lock(&console->mutex);
	console->stop = true;
	chiaki_mutex_unlock(&console->mutex);
	chiaki_thread_join(&console->thread, NULL);
	CHIAKI_SOCKET_CLOSE(console->sock);
	munit_assert_int(err, ==, expected);
	if(err == CHIAKI_ERR_SUCCESS)
		CHIAKI_SOCKET_CLOSE(*chiaki_get_holepunch_sock(session, port));
	return start + took - console->last_request_ms;
}

// The console asks twice and accepts at once. The second of silence after its last request is waited for once.
static MunitResult test_punch_hole_one_quiet_second(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	FakeConsole console;
	fake_console_init(&console, get_test_log());
	const uint64_t after_request = fake_console_punch(&console, CHIAKI_HOLEPUNCH_PORT_TYPE_CTRL, CHIAKI_ERR_SUCCESS);
	munit_assert_uint(console.answered, ==, 2);
	munit_assert_uint64(after_request, >=, 950);
	munit_assert_uint64(after_request, <, 1700);
	fake_console_fini(&console);
	return MUNIT_OK;
}

// The console asks again while both sides accept: it still gets its answer, and its second of silence.
static MunitResult test_punch_hole_late_request(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	FakeConsole console;
	fake_console_init(&console, get_test_log());
	console.request_on_accept = true;
	console.accept_ms = 300;
	const uint64_t after_request = fake_console_punch(&console, CHIAKI_HOLEPUNCH_PORT_TYPE_CTRL, CHIAKI_ERR_SUCCESS);
	munit_assert_uint(console.answered, ==, 3);
	munit_assert_uint64(after_request, >=, 1250); // 300 ms of accepting, then the second
	fake_console_fini(&console);
	return MUNIT_OK;
}

// The way from the console to us is not open when it answers but never asks: no hole, and it had its second to ask.
static MunitResult test_punch_hole_one_way(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	FakeConsole console;
	fake_console_init(&console, get_test_log());
	console.requests = 0;
	const uint64_t start = chiaki_time_now_monotonic_ms();
	fake_console_punch(&console, CHIAKI_HOLEPUNCH_PORT_TYPE_CTRL, CHIAKI_ERR_TIMEOUT);
	munit_assert_uint64(chiaki_time_now_monotonic_ms() - start, >=, 950);
	fake_console_fini(&console);
	return MUNIT_OK;
}

// A slow network keeps all its tries and all its time.
static MunitResult test_punch_hole_silent_console(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	FakeConsole console;
	fake_console_init(&console, get_test_log());
	console.requests = 0;
	console.silent = true;
	const uint64_t start = chiaki_time_now_monotonic_ms();
	fake_console_punch(&console, CHIAKI_HOLEPUNCH_PORT_TYPE_CTRL, CHIAKI_ERR_HOST_UNREACH);
	munit_assert_uint64(chiaki_time_now_monotonic_ms() - start, >=, 10000);
	munit_assert_uint(console.heard, ==, 1 + SELECT_CANDIDATE_TRIES);
	fake_console_fini(&console);
	return MUNIT_OK;
}

// Canceled while nothing gets through: at once, not after all the tries, and the port is free again.
static MunitResult test_punch_hole_canceled(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	FakeConsole console;
	fake_console_init(&console, get_test_log());
	console.requests = 0;
	console.silent = true;
	console.cancel_after_ms = 1200;
	const uint64_t start = chiaki_time_now_monotonic_ms();
	fake_console_punch(&console, CHIAKI_HOLEPUNCH_PORT_TYPE_CTRL, CHIAKI_ERR_CANCELED);
	munit_assert_uint64(chiaki_time_now_monotonic_ms() - start, <, 2500);
	chiaki_socket_t again = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	munit_assert_int(bind(again, (struct sockaddr *)&console.client, sizeof(console.client)), ==, 0);
	CHIAKI_SOCKET_CLOSE(again);
	fake_console_fini(&console);
	return MUNIT_OK;
}

// Canceled just before the wait for the console's OFFER, which does not come: no wait.
static MunitResult test_punch_hole_canceled_before(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	FakeConsole console;
	fake_console_init(&console, get_test_log());
	console.session->local_candidates = calloc(2, sizeof(Candidate));
	console.session->our_offer_msg = calloc(1, sizeof(SessionMessage));
	chiaki_holepunch_main_thread_cancel(console.session, false);
	const uint64_t start = chiaki_time_now_monotonic_ms();
	munit_assert_int(chiaki_holepunch_session_punch_hole(console.session, CHIAKI_HOLEPUNCH_PORT_TYPE_CTRL), ==, CHIAKI_ERR_CANCELED);
	munit_assert_uint64(chiaki_time_now_monotonic_ms() - start, <, 1000);
	fake_console_fini(&console);
	return MUNIT_OK;
}

// Canceled while the router is still being asked: no wait for it, now or when the worker thread ends.
static MunitResult test_offer_canceled(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	FakeConsole console;
	fake_console_init(&console, get_test_log());
	Session *session = console.session;
	console.cancel_after_ms = 300;
	session->upnp_thread_running = true; // and does not end
	session->upnp_start_ms = chiaki_time_now_monotonic_ms();
	ChiakiThread cancel_thread;
	munit_assert_int(chiaki_thread_create(&cancel_thread, cancel_thread_func, &console), ==, CHIAKI_ERR_SUCCESS);
	const uint64_t start = chiaki_time_now_monotonic_ms();
	munit_assert_int(holepunch_session_create_offer(session), ==, CHIAKI_ERR_CANCELED);
	munit_assert_int(upnp_wait_discovery(session), ==, GATEWAY_STATUS_NOT_FOUND);
	munit_assert_uint64(chiaki_time_now_monotonic_ms() - start, <, 1500);
	munit_assert_null(session->our_offer_msg);
	munit_assert_true(CHIAKI_SOCKET_IS_INVALID(session->ipv4_sock));
	chiaki_thread_join(&cancel_thread, NULL);
	session->upnp_thread_running = false;
	fake_console_fini(&console);
	return MUNIT_OK;
}

// The console offers a connection and we could not: an error, not a crash.
static MunitResult test_punch_hole_without_offer(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	FakeConsole console;
	fake_console_init(&console, get_test_log());
	console.no_offer = true;
	fake_console_punch(&console, CHIAKI_HOLEPUNCH_PORT_TYPE_CTRL, CHIAKI_ERR_UNKNOWN);
	fake_console_fini(&console);
	return MUNIT_OK;
}

// PSN is asked only for what is used, over one connection.
static MunitResult test_psn_requests(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	FakeConsole console;
	fake_console_init(&console, get_test_log());
	Session *session = console.session;
	session->state = SESSION_STATE_CREATED;
	const uint8_t device[32] = { 0 };
	psn_notify(session, NOTIFICATION_TYPE_MEMBER_CREATED, "/body/data/members/0/deviceUniqueId",
			"0000000000000000000000000000000000000000000000000000000000000000");
	psn_notify(session, NOTIFICATION_TYPE_CUSTOM_DATA1_UPDATED, "/body/data/customData1", "QUFFQ0F3UUZCZ2NJQ1FvTERBME9Edz09");
	munit_assert_int(chiaki_holepunch_session_start(session, device, CHIAKI_HOLEPUNCH_CONSOLE_TYPE_PS5), ==, CHIAKI_ERR_SUCCESS);
	fake_console_punch(&console, CHIAKI_HOLEPUNCH_PORT_TYPE_CTRL, CHIAKI_ERR_SUCCESS);
	munit_assert_uint(console.posts, ==, 5); // start, then the answer to the offer, our offer, accept, and the answer to accept
	munit_assert_uint(console.gets, ==, 0);
	munit_assert_uint(console.handles, ==, 1); // curl keeps the connection in its handle
	fake_console_fini(&console);
	return MUNIT_OK;
}

// The websocket thread sends a message while another is on its way: it does not wait for that one.
static MunitResult test_psn_requests_at_once(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	FakeConsole console;
	fake_console_init(&console, get_test_log());
	console.post_on_offer = true;
	console.post_on_offer_err = CHIAKI_ERR_UNKNOWN;
	fake_console_punch(&console, CHIAKI_HOLEPUNCH_PORT_TYPE_CTRL, CHIAKI_ERR_SUCCESS);
	munit_assert_int(console.post_on_offer_err, ==, CHIAKI_ERR_SUCCESS);
	munit_assert_uint(console.posts, ==, 5);
	fake_console_fini(&console);
	return MUNIT_OK;
}

// The connect breaks off after a socket was chosen: that one has to be closed too.
static MunitResult test_punch_hole_failed_accept(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	FakeConsole console;
	fake_console_init(&console, get_test_log());
	console.accept_fails = true;
	fake_console_punch(&console, CHIAKI_HOLEPUNCH_PORT_TYPE_CTRL, CHIAKI_ERR_NETWORK);
	munit_assert_uint(console.answered, >, 0);
	chiaki_socket_t again = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	munit_assert_int(bind(again, (struct sockaddr *)&console.client, sizeof(console.client)), ==, 0);
	CHIAKI_SOCKET_CLOSE(again);
	fake_console_fini(&console);
	return MUNIT_OK;
}

static void cancel_log_cb(ChiakiLogLevel level, const char *msg, void *user)
{
	(void)level;
	Session *session = *(Session **)user;
	if(session && strstr(msg, "Found notification of type"))
		session->main_should_stop = true;
}

static void *trylock_thread_func(void *user)
{
	ChiakiMutex *mutex = user;
	if(chiaki_mutex_trylock(mutex) != CHIAKI_ERR_SUCCESS)
		return NULL;
	chiaki_mutex_unlock(mutex);
	return mutex;
}

// Canceled just when the console joins: another thread, which cleans up, must still get the lock.
static MunitResult test_start_canceled(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	Session *session = NULL;
	ChiakiLog log;
	chiaki_log_init(&log, CHIAKI_LOG_ALL, cancel_log_cb, &session);
	FakeConsole console;
	fake_console_init(&console, &log);
	session = console.session;
	session->state = SESSION_STATE_CREATED;
	const uint8_t device[32] = { 0 };
	psn_notify(session, NOTIFICATION_TYPE_MEMBER_CREATED, "/body/data/members/0/deviceUniqueId",
			"0000000000000000000000000000000000000000000000000000000000000000");
	munit_assert_int(chiaki_holepunch_session_start(session, device, CHIAKI_HOLEPUNCH_CONSOLE_TYPE_PS5), ==, CHIAKI_ERR_CANCELED);
	ChiakiThread thread;
	void *locked = NULL;
	munit_assert_int(chiaki_thread_create(&thread, trylock_thread_func, &session->state_mutex), ==, CHIAKI_ERR_SUCCESS);
	chiaki_thread_join(&thread, &locked);
	munit_assert_not_null(locked);
	fake_console_fini(&console);
	return MUNIT_OK;
}

/** Takes the only "[psn] connect timing" line out of the log. */
static void timing_line(CollectedLog *log, char *line, size_t line_size)
{
	const char *start = strstr(log->text, "[I] [psn] connect timing (ms): ");
	munit_assert_not_null(start);
	munit_assert_null(strstr(start + strlen("[I] [psn]"), "[psn]"));
	snprintf(line, line_size, "%.*s", (int)strcspn(start, "\n"), start);
	munit_assert_null(strstr(line, "127.0.0.1"));
}

static int timing_value(const char *line, const char *part, const char *step)
{
	const char *at = strstr(line, part);
	munit_assert_not_null(at);
	at = strstr(at, step);
	if(!at)
		munit_errorf("no %s in: %s", step, line);
	return atoi(at + strlen(step));
}

// One line tells where the time of a connect went, also when it failed.
static MunitResult test_timing_line(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	char line[1024];
	CollectedLog log;
	collected_log_init(&log);
	FakeConsole console;
	fake_console_init(&console, &log.log);
	console.accept_ms = 200;
	fake_console_punch(&console, CHIAKI_HOLEPUNCH_PORT_TYPE_CTRL, CHIAKI_ERR_SUCCESS);
	munit_assert_null(strstr(log.text, "[psn]"));
	sleep_ms(100);
	fake_console_punch(&console, CHIAKI_HOLEPUNCH_PORT_TYPE_DATA, CHIAKI_ERR_SUCCESS);
	timing_line(&log, line, sizeof(line));
	fake_console_fini(&console);
	timing_line(&log, line, sizeof(line));
	const char *const parts[] = { "| control: ", "| data: " };
	for(size_t i = 0; i < 2; i++)
	{
		static const char *const steps[] = { " console_offer=", " sent=", " ack=", " first_packet=", " selected=", " quiet=", " accept=", " late=" };
		for(size_t j = 0; j < sizeof(steps) / sizeof(steps[0]); j++)
			munit_assert_int(timing_value(line, parts[i], steps[j]), >=, 0);
		munit_assert_int(timing_value(line, parts[i], " quiet="), >=, 1400); // two requests, 500 ms apart, and the second
		munit_assert_int(timing_value(line, parts[i], " accept="), >=, 190);
		munit_assert_int(timing_value(line, parts[i], " late="), <, 300);
	}
	munit_assert_int(timing_value(line, "| https", "https: "), ==, 8);
	munit_assert_not_null(strstr(line, " start=- "));
	collected_log_fini(&log);

	collected_log_init(&log);
	fake_console_init(&console, &log.log);
	console.requests = 0;
	fake_console_punch(&console, CHIAKI_HOLEPUNCH_PORT_TYPE_CTRL, CHIAKI_ERR_TIMEOUT);
	fake_console_fini(&console);
	timing_line(&log, line, sizeof(line));
	munit_assert_not_null(strstr(line, " quiet=- "));
	munit_assert_int(timing_value(line, "| control: ", " selected="), >=, 0);
	collected_log_fini(&log);

	// Nothing to tell
	collected_log_init(&log);
	fake_console_init(&console, &log.log);
	fake_console_fini(&console);
	munit_assert_null(strstr(log.text, "[psn]"));
	collected_log_fini(&log);
	return MUNIT_OK;
}

MunitTest tests_holepunch[] = {
	{ "/punch_hole_one_quiet_second", test_punch_hole_one_quiet_second, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/punch_hole_late_request", test_punch_hole_late_request, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/punch_hole_one_way", test_punch_hole_one_way, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/punch_hole_silent_console", test_punch_hole_silent_console, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/punch_hole_canceled", test_punch_hole_canceled, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/punch_hole_canceled_before", test_punch_hole_canceled_before, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/offer_canceled", test_offer_canceled, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/punch_hole_without_offer", test_punch_hole_without_offer, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/psn_requests", test_psn_requests, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/psn_requests_at_once", test_psn_requests_at_once, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/punch_hole_failed_accept", test_punch_hole_failed_accept, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/start_canceled", test_start_canceled, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/timing_line", test_timing_line, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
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

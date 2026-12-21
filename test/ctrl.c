// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

/*
 * Control messages over the internet (RUDP), received on loopback in place of the console.
 */

#include <munit.h>

#include "test_log.h"

// ctrl_message_send() is static.
#include "../lib/src/ctrl.c"

typedef struct
{
	ChiakiSession session;
	ChiakiRPCrypt console_rpcrypt;
	chiaki_socket_t console;
} CtrlFixture;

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

static void *setup(const MunitParameter params[], void *user_data)
{
	(void)params; (void)user_data;
	CtrlFixture *f = calloc(1, sizeof(CtrlFixture));
	munit_assert_not_null(f);
	ChiakiConnectInfo info;
	memset(&info, 0, sizeof(info));
	info.ps5 = true;
	info.host = "127.0.0.1";
	munit_assert_int(chiaki_session_init(&f->session, &info, get_test_log()), ==, CHIAKI_ERR_SUCCESS);

	const uint8_t nonce[CHIAKI_RPCRYPT_KEY_SIZE] = { 1, 2, 3 };
	const uint8_t morning[CHIAKI_RPCRYPT_KEY_SIZE] = { 4, 5, 6 };
	chiaki_rpcrypt_init_auth(&f->session.rpcrypt, CHIAKI_TARGET_PS5_1, nonce, morning);
	chiaki_rpcrypt_init_auth(&f->console_rpcrypt, CHIAKI_TARGET_PS5_1, nonce, morning);

	struct sockaddr_in client_addr, console_addr;
	chiaki_socket_t client = loopback_socket(&client_addr);
	f->console = loopback_socket(&console_addr);
	munit_assert_int(connect(client, (struct sockaddr *)&console_addr, sizeof(console_addr)), ==, 0);
	f->session.rudp = chiaki_rudp_init(&client, get_test_log());
	munit_assert_not_null(f->session.rudp);
	return f;
}

static void tear_down(void *data)
{
	CtrlFixture *f = data;
	chiaki_session_fini(&f->session); // also closes the client socket
	CHIAKI_SOCKET_CLOSE(f->console);
	free(f);
}

/** Receives one control message as the console does and checks it against what was sent. */
static void expect_message(CtrlFixture *f, uint64_t crypt_counter, uint16_t type, const uint8_t *payload, size_t payload_size)
{
	static uint8_t buf[0x2000];
	const size_t header_size = 8 + 2 + 8; // RUDP header, RUDP counter, ctrl header
	int received = recv(f->console, (CHIAKI_SOCKET_BUF_TYPE)buf, sizeof(buf), 0);
	munit_assert_int(received, ==, (int)(header_size + payload_size));
	munit_assert_uint16(ntohs(*(chiaki_unaligned_uint16_t *)buf), ==, 0xC000 | received);
	munit_assert_uint32(ntohl(*(chiaki_unaligned_uint32_t *)(buf + 10)), ==, payload_size);
	munit_assert_uint16(ntohs(*(chiaki_unaligned_uint16_t *)(buf + 14)), ==, type);
	if(payload_size)
	{
		munit_assert_int(chiaki_rpcrypt_decrypt(&f->console_rpcrypt, crypt_counter, buf + header_size, buf + header_size, payload_size), ==, CHIAKI_ERR_SUCCESS);
		munit_assert_memory_equal(payload_size, buf + header_size, payload);
	}
}

// 247 bytes was the longest payload that fitted when the size was kept in 8 bits.
static MunitResult test_message_sizes_rudp(const MunitParameter params[], void *data)
{
	(void)params;
	CtrlFixture *f = data;
	ChiakiCtrl *ctrl = &f->session.ctrl;
	const size_t sizes[] = { 0, 1, 247, 248, 1000, CHIAKI_RUDP_CTRL_MESSAGE_SIZE_MAX - 8 };
	uint8_t payload[CHIAKI_RUDP_CTRL_MESSAGE_SIZE_MAX];
	for(size_t i = 0; i < sizeof(payload); i++)
		payload[i] = (uint8_t)(i * 7 + 1);

	for(size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++)
	{
		const uint64_t crypt_counter = ctrl->crypt_counter_local;
		munit_assert_int(ctrl_message_send(ctrl, CTRL_MESSAGE_TYPE_KEYBOARD_TEXT_CHANGE_REQ, sizes[i] ? payload : NULL, sizes[i]), ==, CHIAKI_ERR_SUCCESS);
		chiaki_rudp_ack_packet(f->session.rudp, chiaki_rudp_get_local_counter(f->session.rudp)); // no resend
		expect_message(f, crypt_counter, CTRL_MESSAGE_TYPE_KEYBOARD_TEXT_CHANGE_REQ, payload, sizes[i]);
	}
	return MUNIT_OK;
}

// A refused message must not use up a counter: the console never sees that value, and every message after it
// would be decrypted with the wrong one.
static MunitResult test_message_too_long_rudp(const MunitParameter params[], void *data)
{
	(void)params;
	CtrlFixture *f = data;
	ChiakiCtrl *ctrl = &f->session.ctrl;
	uint8_t payload[CHIAKI_RUDP_CTRL_MESSAGE_SIZE_MAX] = { 42 };
	const uint64_t crypt_counter = ctrl->crypt_counter_local;
	const uint16_t rudp_counter = chiaki_rudp_get_local_counter(f->session.rudp);

	munit_assert_int(ctrl_message_send(ctrl, CTRL_MESSAGE_TYPE_KEYBOARD_TEXT_CHANGE_REQ, payload, sizeof(payload) - 7), ==, CHIAKI_ERR_BUF_TOO_SMALL);
	munit_assert_uint64(ctrl->crypt_counter_local, ==, crypt_counter);
	munit_assert_uint16(chiaki_rudp_get_local_counter(f->session.rudp), ==, rudp_counter);

	munit_assert_int(ctrl_message_send(ctrl, CTRL_MESSAGE_TYPE_KEYBOARD_CLOSE_REQ, payload, 4), ==, CHIAKI_ERR_SUCCESS);
	expect_message(f, crypt_counter, CTRL_MESSAGE_TYPE_KEYBOARD_CLOSE_REQ, payload, 4);
	return MUNIT_OK;
}

// The size of a message comes from the network. Near 2^32 it must not wrap around in the size checks.
static MunitResult test_received_message_sizes(const MunitParameter params[], void *data)
{
	(void)params;
	CtrlFixture *f = data;
	ChiakiCtrl *ctrl = &f->session.ctrl;
	static const struct { uint32_t payload_size; bool fits; } cases[] = {
		{ 504, true }, { 505, false }, { 0x7fffffff, false }, { 0xfffffff7, false }, { 0xfffffff8, false }, { 0xffffffff, false }
	};
	for(size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
	{
		memset(ctrl->recv_buf, 0, sizeof(ctrl->recv_buf));
		*(chiaki_unaligned_uint32_t *)ctrl->recv_buf = htonl(cases[i].payload_size);
		ctrl->recv_buf[4] = 0x77; // a type the app doesn't know
		ctrl->recv_buf[5] = 0x77;
		ctrl->recv_buf_size = 8;
		munit_assert_int(ctrl_handle_recv_buf(ctrl), ==, cases[i].fits);
		munit_assert_size(ctrl->recv_buf_size, ==, 8); // nothing handled yet
	}

	// A complete message is taken out, the start of the next one stays
	memset(ctrl->recv_buf, 0, sizeof(ctrl->recv_buf));
	ctrl->recv_buf[3] = 4;
	ctrl->recv_buf[4] = ctrl->recv_buf[5] = 0x77;
	ctrl->recv_buf[12] = 0xab;
	ctrl->recv_buf_size = 13;
	munit_assert_true(ctrl_handle_recv_buf(ctrl));
	munit_assert_size(ctrl->recv_buf_size, ==, 1);
	munit_assert_uint8(ctrl->recv_buf[0], ==, 0xab);
	return MUNIT_OK;
}

/** Delivers a control message from the console, encrypted as it arrives. */
static void receive_message(CtrlFixture *f, uint16_t type, const void *payload, size_t payload_size)
{
	uint8_t buf[256];
	munit_assert_size(payload_size, <=, sizeof(buf));
	munit_assert_int(chiaki_rpcrypt_encrypt(&f->console_rpcrypt, f->session.ctrl.crypt_counter_remote, payload, buf, payload_size), ==, CHIAKI_ERR_SUCCESS);
	ctrl_message_received(&f->session.ctrl, type, buf, payload_size);
}

// Text typed on either side, the login PIN and the session id stay out of the log, also when verbose.
static MunitResult test_log_has_no_secrets(const MunitParameter params[], void *data)
{
	(void)params;
	CtrlFixture *f = data;
	ChiakiCtrl *ctrl = &f->session.ctrl;
	CollectedLog log;
	collected_log_init(&log);
	f->session.log = &log.log;

	static const char typed[] = "my typed password";
	static const char session_id[] = "\x4a" "AbCdEfGhIjKlMnOpQrStUvWxYz";
	munit_assert_int(ctrl_message_send(ctrl, CTRL_MESSAGE_TYPE_KEYBOARD_TEXT_CHANGE_REQ, (const uint8_t *)typed, strlen(typed)), ==, CHIAKI_ERR_SUCCESS);
	munit_assert_false(collected_log_reveals(&log, typed, strlen(typed)));
	munit_assert_int(ctrl_message_send(ctrl, CTRL_MESSAGE_TYPE_LOGIN_PIN_REP, (const uint8_t *)"73914628", 8), ==, CHIAKI_ERR_SUCCESS);
	munit_assert_false(collected_log_reveals(&log, "73914628", 8));

	uint8_t text_change[sizeof(CtrlKeyboardTextResponseMessage) + sizeof(typed) - 1] = { 0 };
	((CtrlKeyboardTextResponseMessage *)text_change)->text_length1 = htonl(sizeof(typed) - 1);
	memcpy(text_change + sizeof(CtrlKeyboardTextResponseMessage), typed, sizeof(typed) - 1);
	receive_message(f, CTRL_MESSAGE_TYPE_KEYBOARD_TEXT_CHANGE_RES, text_change, sizeof(text_change));
	munit_assert_false(collected_log_reveals(&log, typed, strlen(typed)));

	receive_message(f, 0x7777, typed, strlen(typed)); // a type the app doesn't know
	munit_assert_false(collected_log_reveals(&log, typed, strlen(typed)));
	munit_assert_not_null(strstr(log.text, "0x7777"));

	receive_message(f, CTRL_MESSAGE_TYPE_SESSION_ID, session_id, 1); // too short
	munit_assert_true(f->session.ctrl_session_id_received);
	munit_assert_false(collected_log_reveals(&log, f->session.session_id, strlen(f->session.session_id))); // the replacement
	f->session.ctrl_session_id_received = false;
	receive_message(f, CTRL_MESSAGE_TYPE_SESSION_ID, session_id, strlen(session_id));
	munit_assert_string_equal(f->session.session_id, session_id + 1);
	munit_assert_false(collected_log_reveals(&log, session_id + 1, strlen(session_id + 1)));

	// What is known to be harmless is still there
	const uint8_t login = CTRL_LOGIN_STATE_SUCCESS;
	log.size = 0;
	log.text[0] = '\0';
	receive_message(f, CTRL_MESSAGE_TYPE_LOGIN, &login, sizeof(login));
	munit_assert_not_null(strstr(log.text, "0 00 "));

	chiaki_rudp_fini(f->session.rudp); // before the log it writes to
	f->session.rudp = NULL;
	f->session.log = get_test_log();
	collected_log_fini(&log);
	return MUNIT_OK;
}

typedef struct
{
	int count;
	char text[32]; // of the last event, "" if it had none
} KeyboardEvents;

static void keyboard_event_cb(ChiakiEvent *event, void *user)
{
	KeyboardEvents *events = user;
	events->count++;
	snprintf(events->text, sizeof(events->text), "%s", event->keyboard.text_str ? event->keyboard.text_str : "");
}

// The length of the text comes from the console. A longer one than the message holds must not be read.
static MunitResult test_keyboard_text_length(const MunitParameter params[], void *data)
{
	(void)params;
	CtrlFixture *f = data;
	KeyboardEvents events = { 0 };
	chiaki_session_set_event_cb(&f->session, keyboard_event_cb, &events);

	static const struct { uint32_t length; const char *text; } cases[] = { // of 4 bytes of text
		{ 4, "abcd" }, { 0, "" }, { 5, NULL }, { 0x10000000, NULL }, { 0xffffffff, NULL }
	};
	for(size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
	{
		uint8_t change[sizeof(CtrlKeyboardTextResponseMessage) + 4] = { 0 };
		((CtrlKeyboardTextResponseMessage *)change)->text_length1 = htonl(cases[i].length);
		memcpy(change + sizeof(CtrlKeyboardTextResponseMessage), "abcd", 4);
		uint8_t open[sizeof(CtrlKeyboardOpenMessage) + 4] = { 0 };
		((CtrlKeyboardOpenMessage *)open)->text_length = htonl(cases[i].length);
		memcpy(open + sizeof(CtrlKeyboardOpenMessage), "abcd", 4);

		events.count = 0;
		receive_message(f, CTRL_MESSAGE_TYPE_KEYBOARD_TEXT_CHANGE_RES, change, sizeof(change));
		munit_assert_int(events.count, ==, cases[i].text ? 1 : 0);
		if(cases[i].text)
			munit_assert_string_equal(events.text, cases[i].text);

		events.count = 0;
		receive_message(f, CTRL_MESSAGE_TYPE_KEYBOARD_OPEN, open, sizeof(open));
		munit_assert_int(events.count, ==, cases[i].text ? 1 : 0);
		if(cases[i].text)
			munit_assert_string_equal(events.text, cases[i].text);
	}
	return MUNIT_OK;
}

MunitTest tests_ctrl[] = {
	{ "/received_message_sizes", test_received_message_sizes, setup, tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/keyboard_text_length", test_keyboard_text_length, setup, tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/log_has_no_secrets", test_log_has_no_secrets, setup, tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/message_sizes_rudp", test_message_sizes_rudp, setup, tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/message_too_long_rudp", test_message_too_long_rudp, setup, tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};

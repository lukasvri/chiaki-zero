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

MunitTest tests_ctrl[] = {
	{ "/message_sizes_rudp", test_message_sizes_rudp, setup, tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/message_too_long_rudp", test_message_too_long_rudp, setup, tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};

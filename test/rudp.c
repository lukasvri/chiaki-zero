// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <munit.h>

#include <chiaki/remote/rudp.h>
#include <chiaki/thread.h>
#include <chiaki/time.h>

#include "test_log.h"

#include <string.h>

#ifdef _WIN32
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

typedef struct
{
	ChiakiRudp rudp;
	chiaki_socket_t console;
} RudpFixture;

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
	RudpFixture *f = calloc(1, sizeof(RudpFixture));
	munit_assert_not_null(f);
	struct sockaddr_in client_addr, console_addr;
	chiaki_socket_t client = loopback_socket(&client_addr);
	f->console = loopback_socket(&console_addr);
	munit_assert_int(connect(client, (struct sockaddr *)&console_addr, sizeof(console_addr)), ==, 0);
	f->rudp = chiaki_rudp_init(&client, get_test_log());
	munit_assert_not_null(f->rudp);
	return f;
}

static void tear_down(void *data)
{
	RudpFixture *f = data;
	chiaki_rudp_fini(f->rudp); // also closes the client socket
	CHIAKI_SOCKET_CLOSE(f->console);
	free(f);
}

// The packet header has 12 bits for the size. A longer message is refused before it takes a counter, because
// the console waits for a counter that never arrives.
static MunitResult test_ctrl_message_too_long(const MunitParameter params[], void *data)
{
	(void)params;
	RudpFixture *f = data;
	uint8_t message[CHIAKI_RUDP_CTRL_MESSAGE_SIZE_MAX + 1] = { 0 };
	const uint16_t counter = chiaki_rudp_get_local_counter(f->rudp);
	munit_assert_int(chiaki_rudp_send_ctrl_message(f->rudp, message, sizeof(message)), ==, CHIAKI_ERR_BUF_TOO_SMALL);
	munit_assert_uint16(chiaki_rudp_get_local_counter(f->rudp), ==, counter);

	munit_assert_int(chiaki_rudp_send_ctrl_message(f->rudp, message, sizeof(message) - 1), ==, CHIAKI_ERR_SUCCESS);
	static uint8_t received[0x2000];
	munit_assert_int(recv(f->console, (CHIAKI_SOCKET_BUF_TYPE)received, sizeof(received), 0), ==, 0xFFF);
	munit_assert_uint8(received[0], ==, 0xCF);
	munit_assert_uint8(received[1], ==, 0xFF);
	return MUNIT_OK;
}

MunitTest tests_rudp[] = {
	{ "/ctrl_message_too_long", test_ctrl_message_too_long, setup, tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};

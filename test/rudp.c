// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <munit.h>

#include <chiaki/remote/rudp.h>
#include <chiaki/thread.h>
#include <chiaki/time.h>

#include "test_log.h"

#include <errno.h>
#include <string.h>

#ifdef _WIN32
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

// Replaces send() in the library's code below, to fail the way a full network queue does.
static int send_error; // the error of the next send, 0 to send

static int test_send(chiaki_socket_t sock, const void *buf, size_t size, int flags)
{
	const int error = send_error;
	send_error = 0;
	if(!error)
		return (int)send(sock, (CHIAKI_SOCKET_BUF_TYPE)buf, size, flags);
#ifdef _WIN32
	WSASetLastError(error);
#else
	errno = error;
#endif
	return -1;
}

#define send test_send
#include "../lib/src/remote/rudp.c"
#undef send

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

// Registration and session requests with their keys travel in RUDP packets.
static MunitResult test_log_has_no_payload(const MunitParameter params[], void *data)
{
	(void)params;
	(void)data;
	static const char secret[] = "RP-Registkey: 5ec2e7";
	CollectedLog log;
	collected_log_init(&log);
	struct sockaddr_in a_addr, b_addr;
	chiaki_socket_t a = loopback_socket(&a_addr), b = loopback_socket(&b_addr);
	munit_assert_int(connect(a, (struct sockaddr *)&b_addr, sizeof(b_addr)), ==, 0);
	munit_assert_int(connect(b, (struct sockaddr *)&a_addr, sizeof(a_addr)), ==, 0);
	ChiakiRudp sender = chiaki_rudp_init(&a, &log.log), receiver = chiaki_rudp_init(&b, &log.log);

	RudpMessage message;
	munit_assert_int(chiaki_rudp_send_session_message(sender, 1, (uint8_t *)secret, sizeof(secret)), ==, CHIAKI_ERR_SUCCESS);
	munit_assert_int(chiaki_rudp_select_recv(receiver, 1500, &message), ==, CHIAKI_ERR_SUCCESS);
	chiaki_rudp_print_message(receiver, &message);
	munit_assert_not_null(message.subMessage);
	munit_assert_memory_equal(sizeof(secret), message.subMessage->data + 2, secret);
	chiaki_rudp_message_pointers_free(&message);

	munit_assert_false(collected_log_reveals(&log, secret, strlen(secret)));
	munit_assert_not_null(strstr(log.text, "Session Message"));
	chiaki_rudp_fini(sender);
	chiaki_rudp_fini(receiver);
	collected_log_fini(&log);
	return MUNIT_OK;
}

#ifdef _WIN32
#define ERROR_FULL WSAEWOULDBLOCK
#define ERROR_HARD WSAENETUNREACH
#else
#define ERROR_FULL EAGAIN
#define ERROR_HARD ENETUNREACH
#endif

/** Waits for a packet at the console. @return its size, 0 if none came */
static int console_receive(RudpFixture *f, uint8_t *buf, size_t buf_size, unsigned int timeout_ms)
{
	fd_set fds;
	FD_ZERO(&fds);
	FD_SET(f->console, &fds);
	struct timeval timeout = { timeout_ms / 1000, (timeout_ms % 1000) * 1000 };
	if(select((int)f->console + 1, &fds, NULL, NULL, &timeout) <= 0)
		return 0;
	return (int)recv(f->console, (CHIAKI_SOCKET_BUF_TYPE)buf, buf_size, 0);
}

// The network queue is full for a moment: the message counts as lost on the way and goes out again, instead of
// leaving a hole in the numbering that the console waits for.
static MunitResult test_send_queue_full(const MunitParameter params[], void *data)
{
	(void)params;
	RudpFixture *f = data;
	uint8_t message[] = { 0, 0, 0, 4, 0x01, 0xfe, 0, 0, 1, 2, 3, 4 };
	uint8_t received[64];

	send_error = ERROR_FULL;
	munit_assert_int(chiaki_rudp_send_ctrl_message(f->rudp, message, sizeof(message)), ==, CHIAKI_ERR_SUCCESS);
	munit_assert_int(console_receive(f, received, sizeof(received), 3000), ==, 10 + (int)sizeof(message));
	munit_assert_memory_equal(sizeof(message), received + 10, message);
	munit_assert_uint16(ntohs(*(chiaki_unaligned_uint16_t *)(received + 8)), ==, (uint16_t)(chiaki_rudp_get_local_counter(f->rudp) - 1));
	chiaki_rudp_ack_packet(f->rudp, chiaki_rudp_get_local_counter(f->rudp));

	send_error = ERROR_FULL;
	munit_assert_int(chiaki_rudp_send_switch_to_stream_connection_message(f->rudp), ==, CHIAKI_ERR_SUCCESS);
	munit_assert_int(console_receive(f, received, sizeof(received), 3000), >, 0);
	return MUNIT_OK;
}

// Any other error still ends the connection, and nothing is sent later.
static MunitResult test_send_failed(const MunitParameter params[], void *data)
{
	(void)params;
	RudpFixture *f = data;
	uint8_t message[] = { 0, 0, 0, 0, 0x01, 0xfe, 0, 0 };
	uint8_t received[64];
	send_error = ERROR_HARD;
	munit_assert_int(chiaki_rudp_send_ctrl_message(f->rudp, message, sizeof(message)), ==, CHIAKI_ERR_NETWORK);
	munit_assert_int(console_receive(f, received, sizeof(received), 1000), ==, 0);
	return MUNIT_OK;
}

// The console can ask once more for the hole it already has. That is no answer to the first RUDP message, and it
// must not cost one of the tries.
static MunitResult test_late_hole_punch_packet(const MunitParameter params[], void *data)
{
	(void)params;
	RudpFixture *f = data;
	struct sockaddr_in client;
	socklen_t client_size = sizeof(client);
	munit_assert_int(getsockname(((RudpInstance *)f->rudp)->sock, (struct sockaddr *)&client, &client_size), ==, 0);
	for(uint8_t type = 0x06; type <= 0x07; type++)
	{
		const uint8_t late[88] = { type };
		const uint8_t init_response[] = { 0xC0, 24, 0x24, 0x4F, 0x24, 0x4F, 0xD0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
		munit_assert_int(sendto(f->console, (CHIAKI_SOCKET_BUF_TYPE)late, sizeof(late), 0, (struct sockaddr *)&client, client_size), >, 0);
		munit_assert_int(sendto(f->console, (CHIAKI_SOCKET_BUF_TYPE)init_response, sizeof(init_response), 0, (struct sockaddr *)&client, client_size), >, 0);
		RudpMessage message;
		munit_assert_int(chiaki_rudp_send_recv(f->rudp, &message, NULL, 0, 0, INIT_REQUEST, INIT_RESPONSE, 8, 1), ==, CHIAKI_ERR_SUCCESS);
		munit_assert_size(message.data_size, ==, sizeof(init_response) - 8);
		chiaki_rudp_message_pointers_free(&message);
	}

	// Only such packets: the wait still ends
	const uint8_t late[88] = { 0x06 };
	munit_assert_int(sendto(f->console, (CHIAKI_SOCKET_BUF_TYPE)late, sizeof(late), 0, (struct sockaddr *)&client, client_size), >, 0);
	RudpMessage message;
	const uint64_t start = chiaki_time_now_monotonic_ms();
	munit_assert_int(chiaki_rudp_select_recv(f->rudp, 1500, &message), ==, CHIAKI_ERR_TIMEOUT);
	munit_assert_uint64(chiaki_time_now_monotonic_ms() - start, <, 1500);
	return MUNIT_OK;
}

// The ctrl thread can meet such a packet too. Read as a RUDP message, its bytes could acknowledge or even end something.
static MunitResult test_late_hole_punch_packet_ctrl(const MunitParameter params[], void *data)
{
	(void)params;
	RudpFixture *f = data;
	struct sockaddr_in client;
	socklen_t client_size = sizeof(client);
	munit_assert_int(getsockname(((RudpInstance *)f->rudp)->sock, (struct sockaddr *)&client, &client_size), ==, 0);
	const uint8_t late[88] = { 0x06, 0, 0, 0, 1, 2, 0xC0 }; // 0xC0 is where RUDP has the type of a finish message
	munit_assert_int(sendto(f->console, (CHIAKI_SOCKET_BUF_TYPE)late, sizeof(late), 0, (struct sockaddr *)&client, client_size), >, 0);
	RudpMessage message;
	memset(&message, 0xff, sizeof(message));
	munit_assert_int(chiaki_rudp_recv_only(f->rudp, 1500, &message), ==, CHIAKI_ERR_SUCCESS);
	munit_assert_uint8(message.subtype, ==, 0);
	munit_assert_size(message.data_size, ==, 0);
	munit_assert_null(message.data);
	munit_assert_null(message.subMessage);
	return MUNIT_OK;
}

MunitTest tests_rudp[] = {
	{ "/late_hole_punch_packet_ctrl", test_late_hole_punch_packet_ctrl, setup, tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/late_hole_punch_packet", test_late_hole_punch_packet, setup, tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/send_queue_full", test_send_queue_full, setup, tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/send_failed", test_send_failed, setup, tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/log_has_no_payload", test_log_has_no_payload, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/ctrl_message_too_long", test_ctrl_message_too_long, setup, tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};

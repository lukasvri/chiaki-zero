// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <munit.h>

#include <chiaki/rpcrypt.h>
#include <chiaki/regist.h>
#include <chiaki/thread.h>
#include <chiaki/time.h>

#include "test_log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

static const uint8_t ambassador[CHIAKI_RPCRYPT_KEY_SIZE] = { 0x13, 0x37, 0xde, 0xad, 0xbe, 0xef, 0xc0, 0xff, 0xee, 0x42, 0x63, 0x68, 0x69, 0x61, 0x6b, 0x69 };
static const uint32_t pin = 13374201;
static const char * const psn_id = "ChiakiNanami1337";

static MunitResult test_aeropause_ps4_pre10(const MunitParameter params[], void *user)
{
	uint8_t expected[CHIAKI_RPCRYPT_KEY_SIZE] = { 0x0b, 0xe1, 0x2f, 0xbb, 0x4c, 0x7c, 0x99, 0x4a, 0x41, 0x1e, 0x2d, 0x4c, 0xa4, 0x19, 0xf4, 0x35 };
	uint8_t aeropause[CHIAKI_RPCRYPT_KEY_SIZE];
	chiaki_rpcrypt_aeropause_ps4_pre10(aeropause, ambassador);
	munit_assert_memory_equal(sizeof(expected), aeropause, expected);
	return MUNIT_OK;
}

static MunitResult test_pin_bright_ps4_pre10(const MunitParameter params[], void *user)
{
	uint8_t expected[CHIAKI_RPCRYPT_KEY_SIZE] = { 0x3f, 0xd0, 0xd6, 0x4f, 0xdc, 0xbb, 0x3e, 0xcc, 0x50, 0xba, 0xed, 0xef, 0x97, 0x34, 0xc7, 0xc9 };
	ChiakiRPCrypt rpcrypt;
	chiaki_rpcrypt_init_regist_ps4_pre10(&rpcrypt, ambassador, pin);
	munit_assert_memory_equal(sizeof(expected), rpcrypt.bright, expected);
	return MUNIT_OK;
}

static MunitResult test_request_payload_ps4_pre10(const MunitParameter params[], void *user)
{
	uint8_t expected[] = {
		0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41,
		0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41,
		0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41,
		0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41,
		0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41,
		0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41,
		0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41,
		0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41,
		0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x0b, 0xe1, 0x2f, 0xbb,
		0x4c, 0x7c, 0x99, 0x4a, 0x41, 0x1e, 0x2d, 0x4c, 0xa4, 0x19, 0xf4, 0x35, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41,
		0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41,
		0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41,
		0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41,
		0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41,
		0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41, 0x41,
		0xf2, 0xfd, 0x4d, 0xdc, 0x86, 0x21, 0xda, 0x3d, 0x9f, 0x35, 0xf3, 0xdf, 0x82, 0x58, 0x65, 0x08, 0x6f, 0xb5, 0xee, 0xd1, 0x1e, 0xdd, 0xdd, 0xaa, 0x5a, 0xce, 0x28, 0xdf, 0x2f, 0x13, 0x9c, 0x0c,
		0x66, 0x6f, 0xec, 0x1c, 0x5d, 0xd1, 0x9f, 0x08, 0x15, 0xdd, 0x5c, 0x61, 0x57, 0xe6, 0xad, 0x69, 0x60, 0x12, 0x67, 0x2d, 0x4b, 0x64,
	};

	ChiakiRPCrypt rpcrypt;

	uint8_t payload[0x400];
	size_t payload_size = sizeof(payload);
	ChiakiErrorCode err = chiaki_regist_request_payload_format(CHIAKI_TARGET_PS4_9, ambassador, payload, &payload_size, &rpcrypt, psn_id, NULL, pin, NULL);
	munit_assert_int(err, ==, CHIAKI_ERR_SUCCESS);
	munit_assert_size(payload_size, ==, sizeof(expected));
	munit_assert_memory_equal(sizeof(expected), payload, expected);
	return MUNIT_OK;
}

typedef struct
{
	chiaki_socket_t search_sock;
	chiaki_socket_t request_sock;
	bool answered;
} FakeConsole;

/** Whether something arrives on the socket in time. Also for a socket that accepts, unlike chiaki_stop_pipe_select_single(). */
static bool wait_readable(chiaki_socket_t sock)
{
	fd_set fds;
	FD_ZERO(&fds);
	FD_SET(sock, &fds);
	struct timeval timeout = { 5, 0 };
	return select((int)sock + 1, &fds, NULL, NULL, &timeout) == 1;
}

/** What a console does with the first part of the request: get the ambassador back out of it. */
static void ambassador_from_request(ChiakiTarget target, const uint8_t *payload, uint8_t *out)
{
	uint8_t aeropause[CHIAKI_RPCRYPT_KEY_SIZE];
	memcpy(aeropause, payload + 0x191, 8);
	memcpy(aeropause + 8, payload + 0xc7, 8);
	// Every byte is mapped on its own, so trying all values finds it
	for(unsigned int v = 0; v < 0x100; v++)
	{
		uint8_t guess[CHIAKI_RPCRYPT_KEY_SIZE], result[CHIAKI_RPCRYPT_KEY_SIZE];
		memset(guess, (int)v, sizeof(guess));
		chiaki_rpcrypt_aeropause(target, payload[0] >> 3, result, guess);
		for(size_t i = 0; i < sizeof(result); i++)
		{
			if(result[i] == aeropause[i])
				out[i] = (uint8_t)v;
		}
	}
}

static void *fake_console_thread_func(void *user)
{
	FakeConsole *console = user;
	uint8_t request[0x800];
	struct sockaddr_in client;
	socklen_t client_size = sizeof(client);
	if(!wait_readable(console->search_sock)
		|| recvfrom(console->search_sock, (void *)request, sizeof(request), 0, (struct sockaddr *)&client, &client_size) <= 0)
		return NULL;
	sendto(console->search_sock, "RES3", 5, 0, (struct sockaddr *)&client, client_size);

	if(!wait_readable(console->request_sock))
		return NULL;
	chiaki_socket_t sock = accept(console->request_sock, NULL, NULL);
	if(CHIAKI_SOCKET_IS_INVALID(sock))
		return NULL;
	size_t size = 0, payload_off = 0, payload_size = 0;
	while(!payload_off || size < payload_off + payload_size)
	{
		if(!wait_readable(sock))
			goto done;
		int received = (int)recv(sock, (void *)(request + size), (int)(sizeof(request) - 1 - size), 0);
		if(received <= 0)
			goto done;
		size += received;
		request[size] = 0;
		const char *length = strstr((char *)request, "Content-Length: ");
		const char *end = length ? strstr(length, "\r\n\r\n") : NULL;
		if(!payload_off && end)
		{
			payload_off = (size_t)(end + 4 - (char *)request);
			payload_size = strtoul(length + 16, NULL, 10);
		}
	}

	uint8_t request_ambassador[CHIAKI_RPCRYPT_KEY_SIZE] = { 0 };
	const uint8_t *payload = request + payload_off;
	ambassador_from_request(CHIAKI_TARGET_PS5_1, payload, request_ambassador);
	ChiakiRPCrypt crypt;
	chiaki_rpcrypt_init_regist(&crypt, CHIAKI_TARGET_PS5_1, request_ambassador, payload[0x18d] & 0x1f, pin);

	uint8_t answer[] =
		"AP-Key: wifi-password\r\n"
		"PS5-Mac: c0ffee123456\r\n"
		"PS5-RegistKey: 3565633265376139\r\n"
		"RP-KeyType: 2\r\n"
		"RP-Key: 00112233445566778899aabbccddeeff\r\n";
	const size_t answer_size = sizeof(answer) - 1;
	chiaki_rpcrypt_encrypt(&crypt, 0, answer, answer, answer_size);
	char header[0x100];
	int header_size = snprintf(header, sizeof(header),
			"HTTP/1.1 200 OK\r\nContent-Length: %u\r\nRP-Nonce: AQIDBAUGBwgJCgsMDQ4PEA==\r\n\r\n", (unsigned int)answer_size);
	console->answered = send(sock, header, header_size, 0) == header_size
		&& send(sock, (const char *)answer, (int)answer_size, 0) == (int)answer_size;
done:
	CHIAKI_SOCKET_CLOSE(sock);
	return NULL;
}

typedef struct
{
	ChiakiRegistEventType type;
	ChiakiRegisteredHost host;
} RegistResult;

static void regist_cb(ChiakiRegistEvent *event, void *user)
{
	RegistResult *result = user;
	result->type = event->type;
	if(event->registered_host)
		result->host = *event->registered_host;
}

// Linking a console at the verbose level: the app gets the keys, the log does not.
static MunitResult test_log_has_no_secrets(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	// The port is fixed, so an address of its own, like the test of the same name in session.c
	struct sockaddr_in addr;
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = htons(9295);
	addr.sin_addr.s_addr = htonl(0x7f000000 | (uint32_t)munit_rand_int_range(0x10000, 0xfffffe));
	FakeConsole console;
	memset(&console, 0, sizeof(console));
	console.search_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	console.request_sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	munit_assert_false(CHIAKI_SOCKET_IS_INVALID(console.search_sock));
	munit_assert_false(CHIAKI_SOCKET_IS_INVALID(console.request_sock));
	if(bind(console.search_sock, (struct sockaddr *)&addr, sizeof(addr)) != 0
		|| bind(console.request_sock, (struct sockaddr *)&addr, sizeof(addr)) != 0)
	{
		CHIAKI_SOCKET_CLOSE(console.search_sock); // macOS has only 127.0.0.1
		CHIAKI_SOCKET_CLOSE(console.request_sock);
		return MUNIT_SKIP;
	}
	munit_assert_int(listen(console.request_sock, 1), ==, 0);
	ChiakiThread thread;
	munit_assert_int(chiaki_thread_create(&thread, fake_console_thread_func, &console), ==, CHIAKI_ERR_SUCCESS);

	char host[INET_ADDRSTRLEN];
	munit_assert_not_null(inet_ntop(AF_INET, &addr.sin_addr, host, sizeof(host)));
	CollectedLog log;
	collected_log_init(&log);
	ChiakiRegistInfo info;
	memset(&info, 0, sizeof(info));
	info.target = CHIAKI_TARGET_PS5_1;
	info.host = host;
	memcpy(info.psn_account_id, "\xa1\xb2\xc3\xd4\xe5\xf6\x07\x18", CHIAKI_PSN_ACCOUNT_ID_SIZE);
	info.pin = pin;
	RegistResult result;
	memset(&result, 0, sizeof(result));
	ChiakiRegist regist;
	munit_assert_int(chiaki_regist_start(&regist, &log.log, &info, regist_cb, &result), ==, CHIAKI_ERR_SUCCESS);
	chiaki_regist_fini(&regist); // waits for the end
	chiaki_thread_join(&thread, NULL);
	CHIAKI_SOCKET_CLOSE(console.search_sock);
	CHIAKI_SOCKET_CLOSE(console.request_sock);

	// It worked, so the keys were there to be logged
	munit_assert_true(console.answered);
	munit_assert_int(result.type, ==, CHIAKI_REGIST_EVENT_TYPE_FINISHED_SUCCESS);
	static const uint8_t rp_key[] = { 0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff };
	munit_assert_memory_equal(sizeof(rp_key), result.host.rp_key, rp_key);
	munit_assert_memory_equal(8, result.host.rp_regist_key, "5ec2e7a9");

	static const char *const secrets[] = {
		"wifi-password", "c0ffee123456", "3565633265376139", "5ec2e7a9", "00112233445566778899aabbccddeeff",
		"AQIDBAUGBwgJCgsMDQ4PEA==", // in the header of the answer
		"10.0.2.15" // in the header of the request, which has no key but an address
	};
	for(size_t i = 0; i < sizeof(secrets) / sizeof(secrets[0]); i++)
		munit_assert_false(collected_log_reveals(&log, secrets[i], strlen(secrets[i])));
	munit_assert_false(collected_log_reveals(&log, rp_key, sizeof(rp_key)));
	munit_assert_false(collected_log_reveals(&log, info.psn_account_id, sizeof(info.psn_account_id)));
	munit_assert_not_null(strstr(log.text, "POST /sie/ps5/rp/sess/rgst HTTP/1.1"));
	munit_assert_not_null(strstr(log.text, "HTTP/1.1 200 OK"));
	munit_assert_not_null(strstr(log.text, "RP-KeyType: 2"));

	collected_log_fini(&log);
	return MUNIT_OK;
}

// The RUDP session starts right after both sides accepted the hole. A console that is slow to listen has 4 s for that.
static MunitResult test_psn_slow_console(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	chiaki_socket_t socks[2];
	struct sockaddr_in addrs[2];
	for(size_t i = 0; i < 2; i++)
	{
		socks[i] = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
		munit_assert_false(CHIAKI_SOCKET_IS_INVALID(socks[i]));
		memset(&addrs[i], 0, sizeof(addrs[i]));
		addrs[i].sin_family = AF_INET;
		addrs[i].sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		munit_assert_int(bind(socks[i], (struct sockaddr *)&addrs[i], sizeof(addrs[i])), ==, 0);
		socklen_t size = sizeof(addrs[i]);
		munit_assert_int(getsockname(socks[i], (struct sockaddr *)&addrs[i], &size), ==, 0);
	}
	munit_assert_int(connect(socks[0], (struct sockaddr *)&addrs[1], sizeof(addrs[1])), ==, 0);

	ChiakiHolepunchRegistInfo holepunch_info;
	memset(&holepunch_info, 0, sizeof(holepunch_info));
	strcpy(holepunch_info.regist_local_ip, "127.0.0.1");
	ChiakiRegistInfo info;
	memset(&info, 0, sizeof(info));
	info.target = CHIAKI_TARGET_PS5_1;
	info.holepunch_info = &holepunch_info;
	info.rudp = chiaki_rudp_init(&socks[0], get_test_log());
	munit_assert_not_null(info.rudp);
	RegistResult result;
	memset(&result, 0, sizeof(result));
	ChiakiRegist regist;
	const uint64_t start = chiaki_time_now_monotonic_ms();
	munit_assert_int(chiaki_regist_start(&regist, get_test_log(), &info, regist_cb, &result), ==, CHIAKI_ERR_SUCCESS);
	chiaki_regist_fini(&regist); // waits for the end
	munit_assert_uint64(chiaki_time_now_monotonic_ms() - start, >=, 3900);
	munit_assert_int(result.type, ==, CHIAKI_REGIST_EVENT_TYPE_FINISHED_FAILED);
	chiaki_rudp_fini(info.rudp); // also closes its socket
	CHIAKI_SOCKET_CLOSE(socks[1]);
	return MUNIT_OK;
}

MunitTest tests_regist[] = {
	{ "/psn_slow_console", test_psn_slow_console, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{
		"/aeropause_ps4_pre10",
		test_aeropause_ps4_pre10,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{
		"/pin_bright_ps4_pre10",
		test_pin_bright_ps4_pre10,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{
		"/request_payload_ps4_pre10",
		test_request_payload_ps4_pre10,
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
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};

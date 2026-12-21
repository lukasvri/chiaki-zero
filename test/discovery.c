// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <munit.h>

#include <chiaki/discovery.h>
#include <chiaki/discoveryservice.h>
#include <chiaki/thread.h>

#include "test_log.h"

#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#endif

// The service with memory that can run out: allocation number alloc_fail_at fails, and what is not freed is counted.
// Only while alloc_fail_at is set, because the other tests use the service from several threads.
static int alloc_fail_at, alloc_calls, alloc_live;

static bool alloc_fails(void)
{
	if(!alloc_fail_at)
		return false;
	if(++alloc_calls == alloc_fail_at)
		return true;
	alloc_live++;
	return false;
}

static void *test_malloc(size_t size) { return alloc_fails() ? NULL : malloc(size); }
static void *test_calloc(size_t count, size_t size) { return alloc_fails() ? NULL : calloc(count, size); }
static char *test_strdup(const char *str) { return alloc_fails() ? NULL : strdup(str); }
static void test_free(void *ptr)
{
	if(ptr && alloc_fail_at)
		alloc_live--;
	free(ptr);
}

#undef strdup
#define malloc test_malloc
#define calloc test_calloc
#define strdup test_strdup
#define free test_free
#include "../lib/src/discoveryservice.c"
#undef malloc
#undef calloc
#undef strdup
#undef free

static const char standby_response[] =
	"HTTP/1.1 620 Server Standby\r\n"
	"host-id:0123456789AB\r\n"
	"host-type:PS5\r\n"
	"host-name:TestConsole\r\n"
	"host-request-port:997\r\n"
	"system-version:09000000\r\n"
	"device-discovery-protocol-version:00030010\r\n"
	"\r\n";

typedef struct
{
	ChiakiMutex mutex;
	ChiakiCond cond;
	bool received;
	char host_addr[INET6_ADDRSTRLEN];
} DiscoveryTestState;

static void discovery_cb(ChiakiDiscoveryHost *host, void *user)
{
	DiscoveryTestState *state = user;
	chiaki_mutex_lock(&state->mutex);
	if(host->host_addr)
		strncpy(state->host_addr, host->host_addr, sizeof(state->host_addr) - 1);
	state->received = true;
	chiaki_cond_signal(&state->cond);
	chiaki_mutex_unlock(&state->mutex);
}

static bool received_pred(void *user)
{
	return ((DiscoveryTestState *)user)->received;
}

static MunitResult test_discovery_response_addr(const MunitParameter params[], void *user)
{
	bool ipv6 = strcmp(munit_parameters_get(params, "family"), "inet6") == 0;
	int family = ipv6 ? AF_INET6 : AF_INET;
	const char *loopback = ipv6 ? "::1" : "127.0.0.1";

	// skip if the family (e.g. IPv6) is not available on this machine
	chiaki_socket_t sender = socket(family, SOCK_DGRAM, IPPROTO_UDP);
	if(CHIAKI_SOCKET_IS_INVALID(sender))
		return MUNIT_SKIP;

	ChiakiDiscovery discovery;
	if(chiaki_discovery_init(&discovery, get_test_log(), (sa_family_t)family) != CHIAKI_ERR_SUCCESS)
	{
		CHIAKI_SOCKET_CLOSE(sender);
		return MUNIT_SKIP;
	}

	// find out which port discovery is bound to and send it a response from loopback
	struct sockaddr_storage bound;
	socklen_t bound_len = sizeof(bound);
	munit_assert_int(getsockname(discovery.socket, (struct sockaddr *)&bound, &bound_len), ==, 0);

	struct sockaddr_storage dst;
	memset(&dst, 0, sizeof(dst));
	socklen_t dst_len;
	if(ipv6)
	{
		struct sockaddr_in6 *a = (struct sockaddr_in6 *)&dst;
		a->sin6_family = AF_INET6;
		a->sin6_port = ((struct sockaddr_in6 *)&bound)->sin6_port;
		inet_pton(AF_INET6, loopback, &a->sin6_addr);
		dst_len = sizeof(*a);
	}
	else
	{
		struct sockaddr_in *a = (struct sockaddr_in *)&dst;
		a->sin_family = AF_INET;
		a->sin_port = ((struct sockaddr_in *)&bound)->sin_port;
		inet_pton(AF_INET, loopback, &a->sin_addr);
		dst_len = sizeof(*a);
	}

	DiscoveryTestState state;
	memset(&state, 0, sizeof(state));
	chiaki_mutex_init(&state.mutex, false);
	chiaki_cond_init(&state.cond);

	ChiakiDiscoveryThread thread;
	munit_assert_int(chiaki_discovery_thread_start(&thread, &discovery, discovery_cb, &state), ==, CHIAKI_ERR_SUCCESS);

	munit_assert_int((int)sendto(sender, standby_response, sizeof(standby_response) - 1, 0, (struct sockaddr *)&dst, dst_len), ==, (int)(sizeof(standby_response) - 1));

	chiaki_mutex_lock(&state.mutex);
	chiaki_cond_timedwait_pred(&state.cond, &state.mutex, 2000, received_pred, &state);
	bool received = state.received;
	chiaki_mutex_unlock(&state.mutex);

	chiaki_discovery_thread_stop(&thread);
	chiaki_discovery_fini(&discovery);
	CHIAKI_SOCKET_CLOSE(sender);
	chiaki_cond_fini(&state.cond);
	chiaki_mutex_fini(&state.mutex);

	munit_assert_true(received);
	// the full sender address must be reported, not a truncated one
	munit_assert_string_equal(state.host_addr, loopback);
	return MUNIT_OK;
}

typedef struct
{
	ChiakiMutex mutex;
	ChiakiCond cond;
	bool found;
	bool lost;
} ServiceTestState;

static void service_cb(ChiakiDiscoveryHost *hosts, size_t hosts_count, void *user)
{
	(void)hosts;
	ServiceTestState *state = user;
	chiaki_mutex_lock(&state->mutex);
	if(hosts_count > 0)
		state->found = true;
	else if(state->found)
		state->lost = true;
	chiaki_mutex_unlock(&state->mutex);
	chiaki_cond_signal(&state->cond);
}

static bool lost_pred(void *user)
{
	return ((ServiceTestState *)user)->lost;
}

// A console that appears and disappears is logged, its id is not.
static MunitResult test_service_log_has_no_id(const MunitParameter params[], void *user)
{
	(void)params;
	(void)user;

	ServiceTestState state;
	memset(&state, 0, sizeof(state));
	chiaki_mutex_init(&state.mutex, false);
	chiaki_cond_init(&state.cond);
	CollectedLog log;
	collected_log_init(&log);

	struct sockaddr_storage addr;
	memset(&addr, 0, sizeof(addr));
	struct sockaddr_in *addr_in = (struct sockaddr_in *)&addr;
	addr_in->sin_family = AF_INET;
	addr_in->sin_addr.s_addr = htonl(INADDR_LOOPBACK);

	ChiakiDiscoveryServiceOptions options;
	memset(&options, 0, sizeof(options));
	options.hosts_max = 2;
	options.host_drop_pings = 0; // lost at the next ping
	options.ping_initial_ms = 300;
	options.ping_ms = 300;
	options.send_addr = &addr;
	options.send_addr_size = sizeof(*addr_in);
	options.cb = service_cb;
	options.cb_user = &state;
	ChiakiDiscoveryService service;
	memset(&service, 0, sizeof(service));
	munit_assert_int(chiaki_discovery_service_init(&service, &options, &log.log), ==, CHIAKI_ERR_SUCCESS);

	struct sockaddr_in bound;
	socklen_t bound_len = sizeof(bound);
	munit_assert_int(getsockname(service.discovery.socket, (struct sockaddr *)&bound, &bound_len), ==, 0);
	addr_in->sin_port = bound.sin_port;
	chiaki_socket_t sender = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	munit_assert_false(CHIAKI_SOCKET_IS_INVALID(sender));
	munit_assert_int((int)sendto(sender, standby_response, sizeof(standby_response) - 1, 0, (struct sockaddr *)addr_in, sizeof(*addr_in)), ==, (int)(sizeof(standby_response) - 1));

	chiaki_mutex_lock(&state.mutex);
	chiaki_cond_timedwait_pred(&state.cond, &state.mutex, 5000, lost_pred, &state);
	const bool lost = state.lost;
	chiaki_mutex_unlock(&state.mutex);

	chiaki_discovery_service_fini(&service);
	CHIAKI_SOCKET_CLOSE(sender);
	munit_assert_true(lost);
	munit_assert_false(collected_log_reveals(&log, "0123456789AB", 12));
	munit_assert_not_null(strstr(log.text, "detected new host"));
	munit_assert_not_null(strstr(log.text, "no longer available"));

	collected_log_fini(&log);
	chiaki_cond_fini(&state.cond);
	chiaki_mutex_fini(&state.mutex);
	return MUNIT_OK;
}

// A service that could not start leaves nothing behind, wherever it failed: the caller has nothing to clean up.
static MunitResult test_service_init_fails(const MunitParameter params[], void *user)
{
	(void)params;
	(void)user;
	struct sockaddr_storage addr, broadcast_addr;
	memset(&addr, 0, sizeof(addr)); // no address family, so that the socket fails when the memory did not
	memset(&broadcast_addr, 0, sizeof(broadcast_addr));
	char host[] = "127.0.0.1";
	ChiakiDiscoveryServiceOptions options;
	memset(&options, 0, sizeof(options));
	options.hosts_max = 1;
	options.send_addr = &addr;
	options.send_addr_size = sizeof(struct sockaddr_in);
	options.send_host = host;
	options.broadcast_addrs = &broadcast_addr;
	options.broadcast_num = 1;

	ChiakiErrorCode err = CHIAKI_ERR_MEMORY;
	int fail_at = 0;
	while(err == CHIAKI_ERR_MEMORY)
	{
		alloc_calls = alloc_live = 0;
		alloc_fail_at = ++fail_at;
		ChiakiDiscoveryService service;
		err = chiaki_discovery_service_init(&service, &options, get_test_log());
		alloc_fail_at = 0;
		if(alloc_live)
			munit_errorf("%d allocations left when number %d failed", alloc_live, fail_at);
	}
	munit_assert_int(err, ==, CHIAKI_ERR_INVALID_DATA);
	munit_assert_int(fail_at, ==, 6); // each of the five allocations has failed once
	return MUNIT_OK;
}

/** One bad packet must not end the search: a console found by its address would stay lost until the app restarts. */
static MunitResult test_discovery_survives_recv_error(const MunitParameter params[], void *user)
{
	chiaki_socket_t sender = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	munit_assert_false(CHIAKI_SOCKET_IS_INVALID(sender));
	ChiakiDiscovery discovery;
	munit_assert_int(chiaki_discovery_init(&discovery, get_test_log(), AF_INET), ==, CHIAKI_ERR_SUCCESS);
	struct sockaddr_in dst;
	socklen_t dst_len = sizeof(dst);
	munit_assert_int(getsockname(discovery.socket, (struct sockaddr *)&dst, &dst_len), ==, 0);
	dst.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

	DiscoveryTestState state;
	memset(&state, 0, sizeof(state));
	chiaki_mutex_init(&state.mutex, false);
	chiaki_cond_init(&state.cond);
	ChiakiDiscoveryThread thread;
	munit_assert_int(chiaki_discovery_thread_start(&thread, &discovery, discovery_cb, &state), ==, CHIAKI_ERR_SUCCESS);

	if(strcmp(munit_parameters_get(params, "error"), "port_unreachable") == 0)
	{
		// Ping a port that nothing listens on, like the PS4 port of a PS5: Windows reports the refusal on the next recvfrom
		chiaki_socket_t closed = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
		munit_assert_false(CHIAKI_SOCKET_IS_INVALID(closed));
		struct sockaddr_in closed_addr;
		memset(&closed_addr, 0, sizeof(closed_addr));
		closed_addr.sin_family = AF_INET;
		closed_addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		socklen_t closed_len = sizeof(closed_addr);
		munit_assert_int(bind(closed, (struct sockaddr *)&closed_addr, closed_len), ==, 0);
		munit_assert_int(getsockname(closed, (struct sockaddr *)&closed_addr, &closed_len), ==, 0);
		CHIAKI_SOCKET_CLOSE(closed);
		ChiakiDiscoveryPacket packet = { 0 };
		packet.cmd = CHIAKI_DISCOVERY_CMD_SRCH;
		packet.protocol_version = CHIAKI_DISCOVERY_PROTOCOL_VERSION_PS4;
		munit_assert_int(chiaki_discovery_send(&discovery, &packet, (struct sockaddr *)&closed_addr, closed_len), ==, CHIAKI_ERR_SUCCESS);
	}
	else
	{
		// Longer than the receive buffer: an error on Windows, cut off on POSIX
		static const char too_long[600] = { 0 };
		munit_assert_int((int)sendto(sender, too_long, sizeof(too_long), 0, (struct sockaddr *)&dst, dst_len), ==, (int)sizeof(too_long));
	}

	// Let the thread run into the error before the answer arrives
	chiaki_mutex_lock(&state.mutex);
	chiaki_cond_timedwait_pred(&state.cond, &state.mutex, 200, received_pred, &state);
	munit_assert_int((int)sendto(sender, standby_response, sizeof(standby_response) - 1, 0, (struct sockaddr *)&dst, dst_len), ==, (int)(sizeof(standby_response) - 1));
	chiaki_cond_timedwait_pred(&state.cond, &state.mutex, 2000, received_pred, &state);
	bool received = state.received;
	chiaki_mutex_unlock(&state.mutex);

	chiaki_discovery_thread_stop(&thread);
	chiaki_discovery_fini(&discovery);
	CHIAKI_SOCKET_CLOSE(sender);
	chiaki_cond_fini(&state.cond);
	chiaki_mutex_fini(&state.mutex);

	munit_assert_true(received);
	return MUNIT_OK;
}

static char *family_params[] = {
	"inet", "inet6", NULL
};

static MunitParameterEnum params[] = {
	{ "family", family_params },
	{ NULL, NULL }
};

static char *error_params[] = {
	"port_unreachable", "too_long", NULL
};

static MunitParameterEnum params_recv_error[] = {
	{ "error", error_params },
	{ NULL, NULL }
};

MunitTest tests_discovery[] = {
	{
		"/response_addr",
		test_discovery_response_addr,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		params
	},
	{
		"/service_log_has_no_id",
		test_service_log_has_no_id,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{
		"/service_init_fails",
		test_service_init_fails,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{
		"/survives_recv_error",
		test_discovery_survives_recv_error,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		params_recv_error
	},
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};

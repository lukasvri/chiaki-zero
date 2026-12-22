// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <munit.h>

#include <chiaki/senkusha.h>

// Tailscale subnet route (laptop log 2026-12-21): the inbound test passed at 1454 only because the tunnel
// fragmented the packets, the outbound test found the real 1280. The console must be asked for 1280.
static MunitResult test_inbound_mtu_tunnel(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	munit_assert_uint32(chiaki_senkusha_inbound_mtu(1454, 1280), ==, 1280);
	return MUNIT_OK;
}

// Plain LAN: both directions carry full packets, nothing changes.
static MunitResult test_inbound_mtu_lan(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	munit_assert_uint32(chiaki_senkusha_inbound_mtu(1454, 1454), ==, 1454);
	return MUNIT_OK;
}

// A smaller inbound value is never raised by a larger outbound one.
static MunitResult test_inbound_mtu_never_raised(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	munit_assert_uint32(chiaki_senkusha_inbound_mtu(1234, 1454), ==, 1234);
	return MUNIT_OK;
}

// No outbound measurement (0): keep the inbound value instead of asking for nothing.
static MunitResult test_inbound_mtu_no_outbound(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	munit_assert_uint32(chiaki_senkusha_inbound_mtu(1454, 0), ==, 1454);
	return MUNIT_OK;
}

// A path that carries packets up to `limit`. Probes number stall_from .. stall_from + stall_count - 1 get no
// answer whatever their size, like a short Wi-Fi stall.
typedef struct
{
	uint32_t limit;
	unsigned int stall_from, stall_count;
	unsigned int probes;
	ChiakiErrorCode err;
} FakePath;

static ChiakiErrorCode fake_probe(uint32_t size, uint32_t attempt, bool *success, void *user)
{
	(void)attempt;
	FakePath *path = user;
	const unsigned int n = path->probes++;
	const bool stalled = n >= path->stall_from && n < path->stall_from + path->stall_count;
	*success = !stalled && size <= path->limit;
	return path->err;
}

static uint32_t search(FakePath *path, uint32_t start)
{
	uint32_t mtu = 0;
	munit_assert_int(chiaki_senkusha_search_mtu(576, 1454, start, 3, fake_probe, path, &mtu), ==, CHIAKI_ERR_SUCCESS);
	return mtu;
}

static MunitResult test_search_mtu(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	FakePath lan = { .limit = 1500 };
	munit_assert_uint32(search(&lan, 1454), ==, 1454);
	munit_assert_uint(lan.probes, ==, 1); // no extra round trips on a normal network

	static const uint32_t limits[] = { 576, 577, 1015, 1016, 1200, 1280, 1420, 1452, 1453 };
	for(size_t i=0; i<sizeof(limits) / sizeof(limits[0]); i++)
	{
		FakePath path = { .limit = limits[i] };
		munit_assert_uint32(search(&path, 1454), ==, limits[i]);
		FakePath out = { .limit = limits[i] }; // the outbound test starts at the inbound result
		munit_assert_uint32(search(&out, 1280), ==, limits[i]);
	}
	return MUNIT_OK;
}

// A stall must not lock the session to a small packet size, wherever in the search it hits.
static MunitResult test_search_mtu_stall(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	for(unsigned int count=1; count<=9; count++)
	{
		FakePath lan = { .limit = 1500, .stall_from = 0, .stall_count = count };
		munit_assert_uint32(search(&lan, 1454), ==, 1454);
	}
	for(unsigned int from=0; from<12; from++)
	{
		FakePath tunnel = { .limit = 1280, .stall_from = from, .stall_count = 3 };
		munit_assert_uint32(search(&tunnel, 1454), ==, 1280);
	}
	return MUNIT_OK;
}

static MunitResult test_search_mtu_error(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	FakePath path = { .limit = 1280, .err = CHIAKI_ERR_CANCELED };
	uint32_t mtu = 0;
	munit_assert_int(chiaki_senkusha_search_mtu(576, 1454, 1454, 3, fake_probe, &path, &mtu), ==, CHIAKI_ERR_CANCELED);
	munit_assert_uint(path.probes, ==, 1);
	return MUNIT_OK;
}

// A round trip of 1 ms must not mean that a packet delayed by 6 ms counts as lost.
static MunitResult test_mtu_timeout(const MunitParameter params[], void *user)
{
	(void)params; (void)user;
	munit_assert_uint64(chiaki_senkusha_mtu_timeout_ms(1000), ==, 50);
	munit_assert_uint64(chiaki_senkusha_mtu_timeout_ms(30000), ==, 150);
	munit_assert_uint64(chiaki_senkusha_mtu_timeout_ms(900000), ==, 500);
	return MUNIT_OK;
}

MunitTest tests_senkusha[] = {
	{ "/search_mtu", test_search_mtu, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/search_mtu_stall", test_search_mtu_stall, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/search_mtu_error", test_search_mtu_error, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/mtu_timeout", test_mtu_timeout, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/inbound_mtu_tunnel", test_inbound_mtu_tunnel, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/inbound_mtu_lan", test_inbound_mtu_lan, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/inbound_mtu_never_raised", test_inbound_mtu_never_raised, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/inbound_mtu_no_outbound", test_inbound_mtu_no_outbound, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};

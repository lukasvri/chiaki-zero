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

MunitTest tests_senkusha[] = {
	{ "/inbound_mtu_tunnel", test_inbound_mtu_tunnel, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/inbound_mtu_lan", test_inbound_mtu_lan, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/inbound_mtu_never_raised", test_inbound_mtu_never_raised, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/inbound_mtu_no_outbound", test_inbound_mtu_no_outbound, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};

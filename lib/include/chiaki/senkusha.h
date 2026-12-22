// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_SENKUSHA_H
#define CHIAKI_SENKUSHA_H

#include "takion.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct chiaki_session_t ChiakiSession;

typedef struct senkusha_t
{
	ChiakiSession *session;
	ChiakiLog *log;
	ChiakiTakion takion;

	int state;
	bool state_finished;
	bool state_failed;
	bool should_stop;
	ChiakiSeqNum32 data_ack_seq_num_expected;
	uint64_t pong_time_us;
	uint16_t ping_test_index;
	uint16_t ping_index;
	uint32_t ping_tag;
	uint32_t mtu_id;

	/**
	 * signaled on change of state_finished or should_stop
	 */
	ChiakiCond state_cond;

	/**
	 * protects state, state_finished, state_failed and should_stop
	 */
	ChiakiMutex state_mutex;
} ChiakiSenkusha;

CHIAKI_EXPORT ChiakiErrorCode chiaki_senkusha_init(ChiakiSenkusha *senkusha, ChiakiSession *session);
CHIAKI_EXPORT void chiaki_senkusha_fini(ChiakiSenkusha *senkusha);
CHIAKI_EXPORT ChiakiErrorCode chiaki_senkusha_run(ChiakiSenkusha *senkusha, uint32_t *mtu_in, uint32_t *mtu_out, uint64_t *rtt_us, chiaki_socket_t *sock);
/** From another thread: makes chiaki_senkusha_run() return CHIAKI_ERR_CANCELED soon. */
CHIAKI_EXPORT void chiaki_senkusha_stop(ChiakiSenkusha *senkusha);

/**
 * The inbound MTU to ask the console for, given both measurements (IP packet sizes, 0 = not measured).
 * A tunnel the console reaches through a router (Tailscale subnet route, WireGuard, other VPNs)
 * fragments oversized packets instead of dropping them, so the inbound test passes at 1454 while the
 * path only carries e.g. 1280, and every video packet would then travel as two fragments. The
 * outbound test is not fooled (this side refuses oversized packets), so never ask for more than it found.
 */
CHIAKI_EXPORT uint32_t chiaki_senkusha_inbound_mtu(uint32_t mtu_in, uint32_t mtu_out);

/** How long to wait for the answer to one MTU probe, given the measured round trip time. */
CHIAKI_EXPORT uint64_t chiaki_senkusha_mtu_timeout_ms(uint64_t rtt_us);

/**
 * Sends one probe of size bytes and waits for the answer.
 *
 * @param attempt counts from 0 for the probes of one size
 * @param success set to whether the answer came
 * @return an error only if the whole search must end (canceled, broken connection)
 */
typedef ChiakiErrorCode (*ChiakiSenkushaMtuProbe)(uint32_t size, uint32_t attempt, bool *success, void *user);

/**
 * Finds the largest packet size in min..max the path carries, by binary search that starts at start.
 * A size counts as too big only after retries probes without an answer. Before the result is accepted,
 * the smallest size that failed is probed again: if it passes now, the failure was a short stall (Wi-Fi)
 * and the search goes on upwards, so a stall does not lock the whole session to tiny packets.
 *
 * @param min is assumed to work and is not probed
 */
CHIAKI_EXPORT ChiakiErrorCode chiaki_senkusha_search_mtu(uint32_t min, uint32_t max, uint32_t start, uint32_t retries, ChiakiSenkushaMtuProbe probe, void *user, uint32_t *mtu);

#ifdef __cplusplus
}
#endif

#endif // CHIAKI_SENKUSHA_H

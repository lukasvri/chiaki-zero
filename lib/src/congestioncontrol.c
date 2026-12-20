// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <chiaki/congestioncontrol.h>
#include <chiaki/launchspec.h>

#include <stdlib.h>

#define CONGESTION_CONTROL_INTERVAL_MS 200

static void *congestion_control_thread_func(void *user)
{
	ChiakiCongestionControl *control = user;
	chiaki_thread_set_affinity(CHIAKI_THREAD_NAME_CONGESTION);

	uint64_t interval_ms = CONGESTION_CONTROL_INTERVAL_MS;
	const char *iv = chiaki_exp_get("CHIAKI_EXP_CC_MS");
	if(iv && *iv)
	{
		unsigned long v = strtoul(iv, NULL, 10);
		if(v >= 10 && v <= 1000)
			interval_ms = v;
	}
	CHIAKI_LOGI(control->takion->log, "[netquality] congestion report interval %llu ms", (unsigned long long)interval_ms);

	ChiakiErrorCode err = chiaki_bool_pred_cond_lock(&control->stop_cond);
	if(err != CHIAKI_ERR_SUCCESS)
		return NULL;

	while(true)
	{
		err = chiaki_bool_pred_cond_timedwait(&control->stop_cond, interval_ms);
		if(err != CHIAKI_ERR_TIMEOUT)
			break;

		uint64_t received;
		uint64_t lost;
		chiaki_packet_stats_get(control->stats, true, &received, &lost);
		// Totals for the GUI's adaptive bitrate. An interval with an impossible lost count is left out of
		// the lost total: chiaki_packet_stats_get reports about 2^64 lost packets when the 16-bit audio
		// sequence number wraps between two resets (fixed in packetstats.c; this guard is kept as a safety net).
		__atomic_fetch_add(&control->received_total, received, __ATOMIC_RELAXED);
		if(lost <= received + 65536)
			__atomic_fetch_add(&control->lost_total, lost, __ATOMIC_RELAXED);
		ChiakiTakionCongestionPacket packet = { 0 };
		uint64_t total = received + lost;
		control->packet_loss = total > 0 ? (double)lost / total : 0;
		if(control->packet_loss > control->packet_loss_max)
		{
			CHIAKI_LOGD(control->takion->log, "Clamping reported packet loss: measured=%.1f%% reported_max=%.1f%%",
				control->packet_loss * 100.0, control->packet_loss_max * 100.0);
			lost = total * control->packet_loss_max;
			received = total - lost;
		}
		packet.received = (uint16_t)received;
		packet.lost = (uint16_t)lost;
		CHIAKI_LOGV(control->takion->log, "Sending Congestion Control Packet, received: %u, lost: %u",
			(unsigned int)packet.received, (unsigned int)packet.lost);
		chiaki_takion_send_congestion(control->takion, &packet);
	}

	chiaki_bool_pred_cond_unlock(&control->stop_cond);
	return NULL;
}

CHIAKI_EXPORT ChiakiErrorCode chiaki_congestion_control_start(ChiakiCongestionControl *control, ChiakiTakion *takion, ChiakiPacketStats *stats, double packet_loss_max)
{
	control->takion = takion;
	control->stats = stats;
	control->packet_loss_max = packet_loss_max;
	control->packet_loss = 0;
	__atomic_store_n(&control->received_total, 0, __ATOMIC_RELAXED);
	__atomic_store_n(&control->lost_total, 0, __ATOMIC_RELAXED);

	ChiakiErrorCode err = chiaki_bool_pred_cond_init(&control->stop_cond);
	if(err != CHIAKI_ERR_SUCCESS)
		return err;

	err = chiaki_thread_create(&control->thread, congestion_control_thread_func, control);
	if(err != CHIAKI_ERR_SUCCESS)
	{
		chiaki_bool_pred_cond_fini(&control->stop_cond);
		return err;
	}

	chiaki_thread_set_name(&control->thread, "Chiaki Congestion Control");

	return CHIAKI_ERR_SUCCESS;
}

CHIAKI_EXPORT ChiakiErrorCode chiaki_congestion_control_stop(ChiakiCongestionControl *control)
{
	ChiakiErrorCode err = chiaki_bool_pred_cond_signal(&control->stop_cond);
	if(err != CHIAKI_ERR_SUCCESS)
		return err;

	err = chiaki_thread_join(&control->thread, NULL);
	if(err != CHIAKI_ERR_SUCCESS)
		return err;
	control->thread.thread = 0;

	return chiaki_bool_pred_cond_fini(&control->stop_cond);
}

CHIAKI_EXPORT void chiaki_congestion_control_get_totals(ChiakiCongestionControl *control, uint64_t *received, uint64_t *lost)
{
	if(received)
		*received = __atomic_load_n(&control->received_total, __ATOMIC_RELAXED);
	if(lost)
		*lost = __atomic_load_n(&control->lost_total, __ATOMIC_RELAXED);
}

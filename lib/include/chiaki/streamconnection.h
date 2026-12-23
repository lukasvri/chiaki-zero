// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_STREAMCONNECTION_H
#define CHIAKI_STREAMCONNECTION_H

#include "feedbacksender.h"
#include "takion.h"
#include "log.h"
#include "ecdh.h"
#include "gkcrypt.h"
#include "audioreceiver.h"
#include "videoreceiver.h"
#include "congestioncontrol.h"

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct chiaki_session_t ChiakiSession;

typedef enum chiaki_dualsense_effect_intensity_t
{
	Off = 0,
	Weak = 3,
	Medium = 2,
	Strong = 1,
} ChiakiDualSenseEffectIntensity;
typedef struct chiaki_stream_connection_t
{
	struct chiaki_session_t *session;
	ChiakiLog *log;
	ChiakiTakion takion;
	uint8_t *ecdh_secret;
	ChiakiGKCrypt *gkcrypt_local;
	ChiakiGKCrypt *gkcrypt_remote;
	uint8_t *streaminfo_early_buf;
	size_t streaminfo_early_buf_size;

	ChiakiPacketStats packet_stats;
	ChiakiAudioReceiver *audio_receiver;
	ChiakiVideoReceiver *video_receiver;
	ChiakiAudioReceiver *haptics_receiver;
	double packet_loss_max;
	uint8_t motion_counter[4];
	uint8_t led_state[3];
	uint8_t player_index;
	ChiakiDualSenseEffectIntensity haptic_intensity;
	ChiakiDualSenseEffectIntensity trigger_intensity;
	ChiakiFeedbackSender feedback_sender;
	ChiakiCongestionControl congestion_control;
	/**
	 * whether the stream is running: feedback_sender is initialized, and Takion, its keys and the receivers are
	 * alive. Only if this is true, feedback_sender may be accessed, and the others by threads that are not part
	 * of the connection!
	 */
	bool feedback_sender_active;
	/**
	 * protects feedback_sender and feedback_sender_active, and is held while another thread uses what
	 * feedback_sender_active stands for
	 */
	ChiakiMutex feedback_sender_mutex;

	/**
	 * signaled on change of state_finished, should_stop, remote_disconnected or takion_disconnected
	 */
	ChiakiCond state_cond;

	/**
	 * protects state, state_finished, state_failed and should_stop
	 */
	ChiakiMutex state_mutex;

	int state;
	bool state_finished;
	bool state_failed;
	bool should_stop;
	bool remote_disconnected;
	char *remote_disconnect_reason;
	/**
	 * Takion's receive thread has ended (for example its socket failed):
	 * nothing can be received or sent anymore.
	 */
	bool takion_disconnected;
	/**
	 * The stream was running and ended because nothing came from the console for lost_after_ms, or because Takion
	 * failed, or because the console had given up during an outage, not because one side ended it.
	 */
	bool lost;
	uint32_t lost_after_ms;
	uint64_t alive_ms; // when the running stream last saw packets come in, checked every second. 0 before it runs
	uint64_t outage_end_ms; // when they came again after half of lost_after_ms or more. 0 if that never happened
	/**
	 * See chiaki_stream_connection_get_silence_ms()
	 */
	uint32_t silence_ms;

	double measured_bitrate;
	// Received video payload per wall-clock second between quality reports (Mbit/s), the PS5's
	// own target bitrate from its last connection quality report (kbit/s), and log throttling.
	double received_bitrate;
	int32_t ps_target_bitrate;
	uint64_t quality_last_us;
	uint64_t quality_log_us;
} ChiakiStreamConnection;

CHIAKI_EXPORT ChiakiErrorCode chiaki_stream_connection_init(ChiakiStreamConnection *stream_connection, ChiakiSession *session, double packet_loss_max);
CHIAKI_EXPORT void chiaki_stream_connection_fini(ChiakiStreamConnection *stream_connection);

/**
 * Run stream_connection synchronously
 */
CHIAKI_EXPORT ChiakiErrorCode chiaki_stream_connection_run(ChiakiStreamConnection *stream_connection, chiaki_socket_t *socket);

CHIAKI_EXPORT ChiakiErrorCode stream_connection_send_toggle_mute_direct_message(ChiakiStreamConnection *stream_connection, bool muted);
/**
 * To be called from a thread other than the one chiaki_stream_connection_run() is running on to stop stream_connection
 */
CHIAKI_EXPORT ChiakiErrorCode chiaki_stream_connection_stop(ChiakiStreamConnection *stream_connection);

/**
 * Forgets what the last chiaki_stream_connection_run() left behind (keys, disconnect reason, statistics), so that it
 * can run again. Only while it is not running. A requested stop is kept.
 */
CHIAKI_EXPORT void chiaki_stream_connection_reset(ChiakiStreamConnection *stream_connection);

/**
 * For how long nothing at all has come from the console while streaming, in steps of a second. 0 when all is well.
 * Thread-safe.
 */
CHIAKI_EXPORT uint32_t chiaki_stream_connection_get_silence_ms(ChiakiStreamConnection *stream_connection);

/**
 * For threads that are not part of the connection, at any time: CHIAKI_ERR_DISCONNECTED when no stream is running.
 */
CHIAKI_EXPORT ChiakiErrorCode chiaki_stream_connection_send_mic_packet(ChiakiStreamConnection *stream_connection, uint8_t *buf, size_t buf_size, bool ps5);
CHIAKI_EXPORT ChiakiErrorCode chiaki_stream_connection_request_idr(ChiakiStreamConnection *stream_connection);
/**
 * @param total frames lost since this connection started, only set on success
 */
CHIAKI_EXPORT ChiakiErrorCode chiaki_stream_connection_get_frames_lost_total(ChiakiStreamConnection *stream_connection, int32_t *total);

CHIAKI_EXPORT ChiakiErrorCode stream_connection_send_corrupt_frame(ChiakiStreamConnection *stream_connection, ChiakiSeqNum16 start, ChiakiSeqNum16 end);
/**
 * Only from the threads of the connection itself, others use chiaki_stream_connection_request_idr()
 */
CHIAKI_EXPORT ChiakiErrorCode stream_connection_send_idr_request(ChiakiStreamConnection *stream_connection);

#ifdef __cplusplus
}
#endif

#endif //CHIAKI_STREAMCONNECTION_H

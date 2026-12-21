// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_STREAMSESSION_H
#define CHIAKI_STREAMSESSION_H

#include <chiaki/session.h>
#include <atomic>
#include <deque>
#include <utility>
#include <vector>
#include <chiaki/opusdecoder.h>
#include <chiaki/opusencoder.h>
#include <chiaki/ffmpegdecoder.h>

#if CHIAKI_LIB_ENABLE_PI_DECODER
#include <chiaki/pidecoder.h>
#endif

#if CHIAKI_GUI_ENABLE_SETSU
#include <setsu.h>
#include <chiaki/orientation.h>
#endif

#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
#include <sdeck.h>
#include <chiaki/orientation.h>
#endif

// Using Q_OS_MACOS instead of __APPLE__ doesn't work for the necessary enums to be included
#ifdef __APPLE__
#include <macMicPermission.h>
#endif

#include "exception.h"
#include "sessionlog.h"
#include "controllermanager.h"
#include "deviceplan.h"
#include "settings.h"
#include "dualsensebthaptics.h"
#include "kbminput.h"

#include <QObject>
#include <QImage>
#include <QMouseEvent>
#include <QMutex>
#include <QTimer>
#include <QQueue>
#include <QElapsedTimer>
#include <QThread>
#include <QWaitCondition>
#include <QAtomicInteger>
#include <QVariantMap>
#if CHIAKI_GUI_ENABLE_SPEEX
#include <QQueue>
#include <speex/speex_echo.h>
#include <speex/speex_preprocess.h>
#endif

class QKeyEvent;
class QWheelEvent;
class QWindow;
class Settings;
class QmlSettings;
class RawMouse;

class ChiakiException: public Exception
{
	public:
		explicit ChiakiException(const QString &msg, Kind kind = Kind::Other) : Exception(msg, kind) {};
};

#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
typedef struct haptic_packet_t
{
   	int16_t haptic_packet[30];
    uint64_t timestamp;
} haptic_packet_t;

class SdeckHapticsWorker;
#endif

// Input / haptics settings that can change while streaming (StreamSession::ReloadInputSettings).
// Built on the GUI thread; the session keeps the values, never the Settings object (decision D9).
struct StreamInputSettings
{
	KbmConfig kbm;
	bool mouse_touch_enabled = true;
	float haptic_override = 1.0f;
	RumbleHapticsIntensity rumble_haptics_intensity = RumbleHapticsIntensity::Off;
	float bt_haptics_gain = 1.0f;
	uint32_t haptic_gate = 3000;
	bool rumble_events = true;
	bool touchpad_clicks_only = true;

	// Effective values (chiaki_exp.txt overrides win; the caller has run chiaki_exp_reload)
	static StreamInputSettings FromSettings(Settings *settings);
	// Current profile through Chiaki.settings (overrides from QmlSettings::experimentOverride)
	static StreamInputSettings FromQmlSettings(QmlSettings *settings);
};

	struct StreamSessionConnectInfo
	{
		Settings *settings;
		QMap<Qt::Key, int> key_map;
		Decoder decoder;
		QString hw_decoder;
		AVBufferRef *hw_device_ctx;
		QString audio_out_device;
		QString audio_in_device;
		uint32_t log_level_mask;
		bool log_sanitize = true;
		QString log_file;
		ChiakiTarget target;
		QString host;
		QString nickname;
		QByteArray regist_key;
		QByteArray morning;
		QString initial_login_pin;
		ChiakiConnectVideoProfile video_profile;
		double packet_loss_max;
		unsigned int audio_buffer_size;
		int audio_volume;
		bool fullscreen;
		bool zoom;
		bool stretch;
		bool enable_keyboard;
		bool keyboard_controller_enabled;
		bool mouse_touch_enabled;
		bool enable_dualsense;
		bool auto_regist;
		float haptic_override;
		ChiakiDisableAudioVideo audio_video_disabled;
		RumbleHapticsIntensity rumble_haptics_intensity;
		bool buttons_by_pos;
		bool enable_idr_on_fec_failure;
		bool start_mic_unmuted;
		bool port_guessing_enabled;
		int port_guess_count;
		int port_guess_socket_count;
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
		bool vertical_sdeck;
		bool enable_steamdeck_haptics;
#endif
#if CHIAKI_GUI_ENABLE_SPEEX
		bool speech_processing_enabled;
		int32_t noise_suppress_level;
		int32_t echo_suppress_level;
#endif
		QString duid;
		QString psn_token;
		QString psn_account_id;
		// Keyboard & mouse and live-tunable haptics (effective values, see StreamInputSettings)
		StreamInputSettings input;
		// Fork switches read through Settings::GetEffective* (decision A5)
		bool bt_haptics_enabled = true;
		bool audio_low_latency = true;
		uint16_t dpad_touch_increment;
		uint dpad_touch_shortcut1;
		uint dpad_touch_shortcut2;
		uint dpad_touch_shortcut3;
		uint dpad_touch_shortcut4;
		// Home (false) or Away (true), resolved once by Settings::ResolveLocation(); the video profile above
		// comes from that place. location_reason: "forced", "lan", "psn" or "internet".
		bool location_remote = true;
		QString location_reason;
		// Configured bitrate for this place (the adaptive bitrate cap); 0 = "Automatic" (resolution preset)
		unsigned int abr_cap_kbps = 0;

	StreamSessionConnectInfo() {}
	StreamSessionConnectInfo(
			Settings *settings,
			ChiakiTarget target,
			QString host,
			QString nickname,
			QByteArray regist_key,
			QByteArray morning,
			QString initial_login_pin,
			QString duid,
			bool auto_regist,
			bool fullscreen,
			bool zoom,
			bool stretch);
};

struct MicBuf
{
	int16_t *buf;
	uint32_t size_bytes;
	uint32_t current_byte;
};

class StreamSession : public QObject
{
	friend class StreamSessionPrivate;

	Q_OBJECT
	Q_PROPERTY(QString host READ GetHost CONSTANT)
	Q_PROPERTY(bool connected READ GetConnected NOTIFY ConnectedChanged)
	// The connection was lost and this session connects again by itself. Not connected meanwhile.
	Q_PROPERTY(bool reconnecting READ IsReconnecting NOTIFY ReconnectingChanged)
	Q_PROPERTY(double measuredBitrate READ GetMeasuredBitrate NOTIFY MeasuredBitrateChanged)
	Q_PROPERTY(double averagePacketLoss READ GetAveragePacketLoss NOTIFY AveragePacketLossChanged)
	// For how long nothing has come from the console; 0 when all is well or no stream runs
	Q_PROPERTY(int secondsWithoutData READ GetSecondsWithoutData NOTIFY SecondsWithoutDataChanged)
	Q_PROPERTY(double rttMs READ GetRttMs NOTIFY MeasuredBitrateChanged)
	Q_PROPERTY(bool muted READ GetMuted WRITE SetMuted NOTIFY MutedChanged)
	Q_PROPERTY(bool cantDisplay READ GetCantDisplay NOTIFY CantDisplayChanged)
	Q_PROPERTY(int framesLost READ GetFramesLost NOTIFY FramesLostChanged)
	// True while the mouse is captured for mouse aim (pointer lock). QML: Chiaki.session.mouseCaptured
	Q_PROPERTY(bool mouseCaptured READ MouseCaptured NOTIFY MouseCapturedChanged)
	// Keys or the mouse were used for play within the last 2 s
	Q_PROPERTY(bool kbmActive READ KbmActive NOTIFY KbmActiveChanged)
	// Keyboard play is on, mouse aim is on and the preset binds the mouse (gaming / custom)
	Q_PROPERTY(bool mouseAimAvailable READ MouseAimAvailable NOTIFY MouseAimAvailableChanged)
	// Keyboard binding layer: 0 = on foot, 1 = vehicle (Caps Lock by default; on foot at session start)
	Q_PROPERTY(int kbmLayer READ KbmLayer NOTIFY KbmLayerChanged)
	// A left click in the picture captures the mouse now (mouse aim available, "capture on click" on,
	// and a game key was used in this session or no game controller is connected; decision D2)
	Q_PROPERTY(bool clickToCapture READ ClickToCapture NOTIFY ClickToCaptureChanged)
	// {queueMs, targetMs, safetyMs, starves, lowLatency}, updated every second
	Q_PROPERTY(QVariantMap audioStats READ GetAudioStats NOTIFY AudioStatsChanged)
	// The PS5 asked for text input (needs the setting ps5KeyboardTyping at session start)
	Q_PROPERTY(bool ps5KeyboardOpen READ Ps5KeyboardOpen NOTIFY ps5KeyboardOpenChanged)

	private:
		SessionLog log;
		ChiakiSession session;
		ChiakiOpusDecoder opus_decoder;
		ChiakiOpusEncoder opus_encoder;
		bool connected; // changes on the GUI thread only
		MicState mic;
		bool port_guessing_enabled;
		int port_guess_count;
		int port_guess_socket_count;
#ifdef Q_OS_MACOS
		bool mic_authorization;
#endif
		bool allow_unmute;
		int input_block;
		QString host;
		int audio_volume;
		double measured_bitrate = 0;
		double average_packet_loss = 0;
		int seconds_without_data = 0;
		void UpdateSecondsWithoutData();
		int32_t frames_lost = 0;
		int32_t pending_frames_lost = 0;
		double packet_loss_max = 0;
		QList<double> packet_loss_history;
		QAtomicInteger<quint64> decoder_flush_generation{0};
		bool cant_display = false;
		// Written by UpdateGamepads (GUI thread), read by PushHapticsFrame (network thread), which must not
		// touch the controllers themselves
		std::atomic<int> haptics_handheld;
		std::atomic<bool> rumble_from_haptics_target{false}; // a controller here can rumble instead of playing haptics
		float rumble_multiplier;
		int ps5_rumble_intensity;
		int ps5_trigger_intensity;
		uint8_t led_color[3];
		uint8_t player_index;
		QHash<int, Controller *> controllers;
#if CHIAKI_GUI_ENABLE_SETSU
		Setsu *setsu;
		QMap<QPair<QString, SetsuTrackingId>, uint8_t> setsu_ids;
		ChiakiControllerState setsu_state;
		SetsuDevice *setsu_motion_device;
		ChiakiOrientationTracker orient_tracker;
		ChiakiAccelNewZero setsu_accel_zero, setsu_real_accel;
		bool orient_dirty;
#endif

#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
		SDeck *sdeck;
		QMutex sdeck_mutex;
		QThread *sdeck_haptics_thread = nullptr;
		SdeckHapticsWorker *sdeck_haptics_worker = nullptr;
		ChiakiControllerState sdeck_state;
		bool enable_steamdeck_haptics;
		ChiakiOrientationTracker sdeck_orient_tracker;
		ChiakiAccelNewZero sdeck_accel_zero, sdeck_real_accel;
		bool sdeck_orient_dirty;
		bool vertical_sdeck;
#endif
		QQueue<uint16_t> rumble_haptics;
		bool rumble_haptics_connected;
		bool rumble_haptics_on;
		float rumble_haptics_level = 0.0f;
		// Haptics -> rumble: level below the gate is treated as silence (background texture a real
		// DualSense barely shows, but rumble motors turn into buzzing). Stats are logged every 5 s.
		std::atomic<uint32_t> haptic_gate{3000};
		std::atomic<bool> rumble_events_enabled{true};
		std::atomic<bool> touchpad_clicks_only{true}; // DualSense touchpad: drop finger touches, keep the click
		std::atomic<uint32_t> fec_failures_unique{0};
		std::atomic<int32_t> last_fec_frame{-1};
		std::atomic<int> stat_haptic_pkts{0}, stat_haptic_passed{0}, stat_haptic_max{0}, stat_rumble_events{0}, stat_rumble_max{0};
		uint16_t rumble_haptics_sent = 0;
		float PS_TOUCHPAD_MAX_X, PS_TOUCHPAD_MAX_Y;
		ChiakiControllerState keyboard_state;
		ChiakiControllerState touch_state;
		QMap<int, uint8_t> touch_tracker;
		int8_t mouse_touch_id;
		ChiakiControllerState dpad_touch_state;
		uint16_t dpad_touch_increment;
		float trigger_override;
		std::atomic<float> haptic_override{1.0f};
		bool keyboard_controller_enabled;
		bool mouse_touch_enabled;
		bool dpad_regular;
		bool dpad_regular_touch_switched;
		uint dpad_touch_shortcut1;
		uint dpad_touch_shortcut2;
		uint dpad_touch_shortcut3;
		uint dpad_touch_shortcut4;
		int8_t dpad_touch_id;
		QPair<uint16_t, uint16_t> dpad_touch_value;
		QTimer *dpad_touch_timer, *dpad_touch_stop_timer;
		QElapsedTimer double_tap_timer;
		std::atomic<RumbleHapticsIntensity> rumble_haptics_intensity{RumbleHapticsIntensity::Off};
		bool start_mic_unmuted;
		bool session_started;

		ChiakiFfmpegDecoder *ffmpeg_decoder;
		void TriggerFfmpegFrameAvailable();
#if CHIAKI_LIB_ENABLE_PI_DECODER
		ChiakiPiDecoder *pi_decoder;
#endif

		QString audio_out_device_name; // the wanted one, empty for the system default
		bool audio_out_on_fallback = false; // the wanted one was not there, the default is open
		unsigned int audio_out_channels = 0; // from the audio header, 0 before the first one
		QTimer *audio_out_reopen_timer = nullptr; // after the open device was removed
		QTimer *audio_out_retry_timer = nullptr;  // after a device appeared
		int audio_out_retry_attempt = 0;
		QString audio_in_device_name;
		SDL_AudioDeviceID audio_out;
		// Set last by OpenAudioOut (GUI thread); until then PushAudioFrame (audio receive thread) drops the frames
		std::atomic<bool> audio_out_ready{false};
		// Held by the GUI thread while it opens or closes audio_out and by PushAudioFrame while it uses it.
		// PushAudioFrame only tries it, so the network thread never waits; the drain thread must not take it,
		// because it is joined while the GUI thread holds it.
		QMutex audio_out_mutex;
		SDL_AudioDeviceID audio_in;
		size_t audio_out_sample_size;
		QMutex audio_out_ring_mutex;
		QByteArray audio_out_ring_buf;
		size_t audio_out_ring_read_pos = 0;
		size_t audio_out_ring_write_pos = 0;
		size_t audio_out_ring_fill = 0;
		bool audio_out_overflow_logged = false;
		// [audio] stats, logged every 5 s from PushAudioFrame (audio receive thread only)
		unsigned int audio_out_rate = 48000;
		// Low-latency audio (default; CHIAKI_EXP_AUDIO_LOWLAT=0 restores the fixed 2x audio_buffer_size queue):
		// 10 ms device buffer and a queue target that follows the measured packet arrival jitter.
		bool audio_lowlat = true;
		size_t audio_out_device_bytes = 0;
		std::atomic<size_t> audio_out_target_bytes{0};
		double audio_target_ms = 24.0;
		std::vector<int64_t> audio_gap_hist_us;
		size_t audio_gap_hist_pos = 0;
		int audio_frames_total = 0;
		double audio_safety_ms = 10.0;
		double audio_window_min_ms = 1e9;
		double audio_prev_min_ms = 1e9;
		int64_t audio_last_bump_us = 0;
		int64_t audio_last_trim_us = 0;
		// Gap-aware floor (2026-12-06): arrival gaps >= 25 ms of the last 45 s as (time us, gap ms). The queue
		// keeps at least min(45, 1.2 * largest - 10) ms, so the recurring 50-95 ms PSN stalls stop draining it.
		std::deque<std::pair<int64_t, double>> audio_big_gaps;
		double audio_gap_floor_ms = 0.0;
		int64_t audio_last_big_gap_us = 0; // last arrival gap >= 40 ms: no catch-up for 30 s after it
		int audio_stat_trimmed = 0;
		double audio_stat_caughtup_ms = 0; // backlog removed by playing slightly faster (PushAudioFrame)
		double audio_removed_since_min_ms = 0; // backlog removed since audio_window_min_ms was taken
		// Splice smoothing after a backlog frame drop (PushAudioFrame): last sample per channel of the frame
		// queued last, and whether the next frame must be ramped onto it.
		int16_t audio_last_sample[8] = {};
		bool audio_splice_pending = false;
		size_t AudioOutTargetBytes() const;
		// audioStats for QML, published by PushAudioFrame (audio thread), read by a 1 s GUI timer
		std::atomic<int> audio_pub_queue_x10{0}, audio_pub_target_x10{0}, audio_pub_safety_x10{0}, audio_pub_starves{0};
		QVariantMap audio_stats;
		size_t AudioOutClearBytes() const;
		int64_t audio_stat_window_us = 0;
		int64_t audio_stat_last_push_us = 0;
		int audio_stat_frames = 0;
		int audio_stat_starved = 0;      // SDL queue was empty when a frame arrived (audible gap)
		int audio_stat_clears = 0;       // backlog thrown away
		double audio_stat_queued_sum_ms = 0;
		double audio_stat_queued_max_ms = 0;
		double audio_stat_queued_min_ms = 1e9;
		double audio_stat_gap_max_ms = 0;
		double audio_stat_frame_ms = 0;
		std::vector<int64_t> audio_stat_gaps_us;
		QMutex audio_out_drain_mutex;
		QWaitCondition audio_out_drain_wait;
		QThread *audio_out_drain_thread = nullptr;
		bool audio_out_drain_thread_running = false;
		bool audio_out_drain_requested = false;
		size_t haptics_buffer_size;
		unsigned int audio_buffer_size;
		ChiakiHolepunchSession holepunch_session;
#if CHIAKI_GUI_ENABLE_SPEEX
		SpeexEchoState *echo_state;
		SpeexPreprocessState *preprocess_state;
		bool speech_processing_enabled;
		SDL_AudioCVT mic_speex_cvt;
		SDL_AudioCVT echo_speex_cvt;
		uint8_t *echo_resampler_buf, *mic_resampler_buf;
		QMutex echo_to_cancel_mutex;
		QQueue<QByteArray> echo_to_cancel;
#endif
		SDL_AudioDeviceID haptics_output;
		// Held while the GUI thread changes haptics_output and while PushHapticsFrame (network thread) uses it.
		// The network thread only tries it. Opening and closing the device happen outside it.
		QMutex haptics_output_mutex;
		// A connected controller restarts the retries; older ones stop
		quint64 haptics_retry_generation = 0;
		size_t haptics_retry_attempt = 0;
		SDL_AudioCVT haptics_cvt;
		uint8_t *haptics_resampler_buf;
		// DualSense over Bluetooth: haptics streamed in HID report 0x32 (dualsensebthaptics.h)
		// Created on the GUI thread, pushed to by the network thread, deleted after that has ended.
		std::atomic<DualSenseBtHaptics *> bt_haptics{nullptr};
		int bt_haptics_controller = -1;
		std::atomic<float> bt_haptics_gain{1.0f};
		bool bt_haptics_enabled = true;
		std::atomic<bool> bt_haptics_need_config{false};
		std::atomic<qint64> bt_haptics_last_signal_ms{0};
		void StartBtHaptics(int controller_id);
		void StopBtHaptics();
		MicBuf mic_buf;
		QMutex mic_ring_mutex;
		QByteArray mic_ring_buf;
		size_t mic_ring_read_pos = 0;
		size_t mic_ring_write_pos = 0;
		size_t mic_ring_fill = 0;
		bool mic_ring_drain_queued = false;
		bool mic_ring_overflow_logged = false;
		QAtomicInteger<bool> mic_active = true;
		QElapsedTimer connect_timer;
		// All of the following: GUI thread only
		QElapsedTimer connected_timer; // since the last connection was made
		QElapsedTimer reconnect_timer; // since the stream was lost, see chiaki_session_starts_reconnect_window()
		bool reconnecting = false;
		// In memory only, for as long as this session exists: a PIN that let the player in is not asked for again
		// when the connection was lost.
		QString login_pin_sent, login_pin;
		void HandleConnected();
		void HandleQuit(ChiakiQuitReason reason, const QString &reason_str);
		void HandleLoginPinRequest(bool incorrect);
		void ReleaseAfterLoss();
		void ClearControllerEffects();
		void ClosePs5Keyboard();
		bool OpenMic();
		void ApplyMic(const MicMessages &messages);
		// New attempt after a failed one or a lost connection
		QTimer *retry_timer = nullptr;
		bool stop_requested = false;
		ChiakiQuitReason retry_reason = CHIAKI_QUIT_REASON_NONE;
		QString retry_reason_str;
		void ScheduleRetry(ChiakiQuitReason reason, const QString &reason_str);
		void Retry();
		void FinishQuit(ChiakiQuitReason reason, const QString &reason_str);

		// Keyboard & mouse play (kbminput.h). The mouse capture (pointer lock) is owned here.
		KbmInput *kbm = nullptr;
		RawMouse *raw_mouse = nullptr;
		bool mouse_captured = false;
		bool swallow_left_release = false;
		bool click_to_capture = false;
		bool ps5_keyboard_open = false;
		QPointF capture_centre;		// non-Windows fallback: the pointer is warped back here
		QPointF capture_last_pos;	// non-Windows fallback: motion is measured from this (last) position
		void ApplyInputSettings(const StreamInputSettings &input);
		void UpdateClickToCapture();
		QWindow *StreamWindow() const;
		void BuildAndSendState(bool from_dpad_timer);
		void UpdateAudioStats();

		// Opens the wanted output device, or the default if it is not there, and closes the one before.
		// Changes nothing about the microphone.
		void OpenAudioOut();
		void WaitAudioOut();
		void RetryAudioOut();
		AudioOutState GetAudioOutState() const { return { audio_out_device_name, audio_out, audio_out_on_fallback }; }
		void StartAudioOutDrainThread();
		void StopAudioOutDrainThread();
		void AudioOutDrainThreadMain();
		void QueueAudioOutData(const QByteArray &audio_data);
		void DrainAudioOutRingBuffer();
		void PushAudioFrame(int16_t *buf, size_t samples_count);
		void PushHapticsFrame(uint8_t *buf, size_t buf_size);
		void CantDisplayMessage(bool cant_display);
		ChiakiErrorCode InitiatePsnConnection(QString psn_token);
#ifdef Q_OS_MACOS
		void SetMicAuthorization(Authorization authorization);
#endif
#if CHIAKI_GUI_ENABLE_SETSU
		void HandleSetsuEvent(SetsuEvent *event);
#endif
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
		void HandleSDeckEvent(SDeckEvent *event);
#endif
		void AdjustAdaptiveTriggerPacket(uint8_t *buf, uint8_t type);
		void WaitHaptics();
		void RetryHaptics(quint64 generation);

	private slots:
		void InitAudio(unsigned int channels, unsigned int rate);
		void InitMic(unsigned int channels, unsigned int rate);
		void InitHaptics();
		void Event(ChiakiEvent *event);
		void DisconnectHaptics();
		void ConnectHaptics();
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
		void ConnectSdeckHaptics();
		void StopSdeckHaptics();
#endif
		void QueueRumbleHaptics(uint16_t strength);
		void ConnectRumbleHaptics();

	public:
		explicit StreamSession(const StreamSessionConnectInfo &connect_info, QObject *parent = nullptr);
		~StreamSession();

		bool IsConnected()	{ return connected; }
		bool IsConnecting()	{ return connect_timer.isValid(); }
		bool IsReconnecting()	{ return reconnecting; }

		void Start();
		void Stop();
		void GoToBed();
	Q_INVOKABLE bool RequestIDR();
		void ToggleMute();
		void SetLoginPIN(const QString &pin);
		void GoHome();
		QString GetHost() { return host; }
		bool GetConnected() { return connected; }
		double GetMeasuredBitrate()	{ return measured_bitrate; }
		double GetAveragePacketLoss()	{ return average_packet_loss; }
		int GetSecondsWithoutData()	{ return seconds_without_data; }
		double GetRttMs()	{ return session.rtt_us / 1000.0; }
		// Adaptive bitrate inputs: measured (unclamped) received / lost units since the stream connection
		// started, and FEC failures counted once per frame since the last call.
		void GetPacketTotals(quint64 *rx, quint64 *lost);
		uint32_t TakeFecFailures() { return fec_failures_unique.exchange(0); }
		quint64 DecoderFlushGeneration() const { return decoder_flush_generation.loadRelaxed(); }
		int GetFramesLost()		{ return frames_lost; }
		bool GetMuted()	{ return mic.muted; }
		void SetMuted(bool enable)	{ if (enable != mic.muted) ToggleMute(); }
		void SetAudioVolume(int volume) { audio_volume = volume; }
		void SetAudioOutDevice(const QString &name);
		bool GetCantDisplay()	{ return cant_display; }
		ChiakiErrorCode ConnectPsnConnection(QString duid, bool ps5);
		void CancelPsnConnection(bool stop_thread);

		ChiakiLog *GetChiakiLog()				{ return log.GetChiakiLog(); }
		QList<Controller *> GetControllers()	{ return controllers.values(); }
		ChiakiFfmpegDecoder *GetFfmpegDecoder()	{ return ffmpeg_decoder; }
#if CHIAKI_LIB_ENABLE_PI_DECODER
		ChiakiPiDecoder *GetPiDecoder()	{ return pi_decoder; }
#endif
		void HandleKeyboardEvent(QKeyEvent *event);
		void HandleTouchEvent(QTouchEvent *event, qreal width, qreal height);
		void HandleDpadTouchEvent(ChiakiControllerState *state, bool placeholder = false);
		void HandleMouseReleaseEvent(QMouseEvent *event);
		void HandleMousePressEvent(QMouseEvent *event);
		void HandleMouseMoveEvent(QMouseEvent *event, qreal width, qreal height);
		// Input hooks called by QmlMainWindow::event (keyboard & mouse unit implements them):
		// wheel while streaming (return true when consumed, false lets the window handle it as before),
		// the window lost focus / was deactivated (release held keys and the mouse capture),
		// and whether the mouse is captured for mouse aim (gates the app shortcuts, see A2).
		bool HandleWheelEvent(QWheelEvent *event);
		void HandleFocusLost();
		bool MouseCaptured() const;
		// Keyboard play is on and a Ctrl key is bound to a game action: Ctrl+letter app shortcuts stay off (A2/E4).
		bool KeyboardPlayBindsCtrl() const;

		// Mouse capture for mouse aim. Capturing needs mouse aim (MouseAimAvailable) and no open menu.
		Q_INVOKABLE void setMouseCaptured(bool captured);
		bool KbmActive() const;
		bool MouseAimAvailable() const;
		int KbmLayer() const;
		bool ClickToCapture() const { return click_to_capture; }
		QVariantMap GetAudioStats() const { return audio_stats; }
		// Re-read the input / haptics settings of the current profile (Chiaki.settings) and apply them
		// now: keyboardEnabled, mouseTouchEnabled, kbmBindingsJson / kbmPreset, the mouse* settings,
		// kbmWalkScale, rumbleHapticsIntensity, hapticOverride, btHapticsGain, hapticGate, rumbleEvents.
		Q_INVOKABLE void reloadInputSettings();
		void ReloadInputSettings(Settings *settings);

		// PS5 on-screen keyboard (only when the session was started with ps5KeyboardTyping)
		bool Ps5KeyboardOpen() const { return ps5_keyboard_open; }
		Q_INVOKABLE void sendPs5KeyboardText(const QString &text);
		Q_INVOKABLE void acceptPs5Keyboard();
		Q_INVOKABLE void rejectPs5Keyboard();
#if CHIAKI_GUI_ENABLE_SPEEX
		bool ProcessMicFrame(int16_t *echo_buf);
#endif
		void QueueMicData(const uint8_t *micdata, size_t micdata_size);
		void DrainMicRingBuffer();
		void ReadMic(const QByteArray &micdata);

		// Called by QmlMainWindow::grabInput / releaseInput (menu or dialog open): blocking releases the
		// mouse capture and every held key (decisions A13 / A14).
		void BlockInput(bool block);

	signals:
		void FfmpegFrameAvailable();
		void RumbleHapticPushed(uint16_t strength);
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
		void SdeckHapticPushed(haptic_packet_t packetl, haptic_packet_t packetr);
#endif
		void DualSenseIntensityChanged(uint8_t intensity);
		void SessionQuit(ChiakiQuitReason reason, const QString &reason_str);
		void LoginPINRequested(bool incorrect);
		void DataHolepunchProgress(bool finished);
		void AutoRegistSucceeded(const ChiakiRegisteredHost &host);
		void NicknameReceived(QString nickname);
		void ConnectedChanged();
		void ReconnectingChanged();
		void MeasuredBitrateChanged();
		void AveragePacketLossChanged();
		void SecondsWithoutDataChanged();
		void FramesLostChanged();
		void MutedChanged();
		void CantDisplayChanged(bool cant_display);
		void FecFailure();
		void MouseCapturedChanged();
		void KbmActiveChanged();
		void KbmLayerChanged();
		void MouseAimAvailableChanged();
		void ClickToCaptureChanged();
		void AudioStatsChanged();
		void ps5KeyboardOpenChanged();
		void ps5KeyboardRequested(const QString &initialText);
		void ps5KeyboardTextChanged(const QString &text);
		void ps5KeyboardClosed();

	private slots:
		void UpdateGamepads();
		void DpadSendFeedbackState();
		void SendFeedbackState();
};

Q_DECLARE_METATYPE(ChiakiQuitReason)
#if CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
Q_DECLARE_METATYPE(haptic_packet_t)
#endif

#endif // CHIAKI_STREAMSESSION_H

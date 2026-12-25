// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_SETTINGS_H
#define CHIAKI_SETTINGS_H

#include <chiaki/session.h>

#include "host.h"
#include "dualsenseedge.h"

#include <QSettings>
#include <QList>
#include <QMap>
#include <QRect>
#include <QDateTime>
#include <QVariantMap>
#include <QStringList>

enum class ControllerButtonExt
{
	// must not overlap with ChiakiControllerButton and ChiakiControllerAnalogButton
	ANALOG_STICK_LEFT_X_UP = (1 << 18),
	ANALOG_STICK_LEFT_X_DOWN = (1 << 19),
	ANALOG_STICK_LEFT_Y_UP = (1 << 20),
	ANALOG_STICK_LEFT_Y_DOWN = (1 << 21),
	ANALOG_STICK_RIGHT_X_UP = (1 << 22),
	ANALOG_STICK_RIGHT_X_DOWN = (1 << 23),
	ANALOG_STICK_RIGHT_Y_UP = (1 << 24),
	ANALOG_STICK_RIGHT_Y_DOWN = (1 << 25),
	ANALOG_STICK_LEFT_X = (1 << 26),
	ANALOG_STICK_LEFT_Y = (1 << 27),
	ANALOG_STICK_RIGHT_X = (1 << 28),
	ANALOG_STICK_RIGHT_Y = (1 << 29),
	MISC1 = (1 << 30),
};

enum class DisconnectAction
{
	AlwaysNothing,
	AlwaysSleep,
	Ask
};

enum class SuspendAction
{
	Nothing,
	Sleep,
};

enum class Decoder
{
	Ffmpeg,
	Pi
};

enum class RenderBackend {
	Vulkan,
	OpenGL
};

enum class WindowType {
	Window,
	Fullscreen,
	Zoom,
	Stretch
};

// Adaptive bitrate memory for one place (Home = local, Away = remote): flat keys settings/abr_<local|remote>_*.
// kbps 0 = nothing stored (the stream asks for the cap).
struct AbrState
{
	unsigned kbps = 0, cap = 0;
	int codec = -1, fps = 0;
	QDateTime time;
	QString reason;
};

class Settings : public QObject
{
	Q_OBJECT

	private:
		QSettings settings;
		bool rendererRestarted = false;
		QSettings default_settings;
		QString time_format;
		QMap<HostMAC, HiddenHost> hidden_hosts;

		QMap<HostMAC, RegisteredHost> registered_hosts;
		QMap<QString, RegisteredHost> nickname_registered_hosts;
		QMap<QString, QString> controller_mappings;
		QList<QString> profiles;
		size_t ps4s_registered;
		QMap<int, ManualHost> manual_hosts;
		int manual_hosts_id_next;

		void LoadRegisteredHosts(QSettings *qsettings = nullptr);
		void SaveRegisteredHosts(QSettings *qsettings = nullptr);

		void LoadHiddenHosts(QSettings *qsettings = nullptr);
		void SaveHiddenHosts(QSettings *qsettings = nullptr);

		void LoadManualHosts(QSettings *qsettings = nullptr);
		void SaveManualHosts(QSettings *qsettings = nullptr);

		void LoadControllerMappings(QSettings *qsettings = nullptr);
		void SaveControllerMappings(QSettings *qsettings = nullptr);

		void LoadProfiles();
		void SaveProfiles();
		static bool BackupSettings(QSettings *store, const QString &profile, const QString &filepath);

	public:
		explicit Settings(const QString &conf, QObject *parent = nullptr);

		/**
		 * Writes this settings set to a file, replacing what the file held.
		 * @param include_private also the consoles (with their keys) and the PlayStation sign-in: only for the
		 * player's own use. Without them the file can be shared.
		 * @return false if the file could not be written
		 */
		bool ExportSettings(const QString &filepath, bool include_private);
		/** Whether filepath is a file written by ExportSettings (not e.g. exported renderer settings or any other file). */
		static bool IsSettingsExport(const QString &filepath);
		/** Whether ImportSettings would take the file: an export, and not of a set whose name leads into another one. */
		static bool CanImport(const QString &filepath);
		/** The settings set filepath was exported from, "" for the default one. */
		static QString SettingsExportProfile(const QString &filepath);
		/** Whether filepath was exported without consoles and sign-in. */
		static bool SettingsExportWithoutPrivate(const QString &filepath);
		/**
		 * Replaces the settings set the file was exported from and makes it the current one. What the set held before
		 * is written to a file in the app's data folder first (importable the same way, path in backup_path).
		 * A file without consoles and sign-in goes into the set in use instead, which keeps its own.
		 * The updater's repository and the state of this PC are never taken from a file.
		 * @return false if the file is no settings export or the backup could not be written (nothing is changed then,
		 * backup_path stays empty), or if writing failed halfway (backup_path is set)
		 */
		bool ImportSettings(const QString &filepath, QString *backup_path = nullptr);

		QRect GetGeometry() const;
		void SetGeometry(QRect geometry);

		QRect GetStreamGeometry() const;
		void SetStreamGeometry(QRect geometry);

		bool GetRemotePlayAsk() const           { return settings.value("settings/remote_play_ask", true).toBool(); }
		void SetRemotePlayAsk(bool asked)       { settings.setValue("settings/remote_play_ask", asked); }

		bool GetAddSteamShortcutAsk() const           { return settings.value("settings/add_steam_shortcut_ask", true).toBool(); }
		void SetAddSteamShortcutAsk(bool asked)       { settings.setValue("settings/add_steam_shortcut_ask", asked); }

		bool GetLogVerbose() const 				{ return settings.value("settings/log_verbose", false).toBool(); }
		void SetLogVerbose(bool enabled)		{ settings.setValue("settings/log_verbose", enabled); }
		bool GetVSyncEnabled() const           { return settings.value("settings/vsync", false).toBool(); }
		void SetVSyncEnabled(bool enabled)     { settings.setValue("settings/vsync", enabled); }
		uint32_t GetLogLevelMask();

		// "Vibration strength" in percent, 0 (none) to 400. A store without this key gets the strength of the three
		// older ones (vibration.h), which stay stored.
		int GetVibrationStrength() const;
		void SetVibrationStrength(int percent);

		bool GetShowStreamStats() const            { return settings.value("settings/show_stream_stats", false).toBool(); }

		bool GetStreamerMode() const		{ return settings.value("settings/streamer_mode", false).toBool(); }
		void SetStreamerMode(bool enabled)	{ settings.setValue("settings/streamer_mode", enabled); }

		bool GetButtonsByPosition() const 		{ return settings.value("settings/buttons_by_pos", false).toBool(); }
		void SetButtonsByPosition(bool enabled) { settings.setValue("settings/buttons_by_pos", enabled); }

		bool GetStartMicUnmuted() const          { return settings.value("settings/start_mic_unmuted", false).toBool(); }
		void SetStartMicUnmuted(bool unmuted) { return settings.setValue("settings/start_mic_unmuted", unmuted); }

#ifdef CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
		bool GetVerticalDeckEnabled() const       { return settings.value("settings/gyro_inverted", false).toBool(); }
		void SetVerticalDeckEnabled(bool enabled) { settings.setValue("settings/gyro_inverted", enabled); }

		bool GetSteamDeckHapticsEnabled() const   { return settings.value("settings/steamdeck_haptics", false).toBool(); }
		void SetSteamDeckHapticsEnabled(bool enabled) { settings.setValue("settings/steamdeck_haptics", enabled); }
#endif

		bool GetAutomaticConnect() const         { return settings.value("settings/automatic_connect", false).toBool(); }
		void SetAutomaticConnect(bool autoconnect)    { settings.setValue("settings/automatic_connect", autoconnect); }

		bool GetEffectiveIdrOnFecFailure() const;		// CHIAKI_EXP_IDR_ON_FEC_FAILURE (off)

		// Stream experiments (registry group "experiment"), passed to the stream library as CHIAKI_EXP_* variables.
		QString GetExperiment(const QString &key) const { return settings.value("experiment/" + key).toString(); }

		// ---- UI overhaul settings ------------------------------------------------------------
		// Get<X>() returns the value stored in the profile (what the UI shows and edits).
		// GetEffective<X>() is what the stream runtime must use: a value from chiaki_exp.txt / the
		// environment (chiaki_exp_get, the caller has already run chiaki_exp_reload) wins over the
		// stored value. Never call GetEffective from QML-facing code.

		// 0 = desktop, 1 = TV (10-foot) layout
		int GetUiMode() const					{ return settings.value("settings/ui_mode", 0).toInt(); }
		void SetUiMode(int mode)				{ settings.setValue("settings/ui_mode", mode); }
		// Absent key: true when consoles are already registered (existing users skip onboarding)
		bool GetOnboardingDone() const;
		void SetOnboardingDone(bool done)		{ settings.setValue("settings/onboarding_done", done); }
		// The tips with the shortcut keys: true for the first streams only, counts this one
		bool TakeStreamHint();
		// 0 = off, 1 = compact, 2 = full. Absent key: show_stream_stats ? 2 : 0
		int GetStatsLevel() const;
		void SetStatsLevel(int level);

		// No setting any more: always on, with an automatic hold (0)
		bool GetEffectiveFramePacing() const;			// CHIAKI_EXP_PACING (!= 0)
		int GetEffectivePacerHoldUs() const;			// CHIAKI_EXP_PACER_HOLD_US (0-20000)
		bool GetAudioLowLatency() const			{ return settings.value("settings/audio_low_latency", true).toBool(); }
		void SetAudioLowLatency(bool enabled)	{ settings.setValue("settings/audio_low_latency", enabled); }
		bool GetEffectiveAudioLowLatency() const;		// CHIAKI_EXP_AUDIO_LOWLAT ('0' -> false)

		bool GetBtHaptics() const				{ return settings.value("settings/bt_haptics", true).toBool(); }
		void SetBtHaptics(bool enabled)			{ settings.setValue("settings/bt_haptics", enabled); }
		bool GetEffectiveBtHaptics() const;				// CHIAKI_EXP_BT_HAPTICS
		// No settings any more, only experiments
		double GetEffectiveBtHapticsGain() const;		// CHIAKI_EXP_BT_HAPTICS_GAIN (1.0, on top of the vibration strength)
		int GetEffectiveHapticGate() const;				// CHIAKI_EXP_HAPTIC_GATE (3000)
		bool GetEffectiveRumbleEvents() const;			// CHIAKI_EXP_RUMBLE_EVENTS (on)
		// DualSense touchpad: only real clicks reach the PS5, finger touches/swipes are not sent (user 2026-12-06:
		// resting a thumb on the pad acted like a press in game). Off = touches are sent as before.
		bool GetTouchpadClicksOnly() const		{ return settings.value("settings/touchpad_clicks_only", true).toBool(); }
		void SetTouchpadClicksOnly(bool on)		{ settings.setValue("settings/touchpad_clicks_only", on); }

		// DualSense Edge: back paddles (LB/RB), Fn buttons (Fn-L/Fn-R), physical trigger-stop range,
		// and radial stick deadzones / response curves.
		int GetEdgePaddleRb() const				{ return settings.value("settings/edge_paddle_rb", 0).toInt(); }
		void SetEdgePaddleRb(int action)		{ settings.setValue("settings/edge_paddle_rb", action); }
		int GetEdgePaddleLb() const				{ return settings.value("settings/edge_paddle_lb", 0).toInt(); }
		void SetEdgePaddleLb(int action)		{ settings.setValue("settings/edge_paddle_lb", action); }
		int GetEdgePaddleFnR() const			{ return settings.value("settings/edge_paddle_fn_r", 0).toInt(); }
		void SetEdgePaddleFnR(int action)		{ settings.setValue("settings/edge_paddle_fn_r", action); }
		int GetEdgePaddleFnL() const			{ return settings.value("settings/edge_paddle_fn_l", 0).toInt(); }
		void SetEdgePaddleFnL(int action)		{ settings.setValue("settings/edge_paddle_fn_l", action); }
		int GetEdgeL2TriggerMax() const			{ return settings.value("settings/edge_l2_trigger_max", 100).toInt(); }
		void SetEdgeL2TriggerMax(int pct)		{ settings.setValue("settings/edge_l2_trigger_max", pct); }
		int GetEdgeR2TriggerMax() const			{ return settings.value("settings/edge_r2_trigger_max", 100).toInt(); }
		void SetEdgeR2TriggerMax(int pct)		{ settings.setValue("settings/edge_r2_trigger_max", pct); }
		int GetEdgeTriggerDeadzone() const		{ return settings.value("settings/edge_trigger_deadzone", 0).toInt(); }
		void SetEdgeTriggerDeadzone(int pct)	{ settings.setValue("settings/edge_trigger_deadzone", pct); }
		int GetEdgeLeftStickDeadzone() const	{ return settings.value("settings/edge_left_stick_deadzone", 0).toInt(); }
		void SetEdgeLeftStickDeadzone(int pct)	{ settings.setValue("settings/edge_left_stick_deadzone", pct); }
		int GetEdgeLeftStickCurve() const		{ return settings.value("settings/edge_left_stick_curve", 0).toInt(); }
		void SetEdgeLeftStickCurve(int curve)	{ settings.setValue("settings/edge_left_stick_curve", curve); }
		int GetEdgeRightStickDeadzone() const	{ return settings.value("settings/edge_right_stick_deadzone", 0).toInt(); }
		void SetEdgeRightStickDeadzone(int pct)	{ settings.setValue("settings/edge_right_stick_deadzone", pct); }
		int GetEdgeRightStickCurve() const		{ return settings.value("settings/edge_right_stick_curve", 0).toInt(); }
		void SetEdgeRightStickCurve(int curve)	{ settings.setValue("settings/edge_right_stick_curve", curve); }
		DualSenseEdgeConfig GetDualSenseEdgeConfig() const
		{
			DualSenseEdgeConfig c;
			c.paddle_rb = GetEdgePaddleRb();
			c.paddle_lb = GetEdgePaddleLb();
			c.paddle_fn_r = GetEdgePaddleFnR();
			c.paddle_fn_l = GetEdgePaddleFnL();
			c.l2_trigger_max = GetEdgeL2TriggerMax();
			c.r2_trigger_max = GetEdgeR2TriggerMax();
			c.trigger_deadzone = GetEdgeTriggerDeadzone();
			c.left_stick_deadzone = GetEdgeLeftStickDeadzone();
			c.left_stick_curve = GetEdgeLeftStickCurve();
			c.right_stick_deadzone = GetEdgeRightStickDeadzone();
			c.right_stick_curve = GetEdgeRightStickCurve();
			return DualSenseEdgeConfig::Clamped(c);
		}

		// Picture filters. Off: plain spline16 scaling, colour and HDR handling as always. A store without this key follows
		// the picture preset of older versions, where only "fast" meant fewer filters.
		bool GetPictureFilters() const;
		void SetPictureFilters(bool enabled)	{ settings.setValue("settings/picture_filters", enabled); }
		// Parts of the filter chain, fixed; only for experiments
		QString GetEffectiveUpscaler() const;			// CHIAKI_EXP_UPSCALER, a libplacebo filter name (lanczos)
		bool GetEffectiveChromaLanczos() const;			// CHIAKI_EXP_CHROMA_LANCZOS ('1' -> on, else off)
		bool GetEffectiveDeband() const;				// CHIAKI_EXP_DEBAND ('1' -> on, '0' -> off)
		// Sharpness of the detail filter in percent, 0..100 in steps of 5.
		// SHARPNESS in its shader = 2.0 * (1 - pct/100): 100 -> 0.0 (strongest), 50 -> 1.0, 5 -> 1.9 (soft).
		// 0 % turns the detail filter off (render() passes no output hook).
		// The default lives in settings.cpp (kUpscaleSharpnessDefault).
		static int UpscaleSharpnessDefault();
		int GetUpscaleSharpness() const;
		void SetUpscaleSharpness(int pct);
		int GetEffectiveUpscaleSharpness() const;	// CHIAKI_EXP_UPSCALE_SHARPNESS (0..100)
		static QByteArray UpscaleSharpnessToRcasDefine(int pct);	// "0.00" .. "2.00"
		QString GetEffectiveSharpenMode() const;	// CHIAKI_EXP_SHARPEN_MODE ("zerowave" (default) or "rcas")

		// Keyboard & mouse play
		QString GetKbmBindingsJson() const		{ return settings.value("settings/kbm_bindings", QString()).toString(); }
		void SetKbmBindingsJson(const QString &json) { settings.setValue("settings/kbm_bindings", json); }
		// "gaming", "classic" or "custom". The old "menu" preset is part of "gaming" now.
		QString GetKbmPreset() const;
		void SetKbmPreset(const QString &preset) { settings.setValue("settings/kbm_preset", preset); }
		bool HasKbmPreset() const				{ return settings.contains("settings/kbm_preset"); }
		bool GetMouseAimEnabled() const			{ return settings.value("settings/mouse_aim", true).toBool(); }
		void SetMouseAimEnabled(bool enabled)	{ settings.setValue("settings/mouse_aim", enabled); }
		// 1.0 = full stick at 2400 mouse counts/s (until Dec 2026 1.0 meant 6000 counts/s; stored values are
		// kept and simply feel 2.5x faster, which is what the old default needed)
		double GetMouseSensitivity() const		{ return qBound(0.1, settings.value("settings/mouse_sensitivity", 1.0).toDouble(), 10.0); }
		void SetMouseSensitivity(double v)		{ settings.setValue("settings/mouse_sensitivity", qBound(0.1, v, 10.0)); }
		double GetMouseBoost() const			{ return qBound(0.0, settings.value("settings/mouse_boost", 0.0).toDouble(), 2.0); }
		void SetMouseBoost(double v)			{ settings.setValue("settings/mouse_boost", qBound(0.0, v, 2.0)); }
		bool GetMouseInvertY() const			{ return settings.value("settings/mouse_invert_y", false).toBool(); }
		void SetMouseInvertY(bool enabled)		{ settings.setValue("settings/mouse_invert_y", enabled); }
		double GetMouseAntiDeadzone() const		{ return qBound(0.0, settings.value("settings/mouse_anti_deadzone", 0.15).toDouble(), 0.5); }
		void SetMouseAntiDeadzone(double v)		{ settings.setValue("settings/mouse_anti_deadzone", qBound(0.0, v, 0.5)); }
		QString GetKbmVehicleBindingsJson() const	{ return settings.value("settings/kbm_vehicle_bindings", QString()).toString(); }
		void SetKbmVehicleBindingsJson(const QString &json) { settings.setValue("settings/kbm_vehicle_bindings", json); }
		QString GetKbmVehicleToggleInput() const	{ return settings.value("settings/kbm_vehicle_toggle", QStringLiteral("key:58")).toString(); }
		void SetKbmVehicleToggleInput(const QString &input) { settings.setValue("settings/kbm_vehicle_toggle", input); }
		// Default off (decision A15): with it on the PS5 may hand text entry to the client
		bool GetPs5KeyboardTyping() const		{ return settings.value("settings/ps5_keyboard_typing", false).toBool(); }
		void SetPs5KeyboardTyping(bool enabled)	{ settings.setValue("settings/ps5_keyboard_typing", enabled); }

		// UI language, empty = system language
		QString GetLanguage() const				{ return settings.value("settings/language", QString()).toString(); }
		void SetLanguage(const QString &lang)	{ settings.setValue("settings/language", lang); }
		// PSN online ID (display name) of the signed-in account, '' when unknown
		QString GetPsnOnlineId() const			{ return settings.value("settings/psn_online_id", QString()).toString(); }
		void SetPsnOnlineId(const QString &id)	{ settings.setValue("settings/psn_online_id", id); }
		// Look for a new version at start (updatenotice.h)
		bool GetUpdateCheckOnStart() const		{ return settings.value("settings/update_check_on_start", true).toBool(); }
		void SetUpdateCheckOnStart(bool enabled)	{ settings.setValue("settings/update_check_on_start", enabled); }
		// Once for this PC, not per settings set, or switching sets would ask GitHub again the same day
		qint64 GetUpdateLastCheck() const		{ return default_settings.value("settings/update_last_check", 0).toLongLong(); }
		void SetUpdateLastCheck(qint64 secs)	{ default_settings.setValue("settings/update_last_check", secs); }
		QString GetUpdateNotifiedVersion() const	{ return default_settings.value("settings/update_notified_version").toString(); }
		void SetUpdateNotifiedVersion(const QString &version)	{ default_settings.setValue("settings/update_notified_version", version); }

		ChiakiVideoResolutionPreset GetResolutionLocalPS4() const;
		ChiakiVideoResolutionPreset GetResolutionRemotePS4() const;
		ChiakiVideoResolutionPreset GetResolutionLocalPS5() const;
		ChiakiVideoResolutionPreset GetResolutionRemotePS5() const;
		void SetResolutionLocalPS4(ChiakiVideoResolutionPreset resolution);
		void SetResolutionRemotePS4(ChiakiVideoResolutionPreset resolution);
		void SetResolutionLocalPS5(ChiakiVideoResolutionPreset resolution);
		void SetResolutionRemotePS5(ChiakiVideoResolutionPreset resolution);

		/**
		 * @return 0 if set to "automatic"
		 */
		ChiakiVideoFPSPreset GetFPSLocalPS5() const;
		ChiakiVideoFPSPreset GetFPSRemotePS5() const;
		void SetFPSLocalPS5(ChiakiVideoFPSPreset fps);
		void SetFPSRemotePS5(ChiakiVideoFPSPreset fps);

		unsigned int GetBitrateLocalPS5() const;
		unsigned int GetBitrateRemotePS5() const;
		void SetBitrateLocalPS5(unsigned int bitrate);
		void SetBitrateRemotePS5(unsigned int bitrate);

		ChiakiCodec GetCodecPS4() const;
		ChiakiCodec GetCodecLocalPS5() const;
		ChiakiCodec GetCodecRemotePS5() const;
		void SetCodecPS4(ChiakiCodec codec);
		void SetCodecLocalPS5(ChiakiCodec codec);
		void SetCodecRemotePS5(ChiakiCodec codec);

		// Brightest value of the HDR display in nits, 0 = as the display reports it
		int GetDisplayTargetPeak() const;
		void SetDisplayTargetPeak(int peak);

		Decoder GetDecoder() const;
		void SetDecoder(Decoder decoder);

		QString GetHardwareDecoder() const;
		void SetHardwareDecoder(const QString &hw_decoder);
		// One switch for every way a frame stays on the GPU. The D3D11 -> Vulkan bridge had its own
		// (settings/d3d11_vk_bridge): off in a store means off here as well.
		bool GetUseZeroCopy() const;
		void SetUseZeroCopy(bool enabled);
		// CHIAKI_D3D11_VK_BRIDGE (0/off/false/no -> off) decides about the bridge alone
		bool GetEffectiveUseZeroCopy() const;
		bool GetEffectiveD3D11VkBridge() const;
		// No settings any more, off unless an experiment asks for them.
		// Intel driver post-processing (d3d11va): 0 = off, 1 = auto, 2 = always 2x; noise reduction and sharpening in percent
		int GetEffectiveIntelVsrMode() const;			// CHIAKI_EXP_INTEL_VSR
		int GetEffectiveIntelDenoise() const;			// CHIAKI_EXP_INTEL_DENOISE
		int GetEffectiveIntelSharpen() const;			// CHIAKI_EXP_INTEL_SHARPEN
		bool GetEffectiveSmoothFrames() const;			// CHIAKI_EXP_SMOOTH (30 -> 60 fps)
		// Switch the monitor to a refresh rate that is a multiple of the stream fps while streaming (Windows)
		bool GetMatchRefresh() const { return settings.value("settings/match_refresh", true).toBool(); }
		void SetMatchRefresh(bool enabled) { settings.setValue("settings/match_refresh", enabled); }
		// Set when Vulkan video decode lost the GPU device on Intel; CHIAKI_VK_DECODE=1 is ignored then
		bool GetIntelVkDecodeFailed() const { return settings.value("settings/intel_vk_decode_failed", false).toBool(); }
		void SetIntelVkDecodeFailed(bool failed) { settings.setValue("settings/intel_vk_decode_failed", failed); }
		// ---- Home / Away (settings redesign). "local" = Home, "remote" = Away. ----
		// settings/location_mode: 0 = automatic, 1 = always Home, 2 = always Away
		int GetLocationMode() const { return settings.value("settings/location_mode", 0).toInt(); }
		void SetLocationMode(int mode) { settings.setValue("settings/location_mode", mode); }
		static QString LocationModeName(int mode);
		// Place of the last stream ("home" / "away", empty before the first stream) and when it started
		QString GetLastLocation() const { return settings.value("settings/last_location").toString(); }
		QDateTime GetLastLocationTime() const;
		void SetLastLocation(const QString &loc, const QDateTime &time);
		// Date (yyyy-MM-dd) the "looks like home over PSN" hint was last shown
		QString GetLocationHintDate() const { return settings.value("settings/location_hint_date").toString(); }
		void SetLocationHintDate(const QString &date) { settings.setValue("settings/location_hint_date", date); }
		/**
		 * Home or Away for a connection: returns true for Away. Location mode 1/2 force it (reason "forced");
		 * otherwise Home only without a PSN duid and with a private non-Tailscale host address (reason "lan"),
		 * else Away (reason "psn" with a duid, "tailscale" for a Tailscale address or subnet route,
		 * "internet" for other addresses).
		 */
		bool ResolveLocation(const QString &duid, const QString &host, QString *reason = nullptr) const;
		static bool ResolveLocationFor(int mode, const QString &duid, const QString &host, QString *reason = nullptr,
				const QString &source = {});
		static bool IsLocalAddress(const QString &host);
		static bool IsTailscaleAddress(const QString &host);
		/// The address this PC would send from to reach the private address host (empty when unknown). Sends nothing.
		static QString RouteSource(const QString &host);
		/// How host is reached, whatever the Home/Away choice is: "tailscale", "lan" or "internet"
		static QString RouteKind(const QString &host, const QString &source);
		/**
		 * The way Play takes to a console that can be reached at an address: "address" or "psn".
		 * @param at_home the console answered a broadcast on this network
		 * @param kind of the address, see RouteKind()
		 * @param psn "ready", or anything else when the console cannot be played over PSN now
		 */
		static QString AutomaticRoute(bool at_home, const QString &kind, bool answers, const QString &psn, bool use_tailscale);
		// CHIAKI_ABR_SELFTEST=1: Home/Away migration on a temporary INI store plus ResolveLocation cases,
		// logs "Settings migration selftest ...: PASS/FAIL". Never touches the real settings.
		static bool HomeAwaySelfTest();
		/**
		 * Intel on Windows, decoder "auto": use Vulkan video decode? override_value is CHIAKI_VK_DECODE (null when it
		 * is not set), failed_before GetIntelVkDecodeFailed(). Without the override it is Direct3D 11 decode with
		 * the D3D11 -> Vulkan bridge: Vulkan decode lost the GPU device on Intel's Windows driver (laptop log,
		 * v2.1.1, 2026-12-21). After such a loss the override is ignored, because the app restarts itself and would
		 * crash again and again. reason (optional) says why, for the log.
		 */
		static bool IntelVulkanDecodeChoice(const char *override_value, bool failed_before, QString *reason = nullptr);
		/** --test-stream-profiles: IntelVulkanDecodeChoice cases, logs "Decoder selftest ...: PASS/FAIL". */
		static bool DecoderSelfTest();
		/** --test-stream-profiles: which files count as a settings export, and the backup before an import. */
		static bool ImportSelfTest();
		/**
		 * --test-stream-profiles: settings without a row any more, and rows that were merged. Imports a file with the
		 * old values and checks what the app gets, that the file's values stay stored, and the CHIAKI_EXP_* overrides.
		 */
		static bool FixedSettingsSelfTest();

		// Adaptive bitrate per place: the configured bitrate is the cap; after a session with repeated
		// bitrate-related loss the next session asks for less (see adaptivebitrate.h).
		bool GetAutoBitrateLocal() const { return settings.value("settings/auto_bitrate_local", false).toBool(); }
		void SetAutoBitrateLocal(bool enabled) { settings.setValue("settings/auto_bitrate_local", enabled); }
		bool GetAutoBitrateRemote() const { return settings.value("settings/auto_bitrate_remote", true).toBool(); }
		void SetAutoBitrateRemote(bool enabled) { settings.setValue("settings/auto_bitrate_remote", enabled); }
		AbrState GetAbrState(bool remote) const;
		void SetAbrState(bool remote, const AbrState &state);
		void ClearAbrState(bool remote); // keeps _last
		QVariantMap GetAbrLast(bool remote) const;
		void SetAbrLast(bool remote, const QVariantMap &last);

		// Stream profile name per place ("recommended", "fps30", "stable"; see ui/StreamProfiles.js)
		QString GetStreamProfileLocalPS5() const { return settings.value("settings/stream_profile_local_ps5", QStringLiteral("recommended")).toString(); }
		void SetStreamProfileLocalPS5(const QString &name) { settings.setValue("settings/stream_profile_local_ps5", name); }
		QString GetStreamProfileRemotePS5() const { return settings.value("settings/stream_profile_remote_ps5", QStringLiteral("recommended")).toString(); }
		void SetStreamProfileRemotePS5(const QString &name) { settings.setValue("settings/stream_profile_remote_ps5", name); }
		bool GetEffectiveDeferredSwap() const;			// CHIAKI_EXP_DEFERRED_SWAP (off, Vulkan only)

		WindowType GetWindowType() const;
		void SetWindowType(WindowType type);

		RenderBackend GetRenderBackend() const;
		void SetRenderBackend(RenderBackend backend);
		// Set while Vulkan starts up and cleared once it has shown a frame, so a launch that
		// crashed inside the Vulkan driver or a Vulkan layer can be told apart on the next one
		bool GetVulkanStartupPending() const { return settings.value("settings/vulkan_startup_pending", false).toBool(); }
		// After a successful restart, only the replacement process may clear its startup marker.
		void ReleaseVulkanStartupMarker() { rendererRestarted = true; }
		void SetVulkanStartupPending(bool pending)
		{
			if(!rendererRestarted)
				settings.setValue("settings/vulkan_startup_pending", pending);
		}
		// Launches that found the marker above still set since a stream last ran well. Vulkan gets a second try, then OpenGL is saved
		// (PlanVulkanStartup in picturelogic.h).
		int GetVulkanStartupFailures() const { return settings.value("settings/vulkan_startup_failures", 0).toInt(); }
		void SetVulkanStartupFailures(int failures)
		{
			if(!rendererRestarted && failures != GetVulkanStartupFailures())
				settings.setValue("settings/vulkan_startup_failures", failures);
		}
		void Sync();

		float GetZoomFactor() const;
		void SetZoomFactor(float factor);

		RegisteredHost GetAutoConnectHost() const;
		void SetAutoConnectHost(const QByteArray &mac);

		int GetAudioVolume() const;
		void SetAudioVolume(int volume);

		// 30 ms. Without low-latency audio the queue is twice this; the microphone and the ring buffer always use it.
		unsigned int GetAudioBufferSize() const { return 5760; }

		QString GetAudioOutDevice() const;
		void SetAudioOutDevice(QString device_name);

		QString GetAudioInDevice() const;
		void SetAudioInDevice(QString device_name);

		// Lost part of the stream in percent at which the weak Wi-Fi warning comes: 3, or 0 = no warning
		uint GetWifiDroppedNotif() const;
		void SetWifiDroppedNotif(uint percent);

		/// Play over Tailscale when it leads to the console, instead of PSN
		bool GetUseTailscale() const;
		void SetUseTailscale(bool use);

		bool GetPortGuessingEnabled() const;
		void SetPortGuessingEnabled(bool enabled);

		QString GetPsnAuthToken() const;
		void SetPsnAuthToken(QString auth_token);

		QString GetPsnRefreshToken() const;
		void SetPsnRefreshToken(QString refresh_token);

		QString GetPsnAuthTokenExpiry() const;
		void SetPsnAuthTokenExpiry(QString expiry_date);

		QString GetCurrentProfile() const;
		void SetCurrentProfile(QString profile);

		bool GetKeyboardEnabled() const;
		void SetKeyboardEnabled(bool enabled);

		bool GetMouseTouchEnabled() const;
		void SetMouseTouchEnabled(bool enabled);

		// Buttons of a shortcut, 0 = not used. All four 0 = the shortcut is off, also when an older version stored
		// it as switched off (settings/dpad_touch_enabled, settings/stream_menu_enabled).
		uint GetDpadTouchShortcut1() const;
		void SetDpadTouchShortcut1(uint button);

		uint GetDpadTouchShortcut2() const;
		void SetDpadTouchShortcut2(uint button);

		uint GetDpadTouchShortcut3() const;
		void SetDpadTouchShortcut3(uint button);

		uint GetDpadTouchShortcut4() const;
		void SetDpadTouchShortcut4(uint button);

		uint GetStreamMenuShortcut1() const;
		void SetStreamMenuShortcut1(uint button);

		uint GetStreamMenuShortcut2() const;
		void SetStreamMenuShortcut2(uint button);

		uint GetStreamMenuShortcut3() const;
		void SetStreamMenuShortcut3(uint button);

		uint GetStreamMenuShortcut4() const;
		void SetStreamMenuShortcut4(uint button);

		void DeleteProfile(QString profile);

		QString GetPsnAccountId() const;
		void SetPsnAccountId(QString account_id);

		QString GetTimeFormat() const     { return time_format; }
		void ClearKeyMapping();

#if CHIAKI_GUI_ENABLE_SPEEX
		bool GetSpeechProcessingEnabled() const;
		int GetNoiseSuppressLevel() const { return 6; } // dB
		int GetEchoSuppressLevel() const { return 30; } // dB

		void SetSpeechProcessingEnabled(bool enabled);
#endif

		ChiakiConnectVideoProfile GetVideoProfileLocalPS4() const;
		ChiakiConnectVideoProfile GetVideoProfileRemotePS4() const;
		ChiakiConnectVideoProfile GetVideoProfileLocalPS5();
		ChiakiConnectVideoProfile GetVideoProfileRemotePS5();

		DisconnectAction GetDisconnectAction();
		void SetDisconnectAction(DisconnectAction action);

		SuspendAction GetSuspendAction();
		void SetSuspendAction(SuspendAction action);

		// No settings any more: frames go straight to the renderer
		bool GetEffectiveFrameQueue() const;			// CHIAKI_EXP_FRAME_QUEUE (off)
		QString GetEffectiveFrameMixer() const;			// CHIAKI_EXP_FRAME_MIXER (none, only with the frame queue)

		QList<RegisteredHost> GetRegisteredHosts() const			{ return registered_hosts.values(); }
		void AddRegisteredHost(const RegisteredHost &host);
		void RemoveRegisteredHost(const HostMAC &mac);
		bool GetRegisteredHostRegistered(const HostMAC &mac) const	{ return registered_hosts.contains(mac); }
		RegisteredHost GetRegisteredHost(const HostMAC &mac) const	{ return registered_hosts[mac]; }
		QList<HiddenHost> GetHiddenHosts() const 					{ return hidden_hosts.values(); }
		void AddHiddenHost(const HiddenHost &host);
		void RemoveHiddenHost(const HostMAC &mac);
		bool GetHiddenHostHidden(const HostMAC &mac) const			{ return hidden_hosts.contains(mac); }
		HiddenHost GetHiddenHost(const HostMAC &mac) const 			{ return hidden_hosts[mac]; }
		bool GetNicknameRegisteredHostRegistered(const QString &nickname) const { return nickname_registered_hosts.contains(nickname); }
		RegisteredHost GetNicknameRegisteredHost(const QString &nickname) const { return nickname_registered_hosts[nickname]; }
		size_t GetPS4RegisteredHostsRegistered() const { return ps4s_registered; }
		QList<QString> GetProfiles() const                          { return profiles; }

		QList<ManualHost> GetManualHosts() const 					{ return manual_hosts.values(); }
		int SetManualHost(const ManualHost &host);
		void RemoveManualHost(int id);
		bool GetManualHostExists(int id)							{ return manual_hosts.contains(id); }
		ManualHost GetManualHost(int id) const						{ return manual_hosts[id]; }

		QMap<QString, QString> GetControllerMappings() const		{ return controller_mappings; }
		void SetControllerMapping(const QString &vidpid, const QString &mapping);
		void RemoveControllerMapping(const QString &vidpid);

		static QString GetChiakiControllerButtonName(int);
		void SetControllerButtonMapping(int, Qt::Key);
		QMap<int, Qt::Key> GetControllerMapping();
		QMap<Qt::Key, int> GetControllerMappingForDecoding();

	signals:
		void RegisteredHostsUpdated();
		void HiddenHostsUpdated();
		void ManualHostsUpdated();
		void ControllerMappingsUpdated();
		void CurrentProfileChanged();
		void ProfilesUpdated();
};

// Product name and source link of this build (gui/CMakeLists.txt cache variables).
#ifndef CHIAKI_APP_DISPLAY_NAME
#define CHIAKI_APP_DISPLAY_NAME "RemotePlay"
#endif
#ifndef CHIAKI_FORK_SOURCE_URL
#define CHIAKI_FORK_SOURCE_URL ""
#endif

// The user-visible application name, without the " · <profile>" suffix the window title may carry.
QString AppDisplayName();

// chiaki_exp.txt (stream experiment overrides, NAME=VALUE lines). Windows: the app data folder
// (%APPDATA%/Chiaki/Chiaki, where it always was); elsewhere QStandardPaths::AppConfigLocation (for
// example ~/.config/Chiaki/Chiaki on Linux). Needs the organisation/application names to be set.
// Also given to the library (chiaki_exp_set_file) in main().
QString ExperimentFilePath();

/**
 * CHIAKI_TEST_STORE=1 starts the real app for checks with an empty store of its own (organisation "ChiakiSelfTest")
 * instead of the player's settings, logs and caches, and without looking for consoles or updates.
 */
bool InTestStore();
/**
 * Empties the store that the names set in QCoreApplication point to and copies the INI file in CHIAKI_TEST_SETTINGS
 * into it, if any. false: the store could not be prepared, so the app must not start. Call before the first Settings.
 */
bool PrepareTestStore();

#endif // CHIAKI_SETTINGS_H

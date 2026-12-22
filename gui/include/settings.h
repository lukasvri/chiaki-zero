// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_SETTINGS_H
#define CHIAKI_SETTINGS_H

#include <chiaki/session.h>

#include "host.h"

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

enum class RumbleHapticsIntensity
{
	Off,
	VeryWeak,
	Weak,
	Normal,
	Strong,
	VeryStrong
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

enum class PlaceboPreset {
	Fast,
	Default,
	HighQuality,
	HighQualitySpatial,
	HighQualityAdvancedSpatial,
	Custom
};

enum class RenderBackend {
	Vulkan,
	OpenGL
};

enum class WindowType {
	SelectedResolution,
	CustomResolution,
	AdjustableResolution,
	Fullscreen,
	Zoom,
	Stretch
};

enum class PlaceboUpscaler {
	None,
	Nearest,
	Bilinear,
	Oversample,
	Bicubic,
	Gaussian,
	CatmullRom,
	Lanczos,
	EwaLanczos,
	EwaLanczosSharp,
	EwaLanczos4Sharpest,
	FSR,
	FSRCNNX8,
	FSRCNNX16
};

enum class PlaceboDownscaler {
	None,
	Box,
	Hermite,
	Bilinear,
	Bicubic,
	Gaussian,
	CatmullRom,
	Mitchell,
	Lanczos
};

enum class PlaceboFrameMixer {
	None,
	Oversample,
	Hermite,
	Linear,
	Cubic
};

enum class PlaceboDeinterlacePreset {
	Default,
};

enum class PlaceboDeinterlaceAlgorithm {
	Weave,
	Bob,
	Yadif,
	Bwdif,
};

enum class PlaceboDebandPreset {
	None,
	Default
};

enum class PlaceboSigmoidPreset {
	None,
	Default
};

enum class PlaceboColorAdjustmentPreset {
	None,
	Neutral
};

enum class PlaceboPeakDetectionPreset {
	None,
	Default,
	HighQuality
};

enum class PlaceboColorMappingPreset {
	None,
	Default,
	HighQuality
};

enum class PlaceboGamutMappingFunction {
	Clip,
	Perceptual,
	SoftClip,
	Relative,
	Saturation,
	Absolute,
	Desaturate,
	Darken,
	Highlight,
	Linear
};

enum class PlaceboToneMappingFunction {
	Clip,
	Spline,
	St209440,
	St209410,
	Bt2390,
	Bt2446a,
	Reinhard,
	Mobius,
	Hable,
	Gamma,
	Linear,
	LinearLight
};

enum class PlaceboToneMappingMetadata {
	Any,
	None,
	Hdr10,
	Hdr10Plus,
	CieY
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
		QSettings placebo_settings;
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

		void ExportPlaceboSettings(QString filepath);
		void ImportPlaceboSettings(QString filepath);

		QMap<QString, QString> GetPlaceboValues();

		ChiakiDisableAudioVideo GetAudioVideoDisabled() const       { return static_cast<ChiakiDisableAudioVideo>(settings.value("settings/audio_video_disabled", 0).toInt()); }
		void SetAudioVideoDisabled(ChiakiDisableAudioVideo disabled) { settings.setValue("settings/audio_video_disabled", disabled); }

		bool GetDiscoveryEnabled() const		{ return settings.value("settings/auto_discovery", true).toBool(); }
		void SetDiscoveryEnabled(bool enabled)	{ settings.setValue("settings/auto_discovery", enabled); }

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
		bool GetLogSanitize() const            { return settings.value("settings/log_sanitize", true).toBool(); }
		void SetLogSanitize(bool enabled)      { settings.setValue("settings/log_sanitize", enabled); }
		bool GetVSyncEnabled() const           { return settings.value("settings/vsync", false).toBool(); }
		void SetVSyncEnabled(bool enabled)     { settings.setValue("settings/vsync", enabled); }
		uint32_t GetLogLevelMask();

		bool GetHideCursor() const				{ return settings.value("settings/hide_cursor", true).toBool(); }
		void SetHideCursor(bool enabled)		{ settings.setValue("settings/hide_cursor", enabled); }

		RumbleHapticsIntensity GetRumbleHapticsIntensity() const;
		void SetRumbleHapticsIntensity(RumbleHapticsIntensity intensity);

		bool GetShowStreamStats() const            { return settings.value("settings/show_stream_stats", false).toBool(); }
		// Keeps settings/stats_level consistent: true -> stats level max(1, level), false -> 0.
		void SetShowStreamStats(bool enabled);

		bool GetStreamerMode() const		{ return settings.value("settings/streamer_mode", false).toBool(); }
		void SetStreamerMode(bool enabled)	{ settings.setValue("settings/streamer_mode", enabled); }

		bool GetButtonsByPosition() const 		{ return settings.value("settings/buttons_by_pos", false).toBool(); }
		void SetButtonsByPosition(bool enabled) { settings.setValue("settings/buttons_by_pos", enabled); }

		bool GetAllowJoystickBackgroundEvents() const { return settings.value("settings/allow_joystick_background_events", true).toBool(); }
		void SetAllowJoystickBackgroundEvents(bool enabled) { settings.setValue("settings/allow_joystick_background_events", enabled); }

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

		bool GetFullscreenDoubleClickEnabled() const	   { return settings.value("settings/fullscreen_doubleclick", false).toBool(); }
		void SetFullscreenDoubleClickEnabled(bool enabled) { settings.setValue("settings/fullscreen_doubleclick", enabled); }

		bool GetIDROnFECFailureEnabled() const	   { return settings.value("settings/idr_on_fec_failure", false).toBool(); }
		void SetIDROnFECFailureEnabled(bool enabled) { settings.setValue("settings/idr_on_fec_failure", enabled); }

		// Stream experiments (registry group "experiment"), passed to the stream library as CHIAKI_EXP_* variables.
		QString GetExperiment(const QString &key) const { return settings.value("experiment/" + key).toString(); }
		float GetHapticOverride() const 			{ return settings.value("settings/haptic_override", 1.0).toFloat(); }
		void SetHapticOverride(float override)	{ settings.setValue("settings/haptic_override", override); }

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
		bool GetShowStreamHints() const			{ return settings.value("settings/show_stream_hints", true).toBool(); }
		void SetShowStreamHints(bool enabled)	{ settings.setValue("settings/show_stream_hints", enabled); }
		// 0 = off, 1 = compact, 2 = full. Absent key: show_stream_stats ? 2 : 0
		int GetStatsLevel() const;
		void SetStatsLevel(int level);

		bool GetFramePacing() const				{ return settings.value("settings/frame_pacing", true).toBool(); }
		void SetFramePacing(bool enabled)		{ settings.setValue("settings/frame_pacing", enabled); }
		bool GetEffectiveFramePacing() const;			// CHIAKI_EXP_PACING (!= 0)
		// 0 = automatic, else a fixed pacer hold in microseconds (0-20000)
		int GetPacerHoldUs() const				{ return qBound(0, settings.value("settings/pacer_hold_us", 0).toInt(), 20000); }
		void SetPacerHoldUs(int us)				{ settings.setValue("settings/pacer_hold_us", qBound(0, us, 20000)); }
		int GetEffectivePacerHoldUs() const;			// CHIAKI_EXP_PACER_HOLD_US
		bool GetAudioLowLatency() const			{ return settings.value("settings/audio_low_latency", true).toBool(); }
		void SetAudioLowLatency(bool enabled)	{ settings.setValue("settings/audio_low_latency", enabled); }
		bool GetEffectiveAudioLowLatency() const;		// CHIAKI_EXP_AUDIO_LOWLAT ('0' -> false)

		bool GetBtHaptics() const				{ return settings.value("settings/bt_haptics", true).toBool(); }
		void SetBtHaptics(bool enabled)			{ settings.setValue("settings/bt_haptics", enabled); }
		bool GetEffectiveBtHaptics() const;				// CHIAKI_EXP_BT_HAPTICS
		double GetBtHapticsGain() const			{ return qBound(0.1, settings.value("settings/bt_haptics_gain", 1.0).toDouble(), 4.0); }
		void SetBtHapticsGain(double gain)		{ settings.setValue("settings/bt_haptics_gain", qBound(0.1, gain, 4.0)); }
		double GetEffectiveBtHapticsGain() const;		// CHIAKI_EXP_BT_HAPTICS_GAIN
		int GetHapticGate() const				{ return qBound(0, settings.value("settings/haptic_gate", 3000).toInt(), 60000); }
		void SetHapticGate(int gate)			{ settings.setValue("settings/haptic_gate", qBound(0, gate, 60000)); }
		int GetEffectiveHapticGate() const;				// CHIAKI_EXP_HAPTIC_GATE
		bool GetRumbleEvents() const			{ return settings.value("settings/rumble_events", true).toBool(); }
		// DualSense touchpad: only real clicks reach the PS5, finger touches/swipes are not sent (user 2026-12-06:
		// resting a thumb on the pad acted like a press in game). Off = touches are sent as before.
		bool GetTouchpadClicksOnly() const		{ return settings.value("settings/touchpad_clicks_only", true).toBool(); }
		void SetTouchpadClicksOnly(bool on)		{ settings.setValue("settings/touchpad_clicks_only", on); }
		void SetRumbleEvents(bool enabled)		{ settings.setValue("settings/rumble_events", enabled); }
		bool GetEffectiveRumbleEvents() const;			// CHIAKI_EXP_RUMBLE_EVENTS

		// 0 = auto, 1 = always, 2 = never (Intel Vulkan video decode)
		int GetVulkanDecodeMode() const			{ return qBound(0, settings.value("settings/vulkan_decode_mode", 0).toInt(), 2); }
		void SetVulkanDecodeMode(int mode)		{ settings.setValue("settings/vulkan_decode_mode", qBound(0, mode, 2)); }
		int GetEffectiveVulkanDecodeMode() const;		// CHIAKI_VK_DECODE (!= 0 -> 1, 0 -> 2)
		bool GetD3D11VkBridge() const			{ return settings.value("settings/d3d11_vk_bridge", true).toBool(); }
		void SetD3D11VkBridge(bool enabled)		{ settings.setValue("settings/d3d11_vk_bridge", enabled); }
		bool GetEffectiveD3D11VkBridge() const;			// CHIAKI_D3D11_VK_BRIDGE (0/off/false/no -> off)

		// libplacebo filter name used by the Balanced preset (spline16 default)
		QString GetBalancedUpscaler() const		{ return settings.value("settings/balanced_upscaler", QStringLiteral("spline16")).toString(); }
		void SetBalancedUpscaler(const QString &name) { settings.setValue("settings/balanced_upscaler", name); }
		QString GetEffectiveBalancedUpscaler() const;	// CHIAKI_EXP_UPSCALER
		bool GetBalancedChromaLanczos() const	{ return settings.value("settings/balanced_chroma_lanczos", false).toBool(); }
		void SetBalancedChromaLanczos(bool enabled) { settings.setValue("settings/balanced_chroma_lanczos", enabled); }
		bool GetEffectiveBalancedChromaLanczos() const;	// CHIAKI_EXP_CHROMA_LANCZOS ('1' -> true, else false)
		// Balanced deband (libplacebo default deband: removes the stripes a low stream bitrate leaves in dark skies).
		bool GetBalancedDeband() const	{ return settings.value("settings/balanced_deband", true).toBool(); }
		void SetBalancedDeband(bool enabled) { settings.setValue("settings/balanced_deband", enabled); }
		bool GetEffectiveBalancedDeband() const;	// CHIAKI_EXP_DEBAND ('1' -> on, '0' -> off)
		// Balanced preset sharpening (RCAS strength) in percent, 0..100 in steps of 5.
		// RCAS SHARPNESS = 2.0 * (1 - pct/100): 100 -> 0.0 (strongest), 50 -> 1.0, 5 -> 1.9 (soft).
		// 0 % turns RCAS off (render() passes no output hook).
		// The default lives in settings.cpp (kUpscaleSharpnessDefault).
		static int UpscaleSharpnessDefault();
		int GetUpscaleSharpness() const;
		void SetUpscaleSharpness(int pct);
		int GetEffectiveUpscaleSharpness() const;	// CHIAKI_EXP_UPSCALE_SHARPNESS (0..100)
		static QByteArray UpscaleSharpnessToRcasDefine(int pct);	// "0.00" .. "2.00"
		QString GetSharpenMode() const;
		void SetSharpenMode(const QString &mode);
		QString GetEffectiveSharpenMode() const;	// CHIAKI_EXP_SHARPEN_MODE ("zerowave" or "rcas")

		// Keyboard & mouse play
		QString GetKbmBindingsJson() const		{ return settings.value("settings/kbm_bindings", QString()).toString(); }
		void SetKbmBindingsJson(const QString &json) { settings.setValue("settings/kbm_bindings", json); }
		QString GetKbmPreset() const			{ return settings.value("settings/kbm_preset", QStringLiteral("gaming")).toString(); }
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
		double GetMouseSmoothing() const		{ return qBound(0.0, settings.value("settings/mouse_smoothing", 8.0).toDouble(), 20.0); }
		void SetMouseSmoothing(double v)		{ settings.setValue("settings/mouse_smoothing", qBound(0.0, v, 20.0)); }
		double GetMouseYRatio() const			{ return qBound(0.25, settings.value("settings/mouse_y_ratio", 1.0).toDouble(), 4.0); }
		void SetMouseYRatio(double v)			{ settings.setValue("settings/mouse_y_ratio", qBound(0.25, v, 4.0)); }
		bool GetMouseInvertY() const			{ return settings.value("settings/mouse_invert_y", false).toBool(); }
		void SetMouseInvertY(bool enabled)		{ settings.setValue("settings/mouse_invert_y", enabled); }
		double GetMouseCurve() const			{ return qBound(0.5, settings.value("settings/mouse_curve", 1.0).toDouble(), 2.0); }
		void SetMouseCurve(double v)			{ settings.setValue("settings/mouse_curve", qBound(0.5, v, 2.0)); }
		double GetMouseAntiDeadzone() const		{ return qBound(0.0, settings.value("settings/mouse_anti_deadzone", 0.15).toDouble(), 0.5); }
		void SetMouseAntiDeadzone(double v)		{ settings.setValue("settings/mouse_anti_deadzone", qBound(0.0, v, 0.5)); }
		bool GetMouseAutoCapture() const		{ return settings.value("settings/mouse_auto_capture", true).toBool(); }
		void SetMouseAutoCapture(bool enabled)	{ settings.setValue("settings/mouse_auto_capture", enabled); }
		QString GetKbmVehicleBindingsJson() const	{ return settings.value("settings/kbm_vehicle_bindings", QString()).toString(); }
		void SetKbmVehicleBindingsJson(const QString &json) { settings.setValue("settings/kbm_vehicle_bindings", json); }
		QString GetKbmVehicleToggleInput() const	{ return settings.value("settings/kbm_vehicle_toggle", QStringLiteral("key:58")).toString(); }
		void SetKbmVehicleToggleInput(const QString &input) { settings.setValue("settings/kbm_vehicle_toggle", input); }
		bool GetKbmVehicleAutoSwitch() const	{ return settings.value("settings/kbm_vehicle_auto", false).toBool(); }
		void SetKbmVehicleAutoSwitch(bool enabled) { settings.setValue("settings/kbm_vehicle_auto", enabled); }
		double GetKbmWalkScale() const			{ return qBound(0.1, settings.value("settings/kbm_walk_scale", 0.5).toDouble(), 1.0); }
		void SetKbmWalkScale(double v)			{ settings.setValue("settings/kbm_walk_scale", qBound(0.1, v, 1.0)); }
		// Default off (decision A15): with it on the PS5 may hand text entry to the client
		bool GetPs5KeyboardTyping() const		{ return settings.value("settings/ps5_keyboard_typing", false).toBool(); }
		void SetPs5KeyboardTyping(bool enabled)	{ settings.setValue("settings/ps5_keyboard_typing", enabled); }

		bool GetShowPs4Settings() const			{ return settings.value("settings/show_ps4_settings", false).toBool(); }
		void SetShowPs4Settings(bool enabled)	{ settings.setValue("settings/show_ps4_settings", enabled); }
		// UI language, empty = system language
		QString GetLanguage() const				{ return settings.value("settings/language", QString()).toString(); }
		void SetLanguage(const QString &lang)	{ settings.setValue("settings/language", lang); }
		// PSN online ID (display name) of the signed-in account, '' when unknown
		QString GetPsnOnlineId() const			{ return settings.value("settings/psn_online_id", QString()).toString(); }
		void SetPsnOnlineId(const QString &id)	{ settings.setValue("settings/psn_online_id", id); }
		// GitHub repository ("owner/repo") checked by the in-app updater; empty = compiled CHIAKI_FORK_SOURCE_URL
		QString GetUpdateRepo() const			{ return settings.value("settings/update_repo", QString()).toString(); }
		void SetUpdateRepo(const QString &repo)	{ settings.setValue("settings/update_repo", repo); }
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
		ChiakiVideoFPSPreset GetFPSLocalPS4() const;
		ChiakiVideoFPSPreset GetFPSRemotePS4() const;
		ChiakiVideoFPSPreset GetFPSLocalPS5() const;
		ChiakiVideoFPSPreset GetFPSRemotePS5() const;
		void SetFPSLocalPS4(ChiakiVideoFPSPreset fps);
		void SetFPSRemotePS4(ChiakiVideoFPSPreset fps);
		void SetFPSLocalPS5(ChiakiVideoFPSPreset fps);
		void SetFPSRemotePS5(ChiakiVideoFPSPreset fps);

		unsigned int GetBitrateLocalPS4() const;
		unsigned int GetBitrateRemotePS4() const;
		unsigned int GetBitrateLocalPS5() const;
		unsigned int GetBitrateRemotePS5() const;
		void SetBitrateLocalPS4(unsigned int bitrate);
		void SetBitrateRemotePS4(unsigned int bitrate);
		void SetBitrateLocalPS5(unsigned int bitrate);
		void SetBitrateRemotePS5(unsigned int bitrate);

		ChiakiCodec GetCodecPS4() const;
		ChiakiCodec GetCodecLocalPS5() const;
		ChiakiCodec GetCodecRemotePS5() const;
		void SetCodecPS4(ChiakiCodec codec);
		void SetCodecLocalPS5(ChiakiCodec codec);
		void SetCodecRemotePS5(ChiakiCodec codec);

		int GetDisplayTargetContrast() const;
		void SetDisplayTargetContrast(int contrast);

		int GetDisplayTargetPeak() const;
		void SetDisplayTargetPeak(int peak);

		int GetDisplayTargetTrc() const;
		void SetDisplayTargetTrc(int trc);

		int GetDisplayTargetPrim() const;
		void SetDisplayTargetPrim(int prim);

		Decoder GetDecoder() const;
		void SetDecoder(Decoder decoder);

		QString GetHardwareDecoder() const;
		void SetHardwareDecoder(const QString &hw_decoder);
		bool GetUseZeroCopy() const { return settings.value("settings/use_zero_copy", true).toBool(); }
		void SetUseZeroCopy(bool enabled) { settings.setValue("settings/use_zero_copy", enabled); }
		// Intel driver post-processing (d3d11va): 0 = off, 1 = auto, 2 = always 2x
		int GetIntelVsrMode() const { return settings.value("settings/intel_vsr_mode", 0).toInt(); }
		void SetIntelVsrMode(int mode) { settings.setValue("settings/intel_vsr_mode", mode); }
		// Driver noise reduction strength in percent (0 = off)
		bool GetSmoothFrames() const { return settings.value("settings/smooth_frames", false).toBool(); }
		// Switch the monitor to a refresh rate that is a multiple of the stream fps while streaming (Windows)
		bool GetMatchRefresh() const { return settings.value("settings/match_refresh", true).toBool(); }
		void SetMatchRefresh(bool enabled) { settings.setValue("settings/match_refresh", enabled); }
		// Set when Vulkan video decode lost the GPU device on Intel; "auto" then uses d3d11va (+ bridge)
		bool GetIntelVkDecodeFailed() const { return settings.value("settings/intel_vk_decode_failed", false).toBool(); }
		void SetIntelVkDecodeFailed(bool failed) { settings.setValue("settings/intel_vk_decode_failed", failed); }
		void SetSmoothFrames(bool enabled) { settings.setValue("settings/smooth_frames", enabled); }
		int GetIntelDenoise() const { return settings.value("settings/intel_denoise", 0).toInt(); }
		void SetIntelDenoise(int percent) { settings.setValue("settings/intel_denoise", percent); }
		// Driver edge enhancement (sharpening) in percent (0 = off)
		int GetIntelSharpen() const { return settings.value("settings/intel_sharpen", 0).toInt(); }
		void SetIntelSharpen(int percent) { settings.setValue("settings/intel_sharpen", percent); }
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
		// CHIAKI_ABR_SELFTEST=1: Home/Away migration on a temporary INI store plus ResolveLocation cases,
		// logs "Settings migration selftest ...: PASS/FAIL". Never touches the real settings.
		static bool HomeAwaySelfTest();
		/**
		 * Intel on Windows, decoder "auto": use Vulkan video decode? effective_mode is
		 * GetEffectiveVulkanDecodeMode() (0 automatic, 1 always, 2 never), exp_set whether chiaki_exp.txt or
		 * the environment set CHIAKI_VK_DECODE, failed_before GetIntelVkDecodeFailed(). Automatic means
		 * Direct3D 11 decode with the D3D11 -> Vulkan bridge: Vulkan decode lost the GPU device on Intel's
		 * Windows driver (laptop log, v2.1.1, 2026-12-21). reason (optional) says why, for the log.
		 */
		static bool IntelVulkanDecodeChoice(int effective_mode, bool exp_set, bool failed_before, QString *reason = nullptr);
		/** --test-stream-profiles: IntelVulkanDecodeChoice cases, logs "Decoder selftest ...: PASS/FAIL". */
		static bool DecoderSelfTest();
		/** --test-stream-profiles: which files count as a settings export, and the backup before an import. */
		static bool ImportSelfTest();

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
		// One-time "your earlier settings were kept" card on the Stream page
		bool GetHomeAwayNoticeShown() const { return settings.value("settings/home_away_notice_shown", true).toBool(); }
		void SetHomeAwayNoticeShown(bool shown) { settings.setValue("settings/home_away_notice_shown", shown); }
		bool GetVulkanDeferredSwap() const { return settings.value("settings/vulkan_deferred_swap", false).toBool(); }
		void SetVulkanDeferredSwap(bool enabled) { settings.setValue("settings/vulkan_deferred_swap", enabled); }

		WindowType GetWindowType() const;
		void SetWindowType(WindowType type);

		uint GetCustomResolutionWidth() const;
		void SetCustomResolutionWidth(uint width);

		uint GetCustomResolutionHeight() const;
		void SetCustomResolutionHeight(uint length);

		PlaceboPreset GetPlaceboPreset() const;
		void SetPlaceboPreset(PlaceboPreset preset);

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

		float GetPacketLossReportedMax() const;
		void SetPacketLossReportedMax(float reported_max);

		RegisteredHost GetAutoConnectHost() const;
		void SetAutoConnectHost(const QByteArray &mac);

		int GetAudioVolume() const;
		void SetAudioVolume(int volume);

		unsigned int GetAudioBufferSizeDefault() const;

		/**
		 * @return 0 if set to "automatic"
		 */
		unsigned int GetAudioBufferSizeRaw() const;

		/**
		 * @return actual size to be used, default value if GetAudioBufferSizeRaw() would return 0
		 */
		unsigned int GetAudioBufferSize() const;
		void SetAudioBufferSize(unsigned int size);
		
		QString GetAudioOutDevice() const;
		void SetAudioOutDevice(QString device_name);

		QString GetAudioInDevice() const;
		void SetAudioInDevice(QString device_name);

		uint GetWifiDroppedNotif() const;
		void SetWifiDroppedNotif(uint percent);

		bool GetPortGuessingEnabled() const;
		void SetPortGuessingEnabled(bool enabled);
		int GetPortGuessCount() const;
		void SetPortGuessCount(int count);
		int GetPortGuessSocketCount() const;
		void SetPortGuessSocketCount(int count);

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

		bool GetDpadTouchEnabled() const;
		void SetDpadTouchEnabled(bool enabled);

		uint16_t GetDpadTouchIncrement() const;
		void SetDpadTouchIncrement(uint16_t increment);

		uint GetDpadTouchShortcut1() const;
		void SetDpadTouchShortcut1(uint button);

		uint GetDpadTouchShortcut2() const;
		void SetDpadTouchShortcut2(uint button);

		uint GetDpadTouchShortcut3() const;
		void SetDpadTouchShortcut3(uint button);

		uint GetDpadTouchShortcut4() const;
		void SetDpadTouchShortcut4(uint button);

		bool GetStreamMenuEnabled() const;
		void SetStreamMenuEnabled(bool enabled);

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
		int GetNoiseSuppressLevel() const;
		int GetEchoSuppressLevel() const;

		void SetSpeechProcessingEnabled(bool enabled);
		void SetNoiseSuppressLevel(int reduceby);
		void SetEchoSuppressLevel(int reduceby);
#endif

		ChiakiConnectVideoProfile GetVideoProfileLocalPS4();
		ChiakiConnectVideoProfile GetVideoProfileRemotePS4();
		ChiakiConnectVideoProfile GetVideoProfileLocalPS5();
		ChiakiConnectVideoProfile GetVideoProfileRemotePS5();

		DisconnectAction GetDisconnectAction();
		void SetDisconnectAction(DisconnectAction action);

		SuspendAction GetSuspendAction();
		void SetSuspendAction(SuspendAction action);

		PlaceboUpscaler GetPlaceboUpscaler() const;
		void SetPlaceboUpscaler(PlaceboUpscaler upscaler);

		PlaceboUpscaler GetPlaceboPlaneUpscaler() const;
		void SetPlaceboPlaneUpscaler(PlaceboUpscaler upscaler);
		
		PlaceboDownscaler GetPlaceboDownscaler() const;
		void SetPlaceboDownscaler(PlaceboDownscaler downscaler);

		PlaceboDownscaler GetPlaceboPlaneDownscaler() const;
		void SetPlaceboPlaneDownscaler(PlaceboDownscaler downscaler);

		PlaceboFrameMixer GetPlaceboFrameMixer() const;
		bool GetDirectFrameMapping() const { return settings.value("settings/direct_frame_mapping", true).toBool(); }
		void SetDirectFrameMapping(bool enabled) { settings.setValue("settings/direct_frame_mapping", enabled); }
		void SetPlaceboFrameMixer(PlaceboFrameMixer frame_mixer);

		bool GetPlaceboDeinterlaceEnabled() const;
		void SetPlaceboDeinterlaceEnabled(bool enabled);
		PlaceboDeinterlacePreset GetPlaceboDeinterlacePreset() const;
		void SetPlaceboDeinterlacePreset(PlaceboDeinterlacePreset preset);
		PlaceboDeinterlaceAlgorithm GetPlaceboDeinterlaceAlgorithm() const;
		void SetPlaceboDeinterlaceAlgorithm(PlaceboDeinterlaceAlgorithm algorithm);
		bool GetPlaceboDeinterlaceSkipSpatial() const;
		void SetPlaceboDeinterlaceSkipSpatial(bool skip);
		QString GetPlaceboDeinterlacePresetValue() const;
		QString GetPlaceboDeinterlaceAlgorithmValue() const;

		float GetPlaceboAntiringingStrength() const;
		void SetPlaceboAntiringingStrength(float strength);

		bool GetPlaceboDebandEnabled() const;
		void SetPlaceboDebandEnabled(bool enabled);

		PlaceboDebandPreset GetPlaceboDebandPreset() const;
		void SetPlaceboDebandPreset(PlaceboDebandPreset preset);

		int GetPlaceboDebandIterations() const;
		void SetPlaceboDebandIterations(int iterations);

		float GetPlaceboDebandThreshold() const;
		void SetPlaceboDebandThreshold(float threshold);

		float GetPlaceboDebandRadius() const;
		void SetPlaceboDebandRadius(float radius);
		
		float GetPlaceboDebandGrain() const;
		void SetPlaceboDebandGrain(float grain);
		
		bool GetPlaceboSigmoidEnabled() const;
		void SetPlaceboSigmoidEnabled(bool enabled);

		PlaceboSigmoidPreset GetPlaceboSigmoidPreset() const;
		void SetPlaceboSigmoidPreset(PlaceboSigmoidPreset preset);
		
		float GetPlaceboSigmoidCenter() const;
		void SetPlaceboSigmoidCenter(float center);

		float GetPlaceboSigmoidSlope() const;
		void SetPlaceboSigmoidSlope(float slope);

		bool GetPlaceboColorAdjustmentEnabled() const;
		void SetPlaceboColorAdjustmentEnabled(bool enabled);

		PlaceboColorAdjustmentPreset GetPlaceboColorAdjustmentPreset() const;
		void SetPlaceboColorAdjustmentPreset(PlaceboColorAdjustmentPreset preset);

		float GetPlaceboColorAdjustmentBrightness() const;
		void SetPlaceboColorAdjustmentBrightness(float brightness);

		float GetPlaceboColorAdjustmentContrast() const;
		void SetPlaceboColorAdjustmentContrast(float contrast);

		float GetPlaceboColorAdjustmentSaturation() const;
		void SetPlaceboColorAdjustmentSaturation(float saturation);

		float GetPlaceboColorAdjustmentHue() const;
		void SetPlaceboColorAdjustmentHue(float hue);

		float GetPlaceboColorAdjustmentGamma() const;
		void SetPlaceboColorAdjustmentGamma(float gamma);

		float GetPlaceboColorAdjustmentTemperature() const;
		void SetPlaceboColorAdjustmentTemperature(float temperature);

		bool GetPlaceboPeakDetectionEnabled() const;
		void SetPlaceboPeakDetectionEnabled(bool enabled);

		PlaceboPeakDetectionPreset GetPlaceboPeakDetectionPreset() const;
		void SetPlaceboPeakDetectionPreset(PlaceboPeakDetectionPreset preset);

		float GetPlaceboPeakDetectionPeakSmoothingPeriod() const;
		void SetPlaceboPeakDetectionPeakSmoothingPeriod(float period);

		float GetPlaceboPeakDetectionSceneThresholdLow() const;
		void SetPlaceboPeakDetectionSceneThresholdLow(float threshold_low);

		float GetPlaceboPeakDetectionSceneThresholdHigh() const;
		void SetPlaceboPeakDetectionSceneThresholdHigh(float threshold_high);

		float GetPlaceboPeakDetectionPeakPercentile() const;
		void SetPlaceboPeakDetectionPeakPercentile(float percentile);

		float GetPlaceboPeakDetectionBlackCutoff() const;
		void SetPlaceboPeakDetectionBlackCutoff(float cutoff);

		bool GetPlaceboPeakDetectionAllowDelayedPeak() const;
		void SetPlaceboPeakDetectionAllowDelayedPeak(bool allowed);

		bool GetPlaceboColorMappingEnabled() const;
		void SetPlaceboColorMappingEnabled(bool enabled);

		PlaceboColorMappingPreset GetPlaceboColorMappingPreset() const;
		void SetPlaceboColorMappingPreset(PlaceboColorMappingPreset preset);

		PlaceboGamutMappingFunction GetPlaceboGamutMappingFunction() const;
		void SetPlaceboGamutMappingFunction(PlaceboGamutMappingFunction function);

		float GetPlaceboGamutMappingPerceptualDeadzone() const;
		void SetPlaceboGamutMappingPerceptualDeadzone(float deadzone);

		float GetPlaceboGamutMappingPerceptualStrength() const;
		void SetPlaceboGamutMappingPerceptualStrength(float strength);

		float GetPlaceboGamutMappingColorimetricGamma() const;
		void SetPlaceboGamutMappingColorimetricGamma(float gamma);

		float GetPlaceboGamutMappingSoftClipKnee() const;
		void SetPlaceboGamutMappingSoftClipKnee(float knee);

		float GetPlaceboGamutMappingSoftClipDesat() const;
		void SetPlaceboGamutMappingSoftClipDesat(float strength);

		int GetPlaceboGamutMappingLut3dSizeI() const;
		void SetPlaceboGamutMappingLut3dSizeI(int size);

		int GetPlaceboGamutMappingLut3dSizeC() const;
		void SetPlaceboGamutMappingLut3dSizeC(int size);

		int GetPlaceboGamutMappingLut3dSizeH() const;
		void SetPlaceboGamutMappingLut3dSizeH(int size);

		bool GetPlaceboGamutMappingLut3dTricubicEnabled() const;
		void SetPlaceboGamutMappingLut3dTricubicEnabled(bool enabled);

		bool GetPlaceboGamutMappingGamutExpansionEnabled() const;
		void SetPlaceboGamutMappingGamutExpansionEnabled(bool enabled);

		PlaceboToneMappingFunction GetPlaceboToneMappingFunction() const;
		void SetPlaceboToneMappingFunction(PlaceboToneMappingFunction function);

		float GetPlaceboToneMappingKneeAdaptation() const;
		void SetPlaceboToneMappingKneeAdaptation(float knee);

		float GetPlaceboToneMappingKneeMinimum() const;
		void SetPlaceboToneMappingKneeMinimum(float knee);

		float GetPlaceboToneMappingKneeMaximum() const;
		void SetPlaceboToneMappingKneeMaximum(float knee);

		float GetPlaceboToneMappingKneeDefault() const;
		void SetPlaceboToneMappingKneeDefault(float knee);

		float GetPlaceboToneMappingKneeOffset() const;
		void SetPlaceboToneMappingKneeOffset(float knee);

		float GetPlaceboToneMappingSlopeTuning() const;
		void SetPlaceboToneMappingSlopeTuning(float slope);

		float GetPlaceboToneMappingSlopeOffset() const;
		void SetPlaceboToneMappingSlopeOffset(float offset);

		float GetPlaceboToneMappingSplineContrast() const;
		void SetPlaceboToneMappingSplineContrast(float contrast);

		float GetPlaceboToneMappingReinhardContrast() const;
		void SetPlaceboToneMappingReinhardContrast(float contrast);

		float GetPlaceboToneMappingLinearKnee() const;
		void SetPlaceboToneMappingLinearKnee(float knee);

		float GetPlaceboToneMappingExposure() const;
		void SetPlaceboToneMappingExposure(float exposure);

		bool GetPlaceboToneMappingInverseToneMappingEnabled() const;
		void SetPlaceboToneMappingInverseToneMappingEnabled(bool enabled);

		PlaceboToneMappingMetadata GetPlaceboToneMappingMetadata() const;
		void SetPlaceboToneMappingMetadata(PlaceboToneMappingMetadata function);

		int GetPlaceboToneMappingToneLutSize() const;
		void SetPlaceboToneMappingToneLutSize(int size);

		float GetPlaceboToneMappingContrastRecovery() const;
		void SetPlaceboToneMappingContrastRecovery(float recovery);

		float GetPlaceboToneMappingContrastSmoothness() const;
		void SetPlaceboToneMappingContrastSmoothness(float smoothness);

		void PlaceboSettingsApply();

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
		void PlaceboSettingsUpdated();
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

#endif // CHIAKI_SETTINGS_H

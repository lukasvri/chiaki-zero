#pragma once

#include "settings.h"

#include <QHash>

class QmlSettings : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool remotePlayAsk READ remotePlayAsk WRITE setRemotePlayAsk NOTIFY remotePlayAskChanged)
    Q_PROPERTY(bool addSteamShortcutAsk READ addSteamShortcutAsk WRITE setAddSteamShortcutAsk NOTIFY addSteamShortcutAskChanged)
    Q_PROPERTY(int resolutionLocalPS4 READ resolutionLocalPS4 WRITE setResolutionLocalPS4 NOTIFY resolutionLocalPS4Changed)
    Q_PROPERTY(int resolutionRemotePS4 READ resolutionRemotePS4 WRITE setResolutionRemotePS4 NOTIFY resolutionRemotePS4Changed)
    Q_PROPERTY(int resolutionLocalPS5 READ resolutionLocalPS5 WRITE setResolutionLocalPS5 NOTIFY resolutionLocalPS5Changed)
    Q_PROPERTY(int resolutionRemotePS5 READ resolutionRemotePS5 WRITE setResolutionRemotePS5 NOTIFY resolutionRemotePS5Changed)
    Q_PROPERTY(int disconnectAction READ disconnectAction WRITE setDisconnectAction NOTIFY disconnectActionChanged)
    Q_PROPERTY(int suspendAction READ suspendAction WRITE setSuspendAction NOTIFY suspendActionChanged)
    Q_PROPERTY(bool logVerbose READ logVerbose WRITE setLogVerbose NOTIFY logVerboseChanged)
    Q_PROPERTY(bool updateCheckOnStart READ updateCheckOnStart WRITE setUpdateCheckOnStart NOTIFY updateCheckOnStartChanged)
    Q_PROPERTY(bool vSyncEnabled READ vSyncEnabled WRITE setVSyncEnabled NOTIFY vSyncEnabledChanged)
#ifdef CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
    Q_PROPERTY(bool steamDeckHaptics READ steamDeckHaptics WRITE setSteamDeckHaptics NOTIFY steamDeckHapticsChanged)
    Q_PROPERTY(bool verticalDeck READ verticalDeck WRITE setVerticalDeck NOTIFY verticalDeckChanged)
#endif
    Q_PROPERTY(bool buttonsByPosition READ buttonsByPosition WRITE setButtonsByPosition NOTIFY buttonsByPositionChanged)
    Q_PROPERTY(bool startMicUnmuted READ startMicUnmuted WRITE setStartMicUnmuted NOTIFY startMicUnmutedChanged)
#ifdef CHIAKI_GUI_ENABLE_SPEEX
    Q_PROPERTY(bool speechProcessing READ speechProcessing WRITE setSpeechProcessing NOTIFY speechProcessingChanged)
#endif
    Q_PROPERTY(bool streamerMode READ streamerMode WRITE setStreamerMode NOTIFY streamerModeChanged)
    Q_PROPERTY(int vibrationStrength READ vibrationStrength WRITE setVibrationStrength NOTIFY vibrationStrengthChanged)
    Q_PROPERTY(int displayTargetPeak READ displayTargetPeak WRITE setDisplayTargetPeak NOTIFY displayTargetPeakChanged)
    Q_PROPERTY(int fpsLocalPS5 READ fpsLocalPS5 WRITE setFpsLocalPS5 NOTIFY fpsLocalPS5Changed)
    Q_PROPERTY(int fpsRemotePS5 READ fpsRemotePS5 WRITE setFpsRemotePS5 NOTIFY fpsRemotePS5Changed)
    Q_PROPERTY(int bitrateLocalPS5 READ bitrateLocalPS5 WRITE setBitrateLocalPS5 NOTIFY bitrateLocalPS5Changed)
    Q_PROPERTY(int bitrateRemotePS5 READ bitrateRemotePS5 WRITE setBitrateRemotePS5 NOTIFY bitrateRemotePS5Changed)
    Q_PROPERTY(int codecLocalPS5 READ codecLocalPS5 WRITE setCodecLocalPS5 NOTIFY codecLocalPS5Changed)
    Q_PROPERTY(int codecRemotePS5 READ codecRemotePS5 WRITE setCodecRemotePS5 NOTIFY codecRemotePS5Changed)
    Q_PROPERTY(int audioVolume READ audioVolume WRITE setAudioVolume NOTIFY audioVolumeChanged)
    Q_PROPERTY(QString audioInDevice READ audioInDevice WRITE setAudioInDevice NOTIFY audioInDeviceChanged)
    Q_PROPERTY(QString audioOutDevice READ audioOutDevice WRITE setAudioOutDevice NOTIFY audioOutDeviceChanged)
    Q_PROPERTY(QString decoder READ decoder WRITE setDecoder NOTIFY decoderChanged)
    Q_PROPERTY(bool useZeroCopy READ useZeroCopy WRITE setUseZeroCopy NOTIFY useZeroCopyChanged)
    // ---- Home / Away and adaptive bitrate (settings redesign). "Local" = Home, "Remote" = Away. ----
    Q_PROPERTY(int locationMode READ locationMode WRITE setLocationMode NOTIFY locationModeChanged)
    Q_PROPERTY(QString lastLocation READ lastLocation NOTIFY lastLocationChanged)
    Q_PROPERTY(QString lastLocationTime READ lastLocationTime NOTIFY lastLocationChanged)
    Q_PROPERTY(bool autoBitrateLocal READ autoBitrateLocal WRITE setAutoBitrateLocal NOTIFY autoBitrateLocalChanged)
    Q_PROPERTY(bool autoBitrateRemote READ autoBitrateRemote WRITE setAutoBitrateRemote NOTIFY autoBitrateRemoteChanged)
    Q_PROPERTY(QString streamProfileLocalPS5 READ streamProfileLocalPS5 WRITE setStreamProfileLocalPS5 NOTIFY streamProfileLocalPS5Changed)
    Q_PROPERTY(QString streamProfileRemotePS5 READ streamProfileRemotePS5 WRITE setStreamProfileRemotePS5 NOTIFY streamProfileRemotePS5Changed)
    Q_PROPERTY(QVariantMap abrStateLocal READ abrStateLocal NOTIFY abrChanged)
    Q_PROPERTY(QVariantMap abrStateRemote READ abrStateRemote NOTIFY abrChanged)
    Q_PROPERTY(QVariantMap abrLastLocal READ abrLastLocal NOTIFY abrChanged)
    Q_PROPERTY(QVariantMap abrLastRemote READ abrLastRemote NOTIFY abrChanged)
    Q_PROPERTY(int windowType READ windowType WRITE setWindowType NOTIFY windowTypeChanged)
    Q_PROPERTY(int rendererBackend READ rendererBackend WRITE setRendererBackend NOTIFY rendererBackendChanged)
    Q_PROPERTY(float sZoomFactor READ sZoomFactor WRITE setSZoomFactor NOTIFY sZoomFactorChanged)
    Q_PROPERTY(QString autoConnectMac READ autoConnectMac WRITE setAutoConnectMac NOTIFY autoConnectMacChanged)
    Q_PROPERTY(QString logDirectory READ logDirectory CONSTANT)
    Q_PROPERTY(QStringList availableDecoders READ availableDecoders CONSTANT)
    Q_PROPERTY(QStringList availableAudioInDevices READ availableAudioInDevices NOTIFY audioDevicesChanged)
    Q_PROPERTY(QStringList availableAudioOutDevices READ availableAudioOutDevices NOTIFY audioDevicesChanged)
    Q_PROPERTY(QVariantList registeredHosts READ registeredHosts NOTIFY registeredHostsChanged)
    Q_PROPERTY(QStringList profiles READ profiles NOTIFY profilesChanged)
    Q_PROPERTY(QString currentProfile READ currentProfile WRITE setCurrentProfile NOTIFY currentProfileChanged)
    Q_PROPERTY(QVariantList controllerMapping READ controllerMapping NOTIFY controllerMappingChanged)
    Q_PROPERTY(uint wifiDroppedNotif READ wifiDroppedNotif WRITE setWifiDroppedNotif NOTIFY wifiDroppedNotifChanged)
    Q_PROPERTY(bool useTailscale READ useTailscale WRITE setUseTailscale NOTIFY useTailscaleChanged)
    Q_PROPERTY(bool portGuessingEnabled READ portGuessingEnabled WRITE setPortGuessingEnabled NOTIFY portGuessingEnabledChanged)
    Q_PROPERTY(QString psnRefreshToken READ psnRefreshToken WRITE setPsnRefreshToken NOTIFY psnRefreshTokenChanged)
    Q_PROPERTY(QString psnAuthToken READ psnAuthToken WRITE setPsnAuthToken NOTIFY psnAuthTokenChanged)
    Q_PROPERTY(QString psnAuthTokenExpiry READ psnAuthTokenExpiry WRITE setPsnAuthTokenExpiry NOTIFY psnAuthTokenExpiryChanged)
    Q_PROPERTY(QString psnAccountId READ psnAccountId WRITE setPsnAccountId NOTIFY psnAccountIdChanged)
    Q_PROPERTY(bool mouseTouchEnabled READ mouseTouchEnabled WRITE setMouseTouchEnabled NOTIFY mouseTouchEnabledChanged)
    Q_PROPERTY(bool keyboardEnabled READ keyboardEnabled WRITE setKeyboardEnabled NOTIFY keyboardEnabledChanged)
    Q_PROPERTY(uint dpadTouchShortcut1 READ dpadTouchShortcut1 WRITE setDpadTouchShortcut1 NOTIFY dpadTouchShortcut1Changed)
    Q_PROPERTY(uint dpadTouchShortcut2 READ dpadTouchShortcut2 WRITE setDpadTouchShortcut2 NOTIFY dpadTouchShortcut2Changed)
    Q_PROPERTY(uint dpadTouchShortcut3 READ dpadTouchShortcut3 WRITE setDpadTouchShortcut3 NOTIFY dpadTouchShortcut3Changed)
    Q_PROPERTY(uint dpadTouchShortcut4 READ dpadTouchShortcut4 WRITE setDpadTouchShortcut4 NOTIFY dpadTouchShortcut4Changed)
    Q_PROPERTY(uint streamMenuShortcut1 READ streamMenuShortcut1 WRITE setStreamMenuShortcut1 NOTIFY streamMenuShortcut1Changed)
    Q_PROPERTY(uint streamMenuShortcut2 READ streamMenuShortcut2 WRITE setStreamMenuShortcut2 NOTIFY streamMenuShortcut2Changed)
    Q_PROPERTY(uint streamMenuShortcut3 READ streamMenuShortcut3 WRITE setStreamMenuShortcut3 NOTIFY streamMenuShortcut3Changed)
    Q_PROPERTY(uint streamMenuShortcut4 READ streamMenuShortcut4 WRITE setStreamMenuShortcut4 NOTIFY streamMenuShortcut4Changed)
    // ---- UI overhaul (stored values; the runtime uses Settings::GetEffective*) ----
    Q_PROPERTY(int uiMode READ uiMode WRITE setUiMode NOTIFY uiModeChanged)
    Q_PROPERTY(bool onboardingDone READ onboardingDone WRITE setOnboardingDone NOTIFY onboardingDoneChanged)
    Q_PROPERTY(int statsLevel READ statsLevel WRITE setStatsLevel NOTIFY statsLevelChanged)
    Q_PROPERTY(bool matchRefresh READ matchRefresh WRITE setMatchRefresh NOTIFY matchRefreshChanged)
    Q_PROPERTY(bool audioLowLatency READ audioLowLatency WRITE setAudioLowLatency NOTIFY audioLowLatencyChanged)
    Q_PROPERTY(bool btHaptics READ btHaptics WRITE setBtHaptics NOTIFY btHapticsChanged)
    Q_PROPERTY(bool touchpadClicksOnly READ touchpadClicksOnly WRITE setTouchpadClicksOnly NOTIFY touchpadClicksOnlyChanged)
    Q_PROPERTY(int edgePaddleRb READ edgePaddleRb WRITE setEdgePaddleRb NOTIFY edgePaddleRbChanged)
    Q_PROPERTY(int edgePaddleLb READ edgePaddleLb WRITE setEdgePaddleLb NOTIFY edgePaddleLbChanged)
    Q_PROPERTY(int edgePaddleFnR READ edgePaddleFnR WRITE setEdgePaddleFnR NOTIFY edgePaddleFnRChanged)
    Q_PROPERTY(int edgePaddleFnL READ edgePaddleFnL WRITE setEdgePaddleFnL NOTIFY edgePaddleFnLChanged)
    Q_PROPERTY(int edgeL2TriggerMax READ edgeL2TriggerMax WRITE setEdgeL2TriggerMax NOTIFY edgeL2TriggerMaxChanged)
    Q_PROPERTY(int edgeR2TriggerMax READ edgeR2TriggerMax WRITE setEdgeR2TriggerMax NOTIFY edgeR2TriggerMaxChanged)
    Q_PROPERTY(int edgeTriggerDeadzone READ edgeTriggerDeadzone WRITE setEdgeTriggerDeadzone NOTIFY edgeTriggerDeadzoneChanged)
    Q_PROPERTY(int edgeLeftStickDeadzone READ edgeLeftStickDeadzone WRITE setEdgeLeftStickDeadzone NOTIFY edgeLeftStickDeadzoneChanged)
    Q_PROPERTY(int edgeLeftStickCurve READ edgeLeftStickCurve WRITE setEdgeLeftStickCurve NOTIFY edgeLeftStickCurveChanged)
    Q_PROPERTY(int edgeRightStickDeadzone READ edgeRightStickDeadzone WRITE setEdgeRightStickDeadzone NOTIFY edgeRightStickDeadzoneChanged)
    Q_PROPERTY(int edgeRightStickCurve READ edgeRightStickCurve WRITE setEdgeRightStickCurve NOTIFY edgeRightStickCurveChanged)
    Q_PROPERTY(bool pictureFilters READ pictureFilters WRITE setPictureFilters NOTIFY pictureFiltersChanged)
    Q_PROPERTY(int upscaleSharpness READ upscaleSharpness WRITE setUpscaleSharpness NOTIFY upscaleSharpnessChanged)
    Q_PROPERTY(int upscaleSharpnessDefault READ upscaleSharpnessDefault CONSTANT)
    Q_PROPERTY(QString kbmBindingsJson READ kbmBindingsJson WRITE setKbmBindingsJson NOTIFY kbmBindingsJsonChanged)
    Q_PROPERTY(QString kbmPreset READ kbmPreset WRITE setKbmPreset NOTIFY kbmPresetChanged)
    Q_PROPERTY(bool mouseAimEnabled READ mouseAimEnabled WRITE setMouseAimEnabled NOTIFY mouseAimEnabledChanged)
    Q_PROPERTY(double mouseSensitivity READ mouseSensitivity WRITE setMouseSensitivity NOTIFY mouseSensitivityChanged)
    Q_PROPERTY(bool mouseInvertY READ mouseInvertY WRITE setMouseInvertY NOTIFY mouseInvertYChanged)
    Q_PROPERTY(double mouseAntiDeadzone READ mouseAntiDeadzone WRITE setMouseAntiDeadzone NOTIFY mouseAntiDeadzoneChanged)
    Q_PROPERTY(double mouseBoost READ mouseBoost WRITE setMouseBoost NOTIFY mouseBoostChanged)
    Q_PROPERTY(QString kbmVehicleBindingsJson READ kbmVehicleBindingsJson WRITE setKbmVehicleBindingsJson NOTIFY kbmVehicleBindingsJsonChanged)
    Q_PROPERTY(QString kbmVehicleToggleInput READ kbmVehicleToggleInput WRITE setKbmVehicleToggleInput NOTIFY kbmVehicleToggleInputChanged)
    Q_PROPERTY(bool ps5KeyboardTyping READ ps5KeyboardTyping WRITE setPs5KeyboardTyping NOTIFY ps5KeyboardTypingChanged)
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY languageChanged)
    // Bumped by reloadExperimentOverrides(); bind to it so experimentOverride() calls re-evaluate.
    Q_PROPERTY(int experimentOverridesRevision READ experimentOverridesRevision NOTIFY experimentOverridesChanged)

public:
    QmlSettings(Settings *settings, QObject *parent = nullptr);

    int resolutionLocalPS4() const;
    void setResolutionLocalPS4(int resolution);
    int resolutionRemotePS4() const;
    void setResolutionRemotePS4(int resolution);
    int resolutionLocalPS5() const;
    void setResolutionLocalPS5(int resolution);
    int resolutionRemotePS5() const;
    void setResolutionRemotePS5(int resolution);



    bool streamerMode() const;
    void setStreamerMode(bool enabled);

    int vibrationStrength() const;
    void setVibrationStrength(int percent);

    int displayTargetPeak() const;
    void setDisplayTargetPeak(int peak);

    int disconnectAction() const;
    void setDisconnectAction(int action);

    int suspendAction() const;
    void setSuspendAction(int action);

    bool logVerbose() const;
    void setLogVerbose(bool verbose);

    bool updateCheckOnStart() const;
    void setUpdateCheckOnStart(bool enabled);
    bool vSyncEnabled() const;
    void setVSyncEnabled(bool enabled);


#ifdef CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
    bool steamDeckHaptics() const;
    void setSteamDeckHaptics(bool steamDeckHaptics);

    bool verticalDeck() const;
    void setVerticalDeck(bool vertical);
#endif

    bool buttonsByPosition() const;
    void setButtonsByPosition(bool buttonsByPosition);



    bool startMicUnmuted() const;
    void setStartMicUnmuted(bool startMicUnmuted);

#ifdef CHIAKI_GUI_ENABLE_SPEEX
    bool speechProcessing() const;
    void setSpeechProcessing(bool processing);
#endif

    bool remotePlayAsk() const;
    void setRemotePlayAsk(bool asked);

    bool addSteamShortcutAsk() const;
    void setAddSteamShortcutAsk(bool asked);


    int fpsLocalPS5() const;
    void setFpsLocalPS5(int fps);
    int fpsRemotePS5() const;
    void setFpsRemotePS5(int fps);

    int bitrateLocalPS5() const;
    void setBitrateLocalPS5(int bitrate);
    int bitrateRemotePS5() const;
    void setBitrateRemotePS5(int bitrate);

    int codecLocalPS5() const;
    void setCodecLocalPS5(int codec);
    int codecRemotePS5() const;
    void setCodecRemotePS5(int codec);


    int audioVolume() const;
    void setAudioVolume(int volume);

    QString audioInDevice() const;
    void setAudioInDevice(const QString &device);

    QString audioOutDevice() const;
    void setAudioOutDevice(const QString &device);

    QString decoder() const;
    void setDecoder(const QString &decoder);
    bool useZeroCopy() const;
    void setUseZeroCopy(bool enabled);
    int locationMode() const;
    void setLocationMode(int mode);
    QString lastLocation() const;
    QString lastLocationTime() const;
    bool autoBitrateLocal() const;
    void setAutoBitrateLocal(bool enabled);
    bool autoBitrateRemote() const;
    void setAutoBitrateRemote(bool enabled);
    QString streamProfileLocalPS5() const;
    void setStreamProfileLocalPS5(const QString &name);
    QString streamProfileRemotePS5() const;
    void setStreamProfileRemotePS5(const QString &name);
    QVariantMap abrStateLocal() const { return abrStateMap(false); }
    QVariantMap abrStateRemote() const { return abrStateMap(true); }
    QVariantMap abrLastLocal() const;
    QVariantMap abrLastRemote() const;
    // Drops the stored lower request for "home" or "away" (the next stream asks for the maximum).
    Q_INVOKABLE void forgetAdaptiveBitrate(const QString &loc);

    int windowType() const;
    void setWindowType(int type);

    float sZoomFactor() const;
    void setSZoomFactor(float factor);


    int rendererBackend() const;
    void setRendererBackend(int backend);
    Q_INVOKABLE bool restartApplication();

    QString autoConnectMac() const;
    void setAutoConnectMac(const QString &mac);

    uint wifiDroppedNotif() const;
    void setWifiDroppedNotif(uint percent);
    bool useTailscale() const;
    void setUseTailscale(bool use);

    bool portGuessingEnabled() const;
    void setPortGuessingEnabled(bool enabled);


    QString psnAuthToken() const;
    void setPsnAuthToken(const QString &auth_token);

    QString psnRefreshToken() const;
    void setPsnRefreshToken(const QString &refresh_token);

    QString psnAuthTokenExpiry() const;
    void setPsnAuthTokenExpiry(const QString &expiry);

    QString psnAccountId() const;
    void setPsnAccountId(const QString &account_id);

    bool mouseTouchEnabled() const;
    void setMouseTouchEnabled(bool enabled);

    bool keyboardEnabled() const;
    void setKeyboardEnabled(bool enabled);



    uint dpadTouchShortcut1() const;
    void setDpadTouchShortcut1(uint button);

    uint dpadTouchShortcut2() const;
    void setDpadTouchShortcut2(uint button);

    uint dpadTouchShortcut3() const;
    void setDpadTouchShortcut3(uint button);

    uint dpadTouchShortcut4() const;
    void setDpadTouchShortcut4(uint button);


    uint streamMenuShortcut1() const;
    void setStreamMenuShortcut1(uint button);

    uint streamMenuShortcut2() const;
    void setStreamMenuShortcut2(uint button);

    uint streamMenuShortcut3() const;
    void setStreamMenuShortcut3(uint button);

    uint streamMenuShortcut4() const;
    void setStreamMenuShortcut4(uint button);

    QString currentProfile() const;
    void setCurrentProfile(const QString &profile);

    // ---- UI overhaul ----
    int uiMode() const;
    void setUiMode(int mode);
    bool onboardingDone() const;
    void setOnboardingDone(bool done);
    int statsLevel() const;
    void setStatsLevel(int level);
    bool matchRefresh() const;
    void setMatchRefresh(bool enabled);
    bool audioLowLatency() const;
    void setAudioLowLatency(bool enabled);
    bool btHaptics() const;
    void setBtHaptics(bool enabled);
    bool touchpadClicksOnly() const;
    void setTouchpadClicksOnly(bool on);
    int edgePaddleRb() const;
    void setEdgePaddleRb(int action);
    int edgePaddleLb() const;
    void setEdgePaddleLb(int action);
    int edgePaddleFnR() const;
    void setEdgePaddleFnR(int action);
    int edgePaddleFnL() const;
    void setEdgePaddleFnL(int action);
    int edgeL2TriggerMax() const;
    void setEdgeL2TriggerMax(int pct);
    int edgeR2TriggerMax() const;
    void setEdgeR2TriggerMax(int pct);
    int edgeTriggerDeadzone() const;
    void setEdgeTriggerDeadzone(int pct);
    int edgeLeftStickDeadzone() const;
    void setEdgeLeftStickDeadzone(int pct);
    int edgeLeftStickCurve() const;
    void setEdgeLeftStickCurve(int curve);
    int edgeRightStickDeadzone() const;
    void setEdgeRightStickDeadzone(int pct);
    int edgeRightStickCurve() const;
    void setEdgeRightStickCurve(int curve);
    bool pictureFilters() const;
    void setPictureFilters(bool enabled);
    int upscaleSharpness() const;
    void setUpscaleSharpness(int pct);
    int upscaleSharpnessDefault() const;
    QString kbmBindingsJson() const;
    void setKbmBindingsJson(const QString &json);
    QString kbmPreset() const;
    void setKbmPreset(const QString &preset);
    bool mouseAimEnabled() const;
    void setMouseAimEnabled(bool enabled);
    double mouseSensitivity() const;
    void setMouseSensitivity(double value);
    bool mouseInvertY() const;
    void setMouseInvertY(bool enabled);
    double mouseAntiDeadzone() const;
    void setMouseAntiDeadzone(double value);
    double mouseBoost() const;
    void setMouseBoost(double value);
    QString kbmVehicleBindingsJson() const;
    void setKbmVehicleBindingsJson(const QString &json);
    QString kbmVehicleToggleInput() const;
    void setKbmVehicleToggleInput(const QString &input);
    bool ps5KeyboardTyping() const;
    void setPs5KeyboardTyping(bool enabled);
    QString language() const;
    void setLanguage(const QString &language);
    int experimentOverridesRevision() const { return experiment_overrides_revision; }

    // Value of NAME in chiaki_exp.txt (ExperimentFilePath(), or the environment), '' when not set.
    // Served from a cache filled by reloadExperimentOverrides(); never touches the library's table.
    Q_INVOKABLE QString experimentOverride(const QString &expKey) const;
    // Re-reads chiaki_exp.txt into the cache (call when the Settings window opens).
    Q_INVOKABLE void reloadExperimentOverrides();
    Q_INVOKABLE QString kbmInputName(const QString &inputId) const;
    Q_INVOKABLE QString kbmDefaultBindings(const QString &preset) const;
    // Vehicle layer overrides of a preset (Gaming / Custom: W/S = R2/L2, A/D steer, Space = R1; else "[]")
    Q_INVOKABLE QString kbmDefaultVehicleBindings(const QString &preset) const;

    void setSettings(Settings *new_settings);
    void refreshAllKeys();

    QString logDirectory() const;
    QStringList availableDecoders() const;
    QStringList availableAudioOutDevices() const;
    QStringList availableAudioInDevices() const;
    QVariantList registeredHosts() const;
    QVariantList controllerMapping() const;
    QStringList profiles() const;

    Q_INVOKABLE void deleteRegisteredHost(int index);
    Q_INVOKABLE void refreshAudioDevices();
    Q_INVOKABLE QString changeControllerKey(int button, int key);
    Q_INVOKABLE void clearKeyMapping();
    // Asks for a file: {} if cancelled, else { ok, file }. includePrivate: also consoles and sign-in
    Q_INVOKABLE QVariantMap exportSettings(bool includePrivate);
    Q_INVOKABLE QString chooseSteamBasePath();
    // Asks for a file: {} if cancelled, else { file, name (without folder), set (settings set it replaces), valid,
    // keepsSignIn (the file has no consoles and sign-in, so the ones in the set stay) }
    Q_INVOKABLE QVariantMap chooseSettingsImport();
    // { ok, backup (file with the settings from before, "" if there were none) }
    Q_INVOKABLE QVariantMap importSettings(const QString &file);
    Q_INVOKABLE void deleteProfile(QString profile);
    // Whether to show the shortcut tips at the start of this stream; only the first streams get them
    Q_INVOKABLE bool takeStreamHint();
    Q_INVOKABLE QString stringForDpadShortcut() const;
    Q_INVOKABLE QString stringForStreamMenuShortcut() const;

signals:
    void resolutionLocalPS4Changed();
    void resolutionRemotePS4Changed();
    void resolutionLocalPS5Changed();
    void resolutionRemotePS5Changed();
    void disconnectActionChanged();
    void suspendActionChanged();
    void logVerboseChanged();
    void updateCheckOnStartChanged();
    void vSyncEnabledChanged();
    void buttonsByPositionChanged();
    void startMicUnmutedChanged();
#ifdef CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
    void verticalDeckChanged();
    void steamDeckHapticsChanged();
#endif
#ifdef CHIAKI_GUI_ENABLE_SPEEX
    void speechProcessingChanged();
#endif
    void remotePlayAskChanged();
    void addSteamShortcutAskChanged();
    void streamerModeChanged();
    void fpsLocalPS5Changed();
    void fpsRemotePS5Changed();
    void bitrateLocalPS5Changed();
    void bitrateRemotePS5Changed();
    void codecLocalPS5Changed();
    void codecRemotePS5Changed();
    void vibrationStrengthChanged();
    void displayTargetPeakChanged();
    void audioVolumeChanged();
    void audioOutDeviceChanged();
    void audioInDeviceChanged();
    void wifiDroppedNotifChanged();
    void useTailscaleChanged();
    void portGuessingEnabledChanged();
    void decoderChanged();
    void useZeroCopyChanged();
    void locationModeChanged();
    void lastLocationChanged();
    void autoBitrateLocalChanged();
    void autoBitrateRemoteChanged();
    void streamProfileLocalPS5Changed();
    void streamProfileRemotePS5Changed();
    void abrChanged();
    void windowTypeChanged();
    void sZoomFactorChanged();
    void rendererBackendChanged();
    void autoConnectMacChanged();
    void audioDevicesChanged();
    void registeredHostsChanged();
    void psnAuthTokenChanged();
    void psnRefreshTokenChanged();
    void psnAuthTokenExpiryChanged();
    void psnAccountIdChanged();
    void mouseTouchEnabledChanged();
    void keyboardEnabledChanged();
    void dpadTouchShortcut1Changed();
    void dpadTouchShortcut2Changed();
    void dpadTouchShortcut3Changed();
    void dpadTouchShortcut4Changed();
    void streamMenuShortcut1Changed();
    void streamMenuShortcut2Changed();
    void streamMenuShortcut3Changed();
    void streamMenuShortcut4Changed();
    void controllerMappingChanged();
    void currentProfileChanged();
    void profilesChanged();
    void uiModeChanged();
    void onboardingDoneChanged();
    void statsLevelChanged();
    void matchRefreshChanged();
    void audioLowLatencyChanged();
    void btHapticsChanged();
    void touchpadClicksOnlyChanged();
    void edgePaddleRbChanged();
    void edgePaddleLbChanged();
    void edgePaddleFnRChanged();
    void edgePaddleFnLChanged();
    void edgeL2TriggerMaxChanged();
    void edgeR2TriggerMaxChanged();
    void edgeTriggerDeadzoneChanged();
    void edgeLeftStickDeadzoneChanged();
    void edgeLeftStickCurveChanged();
    void edgeRightStickDeadzoneChanged();
    void edgeRightStickCurveChanged();
    void pictureFiltersChanged();
    void upscaleSharpnessChanged();
    void kbmBindingsJsonChanged();
    void kbmPresetChanged();
    void mouseAimEnabledChanged();
    void mouseSensitivityChanged();
    void mouseInvertYChanged();
    void mouseAntiDeadzoneChanged();
    void mouseBoostChanged();
    void kbmVehicleBindingsJsonChanged();
    void kbmVehicleToggleInputChanged();
    void ps5KeyboardTypingChanged();
    void languageChanged();
    void experimentOverridesChanged();

private:
    void emitUiOverhaulKeys();
    QVariantMap abrStateMap(bool remote) const;
    QHash<QString, QString> experiment_overrides;
    int experiment_overrides_revision = 0;
    Settings *settings = {};
    QStringList audio_in_devices;
    QStringList audio_out_devices;
};

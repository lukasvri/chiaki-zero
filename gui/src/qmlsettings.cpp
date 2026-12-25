#include "qmlsettings.h"
#include "sessionlog.h"
#include "kbmbindings.h"
#include "restartenv.h"

#include <QSet>
#include <QKeySequence>
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <QLoggingCategory>
#include <QStandardPaths>
#include <QFileDialog>
#include <QApplication>
#include <QCoreApplication>
#include <QProcess>
#include <QFile>
#include <QRegularExpression>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
#include <SDL.h>
}

static bool codecSupportsHwDevice(enum AVCodecID codec_id, AVHWDeviceType type)
{
    const AVCodec *codec = avcodec_find_decoder(codec_id);
    if (!codec)
        return false;

    for (int i = 0;; i++) {
        const AVCodecHWConfig *config = avcodec_get_hw_config(codec, i);
        if (!config)
            return false;
        if ((config->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX) && config->device_type == type)
            return true;
    }
}

static bool hwDecoderRuntimeAvailable(const QString &name)
{
    const QByteArray name_utf8 = name.toUtf8();
    const AVHWDeviceType type = av_hwdevice_find_type_by_name(name_utf8.constData());
    if (type == AV_HWDEVICE_TYPE_NONE)
        return false;

    // CUDA can be compiled into FFmpeg even when the runtime driver/device is unusable,
    // or the h264/hevc decoders were built without a CUDA hwconfig.
    if (type == AV_HWDEVICE_TYPE_CUDA) {
        AVBufferRef *hw_device_ctx = nullptr;
        const int err = av_hwdevice_ctx_create(&hw_device_ctx, type, nullptr, nullptr, 0);
        if (hw_device_ctx)
            av_buffer_unref(&hw_device_ctx);
        if (err < 0)
            return false;
        return codecSupportsHwDevice(AV_CODEC_ID_H264, type)
            && codecSupportsHwDevice(AV_CODEC_ID_HEVC, type);
    }

    return true;
}

QmlSettings::QmlSettings(Settings *settings, QObject *parent)
    : QObject(parent)
    , settings(settings)
{
    if (settings->GetLogVerbose())
        QLoggingCategory::setFilterRules(QStringLiteral("chiaki.gui.debug=true"));

    connect(settings, &Settings::RegisteredHostsUpdated, this, &QmlSettings::registeredHostsChanged);
    connect(settings, &Settings::ProfilesUpdated, this, &QmlSettings::profilesChanged);
    // D2: migrate an old key map (and fix the preset) before the Keyboard & mouse page is shown,
    // not only at the first stream. Idempotent. No signals needed here: nothing is bound yet.
    KbmBindings::MigrateLegacy(settings);
    reloadExperimentOverrides();
}

bool QmlSettings::remotePlayAsk() const
{
    return settings->GetRemotePlayAsk();
}

void QmlSettings::setRemotePlayAsk(bool asked)
{
    settings->SetRemotePlayAsk(asked);
    emit remotePlayAskChanged();
}

bool QmlSettings::addSteamShortcutAsk() const
{
    return settings->GetAddSteamShortcutAsk();
}

void QmlSettings::setAddSteamShortcutAsk(bool asked)
{
    settings->SetAddSteamShortcutAsk(asked);
    emit addSteamShortcutAskChanged();
}

bool QmlSettings::streamerMode() const
{
    return settings->GetStreamerMode();
}

void QmlSettings::setStreamerMode(bool enabled)
{
    settings->SetStreamerMode(enabled);
    emit streamerModeChanged();
}

int QmlSettings::resolutionLocalPS4() const
{
    return settings->GetResolutionLocalPS4();
}

void QmlSettings::setResolutionLocalPS4(int resolution)
{
    settings->SetResolutionLocalPS4(static_cast<ChiakiVideoResolutionPreset>(resolution));
    emit resolutionLocalPS4Changed();
}

int QmlSettings::resolutionRemotePS4() const
{
    return settings->GetResolutionRemotePS4();
}

void QmlSettings::setResolutionRemotePS4(int resolution)
{
    settings->SetResolutionRemotePS4(static_cast<ChiakiVideoResolutionPreset>(resolution));
    emit resolutionRemotePS4Changed();
}

int QmlSettings::resolutionLocalPS5() const
{
    return settings->GetResolutionLocalPS5();
}

void QmlSettings::setResolutionLocalPS5(int resolution)
{
    settings->SetResolutionLocalPS5(static_cast<ChiakiVideoResolutionPreset>(resolution));
    emit resolutionLocalPS5Changed();
}

int QmlSettings::resolutionRemotePS5() const
{
    return settings->GetResolutionRemotePS5();
}

void QmlSettings::setResolutionRemotePS5(int resolution)
{
    settings->SetResolutionRemotePS5(static_cast<ChiakiVideoResolutionPreset>(resolution));
    emit resolutionRemotePS5Changed();
}

int QmlSettings::disconnectAction() const
{
    return static_cast<int>(settings->GetDisconnectAction());
}

void QmlSettings::setDisconnectAction(int action)
{
    settings->SetDisconnectAction(static_cast<DisconnectAction>(action));
    emit disconnectActionChanged();
}

int QmlSettings::suspendAction() const
{
    return static_cast<int>(settings->GetSuspendAction());
}

void QmlSettings::setSuspendAction(int action)
{
    settings->SetSuspendAction(static_cast<SuspendAction>(action));
    emit suspendActionChanged();
}

bool QmlSettings::logVerbose() const
{
    return settings->GetLogVerbose();
}

void QmlSettings::setLogVerbose(bool verbose)
{
    settings->SetLogVerbose(verbose);
    QLoggingCategory::setFilterRules(QStringLiteral("chiaki.gui.debug=%1").arg(verbose ? "true" : "false"));
    emit logVerboseChanged();
}

bool QmlSettings::updateCheckOnStart() const
{
    return settings->GetUpdateCheckOnStart();
}

void QmlSettings::setUpdateCheckOnStart(bool enabled)
{
    settings->SetUpdateCheckOnStart(enabled);
    emit updateCheckOnStartChanged();
}

bool QmlSettings::vSyncEnabled() const
{
    return settings->GetVSyncEnabled();
}

void QmlSettings::setVSyncEnabled(bool enabled)
{
    settings->SetVSyncEnabled(enabled);
    emit vSyncEnabledChanged();
}

#ifdef CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
bool QmlSettings::steamDeckHaptics() const
{
    return settings->GetSteamDeckHapticsEnabled();
}

void QmlSettings::setSteamDeckHaptics(bool steamDeckHaptics)
{
    settings->SetSteamDeckHapticsEnabled(steamDeckHaptics);
    emit steamDeckHapticsChanged();
}

bool QmlSettings::verticalDeck() const
{
    return settings->GetVerticalDeckEnabled();
}

void QmlSettings::setVerticalDeck(bool vertical)
{
    settings->SetVerticalDeckEnabled(vertical);
    emit verticalDeckChanged();
}
#endif

bool QmlSettings::buttonsByPosition() const
{
    return settings->GetButtonsByPosition();
}

void QmlSettings::setButtonsByPosition(bool buttonsByPosition)
{
    settings->SetButtonsByPosition(buttonsByPosition);
    emit buttonsByPositionChanged();
}

bool QmlSettings::startMicUnmuted() const
{
    return settings->GetStartMicUnmuted();
}

void QmlSettings::setStartMicUnmuted(bool startMicUnmuted)
{
    settings->SetStartMicUnmuted(startMicUnmuted);
    emit startMicUnmutedChanged();
}

#if CHIAKI_GUI_ENABLE_SPEEX
bool QmlSettings::speechProcessing() const
{
    return settings->GetSpeechProcessingEnabled();
}

void QmlSettings::setSpeechProcessing(bool processing)
{
    settings->SetSpeechProcessingEnabled(processing);
    emit speechProcessingChanged();
}

#endif

int QmlSettings::fpsLocalPS5() const
{
    return settings->GetFPSLocalPS5();
}

void QmlSettings::setFpsLocalPS5(int fps)
{
    settings->SetFPSLocalPS5(static_cast<ChiakiVideoFPSPreset>(fps));
    emit fpsLocalPS5Changed();
}

int QmlSettings::fpsRemotePS5() const
{
    return settings->GetFPSRemotePS5();
}

void QmlSettings::setFpsRemotePS5(int fps)
{
    settings->SetFPSRemotePS5(static_cast<ChiakiVideoFPSPreset>(fps));
    emit fpsRemotePS5Changed();
}

int QmlSettings::bitrateLocalPS5() const
{
    return settings->GetBitrateLocalPS5();
}

void QmlSettings::setBitrateLocalPS5(int bitrate)
{
    settings->SetBitrateLocalPS5(bitrate);
    emit bitrateLocalPS5Changed();
}

int QmlSettings::bitrateRemotePS5() const
{
    return settings->GetBitrateRemotePS5();
}

void QmlSettings::setBitrateRemotePS5(int bitrate)
{
    settings->SetBitrateRemotePS5(bitrate);
    emit bitrateRemotePS5Changed();
}

int QmlSettings::codecLocalPS5() const
{
    return settings->GetCodecLocalPS5();
}

void QmlSettings::setCodecLocalPS5(int codec)
{
    settings->SetCodecLocalPS5(static_cast<ChiakiCodec>(codec));
    emit codecLocalPS5Changed();
}

int QmlSettings::codecRemotePS5() const
{
    return settings->GetCodecRemotePS5();
}

void QmlSettings::setCodecRemotePS5(int codec)
{
    settings->SetCodecRemotePS5(static_cast<ChiakiCodec>(codec));
    emit codecRemotePS5Changed();
}

int QmlSettings::vibrationStrength() const
{
    return settings->GetVibrationStrength();
}

void QmlSettings::setVibrationStrength(int percent)
{
    settings->SetVibrationStrength(percent);
    emit vibrationStrengthChanged();
}

int QmlSettings::displayTargetPeak() const
{
    return settings->GetDisplayTargetPeak();
}

void QmlSettings::setDisplayTargetPeak(int peak)
{
    settings->SetDisplayTargetPeak(peak);
    emit displayTargetPeakChanged();
}

int QmlSettings::audioVolume() const
{
    return settings->GetAudioVolume();
}

void QmlSettings::setAudioVolume(int volume)
{
    settings->SetAudioVolume(volume);
    emit audioVolumeChanged();
}

QString QmlSettings::audioInDevice() const
{
    return settings->GetAudioInDevice();
}

void QmlSettings::setAudioInDevice(const QString &device)
{
    settings->SetAudioInDevice(device);
    emit audioInDeviceChanged();
}

QString QmlSettings::audioOutDevice() const
{
    return settings->GetAudioOutDevice();
}

void QmlSettings::setAudioOutDevice(const QString &device)
{
    settings->SetAudioOutDevice(device);
    emit audioOutDeviceChanged();
}

QString QmlSettings::decoder() const
{
    return settings->GetHardwareDecoder();
}

void QmlSettings::setDecoder(const QString &decoder)
{
    settings->SetHardwareDecoder(decoder);
    emit decoderChanged();
}

bool QmlSettings::useZeroCopy() const
{
    return settings->GetUseZeroCopy();
}

void QmlSettings::setUseZeroCopy(bool enabled)
{
    settings->SetUseZeroCopy(enabled);
    emit useZeroCopyChanged();
}

int QmlSettings::locationMode() const
{
    return settings->GetLocationMode();
}

void QmlSettings::setLocationMode(int mode)
{
    settings->SetLocationMode(qBound(0, mode, 2));
    emit locationModeChanged();
}

QString QmlSettings::lastLocation() const
{
    return settings->GetLastLocation();
}

QString QmlSettings::lastLocationTime() const
{
    const QDateTime t = settings->GetLastLocationTime();
    return t.isValid() ? t.toString(Qt::ISODate) : QString();
}

bool QmlSettings::autoBitrateLocal() const
{
    return settings->GetAutoBitrateLocal();
}

void QmlSettings::setAutoBitrateLocal(bool enabled)
{
    settings->SetAutoBitrateLocal(enabled);
    emit autoBitrateLocalChanged();
    emit abrChanged();
}

bool QmlSettings::autoBitrateRemote() const
{
    return settings->GetAutoBitrateRemote();
}

void QmlSettings::setAutoBitrateRemote(bool enabled)
{
    settings->SetAutoBitrateRemote(enabled);
    emit autoBitrateRemoteChanged();
    emit abrChanged();
}

QString QmlSettings::streamProfileLocalPS5() const
{
    return settings->GetStreamProfileLocalPS5();
}

void QmlSettings::setStreamProfileLocalPS5(const QString &name)
{
    settings->SetStreamProfileLocalPS5(name);
    emit streamProfileLocalPS5Changed();
}

QString QmlSettings::streamProfileRemotePS5() const
{
    return settings->GetStreamProfileRemotePS5();
}

void QmlSettings::setStreamProfileRemotePS5(const QString &name)
{
    settings->SetStreamProfileRemotePS5(name);
    emit streamProfileRemotePS5Changed();
}

QVariantMap QmlSettings::abrStateMap(bool remote) const
{
    const AbrState st = settings->GetAbrState(remote);
    if (!st.kbps)
        return {};
    QVariantMap m;
    m["kbps"] = st.kbps;
    m["cap"] = st.cap;
    m["codec"] = st.codec;
    m["fps"] = st.fps;
    m["time"] = st.time.isValid() ? st.time.toString(Qt::ISODate) : QString();
    m["reason"] = st.reason;
    return m;
}

QVariantMap QmlSettings::abrLastLocal() const
{
    return settings->GetAbrLast(false);
}

QVariantMap QmlSettings::abrLastRemote() const
{
    return settings->GetAbrLast(true);
}

void QmlSettings::forgetAdaptiveBitrate(const QString &loc)
{
    if (loc != QLatin1String("home") && loc != QLatin1String("away"))
        return;
    settings->ClearAbrState(loc == QLatin1String("away"));
    emit abrChanged();
}

int QmlSettings::windowType() const
{
    return static_cast<int>(settings->GetWindowType());
}

void QmlSettings::setWindowType(int type)
{
    settings->SetWindowType(static_cast<WindowType>(qBound(0, type, 3)));
    emit windowTypeChanged();
}

float QmlSettings::sZoomFactor() const
{
    return settings->GetZoomFactor();
}

void QmlSettings::setSZoomFactor(float factor)
{
    settings->SetZoomFactor(factor);
    emit sZoomFactorChanged();
}

int QmlSettings::rendererBackend() const
{
    return static_cast<int>(settings->GetRenderBackend());
}

void QmlSettings::setRendererBackend(int backend)
{
    if (backend < static_cast<int>(RenderBackend::Vulkan) ||
        backend > static_cast<int>(RenderBackend::OpenGL)) {
        qWarning() << "Ignoring invalid renderer backend value:" << backend;
        return;
    }

    auto next_backend = static_cast<RenderBackend>(backend);
    if (settings->GetRenderBackend() == next_backend)
        return;

    settings->SetRenderBackend(next_backend);
    settings->SetVulkanStartupFailures(0); // the player's own choice starts with a clean count
    emit rendererBackendChanged();
}

bool QmlSettings::restartApplication()
{
    // The replacement process starts before this window's destructor runs.
    const bool pending = settings->GetVulkanStartupPending();
    if (pending)
        settings->SetVulkanStartupPending(false);
    settings->Sync();
    const QString application = QCoreApplication::applicationFilePath();
    QStringList arguments = QCoreApplication::arguments().mid(1);
    if (settings->GetRenderBackend() == RenderBackend::Vulkan)
        arguments.removeAll(QStringLiteral("--opengl"));
    // A device-loss recovery applies only to the recovery process. An explicit
    // restart from Settings should try the renderer selected by the user.
    QProcess process;
    process.setProgram(application);
    process.setArguments(arguments);
    process.setProcessEnvironment(RestartEnvironment());
    if (!process.startDetached()) {
        if (pending) {
            settings->SetVulkanStartupPending(true);
            settings->Sync();
        }
        qWarning() << "Failed to relaunch application";
        return false;
    }
    settings->ReleaseVulkanStartupMarker();
    return true;
}

QString QmlSettings::autoConnectMac() const
{
    return settings->GetAutoConnectHost().GetServerMAC().ToString();
}

void QmlSettings::setAutoConnectMac(const QString &mac)
{
    settings->SetAutoConnectHost(QByteArray::fromHex(mac.toUtf8()));
    emit autoConnectMacChanged();
}

uint QmlSettings::wifiDroppedNotif() const
{
    return settings->GetWifiDroppedNotif();
}

void QmlSettings::setWifiDroppedNotif(const uint percent)
{
    settings->SetWifiDroppedNotif(percent);
    emit wifiDroppedNotifChanged();
}

bool QmlSettings::useTailscale() const
{
    return settings->GetUseTailscale();
}

void QmlSettings::setUseTailscale(bool use)
{
    settings->SetUseTailscale(use);
    emit useTailscaleChanged();
}

bool QmlSettings::portGuessingEnabled() const
{
    return settings->GetPortGuessingEnabled();
}

void QmlSettings::setPortGuessingEnabled(bool enabled)
{
    settings->SetPortGuessingEnabled(enabled);
    emit portGuessingEnabledChanged();
}

QString QmlSettings::psnAuthToken() const
{
    return settings->GetPsnAuthToken();
}

void QmlSettings::setPsnAuthToken(const QString &auth_token)
{
    settings->SetPsnAuthToken(auth_token);
    emit psnAuthTokenChanged();
}

QString QmlSettings::psnRefreshToken() const
{
    return settings->GetPsnRefreshToken();
}

void QmlSettings::setPsnRefreshToken(const QString &refresh_token)
{
    settings->SetPsnRefreshToken(refresh_token);
    emit psnRefreshTokenChanged();
}

QString QmlSettings::psnAuthTokenExpiry() const
{
    return settings->GetPsnAuthTokenExpiry();
}

void QmlSettings::setPsnAuthTokenExpiry(const QString &expiry)
{
    settings->SetPsnAuthTokenExpiry(expiry);
    emit psnAuthTokenExpiryChanged();
}

QString QmlSettings::psnAccountId() const
{
    return settings->GetPsnAccountId();
}

void QmlSettings::setPsnAccountId(const QString &account_id)
{
    settings->SetPsnAccountId(account_id);
    emit psnAccountIdChanged();
}

bool QmlSettings::mouseTouchEnabled() const
{
    return settings->GetMouseTouchEnabled();
}

void QmlSettings::setMouseTouchEnabled(bool enabled)
{
    settings->SetMouseTouchEnabled(enabled);
    emit mouseTouchEnabledChanged();
}

bool QmlSettings::keyboardEnabled() const
{
    return settings->GetKeyboardEnabled();
}

void QmlSettings::setKeyboardEnabled(bool enabled)
{
    settings->SetKeyboardEnabled(enabled);
    emit keyboardEnabledChanged();
}

uint QmlSettings::dpadTouchShortcut1() const {
	return settings->GetDpadTouchShortcut1();
}
void QmlSettings::setDpadTouchShortcut1(uint button) {
	settings->SetDpadTouchShortcut1(button);
    emit dpadTouchShortcut1Changed();
}

uint QmlSettings::dpadTouchShortcut2() const {
	return settings->GetDpadTouchShortcut2();
}
void QmlSettings::setDpadTouchShortcut2(uint button) {
	settings->SetDpadTouchShortcut2(button);
    emit dpadTouchShortcut2Changed();
}

uint QmlSettings::dpadTouchShortcut3() const {
	return settings->GetDpadTouchShortcut3();
}
void QmlSettings::setDpadTouchShortcut3(uint button) {
	settings->SetDpadTouchShortcut3(button);
    emit dpadTouchShortcut3Changed();
}

uint QmlSettings::dpadTouchShortcut4() const {
	return settings->GetDpadTouchShortcut4();
}
void QmlSettings::setDpadTouchShortcut4(uint button) {
	settings->SetDpadTouchShortcut4(button);
    emit dpadTouchShortcut4Changed();
}

uint QmlSettings::streamMenuShortcut1() const {
	return settings->GetStreamMenuShortcut1();
}
void QmlSettings::setStreamMenuShortcut1(uint button) {
	settings->SetStreamMenuShortcut1(button);
    emit streamMenuShortcut1Changed();
}

uint QmlSettings::streamMenuShortcut2() const {
	return settings->GetStreamMenuShortcut2();
}
void QmlSettings::setStreamMenuShortcut2(uint button) {
	settings->SetStreamMenuShortcut2(button);
    emit streamMenuShortcut2Changed();
}

uint QmlSettings::streamMenuShortcut3() const {
	return settings->GetStreamMenuShortcut3();
}
void QmlSettings::setStreamMenuShortcut3(uint button) {
	settings->SetStreamMenuShortcut3(button);
    emit streamMenuShortcut3Changed();
}

uint QmlSettings::streamMenuShortcut4() const {
	return settings->GetStreamMenuShortcut4();
}
void QmlSettings::setStreamMenuShortcut4(uint button) {
	settings->SetStreamMenuShortcut4(button);
    emit streamMenuShortcut4Changed();
}

QString QmlSettings::currentProfile() const
{
    return settings->GetCurrentProfile();
}

void QmlSettings::setCurrentProfile(const QString &profile)
{
    settings->SetCurrentProfile(profile);
    emit currentProfileChanged();
}

QString QmlSettings::logDirectory() const
{
    return GetLogBaseDir();
}

void QmlSettings::clearKeyMapping()
{
    settings->ClearKeyMapping();
    emit controllerMappingChanged();
}

QStringList QmlSettings::availableDecoders() const
{
    static QSet<QString> allowed = {
        "vulkan",
#if defined(Q_OS_LINUX)
        "vaapi",
        "cuda",
#elif defined(Q_OS_MACOS)
        "videotoolbox",
#elif defined(Q_OS_WIN)
        "d3d11va",
        "cuda",
#endif
    };
    QStringList out = {"none"};
    enum AVHWDeviceType hw_dev = AV_HWDEVICE_TYPE_NONE;
    while (true) {
        hw_dev = av_hwdevice_iterate_types(hw_dev);
        if (hw_dev == AV_HWDEVICE_TYPE_NONE)
            break;
        const QString name = QString::fromUtf8(av_hwdevice_get_type_name(hw_dev));
        if (allowed.contains(name) && hwDecoderRuntimeAvailable(name))
            out.append(name);
    }
    out.append("auto");
    return out;
}

QStringList QmlSettings::availableAudioOutDevices() const
{
    return audio_out_devices;
}

QStringList QmlSettings::availableAudioInDevices() const
{
    return audio_in_devices;
}

QVariantList QmlSettings::registeredHosts() const
{
    QVariantList out;
    for (const auto &host : settings->GetRegisteredHosts()) {
        QVariantMap m;
        m["name"] = host.GetServerNickname();
        m["mac"] = host.GetServerMAC().ToString();
        m["ps5"] = chiaki_target_is_ps5(host.GetTarget());
        out.append(m);
    }
    return out;
}

QStringList QmlSettings::profiles() const
{
    QStringList out = settings->GetProfiles();
    out.prepend("default");
    return out;
}

void QmlSettings::deleteProfile(QString profile)
{
    if(!profile.isEmpty())
        settings->DeleteProfile(std::move(profile));
}

QVariantList QmlSettings::controllerMapping() const
{
    QVariantList out;
    auto key_map = settings->GetControllerMapping();
    for (auto it = key_map.cbegin(); it != key_map.cend(); ++it) {
        QVariantMap m;
        m["buttonName"] = Settings::GetChiakiControllerButtonName(it.key());
        m["buttonValue"] = it.key();
        m["keyName"] = QKeySequence(it.value()).toString();
        out.append(m);
    }
    return out;
}

bool QmlSettings::takeStreamHint()
{
    return settings->TakeStreamHint();
}

QString QmlSettings::stringForDpadShortcut() const
{
    QString shortcut_string = "";
    bool plus_next = false;
    uint shortcut1 = settings->GetDpadTouchShortcut1();
    uint shortcut2 = settings->GetDpadTouchShortcut2();
    uint shortcut3 = settings->GetDpadTouchShortcut3();
    uint shortcut4 = settings->GetDpadTouchShortcut4();
    if(shortcut1)
    {
        shortcut_string.append(Settings::GetChiakiControllerButtonName(1 << (shortcut1 - 1)));
        plus_next = true;
    }
    if(shortcut2)
    {
        if(plus_next)
            shortcut_string.append("+");
        plus_next = true;
        shortcut_string.append(Settings::GetChiakiControllerButtonName(1 << (shortcut2 - 1)));
    }
    if(shortcut3)
    {
        if(plus_next)
            shortcut_string.append("+");
        plus_next = true;
        shortcut_string.append(Settings::GetChiakiControllerButtonName(1 << (shortcut3 - 1)));
    }
    if(shortcut4)
    {
        if(plus_next)
            shortcut_string.append("+");
        shortcut_string.append(Settings::GetChiakiControllerButtonName(1 << (shortcut4 - 1)));
    }
    return shortcut_string;
}

QString QmlSettings::stringForStreamMenuShortcut() const
{
    QString shortcut_string = "";
    bool plus_next = false;
    uint shortcut1 = settings->GetStreamMenuShortcut1();
    uint shortcut2 = settings->GetStreamMenuShortcut2();
    uint shortcut3 = settings->GetStreamMenuShortcut3();
    uint shortcut4 = settings->GetStreamMenuShortcut4();
    if(shortcut1)
    {
        shortcut_string.append(Settings::GetChiakiControllerButtonName(1 << (shortcut1 - 1)));
        plus_next = true;
    }
    if(shortcut2)
    {
        if(plus_next)
            shortcut_string.append("+");
        plus_next = true;
        shortcut_string.append(Settings::GetChiakiControllerButtonName(1 << (shortcut2 - 1)));
    }
    if(shortcut3)
    {
        if(plus_next)
            shortcut_string.append("+");
        plus_next = true;
        shortcut_string.append(Settings::GetChiakiControllerButtonName(1 << (shortcut3 - 1)));
    }
    if(shortcut4)
    {
        if(plus_next)
            shortcut_string.append("+");
        shortcut_string.append(Settings::GetChiakiControllerButtonName(1 << (shortcut4 - 1)));
    }
    return shortcut_string;
}

void QmlSettings::deleteRegisteredHost(int index)
{
    settings->RemoveRegisteredHost(settings->GetRegisteredHosts().value(index).GetServerMAC());
}

void QmlSettings::refreshAudioDevices()
{
    using Result = QPair<QStringList,QStringList>;
    auto watcher = new QFutureWatcher<Result>(this);
    connect(watcher, &QFutureWatcher<Result>::finished, this, [this, watcher]() {
        watcher->deleteLater();
        const Result result = watcher->result();
        audio_in_devices = result.first;
        audio_out_devices = result.second;
        emit audioDevicesChanged();
    });
    watcher->setFuture(QtConcurrent::run([]() {
        Result res;
        int count = SDL_GetNumAudioDevices(true);
        for (int i = 0; i < count; i++)
            res.first.append(SDL_GetAudioDeviceName(i, true));
        count = SDL_GetNumAudioDevices(false);
        for (int i = 0; i < count; i++)
            res.second.append(SDL_GetAudioDeviceName(i, false));
        return res;
    }));
}

QString QmlSettings::changeControllerKey(int button, int key)
{
    Qt::Key qt_key = Qt::Key(key);
    settings->SetControllerButtonMapping(button, qt_key);
    emit controllerMappingChanged(); // Refresh the list, otherwise it still holds the old mapping and "Reset All Keys" may not update it
    return QKeySequence(qt_key).toString();
}

void QmlSettings::setSettings(Settings *new_settings)
{
    settings = new_settings;
    if (KbmBindings::MigrateLegacy(settings)) {
        emit kbmPresetChanged();
        emit kbmBindingsJsonChanged();
    }
    connect(settings, &Settings::RegisteredHostsUpdated, this, &QmlSettings::registeredHostsChanged);
    connect(settings, &Settings::ProfilesUpdated, this, &QmlSettings::profilesChanged);
    refreshAllKeys();
}

void QmlSettings::refreshAllKeys()
{
    emit remotePlayAskChanged();
    emit addSteamShortcutAskChanged();
    emit resolutionLocalPS4Changed();
    emit resolutionRemotePS4Changed();
    emit resolutionLocalPS5Changed();
    emit resolutionRemotePS5Changed();
    emit disconnectActionChanged();
    emit suspendActionChanged();
    emit logVerboseChanged();
    emit updateCheckOnStartChanged();
    emit vSyncEnabledChanged();
    emit buttonsByPositionChanged();
    emit startMicUnmutedChanged();
    emit streamerModeChanged();
#ifdef CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
    emit verticalDeckChanged();
    emit steamDeckHapticsChanged();
#endif
#ifdef CHIAKI_GUI_ENABLE_SPEEX
    emit speechProcessingChanged();
#endif
    emit vibrationStrengthChanged();
    emit displayTargetPeakChanged();
    emit fpsLocalPS5Changed();
    emit fpsRemotePS5Changed();
    emit bitrateLocalPS5Changed();
    emit bitrateRemotePS5Changed();
    emit codecLocalPS5Changed();
    emit codecRemotePS5Changed();
    emit audioVolumeChanged();
    emit audioOutDeviceChanged();
    emit audioInDeviceChanged();
    emit wifiDroppedNotifChanged();
    emit useTailscaleChanged();
    emit portGuessingEnabledChanged();
    emit decoderChanged();
    emit useZeroCopyChanged();
    emit windowTypeChanged();
    emit sZoomFactorChanged();
    emit rendererBackendChanged();
    emit autoConnectMacChanged();
    emit audioDevicesChanged();
    emit registeredHostsChanged();
    emit psnAuthTokenChanged();
    emit psnRefreshTokenChanged();
    emit psnAuthTokenExpiryChanged();
    emit psnAccountIdChanged();
    emit mouseTouchEnabledChanged();
    emit keyboardEnabledChanged();
    emit dpadTouchShortcut1Changed();
    emit dpadTouchShortcut2Changed();
    emit dpadTouchShortcut3Changed();
    emit dpadTouchShortcut4Changed();
    emit streamMenuShortcut1Changed();
    emit streamMenuShortcut2Changed();
    emit streamMenuShortcut3Changed();
    emit streamMenuShortcut4Changed();
    emit controllerMappingChanged();
    emit currentProfileChanged();
    emit profilesChanged();
    emit locationModeChanged();
    emit lastLocationChanged();
    emit autoBitrateLocalChanged();
    emit autoBitrateRemoteChanged();
    emit streamProfileLocalPS5Changed();
    emit streamProfileRemotePS5Changed();
    emit abrChanged();
    emitUiOverhaulKeys();
}

QVariantMap QmlSettings::exportSettings(bool includePrivate)
{
    QString profile = settings->GetCurrentProfile();
    if(profile.isEmpty())
        profile = "Default";
    // The name of a set may have characters that a file name can't
    QString name = profile;
    static const QRegularExpression forbidden(QStringLiteral("[<>:\"/\\\\|?*\\x00-\\x1f]"));
    name.replace(forbidden, QStringLiteral("_"));
    QFileDialog dialog(QApplication::focusWidget(), tr("Export %1 Profile To File").arg(profile),
                       QStandardPaths::writableLocation(QStandardPaths::DesktopLocation), tr("Settings files (*.ini)"));
    dialog.setOption(QFileDialog::DontUseNativeDialog);
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix(QStringLiteral("ini"));
    dialog.selectFile(QStringLiteral("chiaki-zero-%1.ini").arg(name));
    if(dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty())
        return {};
    const QString file = dialog.selectedFiles().constFirst();
    return {
        {"ok", settings->ExportSettings(file, includePrivate)},
        {"file", QDir::toNativeSeparators(file)},
    };
}

QVariantMap QmlSettings::chooseSettingsImport()
{
    const QString file = QFileDialog::getOpenFileName(QApplication::focusWidget(), tr("Import Profile From File"),
                                                    QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
                                                    tr("Settings files (*.ini)"),
                                                    nullptr,
                                                    QFileDialog::DontUseNativeDialog);
    if(file.isEmpty())
        return {};
    const bool valid = Settings::CanImport(file);
    const bool keeps_sign_in = valid && Settings::SettingsExportWithoutPrivate(file);
    const QString set = keeps_sign_in ? settings->GetCurrentProfile()
        : valid ? Settings::SettingsExportProfile(file) : QString();
    return {
        {"file", file},
        {"name", QFileInfo(file).fileName()},
        {"set", set.isEmpty() ? tr("Default") : set},
        {"valid", valid},
        {"keepsSignIn", keeps_sign_in},
    };
}

QVariantMap QmlSettings::importSettings(const QString &file)
{
    QString backup;
    const bool ok = settings->ImportSettings(file, &backup);
    if(ok || !backup.isEmpty())
        refreshAllKeys();
    return {
        {"ok", ok},
        {"backup", QDir::toNativeSeparators(backup)},
    };
}

QString QmlSettings::chooseSteamBasePath()
{
    QString fileName = QFileDialog::getExistingDirectory(QApplication::focusWidget(), tr("Choose Steam Base Path"),
                                                    QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
                                                    QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks | QFileDialog::DontUseNativeDialog);
    printf("Chosen filename: %s", fileName.toUtf8().constData());
    return fileName;
}

// ---- UI overhaul settings ----------------------------------------------------------------

int QmlSettings::uiMode() const
{
    return settings->GetUiMode();
}

void QmlSettings::setUiMode(int value)
{
    settings->SetUiMode(value);
    emit uiModeChanged();
}

bool QmlSettings::onboardingDone() const
{
    return settings->GetOnboardingDone();
}

void QmlSettings::setOnboardingDone(bool value)
{
    settings->SetOnboardingDone(value);
    emit onboardingDoneChanged();
}

int QmlSettings::statsLevel() const
{
    return settings->GetStatsLevel();
}

void QmlSettings::setStatsLevel(int value)
{
    settings->SetStatsLevel(value);
    emit statsLevelChanged();
}

bool QmlSettings::matchRefresh() const
{
    return settings->GetMatchRefresh();
}

void QmlSettings::setMatchRefresh(bool value)
{
    settings->SetMatchRefresh(value);
    emit matchRefreshChanged();
}


bool QmlSettings::audioLowLatency() const
{
    return settings->GetAudioLowLatency();
}

void QmlSettings::setAudioLowLatency(bool value)
{
    settings->SetAudioLowLatency(value);
    emit audioLowLatencyChanged();
}

bool QmlSettings::btHaptics() const
{
    return settings->GetBtHaptics();
}

void QmlSettings::setBtHaptics(bool value)
{
    settings->SetBtHaptics(value);
    emit btHapticsChanged();
}

bool QmlSettings::touchpadClicksOnly() const
{
    return settings->GetTouchpadClicksOnly();
}

void QmlSettings::setTouchpadClicksOnly(bool on)
{
    settings->SetTouchpadClicksOnly(on);
    emit touchpadClicksOnlyChanged();
}

int QmlSettings::edgePaddleRb() const { return settings->GetEdgePaddleRb(); }
void QmlSettings::setEdgePaddleRb(int action) { settings->SetEdgePaddleRb(action); emit edgePaddleRbChanged(); }
int QmlSettings::edgePaddleLb() const { return settings->GetEdgePaddleLb(); }
void QmlSettings::setEdgePaddleLb(int action) { settings->SetEdgePaddleLb(action); emit edgePaddleLbChanged(); }
int QmlSettings::edgePaddleFnR() const { return settings->GetEdgePaddleFnR(); }
void QmlSettings::setEdgePaddleFnR(int action) { settings->SetEdgePaddleFnR(action); emit edgePaddleFnRChanged(); }
int QmlSettings::edgePaddleFnL() const { return settings->GetEdgePaddleFnL(); }
void QmlSettings::setEdgePaddleFnL(int action) { settings->SetEdgePaddleFnL(action); emit edgePaddleFnLChanged(); }
int QmlSettings::edgeL2TriggerMax() const { return settings->GetEdgeL2TriggerMax(); }
void QmlSettings::setEdgeL2TriggerMax(int pct) { settings->SetEdgeL2TriggerMax(pct); emit edgeL2TriggerMaxChanged(); }
int QmlSettings::edgeR2TriggerMax() const { return settings->GetEdgeR2TriggerMax(); }
void QmlSettings::setEdgeR2TriggerMax(int pct) { settings->SetEdgeR2TriggerMax(pct); emit edgeR2TriggerMaxChanged(); }
int QmlSettings::edgeTriggerDeadzone() const { return settings->GetEdgeTriggerDeadzone(); }
void QmlSettings::setEdgeTriggerDeadzone(int pct) { settings->SetEdgeTriggerDeadzone(pct); emit edgeTriggerDeadzoneChanged(); }
int QmlSettings::edgeLeftStickDeadzone() const { return settings->GetEdgeLeftStickDeadzone(); }
void QmlSettings::setEdgeLeftStickDeadzone(int pct) { settings->SetEdgeLeftStickDeadzone(pct); emit edgeLeftStickDeadzoneChanged(); }
int QmlSettings::edgeLeftStickCurve() const { return settings->GetEdgeLeftStickCurve(); }
void QmlSettings::setEdgeLeftStickCurve(int curve) { settings->SetEdgeLeftStickCurve(curve); emit edgeLeftStickCurveChanged(); }
int QmlSettings::edgeRightStickDeadzone() const { return settings->GetEdgeRightStickDeadzone(); }
void QmlSettings::setEdgeRightStickDeadzone(int pct) { settings->SetEdgeRightStickDeadzone(pct); emit edgeRightStickDeadzoneChanged(); }
int QmlSettings::edgeRightStickCurve() const { return settings->GetEdgeRightStickCurve(); }
void QmlSettings::setEdgeRightStickCurve(int curve) { settings->SetEdgeRightStickCurve(curve); emit edgeRightStickCurveChanged(); }

bool QmlSettings::pictureFilters() const
{
    return settings->GetPictureFilters();
}

void QmlSettings::setPictureFilters(bool enabled)
{
    settings->SetPictureFilters(enabled);
    emit pictureFiltersChanged();
}

int QmlSettings::upscaleSharpness() const
{
    return settings->GetUpscaleSharpness();
}

void QmlSettings::setUpscaleSharpness(int pct)
{
    const int before = settings->GetUpscaleSharpness();
    settings->SetUpscaleSharpness(pct);
    if (settings->GetUpscaleSharpness() == before)
        return;
    emit upscaleSharpnessChanged();
}

int QmlSettings::upscaleSharpnessDefault() const
{
    return Settings::UpscaleSharpnessDefault();
}

QString QmlSettings::kbmBindingsJson() const
{
    return settings->GetKbmBindingsJson();
}

void QmlSettings::setKbmBindingsJson(const QString &value)
{
    settings->SetKbmBindingsJson(value);
    emit kbmBindingsJsonChanged();
}

QString QmlSettings::kbmPreset() const
{
    return settings->GetKbmPreset();
}

void QmlSettings::setKbmPreset(const QString &value)
{
    settings->SetKbmPreset(value);
    emit kbmPresetChanged();
}

bool QmlSettings::mouseAimEnabled() const
{
    return settings->GetMouseAimEnabled();
}

void QmlSettings::setMouseAimEnabled(bool value)
{
    settings->SetMouseAimEnabled(value);
    emit mouseAimEnabledChanged();
}

double QmlSettings::mouseSensitivity() const
{
    return settings->GetMouseSensitivity();
}

void QmlSettings::setMouseSensitivity(double value)
{
    settings->SetMouseSensitivity(value);
    emit mouseSensitivityChanged();
}

bool QmlSettings::mouseInvertY() const
{
    return settings->GetMouseInvertY();
}

void QmlSettings::setMouseInvertY(bool value)
{
    settings->SetMouseInvertY(value);
    emit mouseInvertYChanged();
}

double QmlSettings::mouseAntiDeadzone() const
{
    return settings->GetMouseAntiDeadzone();
}

void QmlSettings::setMouseAntiDeadzone(double value)
{
    settings->SetMouseAntiDeadzone(value);
    emit mouseAntiDeadzoneChanged();
}

double QmlSettings::mouseBoost() const
{
    return settings->GetMouseBoost();
}

void QmlSettings::setMouseBoost(double value)
{
    settings->SetMouseBoost(value);
    emit mouseBoostChanged();
}

QString QmlSettings::kbmVehicleBindingsJson() const
{
    return settings->GetKbmVehicleBindingsJson();
}

void QmlSettings::setKbmVehicleBindingsJson(const QString &value)
{
    settings->SetKbmVehicleBindingsJson(value);
    emit kbmVehicleBindingsJsonChanged();
}

QString QmlSettings::kbmVehicleToggleInput() const
{
    return settings->GetKbmVehicleToggleInput();
}

void QmlSettings::setKbmVehicleToggleInput(const QString &value)
{
    settings->SetKbmVehicleToggleInput(value);
    emit kbmVehicleToggleInputChanged();
}

bool QmlSettings::ps5KeyboardTyping() const
{
    return settings->GetPs5KeyboardTyping();
}

void QmlSettings::setPs5KeyboardTyping(bool value)
{
    settings->SetPs5KeyboardTyping(value);
    emit ps5KeyboardTypingChanged();
}

QString QmlSettings::language() const
{
    return settings->GetLanguage();
}

void QmlSettings::setLanguage(const QString &value)
{
    settings->SetLanguage(value);
    emit languageChanged();
}

void QmlSettings::emitUiOverhaulKeys()
{
    emit uiModeChanged();
    emit onboardingDoneChanged();
    emit statsLevelChanged();
    emit matchRefreshChanged();
    emit audioLowLatencyChanged();
    emit btHapticsChanged();
    emit touchpadClicksOnlyChanged();
    emit edgePaddleRbChanged();
    emit edgePaddleLbChanged();
    emit edgePaddleFnRChanged();
    emit edgePaddleFnLChanged();
    emit edgeL2TriggerMaxChanged();
    emit edgeR2TriggerMaxChanged();
    emit edgeTriggerDeadzoneChanged();
    emit edgeLeftStickDeadzoneChanged();
    emit edgeLeftStickCurveChanged();
    emit edgeRightStickDeadzoneChanged();
    emit edgeRightStickCurveChanged();
    emit pictureFiltersChanged();
    emit upscaleSharpnessChanged();
    emit kbmBindingsJsonChanged();
    emit kbmPresetChanged();
    emit mouseAimEnabledChanged();
    emit mouseSensitivityChanged();
    emit mouseInvertYChanged();
    emit mouseAntiDeadzoneChanged();
    emit mouseBoostChanged();
    emit kbmVehicleBindingsJsonChanged();
    emit kbmVehicleToggleInputChanged();
    emit ps5KeyboardTypingChanged();
    emit languageChanged();
}

static QString experimentFilePath()
{
    // One resolver for the GUI and the library (main() passes it to chiaki_exp_set_file).
    return ExperimentFilePath();
}

void QmlSettings::reloadExperimentOverrides()
{
    // Same format and rules as lib/src/launchspec.c exp_load_file(): NAME=VALUE per line, '#' at the
    // start of a line comments it out, the name is cut at the first blank, the value at the first
    // blank or line end. Parsed here into a private cache: the library's table is not thread-safe and
    // never forgets removed lines.
    QHash<QString, QString> values;
    const QString path = experimentFilePath();
    QFile f(path);
    if (!path.isEmpty() && f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        while (!f.atEnd()) {
            const QString line = QString::fromUtf8(f.readLine());
            if (line.startsWith(QLatin1Char('#')))
                continue;
            const int eq = line.indexOf(QLatin1Char('='));
            if (eq < 0)
                continue;
            QString name = line.left(eq);
            while (!name.isEmpty() && (name.front() == QLatin1Char(' ') || name.front() == QLatin1Char('\t')))
                name.remove(0, 1);
            const int name_end = name.indexOf(QRegularExpression(QStringLiteral("[ \\t]")));
            if (name_end >= 0)
                name.truncate(name_end);
            QString value = line.mid(eq + 1);
            const int value_end = value.indexOf(QRegularExpression(QStringLiteral("[\\r\\n \\t]")));
            if (value_end >= 0)
                value.truncate(value_end);
            if (!name.isEmpty() && !value.isEmpty())
                values.insert(name, value);
        }
    }
    if (values != experiment_overrides || experiment_overrides_revision == 0) {
        experiment_overrides = values;
        experiment_overrides_revision++;
        emit experimentOverridesChanged();
    }
}

QString QmlSettings::experimentOverride(const QString &expKey) const
{
    // chiaki_exp_get() falls back to the environment, so an environment variable also overrides.
    const auto it = experiment_overrides.constFind(expKey);
    if (it != experiment_overrides.constEnd())
        return it.value();
    return qEnvironmentVariable(expKey.toUtf8().constData());
}

QString QmlSettings::kbmInputName(const QString &inputId) const
{
    return KbmBindings::DisplayName(inputId);
}

QString QmlSettings::kbmDefaultBindings(const QString &preset) const
{
    return KbmBindings::DefaultJson(preset);
}

QString QmlSettings::kbmDefaultVehicleBindings(const QString &preset) const
{
    return KbmBindings::DefaultVehicleJson(preset);
}

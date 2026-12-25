#include "qmlbackend.h"
#include "kbmbindings.h"
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <cmath>
#include <cstdlib>
#include "qmlsettings.h"
#include "qmlmainwindow.h"
#include "systeminfo.h"
#include "streamsession.h"
#include "controllermanager.h"
#include "psnaccountid.h"
#include "psntoken.h"
#include "playererror.h"
#include "playertext.h"
#include "systemdinhibit.h"
#include "networkwatch.h"
#include "chiaki/remote/holepunch.h"
#ifdef Q_OS_MACOS
#include "macWakeSleep.h"
#elif defined(Q_OS_WINDOWS)
#include "windowsWakeSleep.h"
#endif
#if CHIAKI_GUI_ENABLE_STEAM_SHORTCUT
#include "steamtools.h"
#endif

#ifdef CHIAKI_HAVE_WEBENGINE
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
#include <QWebEngineClientHints>
#endif
#include <QWebEngineCookieStore>
#endif
#include <QUrlQuery>
#include <QMetaObject>
#include <QtGlobal>
#include <QGuiApplication>
#include <QPixmap>
#include <QImageReader>
#include <QProcessEnvironment>
#include <QDesktopServices>
#include <QNetworkInterface>
#include <QProcess>
#include <QtConcurrent>
#include <QTimer>
#include <QScreen>
#include <QClipboard>
#include <QRegularExpression>
#include <memory>
#include "psnwebview2.h"
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <avrt.h>
#endif

extern "C" {
#include <chiaki/time.h>
#include <chiaki/launchspec.h>
#include <libavcodec/avcodec.h>
#include <libavutil/pixdesc.h>
#include <libavutil/hwcontext.h>
#include <libavutil/pixfmt.h>
}

static bool detailedVerboseTelemetryEnabled()
{
    return qEnvironmentVariableIntValue("CHIAKI_VERBOSE_LOG_NOISE") == 1;
}

#define CHIAKI_NOISY_DEBUG() if (!detailedVerboseTelemetryEnabled()) {} else qCDebug(chiakiGui)

static void logDecoderDeliveryStats(qint64 now_us, int32_t frames_lost, bool recovered)
{
    static qint64 last_sample_us = 0;
    static qint64 last_log_us = 0;
    static qint64 min_interval_us = 0;
    static qint64 max_interval_us = 0;
    static qint64 sum_interval_us = 0;
    static int samples = 0;
    static int lost_samples = 0;
    static int recovered_samples = 0;

    if (frames_lost > 0)
        lost_samples += frames_lost;
    if (recovered)
        recovered_samples++;

    if (last_sample_us != 0) {
        const qint64 interval_us = now_us - last_sample_us;
        if (min_interval_us == 0 || interval_us < min_interval_us)
            min_interval_us = interval_us;
        if (interval_us > max_interval_us)
            max_interval_us = interval_us;
        sum_interval_us += interval_us;
        samples++;
    }
    last_sample_us = now_us;

    if (last_log_us == 0)
        last_log_us = now_us;
    else if (now_us - last_log_us >= 1000000 && samples > 0) {
        CHIAKI_NOISY_DEBUG().nospace()
            << "[decode] arrival interval_us_min=" << min_interval_us
            << " interval_us_max=" << max_interval_us
            << " interval_us_avg=" << (sum_interval_us / samples)
            << " frames_lost=" << lost_samples
            << " recovered=" << recovered_samples
            << " samples=" << samples;
        last_log_us = now_us;
        min_interval_us = 0;
        max_interval_us = 0;
        sum_interval_us = 0;
        samples = 0;
        lost_samples = 0;
        recovered_samples = 0;
    }
}

static void logDecoderHandoffStats(qint64 now_us, qint64 handoff_us, double pts)
{
    static qint64 last_log_us = 0;
    static qint64 min_handoff_us = 0;
    static qint64 max_handoff_us = 0;
    static qint64 sum_handoff_us = 0;
    static int samples = 0;

    if (handoff_us < 0)
        handoff_us = 0;
    if (handoff_us >= 12000) {
        CHIAKI_NOISY_DEBUG().nospace()
            << "[decode] handoff_outlier_us=" << handoff_us
            << " pts=" << pts;
    }
    if (min_handoff_us == 0 || handoff_us < min_handoff_us)
        min_handoff_us = handoff_us;
    if (handoff_us > max_handoff_us)
        max_handoff_us = handoff_us;
    sum_handoff_us += handoff_us;
    samples++;

    if (last_log_us == 0)
        last_log_us = now_us;
    else if (now_us - last_log_us >= 1000000 && samples > 0) {
        CHIAKI_NOISY_DEBUG().nospace()
            << "[decode] handoff_us_min=" << min_handoff_us
            << " handoff_us_max=" << max_handoff_us
            << " handoff_us_avg=" << (sum_handoff_us / samples)
            << " pts=" << pts
            << " samples=" << samples;
        last_log_us = now_us;
        min_handoff_us = 0;
        max_handoff_us = 0;
        sum_handoff_us = 0;
        samples = 0;
    }
}

static void logDecoderFramePtsStats(qint64 now_us, double pts, float duration)
{
    static qint64 last_log_us = 0;
    static double last_pts = -1.0;
    static qint64 min_interval_us = 0;
    static qint64 max_interval_us = 0;
    static qint64 sum_interval_us = 0;
    static qint64 min_duration_us = 0;
    static qint64 max_duration_us = 0;
    static qint64 sum_duration_us = 0;
    static int samples = 0;

    if (last_pts >= 0.0) {
        const qint64 interval_us = static_cast<qint64>((pts - last_pts) * 1000000.0 + 0.5);
        if (min_interval_us == 0 || interval_us < min_interval_us)
            min_interval_us = interval_us;
        if (interval_us > max_interval_us)
            max_interval_us = interval_us;
        sum_interval_us += interval_us;
        samples++;
    }
    last_pts = pts;

    const qint64 duration_us = static_cast<qint64>(duration * 1000000.0 + 0.5);
    if (min_duration_us == 0 || duration_us < min_duration_us)
        min_duration_us = duration_us;
    if (duration_us > max_duration_us)
        max_duration_us = duration_us;
    sum_duration_us += duration_us;

    if (last_log_us == 0)
        last_log_us = now_us;
    else if (now_us - last_log_us >= 1000000 && samples > 0) {
        CHIAKI_NOISY_DEBUG().nospace()
            << "[decode] pts interval_us_min=" << min_interval_us
            << " interval_us_max=" << max_interval_us
            << " interval_us_avg=" << (sum_interval_us / samples)
            << " duration_us_min=" << min_duration_us
            << " duration_us_max=" << max_duration_us
            << " duration_us_avg=" << (sum_duration_us / samples)
            << " samples=" << samples;
        last_log_us = now_us;
        min_interval_us = 0;
        max_interval_us = 0;
        sum_interval_us = 0;
        min_duration_us = 0;
        max_duration_us = 0;
        sum_duration_us = 0;
        samples = 0;
    }
}

static inline bool frame_has_planes(const AVFrame *frame)
{
    if (!frame)
        return false;
    if (frame->hw_frames_ctx)
        return true; // zero copy frames still map via hw context
    if (D3D11VkBridge::IsTicket(frame))
        return true; // D3D11 -> Vulkan zero-copy: planes are the shared slot's Vulkan textures
    const int planes = av_pix_fmt_count_planes(static_cast<AVPixelFormat>(frame->format));
    return frame->data[0] && planes > 0;
}

static bool frame_can_use_direct_render(const AVFrame *frame, bool use_opengl_renderer)
{
    if (!frame || !frame->hw_frames_ctx)
        return true; // includes D3D11 -> Vulkan bridge tickets (mapped by the window)

    switch (frame->format) {
    case AV_PIX_FMT_VULKAN:
        return true;
#ifdef Q_OS_LINUX
    case AV_PIX_FMT_VAAPI:
        return !use_opengl_renderer;
#endif
    default:
        return false;
    }
}

#define PSN_DEVICES_TRIES 2
#define MAX_PSN_RECONNECT_TRIES 6
#define PSN_INTERNET_WAIT_SECONDS 5
#define PSN_LIST_WAIT_SECONDS 10
#define WAKEUP_PSN_IGNORE_SECONDS 10
#define WAKEUP_WAIT_SECONDS 25
// A wakeup is one UDP packet, so it is resent this often while a session waits for the console to wake
#define WAKEUP_RESEND_MS 1000
static QMutex chiaki_log_mutex;
static ChiakiLog *chiaki_log_ctx = nullptr;
static QtMessageHandler qt_msg_handler = nullptr;

static void msg_handler(QtMsgType type, const QMessageLogContext &context, const QString &msg)
{
    QMutexLocker lock(&chiaki_log_mutex);
    if (!chiaki_log_ctx) {
        qt_msg_handler(type, context, msg);
        return;
    }
    ChiakiLogLevel chiaki_level;
    switch (type) {
    case QtDebugMsg:
        chiaki_level = CHIAKI_LOG_DEBUG;
        break;
    case QtInfoMsg:
        chiaki_level = CHIAKI_LOG_INFO;
        break;
    case QtWarningMsg:
        chiaki_level = CHIAKI_LOG_WARNING;
        break;
    case QtCriticalMsg:
        chiaki_level = CHIAKI_LOG_ERROR;
        break;
    case QtFatalMsg:
        chiaki_level = CHIAKI_LOG_ERROR;
        break;
    }
    chiaki_log(chiaki_log_ctx, chiaki_level, "%s", qPrintable(msg));
}

static void sanitizedLogCb(ChiakiLogLevel level, const char *msg, void *user)
{
    chiaki_log_cb_print(level, SanitizeLogMessage(QString::fromUtf8(msg)).toUtf8().constData(), user);
}

QmlRegist::QmlRegist(const ChiakiRegistInfo &regist_info, uint32_t log_mask, QObject *parent)
    : QObject(parent)
{
    chiaki_log_init(&chiaki_log, log_mask, &QmlRegist::log_cb, this);
    started = chiaki_regist_start(&chiaki_regist, &chiaki_log, &regist_info, &QmlRegist::regist_cb, this) == CHIAKI_ERR_SUCCESS;
    if (!started) {
        // No thread runs, so no callback will come: report the failure ourselves.
        QMetaObject::invokeMethod(this, &QmlRegist::failed, Qt::QueuedConnection);
        QMetaObject::invokeMethod(this, &QObject::deleteLater, Qt::QueuedConnection);
    }
}

QmlRegist::~QmlRegist()
{
    // Joins the registration thread; it has already reported (the callback queued our deleteLater) or was stopped.
    if (started)
        chiaki_regist_fini(&chiaki_regist);
}

void QmlRegist::Stop()
{
    if (started)
        chiaki_regist_stop(&chiaki_regist);
}

void QmlRegist::log_cb(ChiakiLogLevel level, const char *msg, void *user)
{
    auto r = static_cast<QmlRegist*>(user);
    const QString line = SanitizeLogMessage(QString::fromUtf8(msg));
    chiaki_log_cb_print(level, line.toUtf8().constData(), nullptr);
    QMetaObject::invokeMethod(r, std::bind(&QmlRegist::log, r, level, line), Qt::QueuedConnection);
}

void QmlRegist::regist_cb(ChiakiRegistEvent *event, void *user)
{
    auto r = static_cast<QmlRegist*>(user);
    switch (event->type) {
    case CHIAKI_REGIST_EVENT_TYPE_FINISHED_SUCCESS:
        QMetaObject::invokeMethod(r, std::bind(&QmlRegist::success, r, *event->registered_host), Qt::QueuedConnection);
        QMetaObject::invokeMethod(r, &QObject::deleteLater, Qt::QueuedConnection);
        break;
    case CHIAKI_REGIST_EVENT_TYPE_FINISHED_FAILED:
        QMetaObject::invokeMethod(r, &QmlRegist::failed, Qt::QueuedConnection);
        QMetaObject::invokeMethod(r, &QObject::deleteLater, Qt::QueuedConnection);
        break;
    case CHIAKI_REGIST_EVENT_TYPE_FINISHED_CANCELED:
        QMetaObject::invokeMethod(r, &QmlRegist::canceled, Qt::QueuedConnection);
        QMetaObject::invokeMethod(r, &QObject::deleteLater, Qt::QueuedConnection);
        break;
    default:
        break;
    }
}

QmlBackend::QmlBackend(Settings *settings, QmlMainWindow *window)
    : QObject(window)
    , settings(settings)
    , settings_qml(new QmlSettings(settings, this))
    , updater(new AppUpdater(settings, this))
    , update_notice(new UpdateNotice(updater, settings, [this]() { return streamRunningOrStarting(); }, this))
    , window(window)
{
    qt_msg_handler = qInstallMessageHandler(msg_handler);
    updater->setBusyCheck([this]() { return streamRunningOrStarting(); });

    const char *uri = "org.streetpea.chiaking";
    qmlRegisterSingletonInstance(uri, 1, 0, "Chiaki", this);
    qmlRegisterUncreatableType<QmlMainWindow>(uri, 1, 0, "ChiakiWindow", {});
    qmlRegisterUncreatableType<QmlSettings>(uri, 1, 0, "ChiakiSettings", {});
    qmlRegisterUncreatableType<AppUpdater>(uri, 1, 0, "ChiakiUpdater", {});
    qmlRegisterUncreatableType<StreamSession>(uri, 1, 0, "ChiakiSession", {});

    QObject *frame_obj = new QObject();
    frame_thread = new QThread(frame_obj);
    frame_thread->setObjectName("frame");
    frame_thread->start();
    frame_obj->moveToThread(frame_thread);

    PsnConnectionWorker *worker = new PsnConnectionWorker;
    worker->moveToThread(&psn_connection_thread);
    connect(&psn_connection_thread, &QThread::finished, worker, &QObject::deleteLater);
    connect(this, &QmlBackend::psnConnect, worker, &PsnConnectionWorker::ConnectPsnConnection);
    connect(worker, &PsnConnectionWorker::resultReady, this, &QmlBackend::checkPsnConnection);
    connect(&psn_hosts_watcher, &QFutureWatcher<PsnHostsResult>::finished, this, [this]{
        updating_psn_hosts = false;
        applyPsnHostsResult(psn_hosts_watcher.result());
        if (psn_hosts_refresh_again) {
            psn_hosts_refresh_again = false;
            updatePsnHosts();
        }
    });
    psn_connection_thread.start();

    connect(update_notice, &UpdateNotice::found, this, [this](const QString &version) {
        emit notice(QStringLiteral("info"), tr("Update available"),
                    tr("Version %1 is out. You can get it under Settings > About.").arg(version), QStringLiteral("openSettings:about"));
    });

    setConnectState(PsnConnectState::NotStarted);
    connect(settings_qml, &QmlSettings::audioVolumeChanged, this, &QmlBackend::updateAudioVolume);
    connect(settings_qml, &QmlSettings::audioOutDeviceChanged, this, [this]() {
        if (session)
            session->SetAudioOutDevice(this->settings->GetAudioOutDevice());
    });
    // Host names that are addresses follow streamer mode at once
    connect(settings_qml, &QmlSettings::streamerModeChanged, this, &QmlBackend::hostsChanged);
    connect(settings_qml, &QmlSettings::useTailscaleChanged, this, &QmlBackend::hostsChanged);
    connect(settings_qml, &QmlSettings::pictureFiltersChanged, window, &QmlMainWindow::updatePictureFilters);
    // Debounced in the window, the hook is rebuilt on the render thread
    connect(settings_qml, &QmlSettings::upscaleSharpnessChanged, window, &QmlMainWindow::updateUpscaleSharpness);
    connect(settings_qml, &QmlSettings::mouseTouchEnabledChanged, window, &QmlMainWindow::updateStreamCursor);
        connect(settings_qml,
            &QmlSettings::vSyncEnabledChanged,
            window,
            &QmlMainWindow::updateVSync,
            Qt::QueuedConnection);
    connect(settings_qml, &QmlSettings::streamMenuShortcut1Changed, this, &QmlBackend::updateStreamShortcut);
    connect(settings_qml, &QmlSettings::streamMenuShortcut2Changed, this, &QmlBackend::updateStreamShortcut);
    connect(settings_qml, &QmlSettings::streamMenuShortcut3Changed, this, &QmlBackend::updateStreamShortcut);
    connect(settings_qml, &QmlSettings::streamMenuShortcut4Changed, this, &QmlBackend::updateStreamShortcut);
    connect(settings_qml, &QmlSettings::edgePaddleRbChanged, this, &QmlBackend::syncDualSenseEdgeConfig);
    connect(settings_qml, &QmlSettings::edgePaddleLbChanged, this, &QmlBackend::syncDualSenseEdgeConfig);
    connect(settings_qml, &QmlSettings::edgePaddleFnRChanged, this, &QmlBackend::syncDualSenseEdgeConfig);
    connect(settings_qml, &QmlSettings::edgePaddleFnLChanged, this, &QmlBackend::syncDualSenseEdgeConfig);
    connect(settings_qml, &QmlSettings::edgeL2TriggerMaxChanged, this, &QmlBackend::syncDualSenseEdgeConfig);
    connect(settings_qml, &QmlSettings::edgeR2TriggerMaxChanged, this, &QmlBackend::syncDualSenseEdgeConfig);
    connect(settings_qml, &QmlSettings::edgeTriggerDeadzoneChanged, this, &QmlBackend::syncDualSenseEdgeConfig);
    connect(settings_qml, &QmlSettings::edgeLeftStickDeadzoneChanged, this, &QmlBackend::syncDualSenseEdgeConfig);
    connect(settings_qml, &QmlSettings::edgeLeftStickCurveChanged, this, &QmlBackend::syncDualSenseEdgeConfig);
    connect(settings_qml, &QmlSettings::edgeRightStickDeadzoneChanged, this, &QmlBackend::syncDualSenseEdgeConfig);
    connect(settings_qml, &QmlSettings::edgeRightStickCurveChanged, this, &QmlBackend::syncDualSenseEdgeConfig);
    syncDualSenseEdgeConfig();
    connect(settings, &Settings::RegisteredHostsUpdated, this, &QmlBackend::hostsChanged);
    connect(settings, &Settings::HiddenHostsUpdated, this, &QmlBackend::hiddenHostsChanged);
    connect(settings, &Settings::HiddenHostsUpdated, this, &QmlBackend::hostsChanged);
    connect(settings, &Settings::ManualHostsUpdated, this, &QmlBackend::hostsChanged);
    connect(settings, &Settings::CurrentProfileChanged, this, &QmlBackend::profileChanged);
    connect(&discovery_manager, &DiscoveryManager::HostsUpdated, this, &QmlBackend::updateDiscoveryHosts);
    connect(&discovery_manager, &DiscoveryManager::ProbeFinished, this, [this](const QString &address, bool found, const DiscoveryHost &host) {
        const bool registered = found && this->settings->GetRegisteredHostRegistered(host.GetHostMAC());
        if (found)
            probe_macs.insert(address, host.GetHostMAC().ToString());
        emit probeFinished(address, found, found && host.ps5, found ? host.host_name : QString(),
                           found ? QString::fromLatin1(chiaki_discovery_host_state_string(host.state)) : QString(),
                           found ? host.GetHostMAC().ToString() : QString(), registered);
    });
    // onLan / registered / hostId of the PSN devices follow the host list; a pending "play after link" waits for it.
    connect(this, &QmlBackend::hostsChanged, this, &QmlBackend::psnDevicesChanged);
    connect(this, &QmlBackend::hostsChanged, this, &QmlBackend::tryPlayAfter, Qt::QueuedConnection);
    discovery_manager.SetSettings(settings);
    applyDiscoveryState();
    resetProgress();
    abr_timer = new QTimer(this);
    abr_timer->setInterval(1000);
    connect(abr_timer, &QTimer::timeout, this, &QmlBackend::abrTick);
    if (qEnvironmentVariableIntValue("CHIAKI_ABR_SELFTEST") == 1) {
        AbrSelfTest();
        Settings::HomeAwaySelfTest();
    }
    // A page that does not load never reports back
    if (InTestStore() && chiaki_exp_get("CHIAKI_SETTINGS_SELFTEST"))
        QTimer::singleShot(60 * 1000, this, [this]() {
            qCWarning(chiakiGui) << "Settings selftest: FAIL (no result after 60 s)";
            finishSelfTest(false);
        });
    countdown_timer = new QTimer(this);
    countdown_timer->setInterval(1000);
    connect(countdown_timer, &QTimer::timeout, this, [this]() {
        if (countdown_left > 0)
            countdown_left--;
        if (connect_progress.value("phase").toString() == QLatin1String("waitingForConsole"))
            setProgress(QStringLiteral("waitingForConsole"), {{"secondsLeft", countdown_left}});
        if (countdown_left <= 0)
            countdown_timer->stop();
    });
    play_after_timer = new QTimer(this);
    play_after_timer->setSingleShot(true);
    connect(play_after_timer, &QTimer::timeout, this, [this]() {
        if (play_after_id.isEmpty())
            return;
        const DisplayServer server = displayServerById(play_after_id);
        if (server.CanPlay() && !session && !active_regist) {
            qCWarning(chiakiGui) << "Not waiting any longer for the best way to the console, using" << (server.psn_only ? "PSN" : "the address");
            play_after_id.clear();
            connectToServer(server, server.discovery_host.host_name);
            return;
        }
        qCWarning(chiakiGui) << "Linked console" << play_after_id << "did not show up within 30 s, not starting the stream";
        play_after_id.clear();
        failConnect(tr("The console was linked, but it could not be found to start playing. Try Play on its card."), true);
    });
    psn_signin_timer = new QTimer(this);
    psn_signin_timer->setSingleShot(true);
    psn_signin_timer->setInterval(10 * 60 * 1000);
    connect(psn_signin_timer, &QTimer::timeout, this, [this]() {
        if (psn_signin_stage == QLatin1String("waitingForBrowser"))
            setSignInStage(QStringLiteral("failed"), tr("Sign-in timed out after 10 minutes - start again"));
    });
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &QmlBackend::checkClipboardForPsnRedirect);
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive)
            checkClipboardForPsnRedirect();
    });
    connect(ControllerManager::GetInstance(), &ControllerManager::AvailableControllersUpdated, this, &QmlBackend::updateControllers);
    updateControllers();
    updateControllerMappings();
    connect(settings, &Settings::ControllerMappingsUpdated, this, &QmlBackend::updateControllerMappings);
    connect(this, &QmlBackend::controllersChanged, this, &QmlBackend::updateControllerMappings);
    wakeup_start_timer = new QTimer(this);
    wakeup_start_timer->setSingleShot(true);
    wakeup_resend_timer = new QTimer(this);
    wakeup_resend_timer->setInterval(WAKEUP_RESEND_MS);
    setupPsnTimers();
    connect(wakeup_start_timer, &QTimer::timeout, this, [this]
    {
        countdown_timer->stop();
        failConnect(tr("%1 did not wake up within %2 seconds. Check that it is in rest mode with Remote Play allowed, or turn it on and try again.")
                        .arg(current_host_name.isEmpty() ? tr("The console") : current_host_name).arg(WAKEUP_WAIT_SECONDS), true);
        emit wakeupStartFailed();
    });
    connect(wakeup_resend_timer, &QTimer::timeout, this, [this]
    {
        // stop once the console woke up, the wait was cancelled or it timed out
        if(!wakeup_start || !wakeup_start_timer->isActive())
        {
            wakeup_resend_timer->stop();
            return;
        }
        // the console this session is waiting for, not whichever was woken last
        if(session_info.host.isEmpty())
            return;
        try {
            discovery_manager.SendWakeup(session_info.host, session_info.regist_key, chiaki_target_is_ps5(session_info.target));
        } catch (const Exception &e) {
            qCWarning(chiakiGui) << "Failed to resend Wakeup packet:" << e.what();
        }
    });
    sleep_inhibit = new SystemdInhibit(QGuiApplication::applicationName(), tr("Remote Play session"), "sleep", "delay", this);
    connect(sleep_inhibit, &SystemdInhibit::sleep, this, &QmlBackend::goToSleep);
    connect(sleep_inhibit, &SystemdInhibit::resume, this, &QmlBackend::wokeUp);
    connect(ControllerManager::GetInstance(), &ControllerManager::ControllerMoved, sleep_inhibit, &SystemdInhibit::simulateUserActivity);
    network_watch = new NetworkWatch(this);
#ifdef Q_OS_MACOS
    mac_wake_sleep = new MacWakeSleep(this);
    connect(mac_wake_sleep, &MacWakeSleep::wokeUp, this, &QmlBackend::wokeUp);
    connect(ControllerManager::GetInstance(), &ControllerManager::ControllerMoved, mac_wake_sleep, &MacWakeSleep::simulateUserActivity);
#elif defined(Q_OS_WINDOWS)
    windows_wake_sleep = new WindowsWakeSleep(this);
    connect(windows_wake_sleep, &WindowsWakeSleep::wokeUp, this, &QmlBackend::wokeUp);
    connect(windows_wake_sleep, &WindowsWakeSleep::sleeping, this, &QmlBackend::goToSleep);
#endif
    refreshPsnToken();
}

bool QmlBackend::prepareFrameForPresentation(ChiakiFfmpegFrame &frame, bool use_opengl_renderer)
{
    if (!frame.frame)
        return false;

    if (frame.frame->format == AV_PIX_FMT_NONE)
        return false;
    frame_filter = FrameFilter::None;

#ifdef Q_OS_WIN
    if (zc_new_session.fetchAndStoreRelaxed(0) != 0) {
        // First frame of a session: pick up the zero-copy bridge, restart its self-check
        zc_path_logged = false;
        zc_cpu_reason.clear();
        zc_bridge = zc_bridge_wanted.loadRelaxed() ? window->d3d11VkBridge() : nullptr;
        if (zc_bridge)
            zc_bridge->BeginSession();
    }
#endif

    if (!frame.frame->hw_frames_ctx) {
#ifdef Q_OS_WIN
        zeroCopyLogPathOnce(QStringLiteral("path=software-decoded frames, uploaded by libplacebo"));
#endif
        return frame_has_planes(frame.frame);
    }

#ifdef Q_OS_WIN
    // Picture filters off (Ctrl+R): the PS5 frame untouched, so no Smooth in-between frames and no Intel VSR /
    // denoise / sharpen either. Smooth restarts from scratch afterwards (no stale previous frame).
    const bool filters_off = window && !window->pictureFilters();
    if (filters_off != filters_off_last) {
        filters_off_last = filters_off;
        frame_interp->Reset();
    }
    // Smooth 30 -> 60: our own motion-compensated in-between frames (D3D11 compute), replaces the
    // plain GPU->CPU transfer. Falls through to the normal path when it is off or fails.
    if (!filters_off && frame.frame->format == AV_PIX_FMT_D3D11 && frame_interp->Enabled()) {
        AVFrame *processed = nullptr;
        if (frame_interp->Process(frame.frame, &processed)) {
            frame_filter = FrameFilter::Smooth;
            av_frame_free(&frame.frame);
            frame.frame = processed;
            zeroCopyLogPathOnce(QStringLiteral("path=Smooth 30->60 (its own GPU->CPU copy), D3D11->Vulkan bridge not used"));
            return frame_has_planes(frame.frame);
        }
        static bool logged_interp_error = false;
        if (!logged_interp_error && frame_interp->LastError()[0]) {
            logged_interp_error = true;
            qCWarning(chiakiGui) << "Smooth 30->60 unavailable:" << frame_interp->LastError();
        }
    }
    // Intel driver VSR / noise reduction: replaces the plain GPU->CPU transfer with a processed frame.
    if (!filters_off && frame.frame->format == AV_PIX_FMT_D3D11) {
        AVFrame *processed = nullptr;
        if (intel_vpp->Process(frame.frame, &processed)) {
            frame_filter = FrameFilter::IntelVpp;
            av_frame_free(&frame.frame);
            frame.frame = processed;
            zeroCopyLogPathOnce(QStringLiteral("path=Intel VPP (its own GPU->CPU copy), D3D11->Vulkan bridge not used"));
            return frame_has_planes(frame.frame);
        }
    }
#endif

    const bool direct_render = !disable_zero_copy && frame_can_use_direct_render(frame.frame, use_opengl_renderer);
    if (direct_render) {
#ifdef Q_OS_WIN
        const char *fmt_name = av_get_pix_fmt_name(static_cast<AVPixelFormat>(frame.frame->format));
        zeroCopyLogPathOnce(QStringLiteral("path=%1 frames mapped directly (no copy)").arg(fmt_name ? fmt_name : "hw"));
#endif
        return frame_has_planes(frame.frame);
    }

#ifdef Q_OS_WIN
    // D3D11 -> Vulkan zero-copy: GPU copy into a shared slot instead of the CPU readback below.
    if (frame.frame->format == AV_PIX_FMT_D3D11 && tryD3D11VkBridge(frame))
        return frame_has_planes(frame.frame);
    {
        const char *fmt_name = av_get_pix_fmt_name(static_cast<AVPixelFormat>(frame.frame->format));
        zeroCopyLogPathOnce(QStringLiteral("path=CPU readback of %1 frames").arg(fmt_name ? fmt_name : "hw"));
    }
#endif

    const int format = frame.frame->format;
    {
        QMutexLocker locker(&hw_transfer_state_mutex);
        if (!logged_hw_transfer_formats.contains(format)) {
            logged_hw_transfer_formats.insert(format);
            const char *format_name = av_get_pix_fmt_name(static_cast<AVPixelFormat>(format));
            qCInfo(chiakiGui) << "Transferring hardware-decoded frames to software for presentation:"
                              << (format_name ? format_name : "unknown");
        }
    }

    AVFrame *sw_frame = av_frame_alloc();
    if (!sw_frame)
        return false;

    if (av_hwframe_transfer_data(sw_frame, frame.frame, 0) < 0) {
        bool should_log_failure = false;
        {
            QMutexLocker locker(&hw_transfer_state_mutex);
            if (!logged_hw_transfer_failures.contains(format)) {
                logged_hw_transfer_failures.insert(format);
                should_log_failure = true;
            }
        }
        if (should_log_failure) {
            const char *format_name = av_get_pix_fmt_name(static_cast<AVPixelFormat>(format));
            qCWarning(chiakiGui) << "Failed to transfer hardware frame for presentation:"
                                 << (format_name ? format_name : "unknown");
        }
        av_frame_free(&sw_frame);
        return false;
    }

    av_frame_copy_props(sw_frame, frame.frame);
    av_frame_free(&frame.frame);
    frame.frame = sw_frame;
    return frame_has_planes(frame.frame);
}

#ifdef Q_OS_WIN
void QmlBackend::zeroCopyLogPathOnce(const QString &line)
{
    if (zc_path_logged)
        return;
    zc_path_logged = true;
    qCInfo(chiakiGui).noquote() << "[zerocopy]" << line;
    // frame thread -> GUI thread: videoPathDetail
    const QString detail = line.startsWith(QLatin1String("path=")) ? line.mid(5) : line;
    QMetaObject::invokeMethod(this, [this, detail]() {
        if (!session)
            return;
        video_path_detail = detail;
        emit lastVideoPipelineChanged();
    }, Qt::QueuedConnection);
}

bool QmlBackend::tryD3D11VkBridge(ChiakiFfmpegFrame &frame)
{
    if (!zc_bridge || disable_zero_copy) {
        QString why;
        if (disable_zero_copy)
            why = QStringLiteral("zero copy is turned off");
        else if (!zc_bridge_wanted.loadRelaxed())
            why = zc_off_reason;
        else
            why = QStringLiteral("bridge unavailable");
        zc_cpu_reason = why;
        zeroCopyLogPathOnce(QStringLiteral("path=CPU readback of d3d11 frames (D3D11->Vulkan bridge off: %1)").arg(why));
        return false;
    }
    if (!zc_bridge->Active()) {
        zc_cpu_reason = QString::fromStdString(zc_bridge->DisabledReason());
        zeroCopyLogPathOnce(QStringLiteral("path=CPU readback of d3d11 frames (D3D11->Vulkan bridge disabled: %1)")
                                .arg(zc_cpu_reason));
        return false;
    }
    std::string why_not;
    AVFrame *ticket = zc_bridge->Submit(frame.frame, &why_not);
    if (!ticket) {
        zc_cpu_reason = QString::fromStdString(why_not);
        zeroCopyLogPathOnce(QStringLiteral("path=CPU readback of d3d11 frames (D3D11->Vulkan bridge: %1)")
                                .arg(zc_cpu_reason));
        return false;
    }

    if (zc_bridge->SelfCheckPending()) {
        // Startup self-check: the old readback of the same frame must match the imported Vulkan planes
        const int frame_no = zc_bridge->SelfCheckPassed() + 1;
        std::string result;
        AVFrame *sw = nullptr;
        // Downloads the Vulkan side first, then reads frame.frame back (sw) and compares
        const bool ok = zc_bridge->SelfCheck(ticket, frame.frame, &sw, &result);
        if (!ok) {
            zc_path_logged = true;
            qCWarning(chiakiGui).noquote().nospace()
                << "[zerocopy] D3D11->Vulkan bridge startup self-check FAILED on bridge frame " << frame_no << "/"
                << D3D11VkBridge::kSelfCheckFrames << ": " << QString::fromStdString(result)
                << "; bridge off for this session, path=CPU readback of d3d11 frames";
            av_frame_free(&ticket);
            if (sw && sw->data[0]) {
                av_frame_free(&frame.frame);
                frame.frame = sw;
                return true;
            }
            av_frame_free(&sw);
            return false;
        }
        av_frame_free(&sw);
        if (!zc_bridge->SelfCheckPending() && zc_path_logged) {
            // E.g. the re-armed check of a new slot pool (resolution / device change) in a running session
            qCInfo(chiakiGui).noquote() << "[zerocopy] D3D11->Vulkan bridge self-check passed, now on the bridge ("
                                        << QString::fromStdString(zc_bridge->Describe()) << ")";
        } else if (!zc_bridge->SelfCheckPending()) {
            zeroCopyLogPathOnce(QStringLiteral("path=D3D11->Vulkan zero-copy bridge (%1); startup self-check %2/%3 frames byte-exact vs CPU readback (%4)")
                                    .arg(QString::fromStdString(zc_bridge->Describe()))
                                    .arg(zc_bridge->SelfCheckPassed())
                                    .arg(D3D11VkBridge::kSelfCheckFrames)
                                    .arg(QString::fromStdString(result)));
        }
    }
    av_frame_free(&frame.frame);
    frame.frame = ticket;
    return true;
}
#endif

QmlBackend::~QmlBackend()
{
    teardownSession();
    // Stop the pacer before the Windows-only frame consumers (zero-copy bridge, VPP, interpolation)
    // that are declared after it are destroyed, as when it lived in the Q_OS_WIN block.
    frame_pacer.reset();
#ifdef CHIAKI_HAVE_WEBENGINE
    if(request_interceptor)
        request_interceptor->deleteLater();
#endif
    frame_thread->quit();
    frame_thread->wait();
    frame_thread->parent()->deleteLater();
    psn_connection_thread.quit();
    psn_connection_thread.wait();
}

void QmlBackend::teardownSession()
{
    if (!session)
        return;

#ifdef Q_OS_WINDOWS
    // Clear the GUI thread's execution state on every session teardown path.
    if (!SetThreadExecutionState(ES_CONTINUOUS))
        qCWarning(chiakiGui) << "Failed to release Windows sleep inhibition";
#endif

    chiaki_log_mutex.lock();
    chiaki_log_ctx = nullptr;
    chiaki_log_mutex.unlock();

    // 1) Stop any new signal deliveries from the session, most importantly the
    //    frame-thread FfmpegFrameAvailable handler.
    session->disconnect();
    network_watch->stop();

    // 2) Drain the frame thread's already-queued lambdas. QMetaObject::invoke
    //    queues this barrier *after* any in-flight FfmpegFrameAvailable call, so
    //    blocking until it runs guarantees no handler still touches `session`
    //    before we schedule its deletion below. Without this, deleteLater's
    //    asynchronous free races the frame thread reading `session`, which is the
    //    use-after-free crash in session->GetFfmpegDecoder().
    if (QObject *frame_ctx = frame_thread ? frame_thread->parent() : nullptr) {
        QMetaObject::invokeMethod(frame_ctx, []() {}, Qt::BlockingQueuedConnection);
    }
#ifdef Q_OS_WIN
    // No frame handler runs any more, so the Intel processor can drop its D3D11 objects.
    intel_vpp->Reset();
    frame_interp->Reset();
#endif
    frame_pacer.reset(); // frees frames still waiting for their slot
    if (window)
        window->setFramePacerActive(false);
    ControllerManager::GetInstance()->SetStreamActive(false);
    if (updater)
        updater->setStreamActive(false);

    // 3) Safe now: schedule the deferred delete and drop the member.
    session->deleteLater();
    session = nullptr;
    session_started = false;
}

bool QmlBackend::streamRunningOrStarting() const
{
    const QString phase = connect_progress.value(QStringLiteral("phase")).toString();
    return session || autoConnect() || reconnecting_session || resume_session || !play_after_id.isEmpty()
        || (phase != QLatin1String("idle") && phase != QLatin1String("failed") && phase != QLatin1String("registered"));
}

QmlMainWindow *QmlBackend::qmlWindow() const
{
    return window;
}

QmlSettings *QmlBackend::qmlSettings() const
{
    return settings_qml;
}

QString QmlBackend::sessionName() const
{
    return current_host_name.isEmpty() && session ? session->GetHost() : current_host_name;
}

StreamSession *QmlBackend::qmlSession() const
{
    return session;
}

void QmlBackend::updateAudioVolume()
{
    if(session)
        session->SetAudioVolume(settings->GetAudioVolume());
}

void QmlBackend::goToSleep()
{
    qCInfo(chiakiGui) << "About to sleep";
    if (session) {
        if (this->settings->GetSuspendAction() == SuspendAction::Sleep)
            session->GoToBed();
        session->Stop();
        if(!session_info.duid.isEmpty())
        {
            connect_canceled |= !session_started;
            psnCancel(true);
        }
        // New settings over PSN: that connect waits for the internet by itself
        resume_session = !(reconnect_pending && psn_reconnect.IsActive());
    }
}
void QmlBackend::wokeUp()
{
    discovery_manager.WokeUp(); // not in resumeFromSleep, which runs after every stream as well
    resumeFromSleep();
}

void QmlBackend::resumeFromSleep()
{
#ifdef Q_OS_WINDOWS
    if(windows_wake_sleep->getWakeState() == WindowsWakeState::AboutToSleep)
    {
        windows_wake_sleep->setWakeState(WindowsWakeState::Awake);
        return;
    }
    windows_wake_sleep->setWakeState(WindowsWakeState::Awake);
#endif
    if (resume_session) {
        qCInfo(chiakiGui) << "Resuming session...";
        resume_session = false;
        if(session_info.duid.isEmpty())
        {
            createSession({
                session_info.settings,
                session_info.target,
                session_info.host,
                session_info.nickname,
                session_info.regist_key,
                session_info.morning,
                session_info.initial_login_pin,
                session_info.duid,
                session_info.auto_regist,
                session_info.fullscreen,
                session_info.zoom,
                session_info.stretch,
            });
        }
        else
        {
            emit showPsnView();
            setConnectState(PsnConnectState::WaitingForInternet);
            psn_reconnect_timer->start(PSN_INTERNET_WAIT_SECONDS * 1000);
        }
    }
}

QList<QmlController*> QmlBackend::qmlControllers() const
{
    return controllers.values();
}

void QmlBackend::profileChanged()
{
    QString profile = settings->GetCurrentProfile();
    Settings *settings_copy = new Settings(profile);
    if(settings_allocd)
        settings->deleteLater();
    settings_allocd = true;
    settings = settings_copy;
    emit hostsChanged();
    updateControllerMappings();
    syncDualSenseEdgeConfig();
    connect(settings, &Settings::RegisteredHostsUpdated, this, &QmlBackend::hostsChanged);
    connect(settings, &Settings::HiddenHostsUpdated, this, &QmlBackend::hiddenHostsChanged);
    connect(settings, &Settings::ManualHostsUpdated, this, &QmlBackend::hostsChanged);
    connect(settings, &Settings::CurrentProfileChanged, this, &QmlBackend::profileChanged);
    connect(settings, &Settings::ControllerMappingsUpdated, this, &QmlBackend::updateControllerMappings);
    connect(settings, &Settings::HiddenHostsUpdated, this, &QmlBackend::hostsChanged);
    settings_qml->setSettings(settings);
    updater->setSettings(settings);
    update_notice->setSettings(settings);
    discovery_manager.SetSettings(settings);
    window->setSettings(settings);
    setupPsnTimers();
    emit psnTokenChanged();
    sleep_inhibit->deleteLater();
    sleep_inhibit = new SystemdInhibit(QGuiApplication::applicationName(), tr("Remote Play session"), "sleep", "delay", this);
    connect(sleep_inhibit, &SystemdInhibit::sleep, this, &QmlBackend::goToSleep);
    connect(sleep_inhibit, &SystemdInhibit::resume, this, &QmlBackend::wokeUp);
    connect(ControllerManager::GetInstance(), &ControllerManager::ControllerMoved, sleep_inhibit, &SystemdInhibit::simulateUserActivity);
#ifdef Q_OS_MACOS
    mac_wake_sleep->deleteLater();
    mac_wake_sleep = new MacWakeSleep(this);
    connect(mac_wake_sleep, &MacWakeSleep::wokeUp, this, &QmlBackend::wokeUp);
    connect(ControllerManager::GetInstance(), &ControllerManager::ControllerMoved, mac_wake_sleep, &MacWakeSleep::simulateUserActivity);
#elif defined(Q_OS_WINDOWS)
    windows_wake_sleep->deleteLater();
    windows_wake_sleep = new WindowsWakeSleep(this);
    connect(windows_wake_sleep, &WindowsWakeSleep::wokeUp, this, &QmlBackend::wokeUp);
    connect(windows_wake_sleep, &WindowsWakeSleep::sleeping, this, &QmlBackend::goToSleep);
#endif
    refreshPsnToken();
    emit hostsChanged();
    emit hiddenHostsChanged();
}

bool QmlBackend::discoveryActive() const
{
    return discovery_manager.GetActive();
}

void QmlBackend::applyDiscoveryState()
{
    // Always on: finding consoles, telling Home from Away, waking and connecting all need it. Off while a stream is
    // connected and during a PSN connect.
    bool want = !psn_reconnect.IsActive() && !(session && (session->IsConnected() || session->IsReconnecting() || !session_info.duid.isEmpty()));
    if (InTestStore()) // a check sends nothing to the network
        want = false;
    if (discovery_manager.GetActive() == want)
        return;
    qCInfo(chiakiGui) << "Console discovery" << (want ? "on" : "off");
    discovery_manager.SetActive(want);
    emit discoveryActiveChanged();
}

void QmlBackend::finishSelfTest(bool ok)
{
    if (InTestStore())
        QTimer::singleShot(0, qApp, [ok]() { QCoreApplication::exit(ok ? 0 : 1); });
}

QmlBackend::PsnConnectState QmlBackend::connectState() const
{
    return psn_connect_state;
}

void QmlBackend::checkNickname(QString nickname)
{
    if(!session)
        return;
    if(!settings->GetNicknameRegisteredHostRegistered(nickname))
    {
        emit error(tr("PS4 Console Unregistered"), tr("Can't proceed...please register your PS4 console locally"));
        session->Stop();
    }
}

void QmlBackend::setConnectState(PsnConnectState connect_state)
{
    psn_connect_state = connect_state;
    // connectProgress follows the PSN connect state machine
    switch (connect_state) {
    case PsnConnectState::NotStarted:
        break;
    case PsnConnectState::WaitingForInternet:
        setProgress(QStringLiteral("psnRefreshingToken"), {{"attempt", psn_reconnect_tries + 1}, {"maxAttempts", MAX_PSN_RECONNECT_TRIES}});
        break;
    case PsnConnectState::InitiatingConnection:
        if (!auto_regist_running)
            setProgress(QStringLiteral("psnLinking"), {{"attempt", 2 - psn_auto_retries_left}, {"maxAttempts", 2}});
        break;
    case PsnConnectState::LinkingConsole:
        setProgress(auto_regist_running ? QStringLiteral("registering") : QStringLiteral("psnLinking"));
        break;
    case PsnConnectState::RegisteringConsole:
        setProgress(QStringLiteral("registering"));
        break;
    case PsnConnectState::RegistrationFinished:
        setProgress(QStringLiteral("registered"));
        break;
    case PsnConnectState::DataConnectionStart:
    case PsnConnectState::DataConnectionFinished:
        if (!auto_regist_running)
            setProgress(QStringLiteral("psnDataConnection"));
        break;
    case PsnConnectState::ConnectFailed:
        if (!connect_canceled && connect_progress.value("phase").toString() != QLatin1String("failed"))
            failConnect(tr("Connecting over PlayStation Network failed. Check the internet connection and try again."), true);
        break;
    case PsnConnectState::ConnectFailedStart:
        failConnect(tr("The console did not answer over PlayStation Network. Make sure it is on or in rest mode with \"Stay connected to the internet\" and Remote Play enabled."), true);
        break;
    case PsnConnectState::ConnectFailedConsoleUnreachable:
        failConnect(tr("The console could not be reached over the internet (the network may block the connection). Try again, or play on the same network."), true);
        break;
    }
    if(connect_state == PsnConnectState::ConnectFailed && !reconnecting_session)
    {
        if(!this->settings->GetGeometry().isEmpty())
        {
            window->setGeometry(this->settings->GetGeometry());
            window->normalTime();
        }
        else
            window->showMaximized();
    }
    emit connectStateChanged();
}

QList<QmlBackend::DisplayServer> QmlBackend::buildDisplayServers(QVariantList *entries) const
{
    QList<DisplayServer> out;
    QList<QString> discovered_nicknames;
    QList<ManualHost> discovered_manual_hosts;
    size_t registered_discovered_ps4s = 0;
    const auto manual_hosts = settings->GetManualHosts();
    const auto discovered_hosts = discovery_manager.GetHosts();
    // Hidden-host housekeeping is applied after the list is built (it emits change signals).
    QList<HostMAC> unhide_registered;
    QList<HiddenHost> rename_hidden;
    QList<ManualHost> link_manual;

    auto entry_for = [](const DisplayServer &server) {
        QVariantMap m;
        m["id"] = server.id;
        m["discovered"] = server.discovered;
        m["psnOnly"] = server.psn_only;
        m["registered"] = server.registered;
        m["display"] = server.display;
        m["duid"] = server.duid;
        m["ps5"] = server.IsPS5();
        m["consolePinSet"] = server.registered && !server.registered_host.GetConsolePin().isEmpty();
        m["app"] = QString();
        m["titleId"] = QString();
        m["state"] = QStringLiteral("unknown");
        m["mac"] = server.registered ? server.registered_host.GetServerMAC().ToString() : QString();
        return m;
    };

    for (const auto &host : discovered_hosts) {
        DisplayServer server;
        server.valid = true;
        server.discovered = true;
        server.discovery_host = host;
        const HostMAC host_mac = host.GetHostMAC();
        server.registered = settings->GetRegisteredHostRegistered(host_mac);
        if (server.registered)
            server.registered_host = settings->GetRegisteredHost(host_mac);
        bool hidden = settings->GetHiddenHostHidden(host_mac);
        if (server.registered && hidden) {
            // a registered console is never hidden
            unhide_registered.append(host_mac);
            hidden = false;
        }
        if (hidden) {
            // keep the hidden host's nickname current
            auto hidden_host = settings->GetHiddenHost(host_mac);
            if (hidden_host.GetNickname() != host.host_name) {
                hidden_host.SetNickname(host.host_name);
                rename_hidden.append(hidden_host);
            }
        }
        bool manual = false;
        for (const auto &manual_host : manual_hosts) {
            if (manual_host.GetRegistered() && manual_host.GetMAC() == host_mac && manual_host.GetHost() == host.host_addr) {
                manual = true;
                discovered_manual_hosts.append(manual_host);
                if (server.manual_host.GetID() < 0)
                    server.manual_host = manual_host;
            } else if (!manual_host.GetRegistered() && manual_host.GetHost() == host.host_addr && !hidden) {
                // The same console, saved before it was linked: one card is enough
                discovered_manual_hosts.append(manual_host);
                if (server.registered)
                    link_manual.append(ManualHost(manual_host.GetID(), manual_host.GetHost(), true, host_mac));
            }
        }
        if (!server.registered) {
            if (psn_nickname_hosts.contains(host.host_name))
                server.duid = psn_nickname_hosts.value(host.host_name).GetDuid();
            else if (!host.ps5)
                server.duid = psn_nickname_hosts.value(QString("Main PS4 Console")).GetDuid();
        }
        server.display = !hidden;
        server.id = hostIdForMac(host_mac);
        if (entries) {
            QVariantMap m = entry_for(server);
            m["manual"] = manual;
            m["name"] = host.host_name;
            m["address"] = host.host_addr;
            m["ps5"] = host.ps5;
            m["mac"] = host_mac.ToString();
            m["state"] = QString::fromLatin1(chiaki_discovery_host_state_string(host.state));
            m["app"] = host.running_app_name;
            m["titleId"] = host.running_app_titleid;
            m["canWake"] = server.registered && host.state == CHIAKI_DISCOVERY_HOST_STATE_STANDBY;
            m["canHide"] = !server.registered;
            m["canDelete"] = server.registered;
            entries->append(m);
        }
        discovered_nicknames.append(host.host_name);
        if (!host.ps5 && server.registered)
            registered_discovered_ps4s++;
        out.append(server);
    }

    // PSN: the account's only PS5 can be linked without a PIN from a manual (internet) address too.
    QString only_ps5_duid;
    int ps5_count = 0;
    for (const auto &psn_host : psn_nickname_hosts) {
        if (psn_host.IsPS5()) {
            ps5_count++;
            only_ps5_duid = psn_host.GetDuid();
        }
    }
    for (const auto &host : manual_hosts) {
        DisplayServer server;
        server.valid = true;
        server.discovered = false;
        server.manual_host = host;
        server.registered = host.GetRegistered() && settings->GetRegisteredHostRegistered(host.GetMAC());
        if (server.registered)
            server.registered_host = settings->GetRegisteredHost(host.GetMAC());
        else if (ps5_count == 1)
            // A manual host outside the local network is never discovered, so it never gets a PSN duid.
            server.duid = only_ps5_duid;
        server.display = !discovered_manual_hosts.contains(host);
        server.id = QStringLiteral("manual:%1").arg(host.GetID());
        if (entries) {
            QVariantMap m = entry_for(server);
            m["manual"] = true;
            m["name"] = PlayerVisibleName(server.registered ? server.registered_host.GetServerNickname() : QString(),
                                          host.GetHost(), settings->GetStreamerMode());
            m["address"] = host.GetHost();
            m["canWake"] = server.registered;
            m["canHide"] = false;
            m["canDelete"] = true;
            entries->append(m);
        }
        out.append(server);
    }

    if (registered_discovered_ps4s >= settings->GetPS4RegisteredHostsRegistered())
        discovered_nicknames.append(QString("Main PS4 Console"));
    for (auto it = psn_hosts.cbegin(); it != psn_hosts.cend(); ++it) {
        const PsnHost &host = it.value();
        // Only list PSN remote hosts that aren't discovered locally (or being woken / put to sleep right now)
        if (discovered_nicknames.contains(host.GetName()) || waking_sleeping_nicknames.contains(host.GetName()))
            continue;
        DisplayServer server;
        server.valid = true;
        server.discovered = false;
        server.psn_only = true;
        server.psn_host = host;
        server.duid = it.key();
        server.registered = true;
        const bool nickname_registered = settings->GetNicknameRegisteredHostRegistered(host.GetName());
        if (nickname_registered)
            server.registered_host = settings->GetNicknameRegisteredHost(host.GetName());
        // A registered console keeps its id when it moves between the LAN and PSN.
        server.id = nickname_registered ? hostIdForMac(server.registered_host.GetServerMAC())
                                        : QStringLiteral("psn:") + it.key();
        if (entries) {
            QVariantMap m = entry_for(server);
            m["manual"] = false;
            m["name"] = host.GetName();
            m["address"] = QString();
            m["ps5"] = host.IsPS5();
            m["consolePinSet"] = nickname_registered && !server.registered_host.GetConsolePin().isEmpty();
            m["mac"] = nickname_registered ? server.registered_host.GetServerMAC().ToString() : QString();
            m["canWake"] = false;
            m["canHide"] = false;
            m["canDelete"] = nickname_registered;
            entries->append(m);
        }
        out.append(server);
    }

    if (entries && (!unhide_registered.isEmpty() || !rename_hidden.isEmpty() || !link_manual.isEmpty())) {
        Settings *s = settings;
        QTimer::singleShot(0, const_cast<QmlBackend *>(this), [this, s, unhide_registered, rename_hidden, link_manual]() {
            if (s != settings)
                return; // profile switched meanwhile
            for (const auto &mac : unhide_registered)
                settings->RemoveHiddenHost(mac);
            for (const auto &hidden_host : rename_hidden) {
                settings->RemoveHiddenHost(hidden_host.GetMAC());
                settings->AddHiddenHost(hidden_host);
            }
            for (const auto &manual_host : link_manual)
                settings->SetManualHost(manual_host);
        });
    }
    return out;
}

QVariantList QmlBackend::hosts() const
{
    QVariantList out;
    const auto servers = buildDisplayServers(&out);
    for (int i = 0; i < servers.size(); i++) {
        const DisplayServer &server = servers.at(i);
        const bool via_psn = !server.psn_only && automaticServer(server).psn_only;
        QVariantMap m = out.at(i).toMap();
        m["viaPsn"] = via_psn;
        // A saved Tailscale address that does not answer is of no use next to the PSN card of the same console
        if (via_psn && !server.discovered && std::any_of(servers.begin(), servers.end(), [&server](const DisplayServer &other) {
                return other.psn_only && other.psn_host.GetName() == server.registered_host.GetServerNickname(); }))
            m["display"] = false;
        out[i] = m;
    }
    return out;
}

int QmlBackend::hiddenHostCount() const
{
    return settings->GetHiddenHosts().size();
}

QmlBackend::DisplayServer QmlBackend::displayServerById(const QString &id) const
{
    if (id.isEmpty())
        return {};
    const auto servers = buildDisplayServers(nullptr);
    // Several entries can share an id (a manual address shadowed by the same console on the LAN):
    // the displayed one wins.
    const DisplayServer *fallback = nullptr;
    for (const auto &server : servers) {
        if (server.id != id)
            continue;
        if (server.display)
            return server;
        if (!fallback)
            fallback = &server;
    }
    if (fallback)
        return *fallback;
    if (!id.startsWith(QLatin1String("mac:")))
        return {};
    // D3: a linked console keyed by MAC that is in no current list under that id (reachable only by a
    // saved address, or offline): resolve it so passcode / wake / delete by id still work.
    for (const auto &server : servers) {
        if (server.registered && !server.psn_only && hostIdForMac(server.registered_host.GetServerMAC()) == id) {
            DisplayServer s = server;
            s.id = id;
            return s;
        }
    }
    for (const auto &rhost : settings->GetRegisteredHosts()) {
        if (hostIdForMac(rhost.GetServerMAC()) != id)
            continue;
        DisplayServer s;
        s.valid = true;
        s.registered = true;
        s.registered_host = rhost;
        s.display = false;
        s.id = id;
        return s;
    }
    return {};
}

bool QmlBackend::autoConnect() const
{
    return auto_connect_mac.GetValue();
}

void QmlBackend::psnCancel(bool stop_thread)
{
    if (session)
        session->CancelPsnConnection(stop_thread);
}

void QmlBackend::checkPsnConnection(const ChiakiErrorCode &result)
{
    const ChiakiErrorCode err = PsnConnectResult(result, connect_canceled);
    if (err != CHIAKI_ERR_SUCCESS && err != CHIAKI_ERR_CANCELED && psn_auto_retries_left > 0 && !psn_reconnect.IsActive() && session) {
        // The first PSN holepunch after a fresh start or registration often times out; a second try
        // normally connects. Retry once on our own instead of sending the user back to the menu.
        psn_auto_retries_left--;
        qCInfo(chiakiGui) << "PSN connection failed (" << chiaki_error_string(err) << "), retrying automatically";
        const StreamSessionConnectInfo retry_info = session_info;
        teardownSession();
        setConnectState(PsnConnectState::InitiatingConnection);
        const quint64 generation = connect_generation;
        QTimer::singleShot(1000, this, [this, retry_info, generation]() {
            if (!session && generation == connect_generation)
                createPsnSession(retry_info);
        });
        return;
    }
    if (err != CHIAKI_ERR_SUCCESS && err != CHIAKI_ERR_CANCELED && psn_reconnect.IsActive()) {
        qCInfo(chiakiGui) << "Connecting again over PSN failed:" << chiaki_error_string(err);
        teardownSession();
        continuePsnReconnect(psn_reconnect.AttemptFailed(), PlayerErrorForQuit(
            psn_reconnect.GetCause() == PsnReconnect::Cause::Lost ? CHIAKI_QUIT_REASON_STREAM_CONNECTION_LOST
                                                                  : CHIAKI_QUIT_REASON_PSN_REGIST_FAILED, false, false).text);
        return;
    }
    if (err != CHIAKI_ERR_SUCCESS)
        qCInfo(chiakiGui) << "PSN connection to" << current_host_name << "ended:" << chiaki_error_string(err);
    switch(err)
    {
        case CHIAKI_ERR_SUCCESS:
            setConnectState(PsnConnectState::LinkingConsole);
            psnSessionStart();
            break;
        case CHIAKI_ERR_HOST_DOWN:
            setConnectState(PsnConnectState::ConnectFailedStart);
            teardownSession();
            applyDiscoveryState();
            if (reconnecting_session) // A12: end the reconnect so StreamView shows the error
                reconnectFailed(connect_progress.value(QStringLiteral("error")).toString());
            break;
        case CHIAKI_ERR_HOST_UNREACH:
            setConnectState(PsnConnectState::ConnectFailedConsoleUnreachable);
            teardownSession();
            applyDiscoveryState();
            if (reconnecting_session) // A12: end the reconnect so StreamView shows the error
                reconnectFailed(connect_progress.value(QStringLiteral("error")).toString());
            break;
        case CHIAKI_ERR_CANCELED:
            // The user cancelled: no error, the views go back as before.
            auto_regist_running = false;
            connect_canceled = true;
            setConnectState(PsnConnectState::ConnectFailed);
            connect_canceled = false;
            resetProgress();
            teardownSession();
            applyDiscoveryState();
            if (reconnecting_session)
                reconnectFailed(QString());
            else
                emit sessionChanged(nullptr); // "Cancelling" is over
            break;
        default:
            setConnectState(PsnConnectState::ConnectFailed);
            teardownSession();
            applyDiscoveryState();
            if (reconnecting_session) // A12: end the reconnect so StreamView shows the error
                reconnectFailed(connect_progress.value(QStringLiteral("error")).toString());
            break;
    }
}

void QmlBackend::abrFirstFrame()
{
    if (!session)
        return;
    abr_active = true;
    if (!abr_location_line.isEmpty())
        qCInfo(chiakiGui).noquote() << abr_location_line;
    if (!abr_start_relogged && !abr_start_line.isEmpty()) {
        // the per-session log file exists only now
        qCInfo(chiakiGui).noquote() << abr_start_line;
        abr_start_relogged = true;
    }
    abr.reset();
    abr_ticks = 0;
    const bool watch_psn_home = abr_location_remote && session_info.location_reason == QLatin1String("psn");
    // A console that answered the search is in this network, however slow the Wi-Fi is
    const bool watch_lan_vpn = !abr_location_remote && session_info.location_reason == QLatin1String("lan")
        && !atHome(displayServerById(current_host_id));
    location_hint_watch = (watch_psn_home || watch_lan_vpn) && settings->GetLocationMode() == 0;
    abr_timer->start();
}

void QmlBackend::abrTick()
{
    if (!session) {
        abr_timer->stop();
        return;
    }
    if (session->IsReconnecting()) {
        abr.interrupted();
        session->TakeFecFailures();
        return;
    }
    quint64 rx = 0, lost = 0;
    session->GetPacketTotals(&rx, &lost);
    abr.tick(rx, lost, static_cast<int>(session->TakeFecFailures()), session->GetMeasuredBitrate());
    abr_ticks++;
    if (location_hint_watch && abr_ticks >= 5) {
        const double rtt = session->GetRttMs();
        if (abr_location_remote) {
            // Automatic picked Away because the PS5 was reached over PSN; a LAN-like round trip in every second
            // from 5 to 35 s suggests the user is at home. Only a hint: the session keeps its profile.
            if (!(rtt > 0.0 && rtt < 5.0)) {
                location_hint_watch = false;
            } else if (abr_ticks >= 35) {
                location_hint_watch = false;
                const QString today = QDate::currentDate().toString(Qt::ISODate);
                if (settings->GetLocationHintDate() != today) {
                    settings->SetLocationHintDate(today);
                    qCInfo(chiakiGui).noquote() << "[location] round trip under 5 ms over PSN for 30 s: showing the Home hint";
                    emit locationHint(tr("This looks like your home network, but the PS5 was reached over PSN, so Away "
                                         "settings are used. Change this in Settings > Stream > Choose Home or Away."));
                }
            }
        } else {
            // Automatic picked Home because the host is a private IP; a sustained remote round trip (>= 10 ms)
            // from 5 to 35 s suggests a VPN. Only a hint: the session keeps its profile.
            if (!(rtt >= 10.0)) {
                location_hint_watch = false;
            } else if (abr_ticks >= 35) {
                location_hint_watch = false;
                const QString today = QDate::currentDate().toString(Qt::ISODate);
                if (settings->GetLocationHintDate() != today) {
                    settings->SetLocationHintDate(today);
                    qCInfo(chiakiGui).noquote() << QStringLiteral("[location] round trip >= 10 ms on private IP for 30 s (last=%1 ms): likely a VPN, showing the Away hint")
                                                       .arg(rtt, 0, 'f', 1);
                    emit locationHint(tr("This private address has a remote round trip (~%1 ms), which usually means a VPN. "
                                         "Switch to Away in Settings > Stream > Choose Home or Away to enable Away settings and adaptive bitrate.")
                                          .arg(qRound(rtt)));
                }
            }
        }
    }
}

void QmlBackend::evaluateAutoBitrate()
{
    // Runs once per finished session (SessionQuit, also "Reconnect to apply").
    abr_timer->stop();
    location_hint_watch = false;
    if (!abr_active)
        return; // no frame was decoded: nothing measured
    abr_active = false;
    const bool remote = abr_location_remote;
    const QString place = remote ? QStringLiteral("Away") : QStringLiteral("Home");
    const bool on = remote ? settings->GetAutoBitrateRemote() : settings->GetAutoBitrateLocal();
    AbrInputs in;
    in.s = abr.counted; // the tail (last samples before quit) is dropped
    in.early = abr.early;
    in.cap_kbps = abr_cap_kbps;
    in.used_kbps = abr_used_kbps;
    abr.reset();
    const AbrDecision d = AbrEvaluate(in);
    const QDateTime now = QDateTime::currentDateTime();

    QString decision;
    unsigned abr_renewed_kbps = 0;
    if (!on) {
        decision = QStringLiteral("off");
    } else if (abr_cap_kbps == 0) {
        decision = QStringLiteral("unchanged"); // automatic bitrate (PS4): no cap to work from
    } else {
        decision = AbrKindName(d.kind);
        const AbrState prev = settings->GetAbrState(remote);
        AbrState st;
        st.cap = abr_cap_kbps;
        st.codec = static_cast<int>(session_info.video_profile.codec);
        st.fps = static_cast<int>(session_info.video_profile.max_fps);
        st.time = now;
        switch (d.kind) {
        case AbrDecision::Lower:
            st.kbps = d.next_kbps;
            st.reason = d.reason;
            settings->SetAbrState(remote, st);
            break;
        case AbrDecision::Raise: {
            st.kbps = d.next_kbps;
            const QString why = d.reason == QLatin1String("clean stream") ? QStringLiteral("a clean stream")
                                                                          : QStringLiteral("a long stream with few loss bursts");
            QString first = prev.reason; // why it was lowered, without an earlier "partly restored" part
            const qsizetype cut = first.indexOf(QLatin1String(", partly restored"));
            if (cut >= 0)
                first.truncate(cut);
            st.reason = first.isEmpty() ? QStringLiteral("raised after %1").arg(why)
                                        : first + QStringLiteral(", partly restored after %1").arg(why);
            settings->SetAbrState(remote, st);
            break;
        }
        case AbrDecision::Clear:
            if (AbrStartKbps(remote, abr_cap_kbps) < abr_cap_kbps) {
                // Without a stored value the next stream would start low again
                st.kbps = abr_cap_kbps;
                st.reason = d.reason;
                settings->SetAbrState(remote, st);
            } else {
                settings->ClearAbrState(remote);
            }
            break;
        default:
            // NoChange from a session that streamed at the stored value: it still needs it, so restart its age
            // (kbps, cap, codec, fps and reason kept). Otherwise it expires after 7 days and one session at the
            // cap has to rediscover the loss.
            if (AbrConfirmsStored(d, prev.kbps, prev.cap, prev.codec, prev.fps, abr_used_kbps, st.cap, st.codec, st.fps)) {
                AbrState keep = prev;
                keep.time = now;
                settings->SetAbrState(remote, keep);
                abr_renewed_kbps = prev.kbps; // log only: the stored "decision" stays "unchanged" for AbrText.js
            }
            break;
        }
    }
    unsigned next = abr_cap_kbps;
    if (on && abr_cap_kbps) {
        const AbrState st = settings->GetAbrState(remote);
        next = st.kbps ? st.kbps : AbrStartKbps(remote, abr_cap_kbps);
    }

    QVariantMap last;
    last["time"] = now.toString(Qt::ISODate);
    last["seconds"] = d.n;
    last["lossPct"] = std::round(d.loss_pct * 10000.0) / 100.0;
    last["lossSeconds"] = d.loss_s;
    last["episodes"] = d.episodes;
    last["rateEpisodes"] = d.rate_episodes;
    last["severeSeconds"] = d.severe_s;
    last["p95Mbps"] = std::round(d.p95_mbps * 10.0) / 10.0;
    last["peakMbps"] = std::round(d.peak_mbps * 10.0) / 10.0;
    last["decision"] = decision;
    last["newKbps"] = next;
    last["reason"] = abr_cap_kbps == 0 && on ? QStringLiteral("automatic bitrate, nothing to adapt") : d.reason;
    last["cap"] = abr_cap_kbps;
    if (!on)
        last["wouldLower"] = d.kind == AbrDecision::Lower;
    settings->SetAbrLast(remote, last);
    emit settings_qml->abrChanged();

    QString outcome = decision;
    if (!on)
        outcome = d.kind == AbrDecision::Lower ? QStringLiteral("off (would have lowered to %1: %2)").arg(d.next_kbps).arg(d.reason)
                                               : QStringLiteral("off (would be %1: %2)").arg(AbrKindName(d.kind), d.reason);
    else
        outcome += QStringLiteral(" (%1)").arg(last["reason"].toString());
    if (abr_renewed_kbps)
        outcome += QStringLiteral(", stored %1 confirmed, age renewed").arg(abr_renewed_kbps);
    qCInfo(chiakiGui).noquote() << QStringLiteral("Adaptive bitrate [%1]: %2 s counted, loss %3% (%4 loss s, %5 episodes, "
                                                  "%6 rate-related, %7 severe), p95 %8 / peak %9 Mbps -> %10, next %11 (cap %12)")
        .arg(place).arg(d.n).arg(d.loss_pct * 100.0, 0, 'f', 2).arg(d.loss_s).arg(d.episodes).arg(d.rate_episodes)
        .arg(d.severe_s).arg(d.p95_mbps, 0, 'f', 1).arg(d.peak_mbps, 0, 'f', 1).arg(outcome).arg(next).arg(abr_cap_kbps);
}

void QmlBackend::psnSessionStart()
{
    startSession(true);
}

void QmlBackend::startSession(bool emit_session_changed)
{
    if (window)
        window->armVerbosePlaceboQuietWindow();

    applyStartupWindowSizing();
    if (emit_session_changed)
        prepareStartupPresentation(true);

    if (!auto_regist_running)
        setProgress(QStringLiteral("starting"));
    try {
        session->Start();
    } catch (const Exception &e) {
        if (window) {
            window->resetPlaceboQueue();
            window->requestOverlayUpdate();
        }
        teardownSession();
        qCWarning(chiakiGui).noquote() << "Failed to start Stream Session:" << e.what();
        const PlayerError why = PlayerErrorForStartFailure(e.GetKind());
        failConnect(why.text, true);
        setReconnecting(false);
        applyDiscoveryState();
        emit sessionChanged(nullptr);
        emit error(why.title, why.text);
        return;
    }
    session_started = true;

    if (emit_session_changed) {
        // A reconnect is complete once the new session is up. Emit while `reconnecting` is still true so
        // Main.qml keeps the existing StreamView (A12/E7), then clear the flag. Over PSN this attempt may still fail
        // and another one follow, so there the flag stays until the session is connected.
        emit sessionChanged(session);
        if (!psn_reconnect.IsActive())
            setReconnecting(false);
    }

    sleep_inhibit->inhibit();
    network_watch->start(session_info.duid.isEmpty() ? session_info.host : QString());
#ifdef Q_OS_WINDOWS
    // USB/Bluetooth gamepad input does not necessarily reset Windows idle timers.
    // Keep both the system and display awake until teardownSession() on this thread.
    if (!SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED))
        qCWarning(chiakiGui) << "Failed to inhibit Windows idle sleep and display timeout";
#endif
}

void QmlBackend::setupFramePacer(unsigned int stream_fps)
{
    frame_pacer.reset();
    // The pacer also helps without Smooth: over the internet frames arrive in clumps, and the
    // window keeps only the newest one, so a real game frame is thrown away (visible hitch).
    // Always on; only CHIAKI_EXP_PACING=0 in chiaki_exp.txt turns it off.
    // Smooth 30->60 always needs it.
    chiaki_exp_reload();
    const bool pacing_wanted = smooth_frames_wanted || settings->GetEffectiveFramePacing();
    qCInfo(chiakiGui) << "Frame pacing" << (pacing_wanted ? "on" : "off");
    if (pacing_wanted) {
        // Even on-screen cadence (see framepacer.h).
        QmlMainWindow *target = window;
        // The pacer has to know the rate at which it gets frames: 60 Hz with Smooth 30->60, otherwise the stream
        // rate. With the 60 Hz grid every other frame of a 30 fps stream would count as 16.7 ms late.
        const unsigned int pacer_fps = stream_fps;
        const int64_t pacer_grid_us = smooth_frames_wanted || pacer_fps == 0 ? 16667 : 1000000 / pacer_fps;
        qCInfo(chiakiGui) << "Frame pacing: jitter grid" << pacer_grid_us << "us";
        frame_pacer = std::make_unique<FramePacer>(
            [target](FramePacer::Item &item) {
                ChiakiFfmpegFrame f = item.frame;
                const int32_t lost = item.frames_lost;
                const qint64 delivery_us = static_cast<qint64>(chiaki_time_now_monotonic_us());
                QMetaObject::invokeMethod(target, [target, f, lost, delivery_us]() mutable {
                    target->presentStreamFrame(f, lost, delivery_us);
                });
            },
            [](FramePacer::Item &item) {
                if (item.frame.frame)
                    av_frame_free(&item.frame.frame);
            },
            16667, pacer_grid_us);
        frame_pacer->SetFixedHoldUs(settings->GetEffectivePacerHoldUs());
        if (smooth_frames_wanted)
            frame_pacer->SetMinHoldUs(4000);
    }
    // The window skips its own present throttle only while a pacer spaces the frames.
    if (window)
        window->setFramePacerActive(frame_pacer != nullptr);
}

void QmlBackend::createSession(const StreamSessionConnectInfo &connect_info)
{
    pending_recovered_frame.storeRelaxed(0);

    if (autoConnect()) {
        auto_connect_mac = {};
        emit autoConnectChanged();
    }

    if (session) {
        qCWarning(chiakiGui) << "Another session is already active";
        return;
    }

    session_info = connect_info;
    connect_canceled = false;
    fec_failures = 0;
    video_path_detail.clear();
    snapshotSessionStartSettings();
    // Reconnects / auto-retry pass the previous session's info back in. Its hw_device_ctx is a raw pointer owned
    // by the window (Vulkan or the bridge's D3D11 device); never inherit it: the decoder choice below assigns it
    // again (which also re-checks the D3D11 device for removal and honours Smooth / VPP / zero copy).
    session_info.hw_device_ctx = nullptr;
    {
        // LaunchSpec / congestion experiments, see lib/src/launchspec.c.
        static const char *const exp_keys[][2] = {
            {"min_bw", "CHIAKI_EXP_MIN_BW"}, {"rtt", "CHIAKI_EXP_RTT"}, {"bw_loss", "CHIAKI_EXP_BW_LOSS"},
            {"enc_profile", "CHIAKI_EXP_ENC_PROFILE"}, {"adaptive", "CHIAKI_EXP_ADAPTIVE"},
            {"cc_ms", "CHIAKI_EXP_CC_MS"}, {"min_fps", "CHIAKI_EXP_MIN_FPS"},
        };
        for (const auto &k : exp_keys) {
            const QString v = settings->GetExperiment(QString::fromLatin1(k[0])).trimmed();
            chiaki_exp_set(k[1], v.isEmpty() ? nullptr : v.toUtf8().constData());
            if (!v.isEmpty())
                qCInfo(chiakiGui) << "Stream experiment" << k[0] << "=" << v;
        }
    }
    {
        // Home / Away of this session (resolved once in StreamSessionConnectInfo) and adaptive bitrate start.
        abr_timer->stop();
        abr.reset();
        abr_active = false;
        abr_start_relogged = false;
        location_hint_watch = false;
        abr_location_remote = session_info.location_remote;
        const QString place = abr_location_remote ? QStringLiteral("Away") : QStringLiteral("Home");
        abr_location_line = QStringLiteral("[location] %1 (%2, mode %3)")
            .arg(place, session_info.location_reason.isEmpty() ? QStringLiteral("unknown") : session_info.location_reason,
                 Settings::LocationModeName(settings->GetLocationMode()));
        qCInfo(chiakiGui).noquote() << abr_location_line;
        settings->SetLastLocation(abr_location_remote ? QStringLiteral("away") : QStringLiteral("home"),
                                  QDateTime::currentDateTime());
        emit settings_qml->lastLocationChanged();

        // A copied connect info (reconnect) may carry last session's lowered request: start from the cap again.
        if (session_info.abr_cap_kbps)
            session_info.video_profile.bitrate = session_info.abr_cap_kbps;
        abr_cap_kbps = session_info.abr_cap_kbps;
        const bool on = abr_location_remote ? settings->GetAutoBitrateRemote() : settings->GetAutoBitrateLocal();
        QString detail;
        if (!on) {
            detail = QStringLiteral("off");
        } else if (abr_cap_kbps == 0) {
            detail = QStringLiteral("automatic bitrate, nothing to adapt");
        } else {
            const AbrState st = settings->GetAbrState(abr_location_remote);
            session_info.video_profile.bitrate = AbrStartKbps(abr_location_remote, abr_cap_kbps);
            if (!st.kbps) {
                detail = QStringLiteral("cap %1, nothing stored").arg(abr_cap_kbps);
            } else {
                const QString why = AbrStoredRejectReason(st.kbps, st.cap, st.codec, st.fps, st.time, abr_cap_kbps,
                    static_cast<int>(session_info.video_profile.codec), static_cast<int>(session_info.video_profile.max_fps),
                    QDateTime::currentDateTime());
                if (!why.isEmpty()) {
                    settings->ClearAbrState(abr_location_remote);
                    emit settings_qml->abrChanged();
                    detail = QStringLiteral("cap %1, stored value dropped (%2)").arg(abr_cap_kbps).arg(why);
                } else {
                    session_info.video_profile.bitrate = st.kbps;
                    detail = QStringLiteral("cap %1, stored %2 (%3, %4)").arg(abr_cap_kbps).arg(st.kbps)
                        .arg(st.time.date().toString(Qt::ISODate), st.reason);
                }
            }
        }
        abr_used_kbps = session_info.video_profile.bitrate;
        abr_start_line = QStringLiteral("Adaptive bitrate [%1]: %2 -> requesting %3").arg(place, detail).arg(abr_used_kbps);
        qCInfo(chiakiGui).noquote() << abr_start_line;
        abr_first_frame_pending.storeRelaxed(1);
    }
    window->setStreamMaxFPS(connect_info.video_profile.max_fps);
    disable_zero_copy = !settings->GetEffectiveUseZeroCopy();
    {
        QMutexLocker locker(&hw_transfer_state_mutex);
        logged_hw_transfer_formats.clear();
        logged_hw_transfer_failures.clear();
    }
    QStringList availableDecoders = settings_qml->availableDecoders();
    if (!session_info.hw_decoder.isEmpty()
        && session_info.hw_decoder != "auto"
        && session_info.hw_decoder != "none"
        && !availableDecoders.contains(session_info.hw_decoder)) {
        qCInfo(chiakiGui) << "Configured hw decoder" << session_info.hw_decoder
                          << "is not currently available, falling back to auto";
        session_info.hw_decoder = "auto";
    }
    bool use_opengl_renderer = window && window->runtimeRendererBackend() == static_cast<int>(RenderBackend::OpenGL);
    bool prefer_cuda = window && window->nvidiaCard() && availableDecoders.contains("cuda");
    auto fallbackVulkanDecoderForOpenGL = [&]() {
        if (!use_opengl_renderer || session_info.hw_decoder != "vulkan")
            return;

        bool fallbackApplied = false;
#if defined(Q_OS_LINUX)
        if (prefer_cuda)
        {
            qCInfo(chiakiGui) << "Renderer backend is OpenGL, falling back from vulkan decoder to cuda";
            session_info.hw_decoder = "cuda";
            fallbackApplied = true;
        }
        else
        if (availableDecoders.contains("vaapi"))
        {
            qCInfo(chiakiGui) << "Renderer backend is OpenGL, falling back from vulkan decoder to vaapi";
            session_info.hw_decoder = "vaapi";
            fallbackApplied = true;
        }
#elif defined(Q_OS_WIN)
        if (prefer_cuda)
        {
            qCInfo(chiakiGui) << "Renderer backend is OpenGL, falling back from vulkan decoder to cuda";
            session_info.hw_decoder = "cuda";
            fallbackApplied = true;
        }
        else
        if (availableDecoders.contains("d3d11va"))
        {
            qCInfo(chiakiGui) << "Renderer backend is OpenGL, falling back from vulkan decoder to d3d11va";
            session_info.hw_decoder = "d3d11va";
            fallbackApplied = true;
        }
#elif defined(Q_OS_MACOS)
        if (availableDecoders.contains("videotoolbox"))
        {
            qCInfo(chiakiGui) << "Renderer backend is OpenGL, falling back from vulkan decoder to videotoolbox";
            session_info.hw_decoder = "videotoolbox";
            fallbackApplied = true;
        }
#endif
        if (!fallbackApplied)
        {
            qCInfo(chiakiGui) << "Renderer backend is OpenGL, falling back from vulkan decoder to software decoder";
            session_info.hw_decoder.clear();
        }
    };
#ifdef Q_OS_WIN
    bool intel_auto_vulkan_decode = false;
    {
        // Intel driver post-processing (experiment, CHIAKI_EXP_INTEL_*) needs d3d11va frames. With it enabled,
        // "auto" picks d3d11va instead of vulkan.
        IntelVppConfig vpp_cfg;
        vpp_cfg.vsr_mode = static_cast<IntelVsrMode>(settings->GetEffectiveIntelVsrMode());
        vpp_cfg.denoise_percent = settings->GetEffectiveIntelDenoise();
        vpp_cfg.sharpen_percent = settings->GetEffectiveIntelSharpen();
        if (window && window->screen()) {
            const QSize px = window->screen()->size() * window->screen()->devicePixelRatio();
            vpp_cfg.display_width = px.width();
            vpp_cfg.display_height = px.height();
        }
        const bool vpp_wanted = vpp_cfg.vsr_mode != IntelVsrMode::Off || vpp_cfg.denoise_percent > 0 || vpp_cfg.sharpen_percent > 0;
        if (!vpp_wanted || !IntelVpp::IntelAdapterPresent()) {
            vpp_cfg.vsr_mode = IntelVsrMode::Off;
            vpp_cfg.denoise_percent = 0;
            vpp_cfg.sharpen_percent = 0;
        }
        intel_vpp->SetConfig(vpp_cfg);
        // Smooth 30 -> 60 works on d3d11va frames.
        smooth_frames_wanted = settings->GetEffectiveSmoothFrames();
        frame_interp->Reset();
        frame_interp->SetEnabled(smooth_frames_wanted);
        setupFramePacer(connect_info.video_profile.max_fps);
        if (smooth_frames_wanted && session_info.hw_decoder == "auto" && availableDecoders.contains("d3d11va")) {
            qCInfo(chiakiGui) << "Smooth 30->60 enabled, selecting d3d11va decoder";
            session_info.hw_decoder = "d3d11va";
        }
        // Intel Windows, decoder "auto": Direct3D 11 decode with the D3D11 -> Vulkan bridge (frames stay on the
        // GPU). Vulkan video decode lost the device on the first frame on 2026-12-04 (fixed then with
        // VK_EXT_host_image_copy) and again on an Intel laptop with v2.1.1 on 2026-12-21, so it is opt-in:
        // CHIAKI_VK_DECODE=1 in chiaki_exp.txt (or the environment), until it loses the device.
        // See Settings::IntelVulkanDecodeChoice. Only inside this guard: Smooth / VPP keep d3d11va anyway.
        if (intelRenderGpu() && !intel_vpp->Enabled() && session_info.hw_decoder == "auto"
            && availableDecoders.contains("d3d11va")) {
            QString reason;
            const bool use_vulkan_decode = Settings::IntelVulkanDecodeChoice(chiaki_exp_get("CHIAKI_VK_DECODE"),
                settings->GetIntelVkDecodeFailed(), &reason);
            if (use_vulkan_decode && !use_opengl_renderer && availableDecoders.contains("vulkan")) {
                qCInfo(chiakiGui) << "Intel GPU: Vulkan video decode (zero copy)," << reason;
                session_info.hw_decoder = "vulkan";
                intel_auto_vulkan_decode = true;
            } else {
                qCInfo(chiakiGui) << "Intel GPU: selecting d3d11va decoder," << reason;
                session_info.hw_decoder = "d3d11va";
            }
        }
        if (intel_vpp->Enabled() && session_info.hw_decoder == "auto" && availableDecoders.contains("d3d11va")) {
            qCInfo(chiakiGui).nospace() << "Intel VPP enabled (VSR mode " << static_cast<int>(vpp_cfg.vsr_mode)
                << ", denoise " << vpp_cfg.denoise_percent << "%, display " << vpp_cfg.display_width << "x"
                << vpp_cfg.display_height << "), selecting d3d11va decoder";
            session_info.hw_decoder = "d3d11va";
        }
    }
#else
    // Smooth 30 -> 60 (D3D11 compute) is Windows-only; the pacer runs everywhere.
    smooth_frames_wanted = false;
    setupFramePacer(connect_info.video_profile.max_fps);
#endif
    {
        // Leave the minimum at zero on Away so a congested link can run below the cap.
        // For a local PS5 this client asks for the
        // requested rate (measured +35 % real bitrate on a PS5 Pro, 2026-12-05). An explicit min_bw (stream
        // experiment setting, chiaki_exp.txt or the environment; re-read by setupFramePacer) wins. Not for
        // PS4, where it is untested.
        const bool explicit_setting = !settings->GetExperiment(QStringLiteral("min_bw")).trimmed().isEmpty();
        const char *file_or_env = chiaki_exp_get("CHIAKI_EXP_MIN_BW");
        const bool explicit_min_bw = explicit_setting || (file_or_env && *file_or_env);
        if (!explicit_min_bw && !session_info.location_remote && chiaki_target_is_ps5(session_info.target) && session_info.video_profile.bitrate > 0) {
            chiaki_exp_set("CHIAKI_EXP_MIN_BW", QByteArray::number(session_info.video_profile.bitrate).constData());
            qCInfo(chiakiGui) << "LaunchSpec minBandwidth" << session_info.video_profile.bitrate << "kbps (PS5 default)";
        }
    }
    if(session_info.hw_decoder == "auto")
    {
        session_info.hw_decoder = QString();
#if defined(Q_OS_LINUX)
        if(!use_opengl_renderer && availableDecoders.contains("vulkan"))
        {
            qCInfo(chiakiGui) << "Auto hw decoder selecting vulkan";
            session_info.hw_decoder = "vulkan";
        }
        else if(prefer_cuda)
        {
            qCInfo(chiakiGui) << "Auto hw decoder selecting cuda";
            session_info.hw_decoder = "cuda";
        }
        else if(availableDecoders.contains("vaapi"))
        {
            qCInfo(chiakiGui) << "Auto hw decoder selecting vaapi";
            session_info.hw_decoder = "vaapi";
        }
#elif defined(Q_OS_WIN)
        if(!use_opengl_renderer && availableDecoders.contains("vulkan"))
        {
            qCInfo(chiakiGui) << "Auto hw decoder selecting vulkan";
            session_info.hw_decoder = "vulkan";
        }
        else if(prefer_cuda)
        {
            qCInfo(chiakiGui) << "Auto hw decoder selecting cuda";
            session_info.hw_decoder = "cuda";
        }
        else if(availableDecoders.contains("d3d11va"))
        {
            qCInfo(chiakiGui) << "Auto hw decoder selecting d3d11va";
            session_info.hw_decoder = "d3d11va";
        }
#elif defined(Q_OS_MACOS)
        if(availableDecoders.contains("videotoolbox"))
        {
            qCInfo(chiakiGui) << "Auto hw decoder selecting videotoolbox";
            session_info.hw_decoder = "videotoolbox";
        }
#endif
    }
    fallbackVulkanDecoderForOpenGL();
#ifdef Q_OS_WIN
    // Vulkan video decode of multi-slice H.264 corrupts the process heap on the Intel Windows driver
    // (32.0.101.8860; access violation in igddxvacommon64.dll, then RtlFreeHeap / RtlAllocateHeap faults
    // in avcodec_send_packet; 2026-12-05). The PS5 sends H.264 with several slices per frame, so the
    // stream crashed within seconds to minutes. HEVC sessions on Vulkan ran clean and stay as they are.
    // Applies to "auto" and an explicit vulkan choice alike; CHIAKI_VK_DECODE_H264=1 (chiaki_exp.txt or
    // the environment) turns the guard off for testing a newer driver.
    if (session_info.hw_decoder == "vulkan" && !chiaki_codec_is_h265(session_info.video_profile.codec)
        && intelRenderGpu() && availableDecoders.contains("d3d11va")) {
        const char *vk_h264 = chiaki_exp_get("CHIAKI_VK_DECODE_H264");
        if (!(vk_h264 && vk_h264[0] == '1')) {
            qCInfo(chiakiGui) << "Intel GPU: H.264 stream, selecting d3d11va decoder instead of vulkan"
                              << "(Vulkan decode of multi-slice H.264 corrupts the heap on this driver)";
            session_info.hw_decoder = "d3d11va";
        }
    }
#endif
#ifdef Q_OS_WIN
    // Vulkan decode chosen by "auto" on Intel: a device loss can then fall back to d3d11va (handleVulkanDeviceLost).
    // Not when the user picked the vulkan decoder, which a fallback would not change.
    window->setIntelAutoVulkanDecode(intel_auto_vulkan_decode && session_info.hw_decoder == "vulkan");
#endif
    if (session_info.hw_decoder == "vulkan") {
        session_info.hw_device_ctx = window->vulkanHwDeviceCtx();
        if (!session_info.hw_device_ctx)
        {
            session_info.hw_decoder.clear();
            qCInfo(chiakiGui) << "vulkan video decoding not supported by your gpu driver, retrying other hw video decoders";
#if defined(Q_OS_LINUX)
            if(prefer_cuda)
            {
                qCInfo(chiakiGui) << "Falling back to cuda";
                session_info.hw_decoder = "cuda";
            }
            else if(availableDecoders.contains("vaapi"))
            {
                qCInfo(chiakiGui) << "Falling back to vaapi";
                session_info.hw_decoder = "vaapi";
            }
#elif defined(Q_OS_WIN)
            if(prefer_cuda)
            {
                qCInfo(chiakiGui) << "Falling back to cuda";
                session_info.hw_decoder = "cuda";
            }
            else if(availableDecoders.contains("d3d11va"))
            {
                qCInfo(chiakiGui) << "Falling back to d3d11va";
                session_info.hw_decoder = "d3d11va";
            }
#endif
        }
        if(session_info.hw_decoder.isEmpty())
            qCInfo(chiakiGui) << "Falling back to software decoder";
    }
#ifdef Q_OS_WIN
    {
        // D3D11 -> Vulkan zero-copy bridge (on with zero copy). CHIAKI_D3D11_VK_BRIDGE=0
        // (chiaki_exp.txt or the environment, also off/false/no) turns off only the bridge.
        const bool bridge_on = settings->GetEffectiveD3D11VkBridge();
        const bool wanted = bridge_on && !disable_zero_copy && !use_opengl_renderer;
        zc_off_reason = disable_zero_copy ? QStringLiteral("zero copy is turned off in the settings")
                      : !bridge_on ? QStringLiteral("D3D11->Vulkan bridge is off (CHIAKI_D3D11_VK_BRIDGE)")
                      : use_opengl_renderer ? QStringLiteral("OpenGL renderer") : QString();
        zc_bridge_wanted.storeRelaxed(wanted ? 1 : 0);
        // The decoder's D3D11 device on the Vulkan adapter so its frames can be shared. Smooth 30->60 and
        // Intel VPP keep the device the decoder creates itself, exactly as before.
        if (wanted && session_info.hw_decoder == "d3d11va" && !session_info.hw_device_ctx
            && !smooth_frames_wanted && !intel_vpp->Enabled())
            session_info.hw_device_ctx = window->d3d11HwDeviceCtx();
        zc_new_session.storeRelease(1);
    }
#endif
    active_decoder = session_info.hw_decoder.isEmpty() ? QStringLiteral("software") : session_info.hw_decoder;
    {
        // Decode / present path for the settings and stream panels: the plan until frames are counted
        video_path = {};
        video_path.decoder = session_info.hw_decoder;
        video_path.hdr = chiaki_codec_is_hdr(session_info.video_profile.codec);
        video_path.zero_copy = !disable_zero_copy;
#ifdef Q_OS_WIN
        video_path.smooth = smooth_frames_wanted;
        video_path.vpp = intel_vpp->Enabled();
        if (video_path.decoder == QLatin1String("d3d11va"))
            video_path.zero_copy = zc_bridge_wanted.loadRelaxed() && session_info.hw_device_ctx;
        video_path.cpu_reason = zc_off_reason;
#endif
        setLastVideoPipeline(VideoPathText(video_path));
    }
    stream_stats.clear();
    emit streamStatsChanged();

    try {
        session = new StreamSession(session_info, this);
    } catch (const Exception &e) {
        qCWarning(chiakiGui).noquote() << "Failed to initialize Stream Session:" << e.what();
        const PlayerError why = PlayerErrorForStartFailure(e.GetKind());
        if (reconnecting_session) {
            reconnectFailed(why.text);
        } else {
            failConnect(why.text, true);
        }
        emit error(why.title, why.text);
        return;
    }
    // 2 ms precise controller poll and [input] statistics while the session exists (teardownSession undoes it).
    ControllerManager::GetInstance()->SetStreamActive(true);
    if (updater)
        updater->setStreamActive(true);
    connect(session, &StreamSession::FecFailure, this, [this]() { fec_failures++; });

    connect(session, &StreamSession::FfmpegFrameAvailable, frame_thread->parent(), [this, use_opengl_renderer, path_counts = VideoPathState(), first_frame = true]() mutable {
        ChiakiFfmpegDecoder *decoder = session->GetFfmpegDecoder();
        if (!decoder) {
            qCCritical(chiakiGui) << "Session has no FFmpeg decoder";
            return;
        }
        int32_t frames_lost;
        ChiakiFfmpegFrame frame = chiaki_ffmpeg_decoder_pull_frame(decoder, &frames_lost);
        if (!frame.frame)
            return;
        logDecoderDeliveryStats(static_cast<qint64>(chiaki_time_now_monotonic_us()), frames_lost, frame.recovered);
        logDecoderFramePtsStats(static_cast<qint64>(chiaki_time_now_monotonic_us()), frame.pts, frame.duration);
        if (frame.recovered)
            pending_recovered_frame.storeRelaxed(1);
        if (abr_first_frame_pending.fetchAndStoreRelaxed(0) != 0)
            QMetaObject::invokeMethod(this, [this]() { abrFirstFrame(); }, Qt::QueuedConnection);

#ifdef Q_OS_WIN
        {
            // Register the frame thread with the Windows multimedia scheduler (MMCSS "Games"), as games do
            // for their render threads, so it is not delayed behind background work.
            static thread_local bool mmcss_done = false;
            if (!mmcss_done) {
                mmcss_done = true;
                DWORD task_index = 0;
                if (HANDLE h = AvSetMmThreadCharacteristicsW(L"Games", &task_index))
                    AvSetMmThreadPriority(h, AVRT_PRIORITY_HIGH);
            }
        }
#endif
        // Test-data capture, only with CHIAKI_FRAME_DUMP=1 in the environment: when <app data>/frame_dump.flag
        // exists, write the next 240 decoded frames as raw NV12 (with timestamps) to <app data>/frame_dump/, then
        // remove the flag. <app data> is the per-user QStandardPaths::AppLocalDataLocation.
        static const bool dump_enabled = qEnvironmentVariable("CHIAKI_FRAME_DUMP") == QLatin1String("1");
        static const QString dump_base = dump_enabled
            ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) : QString();
        if (dump_enabled && !dump_base.isEmpty()) {
            static thread_local int dump_left = 0, dump_index = 0;
            static thread_local qint64 dump_check_us = 0;
            static thread_local bool dump_stopped = false;
            const qint64 now_us = static_cast<qint64>(chiaki_time_now_monotonic_us());
            const QString flag = dump_base + QStringLiteral("/frame_dump.flag");
            const QString dump_dir = dump_base + QStringLiteral("/frame_dump");
            if (!dump_left && !dump_stopped && now_us - dump_check_us > 1000000) {
                dump_check_us = now_us;
                if (QFile::exists(flag)) {
                    if (!QFile::remove(flag)) {
                        // Would start again every second: stop for this run.
                        dump_stopped = true;
                        qCWarning(chiakiGui) << "[dump] could not remove" << flag << "- frame dump disabled for this run";
                    } else {
                        QDir().mkpath(dump_dir);
                        dump_left = 240;
                        dump_index = 0;
                        qCInfo(chiakiGui) << "[dump] capturing 240 frames to" << dump_dir;
                    }
                }
            }
            if (dump_left > 0 && frame.frame) {
                AVFrame *sw = av_frame_alloc();
                const AVFrame *src = frame.frame;
                bool ok = true;
                if (src->hw_frames_ctx) {
                    sw->format = AV_PIX_FMT_NV12;
                    ok = av_hwframe_transfer_data(sw, src, 0) >= 0;
                    src = sw;
                }
                if (ok && (src->format == AV_PIX_FMT_NV12 || src->format == AV_PIX_FMT_YUV420P)) {
                    QFile f(dump_dir + QStringLiteral("/frame_%1.nv12").arg(dump_index, 4, 10, QLatin1Char('0')));
                    if (f.open(QIODevice::WriteOnly)) {
                        const int w = src->width, h = src->height;
                        for (int y = 0; y < h; y++)
                            f.write(reinterpret_cast<const char *>(src->data[0] + static_cast<qint64>(y) * src->linesize[0]), w);
                        if (src->format == AV_PIX_FMT_NV12) {
                            for (int y = 0; y < h / 2; y++)
                                f.write(reinterpret_cast<const char *>(src->data[1] + static_cast<qint64>(y) * src->linesize[1]), w);
                        } else {
                            // planar 4:2:0 -> interleave to NV12
                            QByteArray row(w, 0);
                            for (int y = 0; y < h / 2; y++) {
                                for (int x = 0; x < w / 2; x++) {
                                    row[2 * x] = src->data[1][y * src->linesize[1] + x];
                                    row[2 * x + 1] = src->data[2][y * src->linesize[2] + x];
                                }
                                f.write(row);
                            }
                        }
                    }
                    QFile idx(dump_dir + QStringLiteral("/index.txt"));
                    if (idx.open(QIODevice::Append | QIODevice::Text))
                        idx.write(QStringLiteral("%1 %2 %3 %4\n").arg(dump_index).arg(src->width).arg(src->height).arg(now_us).toUtf8());
                    dump_index++;
                    dump_left--;
                    if (!dump_left)
                        qCInfo(chiakiGui) << "[dump] done";
                } else {
                    qCWarning(chiakiGui) << "[dump] could not read frame format" << src->format;
                    dump_left = 0;
                }
                av_frame_free(&sw);
            }
        }
        const qint64 prepare_begin_us = static_cast<qint64>(chiaki_time_now_monotonic_us());
        if (!prepareFrameForPresentation(frame, use_opengl_renderer))
        {
            av_frame_free(&frame.frame);
            return;
        }
        const qint64 prepare_end_us = static_cast<qint64>(chiaki_time_now_monotonic_us());
        {
            // Latency telemetry, frame thread only: 1 s windows for the stream overlay, logged every 5 s.
            static thread_local qint64 win_start_us = 0, sum_decode_us = 0, max_decode_us = 0, sum_prep_us = 0, max_prep_us = 0;
            static thread_local int n = 0, lost = 0, windows = 0;
            // Prepare time split by path: D3D11->Vulkan bridge frames vs all others (readback, Smooth, VPP...)
            static thread_local qint64 sum_zc_prep_us = 0, sum_other_prep_us = 0;
            static thread_local int n_zc = 0;
            if (!win_start_us || first_frame) {
                // The rest of the session before does not belong in the first second of this one
                win_start_us = prepare_end_us;
                sum_decode_us = max_decode_us = sum_prep_us = max_prep_us = sum_zc_prep_us = sum_other_prep_us = 0;
                n = lost = windows = n_zc = 0;
                first_frame = false;
            }
            const qint64 prep_us = prepare_end_us - prepare_begin_us;
            // Counted per session, unlike the statics above, so the last frames of the session before do not
            // decide the first video path text of this one.
            path_counts.frames++;
            if (D3D11VkBridge::IsTicket(frame.frame) || frame.frame->hw_frames_ctx)
                path_counts.gpu_frames++;
            if (frame_filter == FrameFilter::Smooth)
                path_counts.smooth_frames++;
            else if (frame_filter == FrameFilter::IntelVpp)
                path_counts.vpp_frames++;
            if (D3D11VkBridge::IsTicket(frame.frame)) {
                sum_zc_prep_us += prep_us;
                n_zc++;
            } else {
                sum_other_prep_us += prep_us;
            }
            sum_decode_us += frame.decode_latency_us;
            max_decode_us = qMax(max_decode_us, static_cast<qint64>(frame.decode_latency_us));
            sum_prep_us += prep_us;
            max_prep_us = qMax(max_prep_us, prep_us);
            lost += frames_lost;
            n++;
            if (prepare_end_us - win_start_us >= 1000000) {
                const double fps = n * 1e6 / (prepare_end_us - win_start_us);
                const double decode_avg = sum_decode_us / 1000.0 / n, prep_avg = sum_prep_us / 1000.0 / n;
                const double decode_max = max_decode_us / 1000.0, prep_max = max_prep_us / 1000.0;
                const bool log_now = (++windows % 5 == 0);
                QVariantMap stats;
                stats["fps"] = fps;
                stats["decodeMs"] = decode_avg;
                stats["decodeMaxMs"] = decode_max;
                stats["prepareMs"] = prep_avg;
                stats["prepareMaxMs"] = prep_max;
                stats["lost"] = lost;
                stats["n"] = n;
                stats["decoder"] = active_decoder;
#ifdef Q_OS_WIN
                {
                    static thread_local uint64_t last_interp = 0, last_frames = 0;
                    const FrameInterpStats fs = frame_interp->Stats();
                    // Picture filters off bypasses Smooth: not "on" then, so no overlay claims it.
                    const bool on = frame_interp->Enabled() && (!window || window->pictureFilters());
                    stats["smoothOn"] = on;
                    stats["smoothActive"] = on && fs.active;
                    const uint64_t df = fs.frames - last_frames, di = fs.interpolated - last_interp;
                    stats["smoothShare"] = df ? static_cast<double>(di) / df : 0.0;
                    stats["smoothGpuMs"] = frame_interp->LastGpuMs();
                    last_frames = fs.frames;
                    last_interp = fs.interpolated;
                }
                if (zc_bridge || n_zc) {
                    stats["zcFrames"] = n_zc;
                    stats["zcPrepMs"] = n_zc ? sum_zc_prep_us / 1000.0 / n_zc : 0.0;
                    stats["otherPrepMs"] = n > n_zc ? sum_other_prep_us / 1000.0 / (n - n_zc) : 0.0;
                    stats["zcNoSlot"] = zc_bridge ? static_cast<qulonglong>(zc_bridge->TakeNoSlotCount()) : 0ull;
                }
#endif
                stats["width"] = frame.frame->width;
                stats["height"] = frame.frame->height;
                QString cpu_reason;
#ifdef Q_OS_WIN
                cpu_reason = zc_cpu_reason;
#endif
                QMetaObject::invokeMethod(this, [this, stats, log_now, path_counts, cpu_reason]() mutable {
                    // Network numbers live on the main thread with the session object.
                    if (session) {
                        VideoPathState path = video_path;
                        path.frames = path_counts.frames;
                        path.gpu_frames = path_counts.gpu_frames;
                        path.smooth_frames = path_counts.smooth_frames;
                        path.vpp_frames = path_counts.vpp_frames;
                        if (!cpu_reason.isEmpty())
                            path.cpu_reason = cpu_reason;
                        setLastVideoPipeline(VideoPathText(path));
                        stats["mbps"] = session->GetMeasuredBitrate();
                        stats["packetLoss"] = session->GetAveragePacketLoss();
                        stats["rttMs"] = session->GetRttMs();
                    }
                    stats["requestedKbps"] = static_cast<int>(abr_used_kbps);
                    if (window)
                        stats["dropped"] = window->droppedFrames();
                    if (frame_pacer) {
                        int released = 0, drops = 0;
                        double hold = 0, target = 0;
                        frame_pacer->TakeStats(&released, &drops, &hold, &target);
                        stats["pacerHoldMs"] = hold;
                        stats["pacerTargetMs"] = target;
                        stats["pacerDrops"] = drops;
                    }
                    if (log_now)
                        qCInfo(chiakiGui).nospace() << "[latency] decoder=" << stats["decoder"].toString()
                            << " " << stats["width"].toInt() << "x" << stats["height"].toInt()
                            << " fps=" << QString::number(stats["fps"].toDouble(), 'f', 1)
                            << " decode_ms avg=" << QString::number(stats["decodeMs"].toDouble(), 'f', 2)
                            << " max=" << QString::number(stats["decodeMaxMs"].toDouble(), 'f', 2)
                            << " prepare_ms avg=" << QString::number(stats["prepareMs"].toDouble(), 'f', 2)
                            << " max=" << QString::number(stats["prepareMaxMs"].toDouble(), 'f', 2)
                            << " lost=" << stats["lost"].toInt()
                            << " mbps=" << QString::number(stats["mbps"].toDouble(), 'f', 1)
                            << " loss_pct=" << QString::number(stats["packetLoss"].toDouble() * 100.0, 'f', 2)
                            << " rtt_ms=" << QString::number(stats["rttMs"].toDouble(), 'f', 1)
                            << " dropped_per_s=" << stats["dropped"].toInt()
                            << (stats.contains("pacerHoldMs")
                                ? QStringLiteral(" pacer_hold_ms=%1 pacer_target_ms=%3 pacer_drops=%2")
                                    .arg(stats["pacerHoldMs"].toDouble(), 0, 'f', 1).arg(stats["pacerDrops"].toInt())
                                    .arg(stats["pacerTargetMs"].toDouble(), 0, 'f', 1)
                                : QString())
                            << (stats["smoothOn"].toBool()
                                ? QStringLiteral(" smooth interpolated_pct=%1 gpu_ms=%2")
                                    .arg(stats["smoothShare"].toDouble() * 100.0, 0, 'f', 0)
                                    .arg(stats["smoothGpuMs"].toDouble(), 0, 'f', 2)
                                : QString())
                            << (stats.contains("zcFrames")
                                ? QStringLiteral(" zerocopy_frames=%1/%2 prepare_ms bridge=%3 other=%4 no_free_slot=%5")
                                    .arg(stats["zcFrames"].toInt()).arg(stats["n"].toInt())
                                    .arg(stats["zcPrepMs"].toDouble(), 0, 'f', 2)
                                    .arg(stats["otherPrepMs"].toDouble(), 0, 'f', 2)
                                    .arg(stats["zcNoSlot"].toULongLong())
                                : QString());
                    {
                        // requested stream format of this session
                        const ChiakiConnectVideoProfile &vp = session_info.video_profile;
                        stats["codec"] = vp.codec == CHIAKI_CODEC_H265_HDR ? QStringLiteral("H.265 HDR")
                                       : (vp.codec == CHIAKI_CODEC_H265 ? QStringLiteral("H.265") : QStringLiteral("H.264"));
                        stats["hdr"] = vp.codec == CHIAKI_CODEC_H265_HDR;
                        stats["streamWidth"] = static_cast<int>(vp.width);
                        stats["streamHeight"] = static_cast<int>(vp.height);
                        stats["targetFps"] = static_cast<int>(vp.max_fps);
                        stats["fecFailures"] = fec_failures;
                    }
                    stream_stats = stats;
                    emit streamStatsChanged();
                });
                win_start_us = prepare_end_us;
                sum_decode_us = max_decode_us = sum_prep_us = max_prep_us = 0;
                sum_zc_prep_us = sum_other_prep_us = 0;
                n = lost = n_zc = 0;
                path_counts = {};
            }
        }
        if (prepare_end_us >= prepare_begin_us && prepare_end_us - prepare_begin_us >= 5000) {
            CHIAKI_NOISY_DEBUG().nospace()
                << "[decode] prepare_frame_us=" << (prepare_end_us - prepare_begin_us)
                << " pts=" << frame.pts;
        }

        if (pending_recovered_frame.fetchAndStoreRelaxed(0) != 0) {
            frame.recovered = true;
        }

        // Recovered frames too: sent directly, they would overtake an older frame that still waits in the pacer
        // and the picture would step back.
        QmlMainWindow *target_window = window;
        FramePacer::Deliver(frame_pacer.get(), {frame, frames_lost}, [target_window](FramePacer::Item &item) {
            const qint64 delivery_us = static_cast<qint64>(chiaki_time_now_monotonic_us());
            QMetaObject::invokeMethod(target_window, [target_window, frame = item.frame, frames_lost = item.frames_lost, delivery_us]() mutable {
                target_window->presentStreamFrame(frame, frames_lost, delivery_us);
            });
        });
    }, Qt::QueuedConnection); // queued also from the frame thread itself, so frames held by the decoder keep their order

    StreamSession *session_for_connections = session;
    connect(session, &StreamSession::SessionQuit, this, [this, session_for_connections](ChiakiQuitReason reason, const QString &reason_str) {
        if (session != session_for_connections)
            return;

        evaluateAutoBitrate();
        const bool was_connected = !session->IsConnecting();
        const bool psn_again = psn_reconnect.IsActive(); // this was an attempt to connect again, or the stream before it
        int psn_pause = PsnReconnect::GIVE_UP;
        if (!session_info.duid.isEmpty() && !auto_regist_running && !auto_regist_pending && !reconnect_pending)
            psn_pause = psn_again ? psn_reconnect.AttemptFailed(reason)
                                  : psn_reconnect.StreamEnded(reason, was_connected, chiaki_time_now_monotonic_ms());
        if (reconnect_pending) {
            // reconnectSession(): this quit is ours, no error dialog
            qCInfo(chiakiGui) << "Session stopped for reconnect";
        } else if (psn_pause != PsnReconnect::GIVE_UP) {
            qCWarning(chiakiGui).noquote() << (psn_again ? "Connecting again over PSN failed:" : "Stream over PSN lost, connecting again:")
                                           << chiaki_quit_reason_string(reason);
            if (!psn_again) {
                reconnect_info = connectInfoAgain();
                // As the player left them, and only in memory
                reconnect_info.start_mic_unmuted = !session->GetMuted();
                if (!session->GetLoginPIN().isEmpty())
                    reconnect_info.initial_login_pin = session->GetLoginPIN();
                setProgress(QStringLiteral("psnRefreshingToken"));
                setReconnecting(true);
            }
        } else if (chiaki_quit_reason_is_error(reason)) {
            // The player gets plain text; the technical reason is only in the log
            qCWarning(chiakiGui).noquote() << "Session quit:" << chiaki_quit_reason_string(reason)
                                           << "reason from the console:" << (reason_str.isEmpty() ? QStringLiteral("none") : reason_str);
            // What ended the stream for the player is the loss, not what the last attempt failed with
            const PlayerError why = PlayerErrorForQuit(
                psn_again && psn_reconnect.GetCause() == PsnReconnect::Cause::Lost ? CHIAKI_QUIT_REASON_STREAM_CONNECTION_LOST : reason,
                was_connected, auto_regist_pending);
            emit sessionError(why.title, why.text);
            if (reconnecting_session)
                reconnectFailed(why.text);
            else
                failConnect(why.text, true);
        } else if (auto_regist_pending) {
            // Linking ended without a result. A player who cancels has cleared this already.
            failConnect(PlayerErrorForQuit(CHIAKI_QUIT_REASON_PSN_REGIST_FAILED, false, true).text, true);
        } else if (psn_again) {
            reconnectFailed(QString()); // stopped, for example because the PC goes to sleep
        } else if (!auto_regist_running && !reconnecting_session) {
            resetProgress();
        }

        chiaki_log_mutex.lock();
        chiaki_log_ctx = nullptr;
        chiaki_log_mutex.unlock();
        pending_recovered_frame.storeRelaxed(0);
        {
            QMutexLocker locker(&hw_transfer_state_mutex);
            logged_hw_transfer_formats.clear();
            logged_hw_transfer_failures.clear();
        }

        teardownSession();
        auto_regist_running = false;
        emit sessionChanged(session);

        sleep_inhibit->release();
        applyDiscoveryState();
        if (psn_pause != PsnReconnect::GIVE_UP)
            continuePsnReconnect(psn_pause, QString());
        if (reconnect_pending) {
            reconnect_pending = false;
            // Give the console a moment to release the old session, then connect again with the new settings.
            const quint64 generation = connect_generation;
            QTimer::singleShot(reconnect_pause_ms, this, [this, generation]() {
                if (generation != connect_generation || !reconnecting_session)
                    return;
                if (session) {
                    reconnectFailed(tr("Another session started"));
                    return;
                }
                qCInfo(chiakiGui) << "Reconnecting to" << current_host_name;
                if (reconnect_info.duid.isEmpty())
                    createSession(reconnect_info);
                else
                    startPsnConnect(reconnect_info, current_host_id, current_host_name, false);
            });
        }
        // "Link and play": start the stream once the linked console can be resolved.
        if (!play_after_id.isEmpty())
            QTimer::singleShot(0, this, &QmlBackend::tryPlayAfter);
#ifdef Q_OS_WINDOWS
        qCInfo(chiakiGui) << "Checking sleep state: ";
        if(windows_wake_sleep->getWakeState() == WindowsWakeState::Awake)
            QTimer::singleShot(2000, this, &QmlBackend::resumeFromSleep);
        else
            windows_wake_sleep->setWakeState(WindowsWakeState::Sleeping);
#endif
    }, Qt::QueuedConnection); // also when emitted on this thread: teardownSession() disconnects the receivers after this one

    connect(session, &StreamSession::LoginPINRequested, this, [this, connect_info](bool incorrect) {
        if (!connect_info.initial_login_pin.isEmpty() && incorrect == false)
            session->SetLoginPIN(connect_info.initial_login_pin);
        else
            emit sessionPinDialogRequested();
    });

    connect(session, &StreamSession::DataHolepunchProgress, this, [this](bool finished) {
        if(finished)
        {
            setConnectState(PsnConnectState::DataConnectionFinished);
        }
        else
            setConnectState(PsnConnectState::DataConnectionStart);
    });

    connect(session, &StreamSession::NicknameReceived, this, &QmlBackend::checkNickname);

    connect(session, &StreamSession::AutoRegistSucceeded, this, &QmlBackend::finishAutoRegister);

    connect(session, &StreamSession::ConnectedChanged, this, [this, session_for_connections]() {
        if (session != session_for_connections)
            return;

        if (session_for_connections->IsConnected()) {
            if (!session_info.duid.isEmpty() && !auto_regist_running) {
                psn_reconnect.Connected(chiaki_time_now_monotonic_ms());
                setReconnecting(false);
            }
            applyDiscoveryState(); // off while streaming
            if (!auto_regist_running)
                resetProgress();
        }
    });
    chiaki_log_mutex.lock();
    chiaki_log_ctx = session->GetChiakiLog();
    chiaki_log_mutex.unlock();

    if(connect_info.duid.isEmpty())
    {
        if(!wakeup_nickname.isEmpty())
        {
            wakeup_start = true;
            wakeup_start_timer->start(WAKEUP_WAIT_SECONDS * 1000);
            wakeup_resend_timer->start();
            countdown_left = WAKEUP_WAIT_SECONDS;
            countdown_timer->start();
            setProgress(QStringLiteral("waitingForConsole"), {{"secondsLeft", countdown_left}});
            applyDiscoveryState(); // the wake waits for discovery to report the console ready
            emit wakeupStartInitiated();
            QTimer::singleShot(0, this, &QmlBackend::updateDiscoveryHosts);
        }
        else
        {
            startSession(true);
        }
    }
    else
    {
        applyDiscoveryState(); // off during the PSN connect. startPsnConnect showed the view
        if (session_info.auto_regist && !reconnecting_session)
            emit showPsnView();
        auto_regist_running = session_info.auto_regist;
        if(session_info.auto_regist)
            setConnectState(PsnConnectState::RegisteringConsole);
        else
            setConnectState(PsnConnectState::InitiatingConnection);
        emit psnConnect(session, session_info.duid, chiaki_target_is_ps5(session_info.target));
    }
}

bool QmlBackend::closeRequested()
{
    // Also during a first connect over PSN: there Stop() reaches nothing yet, and the next try would start anyway
    if (psn_reconnect.IsActive() || (session && !session_started && !session_info.duid.isEmpty())) {
        cancelConnect(); // back home, as when a stream is closed
        return false;
    }
    if (!session)
        return true;

    bool stop = true;
    if (session->IsConnected()) {
        switch (settings->GetDisconnectAction()) {
        case DisconnectAction::Ask:
            stop = false;
            emit sessionStopDialogRequested();
            break;
        case DisconnectAction::AlwaysSleep:
            session->GoToBed();
            break;
        default:
            break;
        }
    }

    if (stop)
        session->Stop();

    return false;
}

void QmlBackend::deleteHost(int index)
{
    auto server = displayServerAt(index);
    auto id = server.manual_host.GetID();
    if (!server.valid || (id < 0))
        return;
    settings->RemoveManualHost(id);
}

bool QmlBackend::deleteHostId(const QString &id)
{
    const DisplayServer server = displayServerById(id);
    if (!server.valid)
        return false;
    if (id.startsWith(QLatin1String("manual:"))) {
        qCInfo(chiakiGui) << "Removing manual console address" << server.manual_host.GetHost();
        settings->RemoveManualHost(server.manual_host.GetID());
        return true;
    }
    if (!server.registered || server.registered_host.GetServerMAC().GetValue() == 0)
        return false;
    const HostMAC mac = server.registered_host.GetServerMAC();
    qCInfo(chiakiGui) << "Removing registered console" << server.registered_host.GetServerNickname();
    for (const auto &manual_host : settings->GetManualHosts()) {
        if (manual_host.GetRegistered() && manual_host.GetMAC() == mac)
            settings->RemoveManualHost(manual_host.GetID());
    }
    settings->RemoveRegisteredHost(mac);
    updatePsnHosts(); // the PSN list only lists registered consoles
    emit hostsChanged();
    return true;
}

void QmlBackend::wakeUpHost(int index, QString nickname)
{
    auto server = displayServerAt(index);
    if (!server.valid)
        return;
    if (!server.registered)
        return;
    if (!nickname.isEmpty())
    {
        waking_sleeping_nicknames.append(nickname);
        QTimer::singleShot(WAKEUP_PSN_IGNORE_SECONDS * 1000, this, [this, nickname]{
            waking_sleeping_nicknames.removeOne(nickname);
            emit hostsChanged();
        });
    }
    const QString wake_host = server.GetHostAddr();
    const QByteArray wake_regist_key = server.registered_host.GetRPRegistKey();
    const bool wake_ps5 = server.IsPS5();
    QTimer::singleShot(0, this, [this, wake_host, wake_regist_key, wake_ps5]() {
        if(!sendWakeup(wake_host, wake_regist_key, wake_ps5))
            qCWarning(chiakiGui) << "Couldn't wakeup server";
    });
}

bool QmlBackend::wakeUpHostId(const QString &id)
{
    const DisplayServer server = displayServerById(id);
    if (!server.valid || !server.registered || server.psn_only || server.GetHostAddr().isEmpty())
        return false;
    const QString nickname = server.discovered ? server.discovery_host.host_name : QString();
    if (!nickname.isEmpty())
    {
        waking_sleeping_nicknames.append(nickname);
        QTimer::singleShot(WAKEUP_PSN_IGNORE_SECONDS * 1000, this, [this, nickname]{
            waking_sleeping_nicknames.removeOne(nickname);
            emit hostsChanged();
        });
    }
    qCInfo(chiakiGui) << "Waking" << (nickname.isEmpty() ? server.GetHostAddr() : nickname);
    if (!sendWakeup(server.GetHostAddr(), server.registered_host.GetRPRegistKey(), server.IsPS5())) {
        qCWarning(chiakiGui) << "Couldn't wakeup server";
        return false;
    }
    emit notice(QStringLiteral("info"), tr("Wake-up sent"),
                tr("%1 is starting. This can take up to half a minute.").arg(displayNameOf(server)), QString());
    return true;
}

void QmlBackend::setConsolePin(int index, QString console_pin)
{
    auto server = displayServerAt(index);
    if (!server.valid)
        return;
    server.registered_host.SetConsolePin(server.registered_host, std::move(console_pin));
    settings->AddRegisteredHost(server.registered_host);
}

bool QmlBackend::setConsolePinId(const QString &id, const QString &pin_in)
{
    const QString pin = pin_in.trimmed();
    if (!pin.isEmpty() && !QRegularExpression(QStringLiteral("^\\d{4}$")).match(pin).hasMatch())
        return false;
    DisplayServer server = displayServerById(id);
    if (!server.valid || !server.registered || server.registered_host.GetServerMAC().GetValue() == 0)
        return false;
    server.registered_host.SetConsolePin(server.registered_host, pin);
    settings->AddRegisteredHost(server.registered_host);
    return true;
}

void QmlBackend::addManualHost(int index, const QString &address)
{
    HostMAC hmac;
    QList<RegisteredHost> registered_hosts = settings->GetRegisteredHosts();
    bool registered = (index >= 0 && (index < registered_hosts.length()));
    if (registered)
        hmac = registered_hosts.at(index).GetServerMAC();
    ManualHost host(-1, address, registered, hmac);
    settings->SetManualHost(host);
}

QString QmlBackend::addManualHostAddress(const QString &address_in, const QString &mac_in)
{
    const QString address = address_in.trimmed();
    if (address.isEmpty())
        return QString();
    QString mac = mac_in.trimmed().remove(QLatin1Char(':')).remove(QLatin1Char('-'));
    if (mac.isEmpty())
        mac = probe_macs.value(address);
    HostMAC hmac;
    bool registered = false;
    if (!mac.isEmpty()) {
        const QByteArray bytes = QByteArray::fromHex(mac.toLatin1());
        if (bytes.size() == 6) {
            hmac = HostMAC(reinterpret_cast<const uint8_t *>(bytes.constData()));
            registered = settings->GetRegisteredHostRegistered(hmac);
        }
    }
    for (const auto &existing : settings->GetManualHosts()) {
        if (existing.GetHost().compare(address, Qt::CaseInsensitive) != 0)
            continue;
        if (registered && (!existing.GetRegistered() || existing.GetMAC() != hmac)) {
            ManualHost updated(existing.GetID(), address, true, hmac);
            settings->SetManualHost(updated);
        }
        return QStringLiteral("manual:%1").arg(existing.GetID());
    }
    ManualHost host(-1, address, registered, registered ? hmac : HostMAC());
    const int id = settings->SetManualHost(host);
    qCInfo(chiakiGui) << "Saved console address" << address << (registered ? "of a linked console" : "");
    return QStringLiteral("manual:%1").arg(id);
}

void QmlBackend::probeConsole(const QString &address)
{
    discovery_manager.Probe(address.trimmed(), 2500);
}

void QmlBackend::hideHost(const QString &mac_string, const QString &host_nickname)
{
    QByteArray mac_array = QByteArray::fromHex(mac_string.toUtf8());
    if (mac_array.size() != 6)
    {
        qCCritical(chiakiGui) << "Invalid host mac:" << mac_string.toUtf8();
        qCCritical(chiakiGui) << "Aborting hidden host creation because mac string couldn't be converted to a valid host mac!";
        qCCritical(chiakiGui) << "Received an array of unexpected size. Expected: 6 bytes, Received:" << mac_array.size() << "bytes";
        return;
    }
    HostMAC mac((const uint8_t *)mac_array.constData());
    HiddenHost hidden_host(mac, host_nickname);
    settings->AddHiddenHost(hidden_host);
    emit hostsChanged();
}

bool QmlBackend::hideHostId(const QString &id)
{
    const DisplayServer server = displayServerById(id);
    // Hidden consoles are keyed by MAC and only unregistered consoles found on the LAN can be hidden
    // (a registered console is unhidden automatically).
    if (!server.valid || !server.discovered || server.registered)
        return false;
    hideHost(server.discovery_host.GetHostMAC().ToString(), server.discovery_host.host_name);
    return true;
}

void QmlBackend::unhideHost(const QString &mac_string)
{
    // MACs can contain 00 bytes: check the decoded size, not strlen
    const QByteArray mac_array = QByteArray::fromHex(mac_string.toUtf8());
    if (mac_array.size() != 6)
    {
        qCCritical(chiakiGui) << "Aborting unhide because the mac string" << mac_string << "is not a valid host mac";
        return;
    }
    HostMAC mac(reinterpret_cast<const uint8_t *>(mac_array.constData()));
    settings->RemoveHiddenHost(mac);
    emit hostsChanged();
}

QVariantList QmlBackend::hiddenHosts() const
{
    QVariantList out;
    for (const auto &host : settings->GetHiddenHosts()) {
        QVariantMap m;
        m["name"] = host.GetNickname();
        m["mac"] = host.GetMAC().ToString();
        out.append(m);
    }
    return out;
}

// ---- Registration ---------------------------------------------------------------------------------------

bool QmlBackend::registerHost(const QString &host, const QString &psn_id, const QString &pin, const QString &cpin, bool broadcast, int target, const QJSValue &callback)
{
    ChiakiRegistInfo info = {};
    QByteArray hostb = host.toUtf8();
    info.host = hostb.constData();
    info.target = static_cast<ChiakiTarget>(target);
    info.broadcast = broadcast;
    info.pin = (uint32_t)pin.toULong();
    info.console_pin = (uint32_t)cpin.toULong();
    info.holepunch_info = nullptr;
    info.rudp = nullptr;
    QByteArray psn_idb;
    if (target == CHIAKI_TARGET_PS4_8) {
        psn_idb = psn_id.toUtf8();
        info.psn_online_id = psn_idb.constData();
    } else {
        QByteArray account_id = QByteArray::fromBase64(psn_id.toUtf8());
        if (account_id.size() != CHIAKI_PSN_ACCOUNT_ID_SIZE) {
            emit error(tr("Invalid Account-ID"), tr("The PSN Account-ID must be exactly %1 bytes encoded as base64.").arg(CHIAKI_PSN_ACCOUNT_ID_SIZE));
            return false;
        }
        info.psn_online_id = nullptr;
        memcpy(info.psn_account_id, account_id.constData(), CHIAKI_PSN_ACCOUNT_ID_SIZE);
    }
    return startRegist(info, host, broadcast, false, callback);
}

bool QmlBackend::startRegist(const ChiakiRegistInfo &info, const QString &address, bool broadcast, bool play_after, const QJSValue &callback)
{
    if (active_regist) {
        qCWarning(chiakiGui) << "A registration is already running";
        emit registrationFinished(false, QStringLiteral("other"), tr("Linking is already in progress."), QString());
        return false;
    }
    auto regist = new QmlRegist(info, settings->GetLogLevelMask(), this);
    active_regist = regist;
    regist_active = true;
    regist_reason.clear();
    regist_message.clear();
    regist_play_after = play_after;
    regist_broadcast = broadcast;
    regist_address = address;
    emit registrationActiveChanged();
    connect(regist, &QmlRegist::log, this, [this, callback](ChiakiLogLevel level, QString msg) {
        QJSValue cb = callback;
        const QString line = QString("[%1] %2").arg(chiaki_log_level_char(level)).arg(msg);
        if (cb.isCallable())
            cb.call({line, true, false});
        emit registrationLog(line);
        regist_reason = RegistReasonFromLog(regist_reason, msg);
        if (level == CHIAKI_LOG_ERROR)
            regist_message = msg;
    });
    connect(regist, &QmlRegist::failed, this, [this, callback, regist]() {
        QJSValue cb = callback;
        if (cb.isCallable())
            cb.call({QString(), false, true});
        regist_dialog_server = {};
        if (active_regist != regist)
            return;
        active_regist = nullptr;
        const QString reason = regist_reason.isEmpty() ? QStringLiteral("other") : regist_reason;
        QString message;
        if (reason == QLatin1String("wrongPin"))
            message = tr("Wrong code - check the 8 digits on the PS5 screen (a new code is shown every few minutes).");
        else if (reason == QLatin1String("notInLinkMode"))
            message = tr("The console did not answer. Keep Settings → System → Remote Play → Link Device open on the console while linking.");
        else if (reason == QLatin1String("unreachable"))
            message = regist_broadcast ? tr("No console answered on the local network.")
                    : settings->GetStreamerMode() ? tr("Could not reach the console.")
                                                  : tr("Could not reach the console at %1.").arg(regist_address);
        else if (reason == QLatin1String("psnFailed"))
            message = tr("The console rejected the PlayStation account. Sign in to PlayStation Network again and retry.");
        else if (reason == QLatin1String("inUse"))
            message = PlayerErrorForQuit(CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_IN_USE, false).text;
        else if (reason == QLatin1String("crashed"))
            message = PlayerErrorForQuit(CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_CRASH, false).text;
        else if (reason == QLatin1String("versionMismatch"))
            message = PlayerErrorForQuit(CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_VERSION_MISMATCH, false).text;
        else
            message = tr("Linking failed. Keep the Link Device screen open on the console, then try again with the code it shows.");
        if (reason == QLatin1String("other"))
            qCWarning(chiakiGui) << "Registration failed for an unclassified reason, last error:" << regist_message;
        finishRegistration(false, reason, message, QString());
    });
    connect(regist, &QmlRegist::canceled, this, [this, callback, regist]() {
        QJSValue cb = callback;
        if (cb.isCallable())
            cb.call({QStringLiteral("[I] Registration canceled"), false, true});
        regist_dialog_server = {};
        if (active_regist != regist)
            return;
        active_regist = nullptr;
        finishRegistration(false, QStringLiteral("canceled"), tr("Linking was cancelled."), QString());
    });
    connect(regist, &QmlRegist::success, this, [this, address, broadcast, callback, regist](const RegisteredHost &rhost) {
        QJSValue cb = callback;
        if (cb.isCallable())
            cb.call({QString(), true, true});
        const QString host_id = saveRegisteredHost(rhost, address, broadcast);
        if (active_regist != regist)
            return;
        active_regist = nullptr;
        const bool play_after = regist_play_after;
        current_host_name = rhost.GetServerNickname();
        finishRegistration(true, QString(), tr("Linked with %1.").arg(rhost.GetServerNickname()), host_id);
        if (play_after)
            startPlayAfter(host_id);
    });
    return true;
}

QString QmlBackend::saveRegisteredHost(const RegisteredHost &rhost, const QString &address, bool broadcast)
{
    settings->AddRegisteredHost(rhost);
    const HostMAC mac = rhost.GetServerMAC();
    const QString mac_id = hostIdForMac(mac);
    const DisplayServer dialog_server = regist_dialog_server;
    regist_dialog_server = {};
    // Broadcast ("Register New" without an address) never creates a manual entry (D5).
    if (broadcast || address.isEmpty() || address == QLatin1String("255.255.255.255"))
        return mac_id;
    // A console found on the LAN at this address needs no manual entry either (no duplicate cards).
    for (const auto &host : discovery_manager.GetHosts()) {
        if (host.host_addr == address)
            return mac_id;
    }
    ManualHost manual_host;
    if (dialog_server.valid && !dialog_server.discovered && dialog_server.manual_host.GetID() >= 0
        && dialog_server.manual_host.GetHost() == address)
        manual_host = dialog_server.manual_host;
    else {
        for (const auto &existing : settings->GetManualHosts()) {
            if (existing.GetHost().compare(address, Qt::CaseInsensitive) == 0) {
                manual_host = existing;
                break;
            }
        }
    }
    if (manual_host.GetHost().isEmpty())
        manual_host.SetHost(address);
    manual_host.Register(rhost);
    const int id = settings->SetManualHost(manual_host);
    return QStringLiteral("manual:%1").arg(id);
}

void QmlBackend::finishRegistration(bool ok, const QString &reason, const QString &message, const QString &host_id)
{
    qCInfo(chiakiGui).noquote() << "Registration finished:" << (ok ? "ok" : reason) << message;
    if (regist_active) {
        regist_active = false;
        emit registrationActiveChanged();
    }
    if (ok) {
        if (!regist_play_after)
            setProgress(QStringLiteral("registered"), {{"hostId", host_id}});
    } else if (reason == QLatin1String("canceled")) {
        resetProgress();
    } else if (connect_progress.value("phase").toString() == QLatin1String("registering")) {
        setProgress(QStringLiteral("failed"), {{"error", message}, {"canRetry", false}});
    }
    regist_play_after = false;
    emit registrationFinished(ok, reason, message, host_id);
}

void QmlBackend::registerWithPin(const QString &address_in, const QString &pin_in, const QString &consolePin, bool ps5, bool playAfter, int target)
{
    const QString address = address_in.trimmed();
    const QString pin = pin_in.trimmed().remove(QLatin1Char(' '));
    const QString cpin = consolePin.trimmed();
    if (address.isEmpty()) {
        emit registrationFinished(false, QStringLiteral("unreachable"), tr("Enter the console's address."), QString());
        return;
    }
    if (!QRegularExpression(QStringLiteral("^\\d{8}$")).match(pin).hasMatch()) {
        emit registrationFinished(false, QStringLiteral("wrongPin"), tr("The code has 8 digits."), QString());
        return;
    }
    if (!cpin.isEmpty() && !QRegularExpression(QStringLiteral("^\\d{4}$")).match(cpin).hasMatch()) {
        emit registrationFinished(false, QStringLiteral("other"), tr("The console login passcode has 4 digits."), QString());
        return;
    }
    const ChiakiTarget regist_target = target > 0 ? static_cast<ChiakiTarget>(target)
                                                  : (ps5 ? CHIAKI_TARGET_PS5_1 : CHIAKI_TARGET_PS4_10);
    ChiakiRegistInfo info = {};
    const QByteArray hostb = address.toUtf8();
    info.host = hostb.constData();
    info.target = regist_target;
    info.broadcast = address == QLatin1String("255.255.255.255");
    info.pin = pin.toUInt();
    info.console_pin = cpin.isEmpty() ? 0 : cpin.toUInt();
    info.holepunch_info = nullptr;
    info.rudp = nullptr;
    QByteArray online_idb;
    if (regist_target == CHIAKI_TARGET_PS4_8) {
        online_idb = settings->GetPsnOnlineId().toUtf8();
        if (online_idb.isEmpty()) {
            emit registrationFinished(false, QStringLiteral("noAccountId"),
                                      tr("This PS4 firmware needs the PSN online ID. Sign in to PlayStation Network first."), QString());
            return;
        }
        info.psn_online_id = online_idb.constData();
    } else {
        const QByteArray account_id = QByteArray::fromBase64(settings->GetPsnAccountId().toUtf8());
        if (account_id.size() != CHIAKI_PSN_ACCOUNT_ID_SIZE) {
            emit registrationFinished(false, QStringLiteral("noAccountId"),
                                      tr("Sign in to PlayStation Network first: the console is linked to your account."), QString());
            return;
        }
        info.psn_online_id = nullptr;
        memcpy(info.psn_account_id, account_id.constData(), CHIAKI_PSN_ACCOUNT_ID_SIZE);
    }
    // D5: the address decides where the console is saved (LAN console: no manual entry), not a stale dialog state.
    regist_dialog_server = {};
    QString name;
    for (const auto &host : discovery_manager.GetHosts()) {
        if (host.host_addr == address) {
            name = host.host_name;
            break;
        }
    }
    current_host_id.clear();
    current_host_name = info.broadcast ? tr("PlayStation console")
                                       : PlayerVisibleName(name, address, settings->GetStreamerMode());
    current_host_ps5 = chiaki_target_is_ps5(regist_target);
    setProgress(QStringLiteral("registering"), {{"playAfter", playAfter}, {"attempt", 1}, {"maxAttempts", 1}});
    qCInfo(chiakiGui) << "Linking" << (info.broadcast ? QStringLiteral("(broadcast)") : address) << "target" << static_cast<int>(regist_target);
    startRegist(info, address, info.broadcast, playAfter, QJSValue());
}

void QmlBackend::cancelRegistration()
{
    if (active_regist) {
        qCInfo(chiakiGui) << "Cancelling registration";
        active_regist->Stop(); // reports canceled(); nothing is saved
        return;
    }
    if (auto_regist_pending) {
        qCInfo(chiakiGui) << "Cancelling PSN link";
        auto_regist_play_after = false;
        play_after_id.clear();
        cancelConnect();
    }
}

void QmlBackend::autoRegister()
{
    const auto &server = regist_dialog_server;
    resume_session = false;
    if (session) {
        emit registrationFinished(false, QStringLiteral("other"), tr("Disconnect the running stream first."), QString());
        return;
    }
    connect_generation++;
    psn_auto_retries_left = 1;
    // Manual hosts have no discovery data; automatic registration for them is PS5 only.
    const ChiakiTarget regist_target = server.discovered ? server.discovery_host.target
                                     : (server.psn_only ? server.psn_host.GetTarget() : CHIAKI_TARGET_PS5_1);
    current_host_id = server.id;
    current_host_ps5 = chiaki_target_is_ps5(regist_target);
    current_host_name = displayNameOf(server);
    last_connect_id = QStringLiteral("link:") + server.duid;
    last_connect_route.clear();
    auto_regist_pending = true;
    setProgress(QStringLiteral("registering"), {{"playAfter", auto_regist_play_after}, {"attempt", 1}, {"maxAttempts", 1}});
    StreamSessionConnectInfo info(
            settings,
            regist_target,
            QString(),
            QString(),
            QByteArray(),
            QByteArray(),
            0,
            server.duid,
            true,
            false,
            false,
            false);
    startPsnConnect(info, server.id, current_host_name, true);
}

void QmlBackend::autoRegisterDuid(const QString &duid_in, bool playAfter)
{
    const QString duid = duid_in.trimmed().toLower();
    if (duid.isEmpty())
        return;
    // The LAN / manual entry for this device if there is one (finishAutoRegister checks PS4 names against it)
    regist_dialog_server = {};
    for (const auto &server : buildDisplayServers(nullptr)) {
        if (!server.registered && server.duid.compare(duid, Qt::CaseInsensitive) == 0) {
            regist_dialog_server = server;
            break;
        }
    }
    if (!regist_dialog_server.valid) {
        QString name;
        bool ps5 = true;
        for (const auto &v : std::as_const(psn_devices_raw)) {
            const QVariantMap d = v.toMap();
            if (d.value("duid").toString().compare(duid, Qt::CaseInsensitive) == 0) {
                name = d.value("name").toString();
                ps5 = d.value("ps5").toBool();
                break;
            }
        }
        DisplayServer server;
        server.valid = true;
        server.psn_only = true;
        server.psn_host = PsnHost(duid, name, ps5);
        server.duid = duid;
        server.id = QStringLiteral("psn:") + duid;
        regist_dialog_server = server;
    }
    auto_regist_play_after = playAfter;
    autoRegister();
}

void QmlBackend::finishAutoRegister(const ChiakiRegisteredHost &host)
{
    QString nickname(host.server_nickname);
    auto_regist_pending = false;
    if(!regist_dialog_server.IsPS5() && regist_dialog_server.discovered && regist_dialog_server.discovery_host.host_name != nickname)
    {
        const QString why = tr("Can't proceed...%1 is not your main PS4 console in PSN").arg(regist_dialog_server.discovery_host.host_name);
        emit error(tr("PS4 Console Not Main"), why);
        emit registrationFinished(false, QStringLiteral("psnFailed"), why, QString());
        auto_regist_play_after = false;
        return;
    }
    const RegisteredHost rhost(host);
    settings->AddRegisteredHost(rhost);
    const QString host_id = hostIdForMac(rhost.GetServerMAC());
    current_host_id = host_id;
    current_host_name = nickname;
    setConnectState(PsnConnectState::RegistrationFinished);
    updatePsnHosts();
    qCInfo(chiakiGui) << "Linked" << nickname << "via PSN" << (auto_regist_play_after ? ", starting the stream next" : "");
    emit registrationFinished(true, QString(), tr("Linked with %1.").arg(nickname), host_id);
    if (auto_regist_play_after) {
        auto_regist_play_after = false;
        // A11: the link session ends first, then the PSN list (or discovery) must know the console.
        startPlayAfter(host_id);
    }
}

void QmlBackend::startPlayAfter(const QString &host_id)
{
    play_after_id = host_id;
    play_after_psn_requested = false;
    play_after_timer->start(30000);
    setProgress(QStringLiteral("starting"), {{"hostId", host_id}, {"playAfter", true}});
    QTimer::singleShot(0, this, &QmlBackend::tryPlayAfter);
}

void QmlBackend::tryPlayAfter()
{
    if (play_after_id.isEmpty() || session || active_regist)
        return; // wait for the link session / registration to end
    const DisplayServer server = displayServerById(play_after_id);
    if (!server.CanPlay()) {
        // Over PSN the console appears after the device list refresh started by the link.
        if (!play_after_psn_requested && psnSignedIn()) {
            play_after_psn_requested = true;
            updatePsnHosts();
        }
        return;
    }
    if (waitsForPsnList(server) || waitsForSearch(server))
        return;
    if (server.psn_only && atHome(server))
        return; // the search starts again after a link over PSN, so the console itself answers in a moment
    const QString id = play_after_id;
    play_after_id.clear();
    play_after_timer->stop();
    qCInfo(chiakiGui) << "Console" << id << "is ready, starting the stream";
    connectToHostId(id);
    applyDiscoveryState();
}

#ifdef CHIAKI_HAVE_WEBENGINE
void QmlBackend::clearCookies(QQuickWebEngineProfile *profile)
{
    auto cookieStore = profile->cookieStore();
    cookieStore->deleteAllCookies();
}

void QmlBackend::setWebEngineHints(QQuickWebEngineProfile *profile)
{
    QDate starting_release_date(2025, 02, 18);
    QDate today = QDate::currentDate();
    auto daysSinceStart = starting_release_date.daysTo(today);
    qint64 versionsSinceStart = daysSinceStart / 28;
    qint64 release = 133 + versionsSinceStart;
    QString chrome_version = QString::number(release);
    auto userAgent = profile->httpUserAgent();
    userAgent = userAgent.replace(QRegularExpression(" \\bQtWebEngine[^ ]*\\b"), "");
    userAgent = userAgent.replace(QRegularExpression("\\bChrome[^ ]*\\b"), QString("Chrome/%1.0.0.0").arg(chrome_version));
#ifdef Q_OS_WINDOWS
    userAgent = userAgent.replace("Windows NT 6.2", "Windows NT 10.0");
    userAgent += QString(" Edg/%1.0.0.0").arg(chrome_version);
#endif
    profile->setHttpUserAgent(userAgent);
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    auto hints = profile->clientHints();
    hints->setFullVersion(QString("%1.0.0.0").arg(chrome_version));
    QMap<QString, QVariant> fullVersionList;
    fullVersionList.insert("Not A(Brand", "99.0.0.0");
#ifdef Q_OS_WINDOWS
    fullVersionList.insert("Microsoft Edge", QString("%1.0.0.0").arg(chrome_version));
#else
    fullVersionList.insert("Google Chrome", QString("%1.0.0.0").arg(chrome_version));
#endif
    fullVersionList.insert("Chromium", QString("%1.0.0.0").arg(chrome_version));
    hints->setFullVersionList(fullVersionList);
#endif
    request_interceptor = new SecUaRequestInterceptor(chrome_version);
    profile->setUrlRequestInterceptor(request_interceptor);
}
#endif

void QmlBackend::connectToHost(int index, QString nickname)
{
    const DisplayServer server = automaticServer(displayServerAt(index));
    if (!server.valid) {
        qCWarning(chiakiGui) << "connectToHost: no console at index" << index;
        return;
    }
    connectToServer(server, std::move(nickname));
}

void QmlBackend::connectToHostId(const QString &id)
{
    const DisplayServer card = displayServerById(id);
    if (!card.valid) {
        qCWarning(chiakiGui) << "connectToHostId: the console is not in the list";
        emit notice(QStringLiteral("error"), tr("Console not found"),
                    tr("That console is no longer in the list. Wait for the list to refresh and try again."), QString());
        return;
    }
    if (!session && (waitsForPsnList(card) || waitsForSearch(card))) {
        current_host_id = id;
        current_host_name = displayNameOf(card);
        current_host_ps5 = card.IsPS5();
        startPlayAfter(id);
        play_after_timer->start(PSN_LIST_WAIT_SECONDS * 1000);
        setProgress(QStringLiteral("psnRefreshingToken"));
        emit showPsnView();
        return;
    }
    const DisplayServer server = automaticServer(card);
    connectToServer(server, server.discovered ? server.discovery_host.host_name : QString());
}

bool QmlBackend::atHome(const DisplayServer &server) const
{
    return server.registered && discovery_manager.AnsweredBroadcast(server.registered_host.GetServerMAC());
}

QString QmlBackend::psnRoute(const QString &id) const
{
    if (!psnSignedIn())
        return QStringLiteral("signIn");
    return displayServerVia(id, QStringLiteral("psn")).valid ? QStringLiteral("ready") : QStringLiteral("missing");
}

static QString AddressKind(const QString &address)
{
    return Settings::RouteKind(address, Settings::RouteSource(address));
}

QmlBackend::DisplayServer QmlBackend::automaticServer(const DisplayServer &card) const
{
    if (!card.valid || !card.registered)
        return card;
    const bool at_home = atHome(card);
    if (card.psn_only || card.GetHostAddr().isEmpty()) {
        const DisplayServer again = at_home ? lastAddressServer(card) : DisplayServer();
        return again.valid ? again : card;
    }
    const QString kind = AddressKind(card.GetHostAddr());
    const bool answers = card.discovered || !discovery_manager.SearchSettled(); // or it may still answer
    if (Settings::AutomaticRoute(at_home, kind, answers, psnRoute(card.id), settings->GetUseTailscale()) != QLatin1String("psn"))
        return card;
    // A forwarded port that answers as well is as good as ever
    for (const auto &other : buildDisplayServers(nullptr)) {
        if (other.discovered && other.id == card.id && AddressKind(other.GetHostAddr()) != QLatin1String("tailscale"))
            return other;
    }
    DisplayServer server = displayServerVia(card.id, QStringLiteral("psn"));
    server.route.clear(); // not the player's choice: Try again decides anew
    return server;
}

QmlBackend::DisplayServer QmlBackend::lastAddressServer(const DisplayServer &card) const
{
    if (!card.registered || card.id != last_connect_id || last_connect_address.isEmpty())
        return {};
    DisplayServer again;
    again.valid = true;
    again.registered = true;
    again.registered_host = card.registered_host;
    again.manual_host = ManualHost(-1, last_connect_address, true, card.registered_host.GetServerMAC());
    again.id = card.id;
    return again;
}

// Play would go over PSN if the account has the console
bool QmlBackend::prefersPsn(const DisplayServer &card) const
{
    return card.valid && card.registered && !card.psn_only && psnSignedIn()
        && Settings::AutomaticRoute(atHome(card), AddressKind(card.GetHostAddr()), card.discovered, QStringLiteral("ready"),
                                    settings->GetUseTailscale()) == QLatin1String("psn");
}

// and whether it has it is not known yet
bool QmlBackend::waitsForPsnList(const DisplayServer &card) const
{
    return !psn_devices_updated_at.isValid() && (psn_devices_loading || psn_token_refreshing) && prefersPsn(card);
}

bool QmlBackend::waitsForSearch(const DisplayServer &card) const
{
    return card.valid && card.registered && !card.psn_only && !card.discovered && psnSignedIn() && !atHome(card)
        && discovery_manager.GetActive() && !discovery_manager.SearchSettled()
        && AddressKind(card.GetHostAddr()) == QLatin1String("lan");
}

QString QmlBackend::tailscaleHostId() const
{
    if (session || reconnecting_session || last_connect_id.isEmpty() || !last_connect_address.isEmpty())
        return QString();
    return displayServerVia(last_connect_id, QStringLiteral("tailscale")).valid ? last_connect_id : QString();
}

// The console with this id, reached over the chosen route; not valid when that route doesn't lead to it.
QmlBackend::DisplayServer QmlBackend::displayServerVia(const QString &id, const QString &route) const
{
    DisplayServer server = displayServerById(id);
    if (!server.valid || !server.registered)
        return {};
    if (route == QLatin1String("psn")) {
        if (!server.psn_only) {
            // The account knows the console by its name only.
            const QString name = !server.IsPS5() ? QStringLiteral("Main PS4 Console")
                : (server.discovered ? server.discovery_host.host_name : server.registered_host.GetServerNickname());
            if (!server.IsPS5() && settings->GetPS4RegisteredHostsRegistered() != 1)
                return {};
            // Two consoles with the same name: don't guess which one is meant.
            int linked = 0, devices = 0;
            for (const auto &host : settings->GetRegisteredHosts())
                linked += host.GetServerNickname() == name;
            for (const auto &device : psn_devices_raw)
                devices += device.toMap().value("name").toString() == name;
            if (linked > 1 || devices > 1)
                return {};
            int matches = 0;
            for (const auto &host : psn_hosts) {
                if (host.GetName() != name)
                    continue;
                matches++;
                server.psn_host = host;
            }
            if (matches != 1)
                return {};
            server.duid = server.psn_host.GetDuid();
            server.psn_only = true;
            server.discovered = false;
            server.discovery_host = {};
            server.manual_host = ManualHost();
        }
        server.route = route;
        return server;
    }
    if (route == QLatin1String("tailscale")) {
        // Only while the console answers this way
        if (atHome(server))
            return {};
        for (const auto &other : buildDisplayServers(nullptr)) {
            if (!other.discovered || !other.registered || other.registered_host.GetServerMAC() != server.registered_host.GetServerMAC()
                || AddressKind(other.GetHostAddr()) != QLatin1String("tailscale"))
                continue;
            server = other;
            server.route = route;
            return server;
        }
        return {};
    }
    if (server.psn_only || server.GetHostAddr().isEmpty()) {
        // The card is the PSN one: find a saved address of the same console, a Tailscale one first if it is wanted.
        const HostMAC mac = server.registered_host.GetServerMAC();
        DisplayServer found;
        if (mac.GetValue() != 0) {
            const auto servers = buildDisplayServers(nullptr);
            for (const auto &other : servers) {
                if (!other.registered || other.psn_only || other.registered_host.GetServerMAC() != mac)
                    continue;
                const bool preferred = (AddressKind(other.GetHostAddr()) == QLatin1String("tailscale")) == settings->GetUseTailscale();
                if (!found.valid || preferred)
                    found = other;
                if (preferred)
                    break;
            }
        }
        server = found;
    }
    server.route = route;
    return server;
}

static QString TailscaleApp()
{
#ifdef Q_OS_WINDOWS
    const QString path = qEnvironmentVariable("ProgramFiles") + QStringLiteral("/Tailscale/tailscale-ipn.exe");
    if (QFile::exists(path))
        return path;
#endif
    return QString();
}

QVariantMap QmlBackend::connectRoutes(const QString &id) const
{
    QVariantMap m{{"psn", QString()}, {"address", QString()}, {"tailscale", QString()}, {"useTailscale", settings->GetUseTailscale()}};
    const DisplayServer server = displayServerById(id);
    if (!server.valid || !server.registered)
        return m;
    m["psn"] = psnRoute(id);
    const DisplayServer direct = displayServerVia(id, QStringLiteral("address"));
    if (direct.valid && !direct.GetHostAddr().isEmpty())
    {
        const QString kind = AddressKind(direct.GetHostAddr());
        // A private address may belong to another network, unless the console answers there. At home with a Tailscale
        // route to the console Windows sends the stream through Tailscale, so that is not "local network" either.
        const bool saved = kind == QLatin1String("lan") ? !direct.discovered
            : kind == QLatin1String("tailscale") && direct.discovered && atHome(direct);
        m["address"] = saved ? QStringLiteral("saved") : kind;
    }
    bool on = false;
    const auto addresses = QNetworkInterface::allAddresses();
    for (const auto &address : addresses)
        on |= Settings::IsTailscaleAddress(address.toString());
    if (on)
        m["tailscale"] = QStringLiteral("on");
    else if (!TailscaleApp().isEmpty())
        m["tailscale"] = QStringLiteral("off");
    return m;
}

void QmlBackend::connectToHostVia(const QString &id, const QString &route)
{
    if (route.isEmpty()) {
        connectToHostId(id);
        return;
    }
    const DisplayServer server = displayServerVia(id, route);
    if (server.valid) {
        connectToServer(server, server.discovered ? server.discovery_host.host_name : QString());
        return;
    }
    const DisplayServer card = displayServerById(id);
    DisplayServer again = route != QLatin1String("psn") ? lastAddressServer(card) : DisplayServer();
    if (again.valid) {
        // Try again right after a lost stream
        again.route = route;
        connectToServer(again, QString());
        return;
    }
    const QString name = card.valid ? displayNameOf(card) : tr("The console");
    qCWarning(chiakiGui).noquote() << "connectToHostVia: no way to" << id << "over" << route;
    if (route == QLatin1String("psn"))
        emit notice(QStringLiteral("warning"), tr("Not available over PlayStation Network"),
                    tr("%1 was not found on your PlayStation account. Check that Remote Play is on and that the console "
                       "is signed in to the same account, then refresh the list and try again.").arg(name), QString());
    else
        emit notice(QStringLiteral("warning"), tr("No address for this console"),
                    tr("Add the address of %1 with Add console, then try again.").arg(name), QString());
}

void QmlBackend::openTailscale()
{
    const QString app = TailscaleApp();
    if (app.isEmpty() || !QProcess::startDetached(app, {})) {
        qCWarning(chiakiGui) << "Could not start Tailscale";
        emit notice(QStringLiteral("error"), tr("Could not open Tailscale"),
                    tr("Open it from the Start menu instead."), QString());
        return;
    }
    emit notice(QStringLiteral("info"), tr("Tailscale is starting"),
                tr("Click its icon next to the clock and choose Connect. Your console shows up here when it answers."), QString());
}

QString QmlBackend::displayNameOf(const DisplayServer &server) const
{
    QString name = server.discovered ? server.discovery_host.host_name : QString();
    if (name.isEmpty() && server.registered)
        name = server.registered_host.GetServerNickname();
    if (name.isEmpty() && server.psn_only)
        name = server.psn_host.GetName();
    return PlayerVisibleName(name, server.GetHostAddr(), settings->GetStreamerMode());
}

void QmlBackend::connectToServer(const DisplayServer &server, QString nickname)
{
    if (!server.valid)
        return;
    if (session || psn_reconnect.IsActive()) {
        qCWarning(chiakiGui) << "Another session is already active";
        emit notice(QStringLiteral("warning"), tr("A stream is already running"),
                    tr("Disconnect the current stream first."), QString());
        return;
    }
    connect_generation++;
    psn_auto_retries_left = 1;
    psn_reconnect_tries = 0;
    last_connect_id = server.id;
    last_connect_route = server.route;
    last_connect_address = server.psn_only ? QString() : server.GetHostAddr();
    current_host_id = server.id;
    current_host_ps5 = server.IsPS5();
    current_host_name = displayNameOf(server);
    qCInfo(chiakiGui).noquote() << "Connect to" << current_host_name << "(" + server.id + ")"
                                << (server.psn_only ? "via PSN" : server.GetHostAddr());
    if (server.registered && !server.psn_only && !server.discovered && server.GetHostAddr().isEmpty()) {
        // An offline linked console resolved from settings only (displayServerById): nothing to connect to.
        failConnect(tr("%1 was not found on the network or on your PlayStation account. Turn it on, or add its address.")
                    .arg(current_host_name), true);
        return;
    }
    window->setWindowAdjustable(false);

    if (!server.registered) {
        window->setWindowAdjustable(true);
        resetProgress();
        regist_dialog_server = server;
        emit registDialogRequested(server.GetHostAddr(), server.IsPS5(), server.duid);
        return;
    }

    setProgress(QStringLiteral("starting"), {{"attempt", 1}, {"maxAttempts", 1}});
    if (server.discovered && server.discovery_host.state == CHIAKI_DISCOVERY_HOST_STATE_STANDBY)
    {
        if (nickname.isEmpty())
            nickname = server.discovery_host.host_name;
        setProgress(QStringLiteral("waking"));
        const QString wake_host = server.GetHostAddr();
        const QByteArray wake_regist_key = server.registered_host.GetRPRegistKey();
        const bool wake_ps5 = server.IsPS5();
        if(!sendWakeup(wake_host, wake_regist_key, wake_ps5))
        {
            qCWarning(chiakiGui) << "Couldn't wakeup server";
            failConnect(tr("Could not send the wake-up signal to %1.").arg(current_host_name), true, QStringLiteral("retry"));
            return;
        }
        waking_sleeping_nicknames.append(nickname);
        QTimer::singleShot(WAKEUP_PSN_IGNORE_SECONDS * 1000, this, [this, nickname]{
            waking_sleeping_nicknames.removeOne(nickname);
            emit hostsChanged();
        });
        wakeup_nickname = nickname;
    }

    bool fullscreen = false, zoom = false, stretch = false;
    switch (settings->GetWindowType()) {
    case WindowType::Window:
        break;
    case WindowType::Fullscreen:
        fullscreen = true;
        break;
    case WindowType::Zoom:
        zoom = true;
        break;
    case WindowType::Stretch:
        stretch = true;
        break;
    default:
        break;
    }
    emit windowTypeUpdated(settings->GetWindowType());

    resume_session = false;
    if(server.duid.isEmpty())
    {
        QString host = server.GetHostAddr();
        StreamSessionConnectInfo info(
                settings,
                server.registered_host.GetTarget(),
                std::move(host),
                std::move(nickname),
                server.registered_host.GetRPRegistKey(),
                server.registered_host.GetRPKey(),
                server.registered_host.GetConsolePin(),
                server.duid,
                false,
                fullscreen,
                zoom,
                stretch);
        createSession(info);
    }
    else
    {
        StreamSessionConnectInfo info(
                settings,
                server.psn_host.GetTarget(),
                QString(),
                QString(),
                QByteArray(),
                QByteArray(),
                server.registered_host.GetConsolePin(),
                server.duid,
                false,
                fullscreen,
                zoom,
                stretch);
        startPsnConnect(info, server.id, current_host_name, false);
    }
}

void QmlBackend::continuePsnReconnect(int pause_ms, const QString &error)
{
    if (pause_ms == PsnReconnect::GIVE_UP) {
        reconnectFailed(error);
        return;
    }
    qCInfo(chiakiGui).noquote() << QStringLiteral("[psn_reconnect] try %1 of %2 in %3 ms%4").arg(psn_reconnect.GetTry())
                                       .arg(PsnReconnect::MAX_TRIES).arg(pause_ms)
                                       .arg(psn_reconnect.IsOffline() ? QStringLiteral(", no internet") : QString());
    setProgress(QStringLiteral("psnRefreshingToken"));
    const quint64 generation = connect_generation;
    QTimer::singleShot(pause_ms, this, [this, generation]() {
        if (generation == connect_generation && psn_reconnect.IsActive() && !session)
            startPsnConnect(reconnect_info, current_host_id, current_host_name, false);
    });
}

void QmlBackend::createPsnSession(StreamSessionConnectInfo info, int waited_ms)
{
    // A clean-up that hangs must not keep the player from playing until the app is restarted
    if (StreamSession::PsnCleanupRunning() && waited_ms < 30000) {
        if (!waited_ms && !reconnecting_session && !info.auto_regist)
            setProgress(QStringLiteral("psnLinking")); // not "starting", which ticks off every step before it
        const quint64 generation = connect_generation;
        QTimer::singleShot(250, this, [this, info, waited_ms, generation]() {
            if (generation == connect_generation && !session)
                createPsnSession(info, waited_ms + 250);
        });
        return;
    }
    // The connect info may be older than the sign-in, or have the log file of the session before
    info.psn_token = settings->GetPsnAuthToken();
    info.psn_account_id = settings->GetPsnAccountId();
    info.log_file = CreateLogFilename();
    createSession(info);
}

void QmlBackend::startPsnConnect(const StreamSessionConnectInfo &info_in, const QString &host_id, const QString &host_name, bool registering)
{
    current_host_id = host_id;
    current_host_name = host_name;
    const QString expiry_s = settings->GetPsnAuthTokenExpiry();
    const QString refresh = settings->GetPsnRefreshToken();
    if (expiry_s.isEmpty() || refresh.isEmpty() || settings->GetPsnAccountId().isEmpty()) {
        qCWarning(chiakiGui) << "No PSN sign-in, can't connect" << host_name << "over PSN";
        window->setWindowAdjustable(true);
        const QString why = registering
            ? tr("Sign in to PlayStation Network to link %1 without a code.").arg(host_name)
            : tr("Sign in to PlayStation Network to play %1 over the internet.").arg(host_name);
        if (reconnecting_session)
            reconnectFailed(QString()); // home, where the notice has the button to sign in
        failConnect(why, false, QStringLiteral("signIn"));
        return;
    }
    if (!registering && !reconnecting_session)
        emit showPsnView(); // from the start: the sign-in and the end of the connection before can take a while
    const QDateTime expiry = QDateTime::fromString(expiry_s, settings->GetTimeFormat());
    // give 1 minute buffer. After a loss the refresh also tells whether the internet is there.
    if (!psn_reconnect.IsActive() && QDateTime::currentDateTime().addSecs(60).secsTo(expiry) >= 1) {
        createPsnSession(info_in);
        return;
    }

    setProgress(QStringLiteral("psnRefreshingToken"));
    const quint64 generation = connect_generation;
    auto error_text = std::make_shared<QString>();
    auto unauthorized = std::make_shared<bool>(false);
    PSNToken *psnToken = new PSNToken(settings, this);
    connect(psnToken, &PSNToken::PSNTokenError, this, [error_text](const QString &error) { *error_text = error; });
    connect(psnToken, &PSNToken::UnauthorizedError, this, [unauthorized]() { *unauthorized = true; });
    connect(psnToken, &PSNToken::PSNTokenSuccess, this, [this, info_in, generation]() {
        qCInfo(chiakiGui) << "PSN Remote Connection Tokens Refreshed.";
        emit settings_qml->psnAuthTokenChanged();
        emit settings_qml->psnRefreshTokenChanged();
        emit settings_qml->psnAuthTokenExpiryChanged();
        emit psnTokenChanged();
        if (generation != connect_generation)
            return; // cancelled meanwhile
        psn_reconnect.InternetIsBack();
        createPsnSession(info_in);
    });
    connect(psnToken, &PSNToken::Finished, this, [this, psnToken, error_text, unauthorized, generation]() {
        psnToken->deleteLater();
        if (error_text->isEmpty() && !*unauthorized)
            return; // success, handled above
        qCWarning(chiakiGui) << "Could not refresh token. Automatic PSN Connection Unavailable!" << *error_text;
        if (*unauthorized)
            handlePsnCredsExpired();
        if (generation != connect_generation)
            return;
        if (!*unauthorized && psn_reconnect.IsActive()) {
            continuePsnReconnect(psn_reconnect.NoInternet(chiaki_time_now_monotonic_ms()),
                                 tr("There is no internet connection. Check the network, then connect again."));
            return;
        }
        window->setWindowAdjustable(true);
        const QString why = *unauthorized
            ? tr("Your PlayStation sign-in has expired. Sign in again to play over the internet.")
            : tr("Could not refresh the PlayStation sign-in: %1").arg(*error_text);
        if (reconnecting_session && !*unauthorized) {
            reconnectFailed(why);
            return;
        }
        if (reconnecting_session)
            reconnectFailed(QString()); // as above: trying again cannot work
        failConnect(why, !*unauthorized, *unauthorized ? QStringLiteral("signIn") : QStringLiteral("retry"));
    });
    psnToken->RefreshPsnToken(settings->GetPsnRefreshToken());
}

void QmlBackend::stopSession(bool sleep)
{
    if (psn_reconnect.IsActive()) {
        cancelConnect();
        return;
    }
    if (!session)
        return;

    if (!session_info.nickname.isEmpty())
    {
        waking_sleeping_nicknames.append(session_info.nickname);
        QTimer::singleShot(WAKEUP_PSN_IGNORE_SECONDS * 1000, [this]{
            waking_sleeping_nicknames.removeOne(session_info.nickname);
            emit hostsChanged();
        });
    }

    if (sleep)
        session->GoToBed();

    session->Stop();
}

void QmlBackend::sessionGoHome()
{
    if (!session)
        return;

    session->GoHome();
}

void QmlBackend::enterPin(const QString &pin)
{
    qCInfo(chiakiGui) << "Set login pin";
    if (session)
        session->SetLoginPIN(pin);
}

QUrl QmlBackend::psnLoginUrl() const
{
    size_t duid_size = CHIAKI_DUID_STR_SIZE;
    char duid[duid_size];
    chiaki_holepunch_generate_client_device_uid(duid, &duid_size);
    return QUrl(PSNAuth::LOGIN_URL + "duid=" + QString(duid) + "&");
}

bool QmlBackend::handlePsnLoginRedirect(const QUrl &url)
{
    if (!url.toString().startsWith(QString::fromStdString(PSNAuth::REDIRECT_PAGE)))
    {
        emit psnLoginAccountIdError(QString("Redirect URL invalid does not start with:\n") + QString::fromStdString(PSNAuth::REDIRECT_PAGE));
        return false;
    }

    const QString code = QUrlQuery(url).queryItemValue("code");
    if (code.isEmpty()) {
        qCWarning(chiakiGui) << "Invalid code from redirect url";
        emit psnLoginAccountIdError("Redirect URL invalid");
        return false;
    }
    PSNAccountID *psnId = new PSNAccountID(settings, this);
    connect(psnId, &PSNAccountID::AccountIDResponse, this, [this, psnId](const QString &accountId) {
        emit psnLoginAccountIdDone(accountId);
    });
    connect(psnId, &PSNAccountID::AccountIDResponse, this, &QmlBackend::updatePsnHosts);
    connect(psnId, &PSNAccountID::AccountIDResponse, this, [this]() {
        emit settings_qml->psnAuthTokenChanged();
        emit settings_qml->psnRefreshTokenChanged();
        emit settings_qml->psnAuthTokenExpiryChanged();
        emit settings_qml->psnAccountIdChanged();
        emit psnTokenChanged();
    });
    // AccountIDError(url, error): the url is never shown (the account info URL carries the access token)
    connect(psnId, &PSNAccountID::AccountIDError, this, [this](const QString &, const QString &error) {
        qCWarning(chiakiGui) << "Could not retrieve psn token or account Id!" << error;
        emit psnLoginAccountIdError(error);
    });
    connect(psnId, &PSNAccountID::Finished, psnId, &QObject::deleteLater);
    psnId->GetPsnAccountId(code);
    emit psnTokenChanged();
    return true;
}

void QmlBackend::stopAutoConnect()
{
    auto_connect_mac = {};
    if (psn_auto_connect_timer)
        psn_auto_connect_timer->stop();
    if(!wakeup_nickname.isEmpty())
    {
        wakeup_start_timer->stop();
        wakeup_resend_timer->stop();
        countdown_timer->stop();
        wakeup_nickname.clear();
        if(wakeup_start)
        {
            wakeup_start = false;
            teardownSession();
            if (window)
                window->setWindowAdjustable(true);
        }
    }
    const QString phase = connect_progress.value("phase").toString();
    if (phase == QLatin1String("waking") || phase == QLatin1String("waitingForConsole") || phase == QLatin1String("failed"))
        resetProgress();
    applyDiscoveryState();
    emit autoConnectChanged();
}

QmlBackend::DisplayServer QmlBackend::displayServerAt(int index) const
{
    // Same list and order as hosts(), so a QML model index always names the clicked card.
    if (index < 0)
        return {};
    const auto servers = buildDisplayServers(nullptr);
    if (index >= servers.size())
        return {};
    return servers.at(index);
}

bool QmlBackend::sendWakeup(const DisplayServer &server)
{
    if (!server.registered)
        return false;
    return sendWakeup(server.GetHostAddr(), server.registered_host.GetRPRegistKey(), server.IsPS5());
}

bool QmlBackend::sendWakeup(const QString &host, const QByteArray &regist_key, bool ps5)
{
    try {
        discovery_manager.SendWakeup(host, regist_key, ps5);
        return true;
    } catch (const Exception &e) {
        qCWarning(chiakiGui) << "Failed to send Wakeup packet:" << e.what();
        const PlayerError why = PlayerErrorForStartFailure(e.GetKind());
        emit error(why.title, why.text);
        return false;
    }
}

uint32_t QmlBackend::getStreamShortcut() const
{
	uint32_t stream_menu_shortcut1 = settings->GetStreamMenuShortcut1();
	if(stream_menu_shortcut1 > 0)
		stream_menu_shortcut1 = 1 << (stream_menu_shortcut1 - 1);
	uint32_t stream_menu_shortcut2 = settings->GetStreamMenuShortcut2();
	if(stream_menu_shortcut2 > 0)
		stream_menu_shortcut2 = 1 << (stream_menu_shortcut2 - 1);
	uint32_t stream_menu_shortcut3 = settings->GetStreamMenuShortcut3();
	if(stream_menu_shortcut3 > 0)
		stream_menu_shortcut3 = 1 << (stream_menu_shortcut3 - 1);
	uint32_t stream_menu_shortcut4 = settings->GetStreamMenuShortcut4();
	if(stream_menu_shortcut4 > 0)
		stream_menu_shortcut4 = 1 << (stream_menu_shortcut4 - 1);
    uint32_t shortcut = stream_menu_shortcut1 | stream_menu_shortcut2 | stream_menu_shortcut3 | stream_menu_shortcut4;
    return shortcut;
}

void QmlBackend::updateStreamShortcut()
{
    uint32_t shortcut = getStreamShortcut();
    for (const auto &controller : std::as_const(controllers)) {
       controller->setEscapeShortcut(shortcut);
    }
}

void QmlBackend::updateControllers()
{
    bool changed = false;
    QMap<QString,QString> controller_mappings = settings->GetControllerMappings();
    for (auto it = controllers.begin(); it != controllers.end();) {
        if (ControllerManager::GetInstance()->GetAvailableControllers().contains(it.key())) {
            it++;
            continue;
        }
        if(it.key() == controller_mapping_id)
        {
            controller_mapping_controller = nullptr;
            controllerMappingQuit();
        }
        QString vidpid = it.value()->GetVIDPID();
        QString guid = it.value()->GetGUID();
        it.value()->deleteLater();
        it = controllers.erase(it);
        changed = true;
    }
    uint32_t stream_shortcut = getStreamShortcut();
    for (auto id : ControllerManager::GetInstance()->GetAvailableControllers()) {
        if (controllers.contains(id))
            continue;
        auto controller = ControllerManager::GetInstance()->OpenController(id);
        if (!controller)
            continue;
        controllers[id] = new QmlController(controller, stream_shortcut ,window, this);
        QString vidpid = controller->GetVIDPIDString();
        QString guid = controller->GetGUIDString();
        QStringList existing_vidpid;
        if(controller_guids_to_update.contains(vidpid))
            existing_vidpid.append(controller_guids_to_update.value(vidpid));
        existing_vidpid.append(guid);
        controller_guids_to_update.insert(vidpid, existing_vidpid);
        // replace old guid with new vid/pid
        if(controller_mappings.contains(guid))
        {
            QString old_mapping = controller_mappings.value(guid);
            qsizetype guid_string_length = old_mapping.indexOf(",") + 1;
            old_mapping.remove(0, guid_string_length);
            settings->RemoveControllerMapping(guid);
            settings->SetControllerMapping(vidpid, old_mapping);
            qCInfo(chiakiGui) << "Migrated controller mapping from platform-specific GUID: " << guid << " to platform-agnostic VID/PID: " << vidpid;
        }
        controller_guids_to_update.insert(vidpid, existing_vidpid);
        connect(controller, &Controller::UpdatingControllerMapping, this, &QmlBackend::controllerMappingUpdate);
        connect(controller, &Controller::NewButtonMapping, this, &QmlBackend::controllerMappingChangeButton);
        connect(controller, &Controller::EdgeAppAction, this, &QmlBackend::handleEdgeAppAction, Qt::UniqueConnection);
        changed = true;
    }
    if (changed)
        emit controllersChanged();
}

bool QmlBackend::dualSenseEdgeConnected() const
{
    for (const QmlController *qc : std::as_const(controllers)) {
        if (qc && qc->isDualSenseEdge())
            return true;
    }
    return false;
}

QString QmlBackend::dualSenseEdgeStatus() const
{
    for (const QmlController *qc : std::as_const(controllers)) {
        if (!qc || !qc->isDualSenseEdge())
            continue;
        Controller *c = qc->rawController();
        if (!c)
            continue;
        QStringList parts;
        parts << QStringLiteral("DualSense Edge");
        parts << ((c->IsBluetoothDualSense() || c->IsWireless()) ? QStringLiteral("Bluetooth") : QStringLiteral("USB"));
        const QString battery = c->GetBatteryStatus();
        if (!battery.isEmpty() && battery != QLatin1String("USB"))
            parts << battery;
        return parts.join(QStringLiteral(" · "));
    }
    return QString();
}

void QmlBackend::syncDualSenseEdgeConfig()
{
    if (!settings)
        return;
    ControllerManager::GetInstance()->SetDualSenseEdgeConfig(settings->GetDualSenseEdgeConfig());
}

void QmlBackend::handleEdgeAppAction(int action)
{
    if (!session)
        return;
    noteInputSource(true);
    switch (static_cast<EdgePaddleAction>(action)) {
    case EdgePaddleAction::ToggleStreamMenu:
        if (window)
            emit window->menuRequested();
        break;
    case EdgePaddleAction::ToggleStats:
        if (window)
            emit window->statsCycleRequested();
        break;
    case EdgePaddleAction::TogglePictureFilters:
        if (settings_qml)
            settings_qml->setPictureFilters(!settings_qml->pictureFilters());
        break;
    default:
        break;
    }
}

void QmlBackend::setControllerMappingDefaultMapping(bool is_default_mapping)
{
    if(controller_mapping_default_mapping != is_default_mapping)
    {
        controller_mapping_default_mapping = is_default_mapping;
        emit controllerMappingDefaultMappingChanged();
    }
}

void QmlBackend::setControllerMappingAltered(bool altered)
{
    if(controller_mapping_altered != altered)
    {
        controller_mapping_altered = altered;
        emit controllerMappingAlteredChanged();
    }
}

void QmlBackend::setControllerMappingInProgress(bool is_in_progress)
{
    if(controller_mapping_in_progress != is_in_progress)
    {
        controller_mapping_in_progress = is_in_progress;
        emit controllerMappingInProgressChanged();
    }
}

void QmlBackend::setEnableAnalogStickMapping(bool enabled)
{
    if(enable_analog_stick_mapping != enabled)
    {
        if(controller_mapping_in_progress && controller_mapping_controller)
            controller_mapping_controller->EnableAnalogStickMapping(enabled);
        enable_analog_stick_mapping = enabled;
        emit enableAnalogStickMappingChanged();
    }
}

QVariantList QmlBackend::currentControllerMapping() const
{
    QVariantList out;
    if(!controller_mapping_in_progress)
        return out;
	QMap<int, QStringList> result =
	{
		{CHIAKI_CONTROLLER_BUTTON_CROSS     , controller_mapping_controller_mappings.contains("a") ? controller_mapping_controller_mappings.value("a") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_MOON      , controller_mapping_controller_mappings.contains("b") ? controller_mapping_controller_mappings.value("b") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_BOX       , controller_mapping_controller_mappings.contains("x") ? controller_mapping_controller_mappings.value("x") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_PYRAMID   , controller_mapping_controller_mappings.contains("y") ? controller_mapping_controller_mappings.value("y") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT , controller_mapping_controller_mappings.contains("dpleft") ? controller_mapping_controller_mappings.value("dpleft") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT, controller_mapping_controller_mappings.contains("dpright") ? controller_mapping_controller_mappings.value("dpright") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_UP   , controller_mapping_controller_mappings.contains("dpup") ? controller_mapping_controller_mappings.value("dpup") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN , controller_mapping_controller_mappings.contains("dpdown") ? controller_mapping_controller_mappings.value("dpdown") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_L1        , controller_mapping_controller_mappings.contains("leftshoulder") ? controller_mapping_controller_mappings.value("leftshoulder") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_R1        , controller_mapping_controller_mappings.contains("rightshoulder") ? controller_mapping_controller_mappings.value("rightshoulder") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_L3        , controller_mapping_controller_mappings.contains("leftstick") ? controller_mapping_controller_mappings.value("leftstick") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_R3        , controller_mapping_controller_mappings.contains("rightstick") ? controller_mapping_controller_mappings.value("rightstick") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_OPTIONS   , controller_mapping_controller_mappings.contains("start") ? controller_mapping_controller_mappings.value("start") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_SHARE     , controller_mapping_controller_mappings.contains("back") ? controller_mapping_controller_mappings.value("back") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_TOUCHPAD  , controller_mapping_controller_mappings.contains("touchpad") ? controller_mapping_controller_mappings.value("touchpad") : QStringList()},
		{CHIAKI_CONTROLLER_BUTTON_PS        , controller_mapping_controller_mappings.contains("guide") ? controller_mapping_controller_mappings.value("guide") : QStringList()},
		{CHIAKI_CONTROLLER_ANALOG_BUTTON_L2 , controller_mapping_controller_mappings.contains("lefttrigger") ? controller_mapping_controller_mappings.value("lefttrigger") : QStringList()},
		{CHIAKI_CONTROLLER_ANALOG_BUTTON_R2 , controller_mapping_controller_mappings.contains("righttrigger") ? controller_mapping_controller_mappings.value("righttrigger") : QStringList()},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X)   , controller_mapping_controller_mappings.contains("leftx") ? controller_mapping_controller_mappings.value("leftx") : QStringList()},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y)   , controller_mapping_controller_mappings.contains("lefty") ? controller_mapping_controller_mappings.value("lefty") : QStringList()},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X)  , controller_mapping_controller_mappings.contains("rightx") ? controller_mapping_controller_mappings.value("rightx") : QStringList()},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y)  , controller_mapping_controller_mappings.contains("righty") ? controller_mapping_controller_mappings.value("righty") : QStringList()},
        {static_cast<int>(ControllerButtonExt::MISC1)   ,      controller_mapping_controller_mappings.contains("misc1") ? controller_mapping_controller_mappings.value("misc1") : QStringList()},
	};

    for (auto it = result.cbegin(); it != result.cend(); ++it) {
        QVariantMap m;
        m["buttonName"] = Settings::GetChiakiControllerButtonName(it.key());
        m["buttonValue"] = it.key();
        m["physicalButton"] = it.value();
        out.append(m);
    }
    return out;
}

void QmlBackend::updateControllerMappings()
{
    if(SDL_WasInit(SDL_INIT_GAMECONTROLLER)==0)
        return;
    QMap<QString,QString> controller_mappings = settings->GetControllerMappings();
    QStringList mapping_vidpids = controller_mappings.keys();
    for(int i=0; i<mapping_vidpids.length(); i++)
    {
        QString vidpid = mapping_vidpids.at(i);
        if(!controller_guids_to_update.contains(vidpid))
            continue;
        QStringList guids_to_update = controller_guids_to_update.value(vidpid);
        for(int j=0; j<guids_to_update.length(); j++)
        {
            QString guid = guids_to_update.at(j);
            if(!controller_mapping_original_controller_mappings.contains(guid))
            {
                const SDL_JoystickGUID real_guid = SDL_JoystickGetGUIDFromString(guid.toUtf8().constData());
                const char *mapping = SDL_GameControllerMappingForGUID(real_guid);
                QString original_controller_mapping(mapping);
                SDL_free((char *)mapping);
                if(original_controller_mapping.isEmpty())
                {
                    qCWarning(chiakiGui) << "Error retrieving controller mapping of GUID " << guid << "with error: " << SDL_GetError();
                    return;
                }
                controller_mapping_original_controller_mappings.insert(guid, original_controller_mapping);
            }
            QString controller_mapping_to_add = controller_mappings.value(vidpid);
            controller_mapping_to_add.prepend(QString("%1,").arg(guid));
            int result = SDL_GameControllerAddMapping(controller_mapping_to_add.toUtf8().constData());
            switch(result)
            {
                case -1:
                    qCWarning(chiakiGui) << "Error setting controller mapping for guid: " << guid << " with error: " << SDL_GetError();
                    break;
                case 0:
                    qCInfo(chiakiGui) << "Updated controller mapping for guid: " << guid;
                    break;
                case 1:
                    qCInfo(chiakiGui) << "Added controller mapping for guid: " << guid;
                    break;
                default:
                    qCInfo(chiakiGui) << "Unidentified problem mapping for guid: " << guid;
                    break;
            }
        }
        controller_guids_to_update.remove(vidpid);
    }
}

void QmlBackend::creatingControllerMapping(bool creating_controller_mapping)
{
    ControllerManager::GetInstance()->creatingControllerMapping(creating_controller_mapping);
}

void QmlBackend::beginControllerMapping(bool reset_mapping)
{
    controller_mapping_reset_requested = reset_mapping;
    creatingControllerMapping(true);
}

void QmlBackend::controllerMappingChangeButton(QString button)
{
    if(!controller_mapping_in_progress || !controller_mapping_controller)
        return;
    emit controllerMappingButtonSelected(std::move(button));
}

void QmlBackend::updateButton(int chiaki_button, QString physical_button, int new_index)
{
	QMap<int, QString> button_map =
	{
		{CHIAKI_CONTROLLER_BUTTON_CROSS     , "a"},
		{CHIAKI_CONTROLLER_BUTTON_MOON      , "b"},
		{CHIAKI_CONTROLLER_BUTTON_BOX       , "x"},
		{CHIAKI_CONTROLLER_BUTTON_PYRAMID   , "y"},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT , "dpleft"},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT, "dpright"},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_UP   , "dpup"},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN , "dpdown"},
		{CHIAKI_CONTROLLER_BUTTON_L1        , "leftshoulder"},
		{CHIAKI_CONTROLLER_BUTTON_R1        , "rightshoulder"},
		{CHIAKI_CONTROLLER_BUTTON_L3        , "leftstick"},
		{CHIAKI_CONTROLLER_BUTTON_R3        , "rightstick"},
		{CHIAKI_CONTROLLER_BUTTON_OPTIONS   , "start"},
		{CHIAKI_CONTROLLER_BUTTON_SHARE     , "back"},
		{CHIAKI_CONTROLLER_BUTTON_TOUCHPAD  , "touchpad"},
		{CHIAKI_CONTROLLER_BUTTON_PS        , "guide"},
		{CHIAKI_CONTROLLER_ANALOG_BUTTON_L2 , "lefttrigger"},
		{CHIAKI_CONTROLLER_ANALOG_BUTTON_R2 , "righttrigger"},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X)   , "leftx"},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y)   , "lefty"},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X)  , "rightx"},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y)  , "righty"},
        {static_cast<int>(ControllerButtonExt::MISC1)   , "misc1"},
	};
    QString button = button_map.value(chiaki_button);
    QString old_mapping = controller_mapping_physical_button_mappings.contains(physical_button) ? controller_mapping_physical_button_mappings.value(physical_button) : QString();
    if(button == old_mapping)
        return;
    if(!old_mapping.isEmpty())
    {
        QStringList old_mapping_buttons = controller_mapping_controller_mappings.value(old_mapping);
        if(old_mapping_buttons.length() > 1)
        {
            old_mapping_buttons.removeOne(physical_button);
            controller_mapping_controller_mappings.insert(old_mapping, old_mapping_buttons);
        }
        else
            controller_mapping_controller_mappings.remove(old_mapping);
    }
    QStringList new_mapping_buttons = controller_mapping_controller_mappings.value(button);
    if(new_mapping_buttons.length() > new_index)
    {
        controller_mapping_physical_button_mappings.insert(new_mapping_buttons.at(new_index), QString());
        new_mapping_buttons.remove(new_index);
    }
    if(new_index == 0)
        new_mapping_buttons.prepend(physical_button);
    else
        new_mapping_buttons.append(physical_button);
    controller_mapping_controller_mappings.insert(button, new_mapping_buttons);
    controller_mapping_physical_button_mappings.insert(physical_button, button);
    if(controller_mapping_controller_mappings == controller_mapping_applied_controller_mappings)
        setControllerMappingAltered(false);
    else
        setControllerMappingAltered(true);
    emit currentControllerMappingChanged();
}

void QmlBackend::controllerMappingUpdate(Controller *controller)
{
    if(SDL_WasInit(SDL_INIT_GAMECONTROLLER)==0)
        return;
    if(controller_mapping_in_progress)
        return;
    controller_mapping_controller = controller;
    if(controller->IsSteamVirtual() && !controller_mapping_reset_requested)
    {
        controllerMappingQuit();
        emit controllerMappingSteamControllerSelected();
        return;
    }
    controller_mapping_id = controller->GetDeviceID();
    const char *mapping = SDL_GameControllerMapping(controller->GetController());
    QString original_controller_mapping(mapping);
    qCInfo(chiakiGui) << "Original controller mapping: " << original_controller_mapping;
    SDL_free((char *)mapping);
    if(original_controller_mapping.isEmpty())
    {
        qCWarning(chiakiGui) << "Error retrieving controller mapping " << SDL_GetError();
        controller_mapping_id = -1;
        controller_mapping_controller = nullptr;
        return;
    }
	QStringList mapping_results = original_controller_mapping.split(u',');
    if(mapping_results.length() < 2)
    {
        qCWarning(chiakiGui) << "Received invalid Mapping List";
        controller_mapping_id = -1;
        controller_mapping_controller = nullptr;
        return;
    }
	controller_mapping_controller_guid = mapping_results.takeFirst();
    controller_mapping_controller_vid_pid = controller_mapping_controller->GetVIDPIDString();
    if(!controller_mapping_original_controller_mappings.contains(controller_mapping_controller_guid))
    {
        setControllerMappingDefaultMapping(true);
        controller_mapping_original_controller_mappings.insert(controller_mapping_controller_guid, original_controller_mapping);
    }
    controller_mapping_controller->EnableAnalogStickMapping(enable_analog_stick_mapping);
	controller_mapping_controller_type = mapping_results.takeFirst();
    if(controller_mapping_controller_type == "*")
    {
        controller_mapping_controller_type = controller_mapping_controller->GetType();
        if(controller_mapping_controller_type.isEmpty())
            controller_mapping_controller_type = QString("Unidentified Controller");
    }
    for(int i=0; i<mapping_results.length(); i++)
    {
        QString individual_mapping = mapping_results.at(i);
        QStringList individual_mapping_list = individual_mapping.split(u':');
        if(individual_mapping_list.length() < 2)
            continue;
        QString key = individual_mapping_list.takeFirst();
        if(controller_mapping_controller_mappings.contains(key))
        {
            auto update_list = controller_mapping_controller_mappings.value(key);
            individual_mapping_list = update_list + individual_mapping_list;
        }
        controller_mapping_controller_mappings.insert(key, individual_mapping_list);
        // only add buttons to physical mapping list
        if(key != "crc" && key != "platform" && key != "type" && key != "hint" && !key.startsWith("sdk"))
        {
            for(int j = 0; j < individual_mapping_list.length(); j++)
                controller_mapping_physical_button_mappings.insert(individual_mapping_list[j], key);
        }
    }

    controller_mapping_applied_controller_mappings = controller_mapping_controller_mappings;
    emit currentControllerTypeChanged();
    emit currentControllerMappingChanged();
    setControllerMappingInProgress(true);
}

void QmlBackend::controllerMappingSelectButton()
{
    if(controller_mapping_in_progress && controller_mapping_controller)
        controller_mapping_controller->IsUpdatingMappingButton(true);
}

void QmlBackend::controllerMappingReset()
{
    if(!controller_mapping_original_controller_mappings.contains(controller_mapping_controller_guid) || SDL_WasInit(SDL_INIT_GAMECONTROLLER)==0 || !settings->GetControllerMappings().keys().contains(controller_mapping_controller_vid_pid))
    {
        controllerMappingQuit();
        return;
    }
    settings->RemoveControllerMapping(controller_mapping_controller_vid_pid);
    int result = SDL_GameControllerAddMapping(controller_mapping_original_controller_mappings.value(controller_mapping_controller_guid).toUtf8().constData());
    switch(result)
    {
        case -1:
            qCWarning(chiakiGui) << "Error setting controller mapping for guid: " << controller_mapping_controller_guid << " with error: " << SDL_GetError();
            break;
        case 0:
            qCInfo(chiakiGui) << "Updated controller mapping for guid: " << controller_mapping_controller_guid;
            break;
        case 1:
            qCInfo(chiakiGui) << "Added controller mapping for guid: " << controller_mapping_controller_guid;
            break;
        default:
            qCInfo(chiakiGui) << "Unidentified problem mapping for guid: " << controller_mapping_controller_guid;
            break;
    }
    controllerMappingQuit();
}

void QmlBackend::controllerMappingQuit()
{
    if(controller_mapping_in_progress && controller_mapping_controller)
        controller_mapping_controller->IsUpdatingMappingButton(false);
    else
        creatingControllerMapping(false);
    controller_mapping_reset_requested = false;
    setEnableAnalogStickMapping(false);
    controller_mapping_controller = nullptr;
    setControllerMappingDefaultMapping(false);
    setControllerMappingAltered(false);
    controller_mapping_id = -1;
    controller_mapping_controller_guid.clear();
    controller_mapping_controller_vid_pid.clear();
    controller_mapping_controller_type.clear();
    controller_mapping_controller_mappings.clear();
    controller_mapping_applied_controller_mappings.clear();
    controller_mapping_physical_button_mappings.clear();
    setControllerMappingInProgress(false);
    emit currentControllerTypeChanged();
    emit currentControllerMappingChanged();
}

void QmlBackend::controllerMappingButtonQuit()
{
    if(controller_mapping_in_progress && controller_mapping_controller)
        controller_mapping_controller->IsUpdatingMappingButton(false);
}

void QmlBackend::controllerMappingApply()
{
    QString new_controller_mapping = controller_mapping_controller_type;
    QMapIterator<QString, QStringList> i(controller_mapping_controller_mappings);
    while (i.hasNext()) {
        i.next();
        const auto &physical_buttons = i.value();
        for(int j = 0; j < physical_buttons.length(); j++)
            new_controller_mapping += "," + (i.key() + ":" + physical_buttons.at(j));
    }
    // if user actually reset to default manually, reset mapping, else add
    if(new_controller_mapping == controller_mapping_original_controller_mappings.value(controller_mapping_controller_guid))
    {
        settings->RemoveControllerMapping(controller_mapping_controller_vid_pid);
        int result = SDL_GameControllerAddMapping(controller_mapping_original_controller_mappings.value(controller_mapping_controller_guid).toUtf8().constData());
        switch(result)
        {
            case -1:
                qCWarning(chiakiGui) << "Error setting controller mapping for guid: " << controller_mapping_controller_guid << " with error: " << SDL_GetError();
                break;
            case 0:
                qCInfo(chiakiGui) << "Updated controller mapping for guid: " << controller_mapping_controller_guid;
                break;
            case 1:
                qCInfo(chiakiGui) << "Added controller mapping for guid: " << controller_mapping_controller_guid;
                break;
            default:
                qCInfo(chiakiGui) << "Unidentified problem mapping for guid: " << controller_mapping_controller_guid;
                break;
        }
    }
    else
    {
        QStringList existing_vidpid;
        if(controller_guids_to_update.contains(controller_mapping_controller_vid_pid))
            existing_vidpid.append(controller_guids_to_update.value(controller_mapping_controller_vid_pid));
        existing_vidpid.append(controller_mapping_controller_guid);
        controller_guids_to_update.insert(controller_mapping_controller_vid_pid, existing_vidpid);
        settings->SetControllerMapping(controller_mapping_controller_vid_pid, new_controller_mapping);
    }
}

void QmlBackend::updateDiscoveryHosts()
{
    // Wakeup console that we are currently connecting to
    for (const auto &host : discovery_manager.GetHosts()) {
        if (host.host_addr != session_info.host)
            continue;
        if (host.ps5 != chiaki_target_is_ps5(session_info.target))
            continue;
        if (!settings->GetRegisteredHostRegistered(host.GetHostMAC()))
            continue;
        auto registered = settings->GetRegisteredHost(host.GetHostMAC());
        if (registered.GetRPRegistKey() == session_info.regist_key) {
            if(wakeup_start && session && host.host_name == wakeup_nickname && host.state == CHIAKI_DISCOVERY_HOST_STATE_READY)
            {
                wakeup_nickname.clear();
                wakeup_start = false;
                wakeup_start_timer->stop();
                countdown_timer->stop();
                qCInfo(chiakiGui) << host.host_name << "is awake, starting the stream";
                startSession(true);
            }
            else if(host.state == CHIAKI_DISCOVERY_HOST_STATE_STANDBY && session && session->IsConnecting())
            {
                sendWakeup(host.host_addr, registered.GetRPRegistKey(), host.ps5);
                QString nickname = host.host_name;
                wakeup_nickname = nickname;
                waking_sleeping_nicknames.append(nickname);
                QTimer::singleShot(WAKEUP_PSN_IGNORE_SECONDS * 1000, [this, nickname]{
                    waking_sleeping_nicknames.removeOne(nickname);
                    emit hostsChanged();
                });
                break;
            }
        }
    }
    if (autoConnect()) {
        const int hosts_count = discovery_manager.GetHosts().count();
        for (int i = 0; i < hosts_count; ++i) {
            if (discovery_manager.GetHosts().at(i).GetHostMAC() != auto_connect_mac)
                continue;
            // Over Tailscale: the timer gives the home network and the list from PSN time to answer
            if (psn_auto_connect_timer->isActive() && prefersPsn(displayServerAt(i)))
                break;
            psn_auto_connect_timer->stop();
            connectToHost(i, discovery_manager.GetHosts().at(i).host_name);
            break;
        }
    }
    emit hostsChanged();
}

void QmlBackend::prepareStartupPresentation(bool present_warmup)
{
    if (!window)
        return;

    const auto &connect_info = session_info;
    if (present_warmup && connect_info.video_profile.width > 0 && connect_info.video_profile.height > 0)
        window->presentStartupWarmupFrame(connect_info.video_profile.width,
                                          connect_info.video_profile.height,
                                          connect_info.video_profile.codec == CHIAKI_CODEC_H265_HDR);
}

void QmlBackend::applyStartupWindowSizing()
{
    if (!window || reconnecting_session) // "Reconnect to apply" keeps the window as the player left it (A12)
        return;

    const auto &connect_info = session_info;
    if (window->windowState() == Qt::WindowFullScreen)
        return;

    const QSize stream_size(connect_info.video_profile.width, connect_info.video_profile.height);
    if(settings->GetWindowType() == WindowType::Window)
    {
        const QRect saved = settings->GetStreamGeometry();
        if(!saved.isEmpty() || !stream_size.isEmpty())
            window->showStreamWindow(saved.isEmpty() ? QRect(window->position(), stream_size) : saved);
    }
    else if(!stream_size.isEmpty())
        window->resize(stream_size);
}

#if CHIAKI_GUI_ENABLE_STEAM_SHORTCUT
QString QmlBackend::getExecutable() {
#if defined(Q_OS_LINUX)
    //Check for flatpak
    const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    QString flatpakId = env.value("FLATPAK_ID");
    QString appImagePath = env.value("APPIMAGE");
    if (!flatpakId.isEmpty()) {
        return QString("flatpak");
    }
    if (!appImagePath.isEmpty())
        return appImagePath;
#endif
    return QCoreApplication::applicationFilePath();
}

void QmlBackend::createSteamShortcut(QString shortcutName, QString launchOptions, const QJSValue &callback, QString steamDir)
{
    QJSValue cb = callback;
    QString controller_layout_workshop_id = "3049833406";
    QMap<QString, const QPixmap*> artwork;
    auto landscape = QPixmap(":/icons/steam_landscape.png");
    auto portrait = QPixmap(":/icons/steam_portrait.png");
    QImageReader reader;
    reader.setAllocationLimit(512);
    reader.setFileName(":/icons/steam_hero.png");
    auto hero = QPixmap::fromImageReader(&reader);
    auto icon = QPixmap(":/icons/steam_icon.png");
    auto logo = QPixmap(":/icons/steam_logo.png");
    artwork.insert("landscape", &landscape);
    artwork.insert("portrait", &portrait);
    artwork.insert("hero", &hero);
    artwork.insert("icon", &icon);
    artwork.insert("logo", &logo);
    
    auto infoLambda = [callback](const QString &infoMessage) {
        QJSValue icb = callback;
        if (icb.isCallable())
            icb.call({infoMessage, true, false});
    };

    auto errorLambda = [callback](const QString &errorMessage) {
        QJSValue icb = callback;
        if (icb.isCallable())
            icb.call({errorMessage, false, true});
    };
    SteamTools* steam_tools = new SteamTools(infoLambda, errorLambda, steamDir);
    bool steamExists = steam_tools->steamExists();
    if(!steamExists)
    {
        if (cb.isCallable())
            cb.call({QString("[E] Steam does not exist, cannot create Steam Shortcut"), false, true});
        delete steam_tools;
        return;
    }

    QString executable = getExecutable();
    if(executable == "flatpak")
    {
        const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        QString flatpakId = env.value("FLATPAK_ID");
        launchOptions.prepend(QString("run %1 ").arg(flatpakId));
    }
    SteamShortcutEntry newShortcut = steam_tools->buildShortcutEntry(std::move(shortcutName), std::move(executable), std::move(launchOptions), std::move(artwork));

    QVector<SteamShortcutEntry> shortcuts = steam_tools->parseShortcuts();
    bool found = false;
    for (auto& map : shortcuts) {
        if (map.getExe() == newShortcut.getExe() && map.getLaunchOptions() == newShortcut.getLaunchOptions()) {
            // Replace the entire map with the new one
            
            if (cb.isCallable())
                cb.call({QString("[I] Updating Steam entry"), true, false});
            map = newShortcut;
            found = true;
            break;  // Stop iterating once a match is found
        }
    }

   //If we didn't find it to update, let's add it to the end
    if (!found) {
        if (cb.isCallable())
            cb.call({QString("[I] Adding Steam entry ") + QString(newShortcut.getAppName().toStdString().c_str()), false, true});
        shortcuts.append(newShortcut);
    }
    steam_tools->updateShortcuts(std::move(shortcuts));
    steam_tools->updateControllerConfig(newShortcut.getAppName(), std::move(controller_layout_workshop_id));
    if (!found)
    {
        if (cb.isCallable())
            cb.call({QString("[I] Added Steam entry: ") + QString(newShortcut.getAppName().toStdString().c_str()), true, true});
    }
    else
    {
        if (cb.isCallable())
            cb.call({QString("[I] Updated Steam entry: ") + QString(newShortcut.getAppName().toStdString().c_str()), true, true});
    }
    delete steam_tools;
}
#endif

QString QmlBackend::openPsnLink()
{
    // One URL: the one that is opened is the one that is returned (and shown / copied by the caller).
    const QUrl url = psnLoginUrl();
    QDesktopServices::openUrl(url);
    return QString::fromUtf8(url.toEncoded());
}

bool QmlBackend::checkPsnRedirectURL(const QUrl &url) const
{
    return url.toString().startsWith(QString::fromStdString(PSNAuth::REDIRECT_PAGE));
}

void QmlBackend::initPsnAuth(const QUrl &url, const QJSValue &callback)
{
    const QJSValue cb = callback;
    if (!url.toString().startsWith(QString::fromStdString(PSNAuth::REDIRECT_PAGE)))
    {
        if (cb.isCallable())
            cb.call({QString("[E] Invalid URL: Please make sure you have copy and pasted the URL correctly."), false, true});
        return;
    }
    const QString code = QUrlQuery(url).queryItemValue("code");
    if (code.isEmpty())
    {
        if (cb.isCallable())
            cb.call({QString("[E] Invalid code from redirect url."), false, true});
        return;
    }
    PSNAccountID *psnId = new PSNAccountID(settings, this);
    connect(psnId, &PSNAccountID::AccountIDResponse, this, &QmlBackend::updatePsnHosts);
    // AccountIDError(url, error): the url is never shown (the account info URL carries the access token)
    connect(psnId, &PSNAccountID::AccountIDError, this, [cb](const QString &, const QString &error) {
        if (cb.isCallable())
            cb.call({QString("[E] ") + error, false, true});
    });
    connect(psnId, &PSNAccountID::AccountIDResponse, this, [this, cb]() {
        emit settings_qml->psnAuthTokenChanged();
        emit settings_qml->psnRefreshTokenChanged();
        emit settings_qml->psnAuthTokenExpiryChanged();
        emit settings_qml->psnAccountIdChanged();
        emit psnTokenChanged();
        if (cb.isCallable())
            cb.call({QString("[I] PSN Remote Connection Tokens Generated."), true, true});
    });
    connect(psnId, &PSNAccountID::Finished, psnId, &QObject::deleteLater);
    psnId->GetPsnAccountId(code);
    emit psnTokenChanged();
}

void QmlBackend::refreshAuth(bool from_ui)
{
    auto error_text = std::make_shared<QString>();
    auto unauthorized = std::make_shared<bool>(false);
    auto ok = std::make_shared<bool>(false);
    PSNToken *psnToken = new PSNToken(settings, this);
    psn_token_refreshing = true;
    connect(psnToken, &PSNToken::PSNTokenError, this, [error_text](const QString &error) { *error_text = error; });
    connect(psnToken, &PSNToken::UnauthorizedError, this, [unauthorized]() { *unauthorized = true; });
    connect(psnToken, &PSNToken::PSNTokenSuccess, this, [ok]() { *ok = true; });
    connect(psnToken, &PSNToken::Finished, this, [this, psnToken, error_text, unauthorized, ok, from_ui]() {
        psnToken->deleteLater();
        psn_token_refreshing = false;
        if (*ok) {
            qCInfo(chiakiGui) << "PSN Remote Connection Tokens Refreshed.";
            emit settings_qml->psnAuthTokenChanged();
            emit settings_qml->psnRefreshTokenChanged();
            emit settings_qml->psnAuthTokenExpiryChanged();
            emit psnTokenChanged();
            updatePsnHosts();
            if (from_ui)
                emit notice(QStringLiteral("success"), tr("PlayStation sign-in refreshed"),
                            tr("The console list is being updated."), QString());
            return;
        }
        qCWarning(chiakiGui) << "Could not refresh token. Automatic PSN Connection Unavailable!" << *error_text;
        QTimer::singleShot(0, this, &QmlBackend::tryPlayAfter); // it may wait for the list
        if (*unauthorized) {
            handlePsnCredsExpired(); // shows its own notice
            return;
        }
        retryPsnList();
        if (from_ui)
            emit notice(QStringLiteral("error"), tr("Could not refresh the PlayStation sign-in"),
                        error_text->isEmpty() ? tr("No answer from PlayStation Network - try again.") : *error_text,
                        QString());
    });
    psnToken->RefreshPsnToken(settings->GetPsnRefreshToken());
}

void QmlBackend::updatePsnHosts()
{
    if (updating_psn_hosts)
    {
        // run again when the running fetch is done (the token or the registered consoles may have changed)
        psn_hosts_refresh_again = true;
        return;
    }
    // Everything the worker needs is read here, on the GUI thread (Settings is not thread-safe).
    const QString psn_token = settings->GetPsnAuthToken();
    if (psn_token.isEmpty())
    {
        if (psn_devices_loading) {
            psn_devices_loading = false;
            emit psnDevicesChanged();
        }
        return;
    }
    QSet<QString> registered_nicknames;
    size_t ps4_registered = 0;
    for (const auto &host : settings->GetRegisteredHosts()) {
        registered_nicknames.insert(host.GetServerNickname());
        if (!chiaki_target_is_ps5(host.GetTarget()))
            ps4_registered++;
    }
    const uint32_t log_mask = settings->GetLogLevelMask();
    updating_psn_hosts = true;
    psn_devices_loading = true;
    emit psnDevicesChanged();
    psn_hosts_watcher.setFuture(QtConcurrent::run(&QmlBackend::fetchPsnHosts, this, psn_token,
                                                  registered_nicknames, ps4_registered, log_mask));
}

// Worker thread: must not touch members or settings.
QmlBackend::PsnHostsResult QmlBackend::fetchPsnHosts(QString psn_token, QSet<QString> registered_nicknames,
                                                     size_t ps4_registered, uint32_t log_mask)
{
    PsnHostsResult result;
    ChiakiHolepunchDeviceInfo *device_info_ps5 = nullptr;
    size_t num_devices_ps5 = 0;
    ChiakiLog backend_log;
    chiaki_log_init(&backend_log, log_mask, sanitizedLogCb, nullptr);
    const QByteArray token = psn_token.toUtf8();
    bool ok = false;
    for (int i = 0; i < PSN_DEVICES_TRIES; i++)
    {
        ChiakiErrorCode err = chiaki_holepunch_list_devices(token.constData(), CHIAKI_HOLEPUNCH_CONSOLE_TYPE_PS5, &device_info_ps5, &num_devices_ps5, &backend_log);
        if (err == CHIAKI_ERR_SUCCESS)
        {
            ok = true;
            break;
        }
        num_devices_ps5 = 0;
        if (PSN_DEVICES_TRIES - i > 1)
            qCWarning(chiakiGui) << "Failed to get PS5 devices trying again";
        else
            qCWarning(chiakiGui) << "Failed to get PS5 devices after max tries: " << PSN_DEVICES_TRIES;
    }
    for (size_t i = 0; i < num_devices_ps5; i++)
    {
        const ChiakiHolepunchDeviceInfo &dev = device_info_ps5[i];
        const QByteArray duid_bytes(reinterpret_cast<const char*>(dev.device_uid), sizeof(dev.device_uid));
        const QString duid = QString(duid_bytes.toHex());
        const QString name = QString::fromUtf8(dev.device_name, static_cast<int>(strnlen(dev.device_name, sizeof(dev.device_name))));
        QVariantMap d;
        d["duid"] = duid;
        d["name"] = name;
        d["ps5"] = true;
        d["remotePlayEnabled"] = dev.remoteplay_enabled;
        result.devices.append(d);
        // only devices with remote play enabled can be played or linked
        if (!dev.remoteplay_enabled)
            continue;
        PsnHost psn_host(duid, name, true);
        if (!result.nickname_hosts.contains(name))
            result.nickname_hosts.insert(name, psn_host);
        if (!result.hosts.contains(duid) && registered_nicknames.contains(name))
            result.hosts.insert(duid, psn_host);
    }
    const QByteArray ps4_duid_bytes(32, 'A');
    const QString ps4_duid = QString(ps4_duid_bytes.toHex());
    const QString ps4_name = QString("Main PS4 Console");
    PsnHost ps4_host(ps4_duid, ps4_name, false);
    if (!result.nickname_hosts.contains(ps4_name))
        result.nickname_hosts.insert(ps4_name, ps4_host);
    if (!result.hosts.contains(ps4_duid) && ps4_registered > 0)
        result.hosts.insert(ps4_duid, ps4_host);
    if (device_info_ps5)
        chiaki_holepunch_free_device_list(&device_info_ps5);
    result.ok = ok;
    return result;
}

void QmlBackend::applyPsnHostsResult(const PsnHostsResult &result)
{
    // A sign-out while the fetch ran: drop the result.
    if (result.ok && !settings->GetPsnAuthToken().isEmpty())
    {
        psn_hosts = result.hosts;
        psn_nickname_hosts = result.nickname_hosts;
        psn_devices_raw = result.devices;
        psn_devices_updated_at = QDateTime::currentDateTime();
        qCInfo(chiakiGui) << "Updated PSN hosts:" << psn_devices_raw.size() << "PS5 device(s) on the account,"
                          << psn_hosts.size() << "playable";
    }
    else if (!result.ok)
    {
        qCWarning(chiakiGui) << "Could not update PSN hosts, keeping the previous list";
        retryPsnList();
    }
    psn_devices_loading = false;
    emit psnDevicesChanged();
    emit hostsChanged();
    if (result.ok && autoConnect() && psn_auto_connect_timer && !psn_auto_connect_timer->isActive())
        tryAutoConnect(); // the list was not there yet when the timer ran out
}

// Without a first list the app does not know that the console can be reached over PSN
void QmlBackend::retryPsnList()
{
    if (psn_devices_updated_at.isValid() || InTestStore())
        return;
    static const int pauses_s[] = {5, 15, 30, 60};
    if (!psn_list_retry_timer) {
        psn_list_retry_timer = new QTimer(this);
        psn_list_retry_timer->setSingleShot(true);
        connect(psn_list_retry_timer, &QTimer::timeout, this, [this]() {
            if (!psn_devices_updated_at.isValid() && psnSignedIn())
                refreshPsnToken(false);
        });
    }
    psn_list_retry_timer->start(1000 * pauses_s[std::min<size_t>(psn_list_retries++, std::size(pauses_s) - 1)]);
}

QVariantList QmlBackend::psnDevices() const
{
    QVariantList out;
    const auto discovered = discovery_manager.GetHosts();
    for (const auto &v : psn_devices_raw) {
        QVariantMap d = v.toMap();
        const QString name = d.value("name").toString();
        const QString duid = d.value("duid").toString();
        const bool registered = settings->GetNicknameRegisteredHostRegistered(name);
        QString host_id;
        bool on_lan = false;
        for (const auto &host : discovered) {
            if (host.host_name == name) {
                on_lan = true;
                host_id = hostIdForMac(host.GetHostMAC());
                break;
            }
        }
        if (!on_lan && registered && psn_hosts.contains(duid))
            host_id = hostIdForMac(settings->GetNicknameRegisteredHost(name).GetServerMAC());
        d["registered"] = registered;
        d["onLan"] = on_lan;
        d["hostId"] = host_id;
        out.append(d);
    }
    return out;
}

void QmlBackend::refreshPsnDevices()
{
    if (!psnSignedIn()) {
        emit notice(QStringLiteral("warning"), tr("Not signed in"),
                    tr("Sign in to PlayStation Network to see the consoles on your account."), QStringLiteral("signIn"));
        return;
    }
    refreshPsnToken(false);
}

void QmlBackend::refreshPsnToken(bool fromUi)
{
    QString expiry_s = settings->GetPsnAuthTokenExpiry();
    QString refresh = settings->GetPsnRefreshToken();
    if (expiry_s.isEmpty() || refresh.isEmpty())
    {
        if (fromUi)
            emit notice(QStringLiteral("warning"), tr("Not signed in"),
                        tr("Sign in to PlayStation Network first."), QStringLiteral("signIn"));
        return;
    }
    if (fromUi)
    {
        refreshAuth(true);
        return;
    }
    QDateTime expiry = QDateTime::fromString(expiry_s, settings->GetTimeFormat());
    // give 1 minute buffer
    QDateTime now = QDateTime::currentDateTime().addSecs(60);
    if (now >= expiry)
        refreshAuth(false);
    else
        updatePsnHosts();
}

bool QmlBackend::psnSignedIn() const
{
    return !settings->GetPsnAuthToken().isEmpty() && !settings->GetPsnRefreshToken().isEmpty()
        && !settings->GetPsnAuthTokenExpiry().isEmpty() && !settings->GetPsnAccountId().isEmpty();
}

QString QmlBackend::psnOnlineId() const
{
    return settings->GetPsnOnlineId();
}

bool QmlBackend::embeddedPsnLoginAvailable() const
{
    return PsnWebView2Available();
}

QVariantMap QmlBackend::caps() const
{
    if (!caps_map.isEmpty())
        return caps_map;
    QVariantMap m;
#if defined(Q_OS_WIN)
    const bool windows = true;
    m[QStringLiteral("os")] = QStringLiteral("windows");
    m[QStringLiteral("osName")] = QStringLiteral("Windows");
#elif defined(Q_OS_MACOS)
    const bool windows = false;
    m[QStringLiteral("os")] = QStringLiteral("osx");
    m[QStringLiteral("osName")] = QStringLiteral("macOS");
#elif defined(Q_OS_LINUX)
    const bool windows = false;
    m[QStringLiteral("os")] = QStringLiteral("linux");
    m[QStringLiteral("osName")] = QStringLiteral("Linux");
#else
    const bool windows = false;
    m[QStringLiteral("os")] = QStringLiteral("other");
    m[QStringLiteral("osName")] = tr("this system");
#endif
    const bool wayland = QGuiApplication::platformName().startsWith(QLatin1String("wayland"));
    const bool gamescope = qEnvironmentVariable("XDG_CURRENT_DESKTOP").compare(QLatin1String("gamescope"), Qt::CaseInsensitive) == 0
        || qEnvironmentVariableIsSet("SteamDeck");
    m[QStringLiteral("wayland")] = wayland;
    m[QStringLiteral("gamescope")] = gamescope;
    // Implemented on Windows only; elsewhere the code is a stub (displayrefresh.cpp).
    m[QStringLiteral("displayRefreshMatch")] = windows;
    // The Bluetooth transport is only detected from Windows HID paths so far (Controller::IsBluetoothDualSense).
    m[QStringLiteral("btHaptics")] = windows;
    m[QStringLiteral("mouseAim")] = KbmBindings::MouseAimSupported();
    m[QStringLiteral("kbmPlay")] = KbmBindings::PhysicalKeysSupported();
    m[QStringLiteral("embeddedPsnLogin")] = embeddedPsnLoginAvailable();
#ifdef Q_OS_MACOS
    m[QStringLiteral("modifierLabel")] = QStringLiteral("Cmd");
#else
    m[QStringLiteral("modifierLabel")] = QStringLiteral("Ctrl");
#endif
    QString device_noun;
    if (gamescope)
        device_noun = tr("this Steam Deck");
#if defined(Q_OS_MACOS)
    else
        device_noun = tr("this Mac");
#elif defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    else
        device_noun = tr("this PC");
#else
    else
        device_noun = tr("this device");
#endif
    m[QStringLiteral("deviceNoun")] = device_noun;
    m[QStringLiteral("appName")] = AppDisplayName();
    m[QStringLiteral("version")] = QStringLiteral(CHIAKI_VERSION);
    m[QStringLiteral("sourceUrl")] = QString::fromUtf8(CHIAKI_FORK_SOURCE_URL);
    m[QStringLiteral("upstreamBase")] = QStringLiteral("chiaki-ng 43728af");
    caps_map = m;
    return caps_map;
}

QVariantMap QmlBackend::systemInfo()
{
    // Filled without emitting: a binding that reads this must not get a change signal mid-evaluation.
    if (system_info.isEmpty()) {
        const quint32 vk_vendor = window ? window->vulkanVendorId() : 0;
        system_info = DetectSystemInfo(window, vk_vendor, vk_vendor ? window->vulkanDeviceName() : QString());
    }
    return system_info;
}

void QmlBackend::refreshSystemInfo()
{
    const quint32 vk_vendor = window ? window->vulkanVendorId() : 0;
    const QString vk_name = vk_vendor ? window->vulkanDeviceName() : QString();
    QVariantMap m = DetectSystemInfo(window, vk_vendor, vk_name);
    if (m == system_info)
        return;
    system_info = m;
    qCInfo(chiakiGui).noquote() << "[system]" << m.value(QStringLiteral("gpuVendor")).toString()
        << m.value(QStringLiteral("gpuName")).toString()
        << QStringLiteral("%1x%2@%3Hz").arg(m.value(QStringLiteral("displayWidth")).toInt())
               .arg(m.value(QStringLiteral("displayHeight")).toInt()).arg(m.value(QStringLiteral("displayHz")).toInt())
        << "link=" + m.value(QStringLiteral("link")).toString();
    emit systemInfoChanged();
}

int QmlBackend::kbmNormaliseScanCode(int nativeScanCode) const
{
    if (nativeScanCode <= 0)
        return nativeScanCode < 0 ? -1 : 0;
    return KbmBindings::NormaliseScanCode(static_cast<quint32>(nativeScanCode));
}

#ifdef Q_OS_WIN
bool QmlBackend::intelRenderGpu() const
{
    // The GPU that renders (and decodes with Vulkan) when the Vulkan device is known; DXGI adapter 0
    // otherwise (OpenGL renderer). On hybrid laptops the two can differ.
    const bool dxgi_intel = IntelVpp::IntelAdapterPresent();
    const quint32 vk_vendor = window ? window->vulkanVendorId() : 0;
    if (!vk_vendor)
        return dxgi_intel;
    const bool vk_intel = vk_vendor == 0x8086;
    static bool mismatch_logged = false;
    if (vk_intel != dxgi_intel && !mismatch_logged) {
        mismatch_logged = true;
        qCInfo(chiakiGui).nospace() << "Vulkan device vendor 0x" << QString::number(vk_vendor, 16)
            << " differs from DXGI adapter 0 (Intel: " << dxgi_intel << "); Intel decode choices follow the Vulkan device";
    }
    return vk_intel;
}
#endif

void QmlBackend::setSignInStage(const QString &stage, const QString &message)
{
    if (stage == psn_signin_stage && message == psn_signin_message)
        return;
    psn_signin_stage = stage;
    psn_signin_message = message;
    if (!stage.isEmpty())
        qCInfo(chiakiGui).noquote() << "PSN sign-in:" << stage << (message.isEmpty() ? QString() : "- " + message);
    emit psnSignInStateChanged(stage, message);
}

void QmlBackend::startPsnSignIn()
{
    psn_signin_exchanging = false;
    psn_signin_last_code.clear();
    // ONE login URL: the browser opens the same address that goes to the clipboard.
    const QUrl url = psnLoginUrl();
    psn_signin_url = QString::fromUtf8(url.toEncoded());
    setSignInStage(QStringLiteral("waitingForBrowser"),
                   tr("Sign in in your browser. When the page says the sign-in is done, copy its address - %1 picks it up by itself.").arg(AppDisplayName()));
    psn_signin_timer->start();
    QGuiApplication::clipboard()->setText(psn_signin_url);
    if (!QDesktopServices::openUrl(url))
        qCWarning(chiakiGui) << "Could not open the default browser for the PSN sign-in";
}

void QmlBackend::checkClipboardForPsnRedirect()
{
    if (psn_signin_stage != QLatin1String("waitingForBrowser") || psn_signin_exchanging)
        return;
    QClipboard *clipboard = QGuiApplication::clipboard();
    if (!clipboard)
        return;
    const QString text = clipboard->text().trimmed();
    if (!text.startsWith(QString::fromStdString(PSNAuth::REDIRECT_PAGE)))
        return;
    const QString code = QUrlQuery(QUrl(text)).queryItemValue("code");
    if (code.isEmpty() || code == psn_signin_last_code)
        return;
    qCInfo(chiakiGui) << "PSN sign-in: redirect address found on the clipboard";
    startPsnCodeExchange(code);
}

bool QmlBackend::submitPsnRedirect(const QString &text_in)
{
    const QString text = text_in.trimmed();
    QString code;
    if (text.startsWith(QLatin1String("http"), Qt::CaseInsensitive) || text.contains(QLatin1Char('/'))) {
        if (!text.startsWith(QString::fromStdString(PSNAuth::REDIRECT_PAGE))) {
            setSignInStage(QStringLiteral("failed"),
                           tr("That is not the address of the PlayStation sign-in page. Copy the address that starts with https://remoteplay.dl.playstation.net/remoteplay/redirect"));
            return false;
        }
        code = QUrlQuery(QUrl(text)).queryItemValue("code");
        if (code.isEmpty()) {
            setSignInStage(QStringLiteral("failed"),
                           tr("The address has no sign-in code. Wait until the page has finished loading, then copy it again."));
            return false;
        }
    } else {
        static const QRegularExpression code_re(QStringLiteral("^[A-Za-z0-9._~-]{4,}$"));
        if (!code_re.match(text).hasMatch()) {
            setSignInStage(QStringLiteral("failed"), tr("Paste the full address of the sign-in page."));
            return false;
        }
        code = text;
    }
    if (psn_signin_exchanging && code == psn_signin_last_code)
        return true; // already being exchanged (the clipboard watch was faster)
    startPsnCodeExchange(code);
    return true;
}

void QmlBackend::startPsnCodeExchange(const QString &code)
{
    psn_signin_exchanging = true;
    psn_signin_last_code = code;
    psn_signin_timer->stop();
    setSignInStage(QStringLiteral("exchanging"), tr("Signing in to PlayStation Network..."));
    PSNAccountID *psnId = new PSNAccountID(settings, this);
    connect(psnId, &PSNAccountID::TokenReceived, this, [this]() {
        if (psn_signin_exchanging)
            setSignInStage(QStringLiteral("fetchingAccount"), tr("Reading your account..."));
    });
    connect(psnId, &PSNAccountID::AccountIDResponse, this, [this](const QString &) {
        psn_signin_exchanging = false;
        psn_signin_url.clear();
        settings_qml->setRemotePlayAsk(false);
        emit settings_qml->psnAuthTokenChanged();
        emit settings_qml->psnRefreshTokenChanged();
        emit settings_qml->psnAuthTokenExpiryChanged();
        emit settings_qml->psnAccountIdChanged();
        emit psnTokenChanged();
        const QString online_id = settings->GetPsnOnlineId();
        setSignInStage(QStringLiteral("done"), online_id.isEmpty()
                       ? tr("Signed in to PlayStation Network.")
                       : tr("Signed in as %1.").arg(online_id));
        updatePsnHosts();
    });
    // AccountIDError(url, error): the url is never shown (the account info URL carries the access token)
    connect(psnId, &PSNAccountID::AccountIDError, this, [this](const QString &, const QString &error) {
        psn_signin_exchanging = false;
        qCWarning(chiakiGui) << "PSN sign-in failed:" << error;
        setSignInStage(QStringLiteral("failed"), error.isEmpty() ? tr("The sign-in did not work - try again.") : error);
        emit psnTokenChanged();
    });
    connect(psnId, &PSNAccountID::Finished, psnId, &QObject::deleteLater);
    psnId->GetPsnAccountId(code);
}

void QmlBackend::cancelPsnSignIn()
{
    psn_signin_timer->stop();
    psn_signin_url.clear();
    if (psn_signin_exchanging)
        return; // the running exchange finishes on its own (done / failed)
    setSignInStage(QString());
}

void QmlBackend::psnSignOut()
{
    qCInfo(chiakiGui) << "Signing out of PlayStation Network";
    psn_signin_timer->stop();
    psn_signin_url.clear();
    psn_signin_exchanging = false;
    settings->SetPsnAuthToken(QString());
    settings->SetPsnRefreshToken(QString());
    settings->SetPsnAuthTokenExpiry(QString());
    settings->SetPsnAccountId(QString());
    settings->SetPsnOnlineId(QString());
    psn_hosts.clear();
    psn_nickname_hosts.clear();
    psn_devices_raw.clear();
    psn_devices_updated_at = QDateTime();
    psn_hosts_refresh_again = false;
    emit settings_qml->psnAuthTokenChanged();
    emit settings_qml->psnRefreshTokenChanged();
    emit settings_qml->psnAuthTokenExpiryChanged();
    emit settings_qml->psnAccountIdChanged();
    setSignInStage(QString());
    emit psnTokenChanged();
    emit psnDevicesChanged();
    emit hostsChanged();
}

void QmlBackend::openEmbeddedPsnLogin()
{
    // No WebView2 in this build (embeddedPsnLoginAvailable is false): use the browser flow.
    startPsnSignIn();
}

void QmlBackend::handlePsnCredsExpired()
{
    const bool had_tokens = !settings->GetPsnRefreshToken().isEmpty() || !settings->GetPsnAuthToken().isEmpty();
    qCWarning(chiakiGui) << "PlayStation sign-in expired (refresh token rejected), clearing the tokens";
    // The account id stays: PIN registration still works and signing in again restores the rest.
    settings->SetPsnAuthToken(QString());
    settings->SetPsnRefreshToken(QString());
    settings->SetPsnAuthTokenExpiry(QString());
    emit settings_qml->psnAuthTokenChanged();
    emit settings_qml->psnRefreshTokenChanged();
    emit settings_qml->psnAuthTokenExpiryChanged();
    emit psnTokenChanged();
    emit psnCredsExpired();
    if (had_tokens)
        emit notice(QStringLiteral("warning"), tr("PlayStation sign-in expired"),
                    tr("Sign in again to play over the internet."), QStringLiteral("signIn"));
}

void QmlBackend::tryAutoConnect()
{
    if (session || !autoConnect() || auto_connect_nickname.isEmpty())
        return;
    for (const auto &server : buildDisplayServers(nullptr))
    {
        if ((server.psn_only && server.psn_host.GetName() == auto_connect_nickname)
            || (server.discovered && server.discovery_host.GetHostMAC() == auto_connect_mac))
        {
            const DisplayServer to = automaticServer(server);
            qCInfo(chiakiGui) << "Auto-connecting to" << auto_connect_nickname << (to.psn_only ? "over PSN" : "at its address");
            connectToServer(to, to.discovery_host.host_name);
            return;
        }
    }
    qCWarning(chiakiGui) << "Couldn't find PSN host with the requested nickname: " << auto_connect_nickname;
}

void QmlBackend::setupPsnTimers()
{
    auto_connect_mac = settings->GetAutoConnectHost().GetServerMAC();
    auto_connect_nickname = settings->GetAutoConnectHost().GetServerNickname();
    if (psn_auto_connect_timer) {
        psn_auto_connect_timer->stop();
        psn_auto_connect_timer->deleteLater();
    }
    if (psn_reconnect_timer) {
        psn_reconnect_timer->stop();
        psn_reconnect_timer->deleteLater();
    }
    psn_auto_connect_timer = new QTimer(this);
    psn_auto_connect_timer->setSingleShot(true);
    psn_reconnect_tries = 0;
    psn_reconnect_timer = new QTimer(this);
    if (autoConnect() && !auto_connect_nickname.isEmpty())
    {
        connect(psn_auto_connect_timer, &QTimer::timeout, this, &QmlBackend::tryAutoConnect);
        psn_auto_connect_timer->start(PSN_INTERNET_WAIT_SECONDS * 1000);
    }
    // Resume after sleep over PSN: refresh the token (waits for the internet) and connect again.
    connect(psn_reconnect_timer, &QTimer::timeout, this, [this]{
        QString refresh = this->settings->GetPsnRefreshToken();
        if (refresh.isEmpty())
        {
            qCWarning(chiakiGui) << "No refresh token found, can't refresh PSN token to use PSN remote connection";
            psn_reconnect_tries = 0;
            resume_session = false;
            psn_reconnect_timer->stop();
            failConnect(tr("Sign in to PlayStation Network to play %1 over the internet.").arg(current_host_name),
                        false, QStringLiteral("signIn"));
            setConnectState(PsnConnectState::ConnectFailed);
            return;
        }
        const quint64 generation = connect_generation;
        auto error_text = std::make_shared<QString>();
        auto unauthorized = std::make_shared<bool>(false);
        auto ok = std::make_shared<bool>(false);
        PSNToken *psnToken = new PSNToken(this->settings, this);
        connect(psnToken, &PSNToken::PSNTokenError, this, [error_text](const QString &error) { *error_text = error; });
        connect(psnToken, &PSNToken::UnauthorizedError, this, [unauthorized]() { *unauthorized = true; });
        connect(psnToken, &PSNToken::PSNTokenSuccess, this, [ok]() { *ok = true; });
        connect(psnToken, &PSNToken::Finished, this, [this, psnToken, error_text, unauthorized, ok, generation]() {
            psnToken->deleteLater();
            if (generation != connect_generation)
                return; // cancelled meanwhile
            if (*ok) {
                if (!psn_reconnect_timer->isActive() && !resume_session)
                    return; // an earlier tick already reconnected
                qCInfo(chiakiGui) << "PSN Remote Connection Tokens Refreshed. Internet is back up";
                emit settings_qml->psnAuthTokenChanged();
                emit settings_qml->psnRefreshTokenChanged();
                emit settings_qml->psnAuthTokenExpiryChanged();
                emit psnTokenChanged();
                resume_session = false;
                psn_reconnect_tries = 0;
                psn_reconnect_timer->stop();
                setProgress(QStringLiteral("psnLinking"));
                if (!reconnecting_session)
                    emit showPsnView(); // the clean-up of the connection before can take a while
                createPsnSession(session_info);
                return;
            }
            if (*unauthorized) {
                psn_reconnect_tries = 0;
                resume_session = false;
                psn_reconnect_timer->stop();
                handlePsnCredsExpired();
                failConnect(tr("Your PlayStation sign-in has expired. Sign in again to play over the internet."),
                            false, QStringLiteral("signIn"));
                setConnectState(PsnConnectState::ConnectFailed);
                return;
            }
            qCWarning(chiakiGui) << "Internet is currently down...waiting 5 seconds" << *error_text;
            psn_reconnect_tries++;
            if (psn_reconnect_tries < MAX_PSN_RECONNECT_TRIES) {
                setProgress(QStringLiteral("psnRefreshingToken"),
                            {{"attempt", psn_reconnect_tries + 1}, {"maxAttempts", MAX_PSN_RECONNECT_TRIES}});
                return;
            }
            resume_session = false;
            psn_reconnect_tries = 0;
            psn_reconnect_timer->stop();
            failConnect(tr("No internet connection after waking up - could not reconnect to %1.").arg(current_host_name), true);
            setConnectState(PsnConnectState::ConnectFailed);
        });
        psnToken->RefreshPsnToken(std::move(refresh));
    });
    applyDiscoveryState();
}

void QmlBackend::setProgress(const QString &phase, const QVariantMap &changes)
{
    QVariantMap m = connect_progress;
    m["phase"] = phase;
    m["hostId"] = current_host_id;
    m["hostName"] = current_host_name;
    m["ps5"] = current_host_ps5;
    if (phase != QLatin1String("failed")) {
        m["error"] = QString();
        m["canRetry"] = false;
    }
    if (phase != QLatin1String("waitingForConsole"))
        m["secondsLeft"] = 0;
    if (m.value("attempt").toInt() < 1)
        m["attempt"] = 1;
    if (m.value("maxAttempts").toInt() < 1)
        m["maxAttempts"] = 1;
    m["playAfter"] = !play_after_id.isEmpty() || auto_regist_play_after || regist_play_after;
    for (auto it = changes.cbegin(); it != changes.cend(); ++it)
        m[it.key()] = it.value();
    // What the stream view says while a stream over PSN is connected again
    m["reconnect"] = !psn_reconnect.IsActive() ? QString()
        : psn_reconnect.GetCause() == PsnReconnect::Cause::Lost ? QStringLiteral("lost") : QStringLiteral("apply");
    m["offline"] = psn_reconnect.IsOffline();
    if (psn_reconnect.IsActive()) {
        m["attempt"] = psn_reconnect.GetTry();
        m["maxAttempts"] = PsnReconnect::MAX_TRIES;
    }
    if (m == connect_progress)
        return;
    const bool phase_changed = connect_progress.value("phase").toString() != phase;
    connect_progress = m;
    if (phase_changed)
        qCInfo(chiakiGui).noquote() << "Connect progress:" << phase
                                    << (current_host_name.isEmpty() ? QString() : "(" + current_host_name + ")");
    emit connectProgressChanged();
    if (phase_changed && settings)
        applyDiscoveryState();
}

void QmlBackend::resetProgress()
{
    QVariantMap m;
    m["phase"] = QStringLiteral("idle");
    m["hostId"] = QString();
    m["hostName"] = QString();
    m["ps5"] = true;
    m["secondsLeft"] = 0;
    m["attempt"] = 0;
    m["maxAttempts"] = 0;
    m["error"] = QString();
    m["canRetry"] = false;
    m["playAfter"] = false;
    if (m == connect_progress)
        return;
    connect_progress = m;
    emit connectProgressChanged();
    if (settings)
        applyDiscoveryState();
}

void QmlBackend::failConnect(const QString &error, bool can_retry, const QString &notice_action)
{
    countdown_timer->stop();
    if (window)
        window->setWindowAdjustable(true);
    qCWarning(chiakiGui).noquote() << "Connect failed:" << error;
    setProgress(QStringLiteral("failed"), {{"error", error}, {"canRetry", can_retry}});
    if (!notice_action.isEmpty())
        emit notice(QStringLiteral("error"),
                    tr("Could not connect to %1").arg(current_host_name.isEmpty() ? tr("the console") : current_host_name),
                    error, notice_action);
    if (auto_regist_pending) {
        auto_regist_pending = false;
        auto_regist_play_after = false;
        emit registrationFinished(false, QStringLiteral("psnFailed"), error, QString());
    }
}

void QmlBackend::setReconnecting(bool on)
{
    if (!on)
        psn_reconnect.Stop();
    if (reconnecting_session == on)
        return;
    reconnecting_session = on;
    emit reconnectingChanged();
}

void QmlBackend::reconnectFailed(const QString &error)
{
    const bool was_reconnecting = reconnecting_session;
    reconnect_pending = false;
    psn_reconnect.Stop();
    // First the reason: the stream view looks for it when reconnecting ends
    if (error.isEmpty())
        resetProgress();
    else
        failConnect(error, true);
    setReconnecting(false);
    if (!session)
        applyDiscoveryState(); // off while PSN connects again
    // The stream view stayed open for the reconnect: now it may go home.
    if (was_reconnecting && !session)
        emit sessionChanged(nullptr);
}

StreamSessionConnectInfo QmlBackend::connectInfoAgain() const
{
    // Same console, CURRENT settings (the connect info constructor reads them), same window state.
    return StreamSessionConnectInfo(
            settings,
            session_info.target,
            session_info.host,
            session_info.nickname,
            session_info.regist_key,
            session_info.morning,
            session_info.initial_login_pin,
            session_info.duid,
            false,
            window && window->visibility() == QWindow::FullScreen,
            session_info.zoom,
            session_info.stretch);
}

void QmlBackend::reconnectSession()
{
    if (!session || !session_started || !session->IsConnected()) {
        qCInfo(chiakiGui) << "Reconnect requested without a connected stream, ignoring";
        return;
    }
    if (reconnecting_session || reconnect_pending)
        return;
    reconnect_info = connectInfoAgain();
    reconnect_pause_ms = 1000;
    psn_auto_retries_left = 1;
    if (!session_info.duid.isEmpty()) {
        reconnect_pause_ms = psn_reconnect.Apply();
        if (!session->GetLoginPIN().isEmpty())
            reconnect_info.initial_login_pin = session->GetLoginPIN();
    }
    setReconnecting(true);
    reconnect_pending = true;
    setProgress(QStringLiteral("starting"), {{"attempt", 1}, {"maxAttempts", 1}});
    qCInfo(chiakiGui) << "Reconnecting to" << current_host_name << "to apply new settings";
    session->Stop();
}

void QmlBackend::cancelConnect()
{
    qCInfo(chiakiGui) << "Connect cancelled";
    connect_generation++;
    play_after_id.clear();
    play_after_timer->stop();
    auto_regist_play_after = false;
    if (psn_reconnect_timer)
        psn_reconnect_timer->stop();
    psn_reconnect_tries = 0;
    resume_session = false;
    reconnect_pending = false;
    if (auto_regist_pending) {
        auto_regist_pending = false;
        finishRegistration(false, QStringLiteral("canceled"), tr("Linking was cancelled."), QString());
    }
    stopAutoConnect(); // wake wait (tears its session down) and the auto-connect timer
    if (session && !session_started && !session_info.duid.isEmpty()) {
        // PSN connect still running: checkPsnConnection(CANCELED) tears it down (and ends a reconnect)
        connect_canceled = true;
        psnCancel(false);
    } else if (session && (!session->IsConnected() || reconnecting_session)) {
        setReconnecting(false); // its SessionQuit then goes home
        session->Stop();
    } else if (!session && reconnecting_session) {
        reconnectFailed(QString());
    }
    if (!psn_reconnect.IsActive()) // otherwise the stream view keeps its overlay until the cancel is through
        resetProgress();
    applyDiscoveryState();
    if (window)
        window->setWindowAdjustable(true);
}

void QmlBackend::retryLastConnect()
{
    if (last_connect_id.isEmpty()) {
        qCInfo(chiakiGui) << "Nothing to retry";
        return;
    }
    if (session && session_started && (session->IsConnected() || session->IsReconnecting())) {
        emit notice(QStringLiteral("warning"), tr("A stream is already running"),
                    tr("Disconnect the current stream first."), QString());
        return;
    }
    // A failed wake wait keeps its (never started) session until it is stopped.
    if (session && wakeup_start)
        stopAutoConnect();
    const QString id = last_connect_id;
    qCInfo(chiakiGui).noquote() << "Retrying connect to" << id;
    if (id.startsWith(QLatin1String("link:"))) {
        const QString duid = id.mid(5);
        const bool play_after = connect_progress.value("playAfter").toBool();
        QTimer::singleShot(0, this, [this, duid, play_after]() { autoRegisterDuid(duid, play_after); });
        return;
    }
    const QString route = last_connect_route;
    QTimer::singleShot(0, this, [this, id, route]() { connectToHostVia(id, route); });
}

void QmlBackend::snapshotSessionStartSettings()
{
    QVariantMap m;
    const bool ps5 = chiaki_target_is_ps5(session_info.target);
    // Home / Away as resolved for this session's video profile (Settings::ResolveLocation)
    const bool remote = session_info.location_remote;
    const QString suffix = QString(remote ? "Remote" : "Local") + (ps5 ? "PS5" : "PS4");
    m["remote"] = remote;
    m["ps5"] = ps5;
    m["location"] = remote ? QStringLiteral("away") : QStringLiteral("home");
    m["locationReason"] = session_info.location_reason;
    const QString resolution_key = QStringLiteral("resolution") + suffix;
    // PS4 has no choice of its own for these
    const QString fps_key = ps5 ? QStringLiteral("fps") + suffix : QString();
    const QString bitrate_key = ps5 ? QStringLiteral("bitrate") + suffix : QString();
    const QString codec_key = ps5 ? QStringLiteral("codec") + suffix : QString();
    m["resolutionKey"] = resolution_key;
    m["fpsKey"] = fps_key;
    m["bitrateKey"] = bitrate_key;
    m["codecKey"] = codec_key;
    m["resolution"] = settings_qml->property(resolution_key.toLatin1().constData());
    m["fps"] = ps5 ? settings_qml->property(fps_key.toLatin1().constData()) : session_info.video_profile.max_fps;
    m["bitrate"] = ps5 ? settings_qml->property(bitrate_key.toLatin1().constData()) : session_info.video_profile.bitrate;
    m["codec"] = codec_key.isEmpty() ? QVariant() : settings_qml->property(codec_key.toLatin1().constData());
    for (const char *where : {"Local", "Remote"}) {
        for (const char *what : {"resolution%1PS4", "resolution%1PS5", "fps%1PS5", "bitrate%1PS5", "codec%1PS5"}) {
            const QString name = QString::fromLatin1(what).arg(QLatin1String(where));
            m[name] = settings_qml->property(name.toLatin1().constData());
        }
    }
    for (const char *name : {"audioLowLatency",
                             "useZeroCopy", "autoBitrateLocal", "autoBitrateRemote", "btHaptics", "ps5KeyboardTyping",
                             "startMicUnmuted"})
        m[QString::fromLatin1(name)] = settings_qml->property(name);
    m["hwDecoder"] = settings_qml->property("decoder");
    session_start_settings = m;
}

void QmlBackend::setLastVideoPipeline(const QString &text)
{
    if (text == last_video_pipeline)
        return;
    last_video_pipeline = text;
    qCInfo(chiakiGui).noquote() << "Video pipeline:" << text;
    emit lastVideoPipelineChanged();
}

bool QmlBackend::isLiveSetting(const QString &name) const
{
    static const QSet<QString> live = {
        QStringLiteral("audioVolume"), QStringLiteral("audioOutDevice"), QStringLiteral("pictureFilters"), QStringLiteral("vSyncEnabled"),
        QStringLiteral("vSync"), QStringLiteral("upscaleSharpness"),
        QStringLiteral("matchRefresh"), QStringLiteral("statsLevel"),
        QStringLiteral("keyboardEnabled"), QStringLiteral("mouseTouchEnabled"),
        QStringLiteral("touchpadClicksOnly"), QStringLiteral("vibrationStrength"),
    };
    if (live.contains(name))
        return true;
    for (const char *prefix : {"kbm", "mouse", "streamMenu", "edge"})
        if (name.startsWith(QLatin1String(prefix)))
            return true;
    // Other audio, resolution / fps / bitrate / codec, decoder: next session (A4)
    return false;
}

void QmlBackend::noteInputSource(bool controller)
{
    if (last_input_from_controller == controller)
        return;
    last_input_from_controller = controller;
    emit lastInputFromControllerChanged();
}

void PsnConnectionWorker::ConnectPsnConnection(StreamSession *session, const QString &duid, const bool &ps5)
{
    ChiakiErrorCode result = session->ConnectPsnConnection(duid, ps5);
    emit resultReady(result);
}

#pragma once

#include "psnreconnect.h"
#include "streamsession.h"
#include "discoverymanager.h"
#include "qmlmainwindow.h"
#include "qmlcontroller.h"
#include "qmlsettings.h"
#include "intelvpp.h"
#include "frameinterp.h"
#include "framepacer.h"
#include "picturelogic.h"
#include "adaptivebitrate.h"
#include "appupdater.h"
#include "updatenotice.h"

#include <QObject>
#include <memory>
#include <QMutex>
#include <QThread>
#include <QJSValue>
#include <QSet>
#include <QUrl>
#include <QFutureWatcher>
#include <QFuture>
#include <QAtomicInteger>
#include <QDateTime>
#include <QTimer>
#include <QVariantMap>
#ifdef CHIAKI_HAVE_WEBENGINE
#include <QQuickWebEngineProfile>
#include <QWebEngineUrlRequestInterceptor>
#endif

class SystemdInhibit;
class NetworkWatch;
#ifdef Q_OS_MACOS
    class MacWakeSleep;
#elif defined(Q_OS_WINDOWS)
    class WindowsWakeSleep;
#endif

class QmlRegist : public QObject
{
    Q_OBJECT

public:
    QmlRegist(const ChiakiRegistInfo &regist_info, uint32_t log_mask, QObject *parent = nullptr);
    // Joins the registration thread (chiaki_regist_fini); runs on the GUI thread via deleteLater.
    ~QmlRegist();
    // Asks the registration thread to stop; it then reports canceled() (or failed/success if it already finished).
    void Stop();
    bool Started() const { return started; }

signals:
    void log(ChiakiLogLevel level, const QString &msg);
    void failed();
    void canceled();
    void success(const RegisteredHost& host);

private:
    static void log_cb(ChiakiLogLevel level, const char *msg, void *user);
    static void regist_cb(ChiakiRegistEvent *event, void *user);

    ChiakiLog chiaki_log;
    ChiakiRegist chiaki_regist;
    bool started = false;
};

class PsnConnectionWorker : public QObject
{
    Q_OBJECT

public:
    void ConnectPsnConnection(StreamSession *session, const QString &duid, const bool &ps5);

signals:
    void resultReady(const ChiakiErrorCode &err);
};

#ifdef CHIAKI_HAVE_WEBENGINE
class SecUaRequestInterceptor : public QWebEngineUrlRequestInterceptor {
    Q_OBJECT

public:
    SecUaRequestInterceptor(QString version, QObject *p = Q_NULLPTR) : QWebEngineUrlRequestInterceptor(p) { chrome_version = version; };
    void interceptRequest(QWebEngineUrlRequestInfo &info) override {
#ifdef Q_OS_WINDOWS
        info.setHttpHeader("Sec-Ch-Ua", QString("\"Not(A:Brand\";v=\"99\", \"Microsoft Edge\";v=\"%1\", \"Chromium\";v=\"%1\"").arg(chrome_version).toUtf8());
#else
        info.setHttpHeader("Sec-Ch-Ua", QString("\"Not(A:Brand\";v=\"99\", \"Google Chrome\";v=\"%1\", \"Chromium\";v=\"%1\"").arg(chrome_version).toUtf8());
#endif
    }
private:
    QString chrome_version;
};
#endif
class QmlBackend : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QmlMainWindow* window READ qmlWindow CONSTANT)
    Q_PROPERTY(QmlSettings* settings READ qmlSettings CONSTANT)
    Q_PROPERTY(AppUpdater* updater READ qmlUpdater CONSTANT)
    Q_PROPERTY(StreamSession* session READ qmlSession NOTIFY sessionChanged)
    // The console of the session by name, or by address if it has none
    Q_PROPERTY(QString sessionName READ sessionName NOTIFY sessionChanged)
    Q_PROPERTY(QList<QmlController*> controllers READ qmlControllers NOTIFY controllersChanged)
    Q_PROPERTY(bool dualSenseEdgeConnected READ dualSenseEdgeConnected NOTIFY controllersChanged)
    Q_PROPERTY(QString dualSenseEdgeStatus READ dualSenseEdgeStatus NOTIFY controllersChanged)
    Q_PROPERTY(QVariantList hosts READ hosts NOTIFY hostsChanged)
    Q_PROPERTY(QVariantList hiddenHosts READ hiddenHosts NOTIFY hiddenHostsChanged)
    Q_PROPERTY(bool autoConnect READ autoConnect NOTIFY autoConnectChanged)
    Q_PROPERTY(PsnConnectState connectState READ connectState WRITE setConnectState NOTIFY connectStateChanged)
    Q_PROPERTY(QVariantList currentControllerMapping READ currentControllerMapping NOTIFY currentControllerMappingChanged)
    Q_PROPERTY(QString currentControllerType READ currentControllerType NOTIFY currentControllerTypeChanged)
    Q_PROPERTY(bool controllerMappingDefaultMapping READ controllerMappingDefaultMapping NOTIFY controllerMappingDefaultMappingChanged)
    Q_PROPERTY(bool controllerMappingInProgress READ controllerMappingInProgress NOTIFY controllerMappingInProgressChanged)
    Q_PROPERTY(bool controllerMappingAltered READ controllerMappingAltered NOTIFY controllerMappingAlteredChanged)
    Q_PROPERTY(bool enableAnalogStickMapping READ enableAnalogStickMapping WRITE setEnableAnalogStickMapping NOTIFY enableAnalogStickMappingChanged)
    Q_PROPERTY(QVariantMap streamStats READ streamStats NOTIFY streamStatsChanged)
    // ---- UI overhaul (U3); semantics in scratchpad u3_api.md ----
    Q_PROPERTY(bool discoveryActive READ discoveryActive NOTIFY discoveryActiveChanged)
    Q_PROPERTY(int hiddenHostCount READ hiddenHostCount NOTIFY hostsChanged)
    Q_PROPERTY(QVariantList psnDevices READ psnDevices NOTIFY psnDevicesChanged)
    Q_PROPERTY(bool psnDevicesLoading READ psnDevicesLoading NOTIFY psnDevicesChanged)
    Q_PROPERTY(QDateTime psnDevicesUpdatedAt READ psnDevicesUpdatedAt NOTIFY psnDevicesChanged)
    Q_PROPERTY(QVariantMap connectProgress READ connectProgress NOTIFY connectProgressChanged)
    Q_PROPERTY(bool reconnecting READ reconnecting NOTIFY reconnectingChanged)
    // The console of the last connect over PSN, when it answers over Tailscale now: a way in after a failure. Else empty.
    Q_PROPERTY(QString tailscaleHostId READ tailscaleHostId NOTIFY hostsChanged)
    Q_PROPERTY(bool psnSignedIn READ psnSignedIn NOTIFY psnTokenChanged)
    Q_PROPERTY(QString psnOnlineId READ psnOnlineId NOTIFY psnTokenChanged)
    Q_PROPERTY(QString psnSignInStage READ psnSignInStage NOTIFY psnSignInStateChanged)
    Q_PROPERTY(QString psnSignInMessage READ psnSignInMessage NOTIFY psnSignInStateChanged)
    Q_PROPERTY(bool embeddedPsnLoginAvailable READ embeddedPsnLoginAvailable CONSTANT)
    // What this build/platform supports (Chiaki.caps.<key>); every key is always present, see caps().
    Q_PROPERTY(QVariantMap caps READ caps CONSTANT)
    // What this PC is (GPU, display, Wi-Fi or wired) for the per-PC recommendations (SystemAdvice.js);
    // see DetectSystemInfo. Settings calls refreshSystemInfo() when it opens.
    Q_PROPERTY(QVariantMap systemInfo READ systemInfo NOTIFY systemInfoChanged)
    Q_PROPERTY(bool registrationActive READ registrationActive NOTIFY registrationActiveChanged)
    Q_PROPERTY(QString lastVideoPipeline READ lastVideoPipeline NOTIFY lastVideoPipelineChanged)
    Q_PROPERTY(QString videoPathDetail READ videoPathDetail NOTIFY lastVideoPipelineChanged)
    Q_PROPERTY(QVariantMap sessionStartSettings READ sessionStartSettings NOTIFY sessionChanged)
    Q_PROPERTY(bool lastInputFromController READ lastInputFromController NOTIFY lastInputFromControllerChanged)

public:
    QVariantMap streamStats() const { return stream_stats; }

    enum class PsnConnectState
    {
        NotStarted,
        WaitingForInternet,
        InitiatingConnection,
        LinkingConsole,
        RegisteringConsole,
        RegistrationFinished,
        DataConnectionStart,
        DataConnectionFinished,
        ConnectFailed,
        ConnectFailedStart,
        ConnectFailedConsoleUnreachable,
    };
    Q_ENUM(PsnConnectState);
    QmlBackend(Settings *settings, QmlMainWindow *window);
    ~QmlBackend();

    QmlMainWindow *qmlWindow() const;
    QmlSettings *qmlSettings() const;
    AppUpdater *qmlUpdater() const { return updater; }
    StreamSession *qmlSession() const;
    QString sessionName() const;
    QList<QmlController*> qmlControllers() const;
    bool dualSenseEdgeConnected() const;
    QString dualSenseEdgeStatus() const;
    void syncDualSenseEdgeConfig();
    void handleEdgeAppAction(int action);

    // Whether the app looks for consoles on the local network now: always, except while streaming.
    bool discoveryActive() const;
    void refreshAuth(bool from_ui = false);

    int hiddenHostCount() const;
    QVariantList psnDevices() const;
    bool psnDevicesLoading() const { return psn_devices_loading; }
    QDateTime psnDevicesUpdatedAt() const { return psn_devices_updated_at; }
    QVariantMap connectProgress() const { return connect_progress; }
    bool reconnecting() const { return reconnecting_session; }
    // A stream over PSN is being connected again by itself, or to apply new settings
    bool psnReconnecting() const { return psn_reconnect.IsActive(); }
    QString tailscaleHostId() const;
    bool psnSignedIn() const;
    QString psnOnlineId() const;
    QString psnSignInStage() const { return psn_signin_stage; }
    QString psnSignInMessage() const { return psn_signin_message; }
    bool embeddedPsnLoginAvailable() const;
    QVariantMap caps() const;
    QVariantMap systemInfo();
    Q_INVOKABLE void refreshSystemInfo();
    bool registrationActive() const { return regist_active; }
    QString lastVideoPipeline() const { return last_video_pipeline; }
    QString videoPathDetail() const { return video_path_detail; }
    QVariantMap sessionStartSettings() const { return session ? session_start_settings : QVariantMap(); }
    bool lastInputFromController() const { return last_input_from_controller; }

    PsnConnectState connectState() const;
    void setConnectState(PsnConnectState connect_state);
    QVariantList hosts() const;

    QVariantList hiddenHosts() const;

    QVariantList currentControllerMapping() const;

    QString currentControllerType() const { return controller_mapping_controller_type; }

    void controllerMappingChangeButton(QString button);

    void controllerMappingUpdate(Controller *controller);

    bool controllerMappingDefaultMapping() const { return controller_mapping_default_mapping; }
    void setControllerMappingDefaultMapping(bool is_default_mapping);

    bool controllerMappingAltered() const { return controller_mapping_altered; }
    void setControllerMappingAltered(bool altered);

    bool controllerMappingInProgress() const  {return controller_mapping_in_progress; }
    void setControllerMappingInProgress(bool is_in_progress);

    bool enableAnalogStickMapping() const { return enable_analog_stick_mapping; }
    void setEnableAnalogStickMapping(bool enabled);

    void finishAutoRegister(const ChiakiRegisteredHost &host);

    bool autoConnect() const;

    void psnConnector();

    void createSession(const StreamSessionConnectInfo &connect_info);

    void psnSessionStart();
    void startSession(bool emit_session_changed = true);

    void checkPsnConnection(const ChiakiErrorCode &result);

    void checkNickname(QString nickname);

    bool closeRequested();

    void profileChanged();
    bool prepareFrameForPresentation(ChiakiFfmpegFrame &frame, bool use_opengl_renderer);
    // Frame thread: D3D11 -> Vulkan zero-copy for a d3d11va frame (incl. the startup self-check). true when
    // frame.frame was replaced (by a bridge ticket, or by the readback after a failed self-check).
    bool tryD3D11VkBridge(ChiakiFfmpegFrame &frame);
    void zeroCopyLogPathOnce(const QString &line);
    void prepareStartupPresentation(bool present_warmup);
    void applyStartupWindowSizing();

    void goToSleep();

    bool zeroCopy()        { return !disable_zero_copy; };
    void disableZeroCopy() { disable_zero_copy = true; };
    void enableZeroCopy()  { disable_zero_copy = false; };

    // Keyboard play key id for QML key events: kbmNormaliseScanCode(event.nativeScanCode) gives the
    // "key:<n>" code (Windows set-1 space, see KbmBindings::PhysicalKey). 0 = synthesized key (no scan
    // code); -1 = no usable scan code on this platform or key (macOS always): use "qtkey:" + event.key.
    Q_INVOKABLE int kbmNormaliseScanCode(int nativeScanCode) const;
    Q_INVOKABLE void deleteHost(int index);
    Q_INVOKABLE void wakeUpHost(int index, QString nickname = QString());
    Q_INVOKABLE void addManualHost(int index, const QString &address);
    Q_INVOKABLE void hideHost(const QString &mac_string, const QString &host_nickname);
    Q_INVOKABLE void unhideHost(const QString &mac_string);
    Q_INVOKABLE bool registerHost(const QString &host, const QString &psn_id, const QString &pin, const QString &cpin, bool broadcast, int target, const QJSValue &callback);
    Q_INVOKABLE void connectToHost(int index, QString nickname = QString());
    Q_INVOKABLE void stopSession(bool sleep);
    Q_INVOKABLE void sessionGoHome();
    Q_INVOKABLE void enterPin(const QString &pin);
    Q_INVOKABLE QUrl psnLoginUrl() const;
    Q_INVOKABLE bool checkPsnRedirectURL(const QUrl &url) const;
    Q_INVOKABLE bool handlePsnLoginRedirect(const QUrl &url);
    Q_INVOKABLE void stopAutoConnect();
    Q_INVOKABLE void setConsolePin(int index, QString console_pin);
    Q_INVOKABLE QString openPsnLink();
    Q_INVOKABLE void initPsnAuth(const QUrl &url, const QJSValue &callback);
    Q_INVOKABLE void psnCancel(bool stop_thread);
    Q_INVOKABLE void refreshPsnToken(bool fromUi = false);

    // ---- UI overhaul (U3) ----
    Q_INVOKABLE void connectToHostId(const QString &id);
    // The ways to reach a linked console: { psn, address, tailscale, useTailscale }, see ui/RouteText.js
    Q_INVOKABLE QVariantMap connectRoutes(const QString &id) const;
    // Like connectToHostId, but over the chosen route: "psn", "address" or "tailscale"
    Q_INVOKABLE void connectToHostVia(const QString &id, const QString &route);
    Q_INVOKABLE void openTailscale();
    Q_INVOKABLE bool wakeUpHostId(const QString &id);
    Q_INVOKABLE bool deleteHostId(const QString &id);
    Q_INVOKABLE bool hideHostId(const QString &id);
    Q_INVOKABLE bool setConsolePinId(const QString &id, const QString &pin);
    // Ends the app with exit code 0 or 1 in the test store (CHIAKI_TEST_STORE), so a script gets the result;
    // does nothing with the player's own settings.
    Q_INVOKABLE void finishSelfTest(bool ok);
    Q_INVOKABLE void refreshPsnDevices();
    Q_INVOKABLE void retryLastConnect();
    Q_INVOKABLE void cancelConnect();
    Q_INVOKABLE void reconnectSession();
    Q_INVOKABLE void startPsnSignIn();
    Q_INVOKABLE bool submitPsnRedirect(const QString &text);
    Q_INVOKABLE void cancelPsnSignIn();
    Q_INVOKABLE void psnSignOut();
    Q_INVOKABLE void openEmbeddedPsnLogin();
    Q_INVOKABLE void autoRegisterDuid(const QString &duid, bool playAfter);
    Q_INVOKABLE void registerWithPin(const QString &address, const QString &pin, const QString &consolePin, bool ps5, bool playAfter, int target = 0);
    Q_INVOKABLE void cancelRegistration();
    Q_INVOKABLE void probeConsole(const QString &address);
    Q_INVOKABLE QString addManualHostAddress(const QString &address, const QString &mac = QString());
    Q_INVOKABLE bool isLiveSetting(const QString &name) const;
    Q_INVOKABLE void noteInputSource(bool controller);
    Q_INVOKABLE void beginControllerMapping(bool reset_mapping);
    Q_INVOKABLE void creatingControllerMapping(bool creating_controller_mapping);
    Q_INVOKABLE void updateButton(int chiaki_button, QString physical_button, int new_index);
    Q_INVOKABLE void controllerMappingSelectButton();
    Q_INVOKABLE void controllerMappingReset();
    Q_INVOKABLE void controllerMappingQuit();
    Q_INVOKABLE void controllerMappingButtonQuit();
    Q_INVOKABLE void controllerMappingApply();
    Q_INVOKABLE void autoRegister();
#if CHIAKI_GUI_ENABLE_STEAM_SHORTCUT
    Q_INVOKABLE void createSteamShortcut(QString shortcutName, QString launchOptions, const QJSValue &callback, QString steamDir);
#endif
#ifdef CHIAKI_HAVE_WEBENGINE
    Q_INVOKABLE void setWebEngineHints(QQuickWebEngineProfile *profile);
    Q_INVOKABLE void clearCookies(QQuickWebEngineProfile *profile);
#endif

signals:
    void sessionChanged(StreamSession *session);
    void systemInfoChanged();
    void psnConnect(StreamSession *session, const QString &duid, const bool &ps5);
    void showPsnView();
    void connectStateChanged();
    void controllersChanged();
    void currentControllerMappingChanged();
    void currentControllerTypeChanged();
    void controllerMappingInProgressChanged();
    void controllerMappingDefaultMappingChanged();
    void controllerMappingButtonSelected(QString button);
    void controllerMappingAlteredChanged();
    void controllerMappingSteamControllerSelected();
    void enableAnalogStickMappingChanged();
    void discoveryActiveChanged();
    void hostsChanged();
    void hiddenHostsChanged();
    void psnTokenChanged();
    void psnCredsExpired();
    void autoConnectChanged();
    void wakeupStartInitiated();
    void wakeupStartFailed();
    void windowTypeUpdated(WindowType type);
    void streamStatsChanged();

    void error(const QString &title, const QString &text);
    void sessionError(const QString &title, const QString &text);
    void sessionPinDialogRequested();
    void sessionStopDialogRequested();
    void registDialogRequested(const QString &host, bool ps5, const QString &duid);
    void psnLoginAccountIdDone(const QString &accountId);
    void psnLoginAccountIdError(const QString &error);

    // ---- UI overhaul (U3) ----
    void notice(const QString &level, const QString &title, const QString &text, const QString &action);
    void psnDevicesChanged();
    void connectProgressChanged();
    void reconnectingChanged();
    void psnSignInStateChanged(const QString &stage, const QString &message);
    void registrationActiveChanged();
    void registrationLog(const QString &line);
    void registrationFinished(bool ok, const QString &reason, const QString &message, const QString &hostId);
    void probeFinished(const QString &address, bool found, bool ps5, const QString &name, const QString &state, const QString &mac, bool registered);
    void lastVideoPipelineChanged();
    void lastInputFromControllerChanged();
    // Automatic chose Away (PSN) but the round trip stayed under 5 ms: shown once a day as a stream toast.
    void locationHint(const QString &text);

private:
    QVariantMap stream_stats;
    QString active_decoder;
    struct DisplayServer {
        bool valid = false;

        DiscoveryHost discovery_host = {};
        ManualHost manual_host;
        bool discovered = false;

        PsnHost psn_host;
        QString duid;
        RegisteredHost registered_host;
        bool registered = false;
        bool psn_only = false;
        bool display = true;
        QString id;
        QString route; // chosen by the player: "psn", "address" or "tailscale", empty = automatic

        // Linked, and there is a way to it. displayServerById also finds a console that only the settings know.
        bool CanPlay() const { return valid && registered && (psn_only || !GetHostAddr().isEmpty()); }
        QString GetHostAddr() const { return discovered ? discovery_host.host_addr : manual_host.GetHost(); }
        bool IsPS5() const { return discovered ? discovery_host.ps5 :
            (registered ? chiaki_target_is_ps5(registered_host.GetTarget()) : (psn_only ? psn_host.IsPS5() : true)); }
    };
    struct PsnHostsResult {
        bool ok = false;
        QMap<QString, PsnHost> hosts;
        QMap<QString, PsnHost> nickname_hosts;
        QVariantList devices;
    };

    // The host list in display order; hosts(), displayServerAt() and displayServerById() all use it, so a card
    // and the backend lookup always agree. entries (optional) receives the QML maps.
    QList<DisplayServer> buildDisplayServers(QVariantList *entries) const;
    DisplayServer displayServerAt(int index) const;
    DisplayServer displayServerById(const QString &id) const;
    DisplayServer displayServerVia(const QString &id, const QString &route) const;
    // The way Play takes to the console of this card (Settings::AutomaticRoute)
    DisplayServer automaticServer(const DisplayServer &card) const;
    // The address of the last connect, right after it: the search has not found the console again yet
    DisplayServer lastAddressServer(const DisplayServer &card) const;
    bool atHome(const DisplayServer &server) const;
    QString psnRoute(const QString &id) const;
    bool prefersPsn(const DisplayServer &card) const;
    bool waitsForPsnList(const DisplayServer &card) const;
    // Play has to wait until the search has told whether the saved home address of this console answers
    bool waitsForSearch(const DisplayServer &card) const;
    void tryAutoConnect();
    void retryPsnList();
    QString displayNameOf(const DisplayServer &server) const;
    void connectToServer(const DisplayServer &server, QString nickname);
    // The console of the running session again, with the current settings and the same window
    StreamSessionConnectInfo connectInfoAgain() const;
    // After the pause the connect in reconnect_info, or the end of reconnecting. The old session is gone.
    void continuePsnReconnect(int pause_ms, const QString &error);
    // With the stored sign-in, once the PSN connection before it is cleaned up
    void createPsnSession(StreamSessionConnectInfo info, int waited_ms = 0);
    void startPsnConnect(const StreamSessionConnectInfo &info, const QString &host_id, const QString &host_name, bool registering);
    void setupPsnTimers();
    void applyDiscoveryState();
    void setProgress(const QString &phase, const QVariantMap &changes = {});
    void resetProgress();
    void failConnect(const QString &error, bool can_retry = true, const QString &notice_action = QString());
    void setReconnecting(bool on);
    void reconnectFailed(const QString &error);
    void handlePsnCredsExpired();
    void setSignInStage(const QString &stage, const QString &message = QString());
    void startPsnCodeExchange(const QString &code);
    void checkClipboardForPsnRedirect();
    void finishRegistration(bool ok, const QString &reason, const QString &message, const QString &host_id);
    QString saveRegisteredHost(const RegisteredHost &rhost, const QString &address, bool broadcast);
    bool startRegist(const ChiakiRegistInfo &info, const QString &address, bool broadcast, bool play_after, const QJSValue &callback);
    void startPlayAfter(const QString &host_id);
    void tryPlayAfter();
    void snapshotSessionStartSettings();
    void setLastVideoPipeline(const QString &text);
    PsnHostsResult fetchPsnHosts(QString psn_token, QSet<QString> registered_nicknames, size_t ps4_registered, uint32_t log_mask);
    void applyPsnHostsResult(const PsnHostsResult &result);
    QString hostIdForMac(const HostMAC &mac) const { return QStringLiteral("mac:") + mac.ToString(); }
    bool sendWakeup(const DisplayServer &server);
    bool sendWakeup(const QString &host, const QByteArray &regist_key, bool ps5);
    void updateControllers();
    void updateControllerMappings();
    void updateDiscoveryHosts();
    void updatePsnHosts();
    void updateAudioVolume();
    void resumeFromSleep();
    void wokeUp();
    uint32_t getStreamShortcut() const;
    void updateStreamShortcut();
    QString getExecutable();
    void teardownSession();
    bool streamRunningOrStarting() const;

    Settings *settings = {};
    QmlSettings *settings_qml = {};
    AppUpdater *updater = {};
    UpdateNotice *update_notice = {};
    QmlMainWindow *window = {};
    enum class FrameFilter { None, Smooth, IntelVpp };
    FrameFilter frame_filter = FrameFilter::None; // what the last frame came out of, frame thread only
    bool filters_off_last = false; // decoder side: Smooth / Intel VPP skipped while the picture filters are off
    StreamSession *session = {};
    QThread *frame_thread = {};
    QTimer *psn_reconnect_timer = {};
    QTimer *psn_auto_connect_timer = {};
    QTimer *psn_list_retry_timer = {}; // after a failed first try to get the console list
    int psn_list_retries = 0;
    QTimer *wakeup_start_timer = {};
    QTimer *wakeup_resend_timer = {};
    int psn_reconnect_tries = 0;
    QThread psn_connection_thread;
    PsnConnectState psn_connect_state;
    DiscoveryManager discovery_manager;
    QList<QString> waking_sleeping_nicknames;
    QHash<int, QmlController*> controllers;
    DisplayServer regist_dialog_server;
    StreamSessionConnectInfo session_info = {};
    // Automatic retry of a PSN connection that timed out (first try after registration often does).
    int psn_auto_retries_left = 1;
    // Adaptive bitrate bookkeeping for the running session (main thread), see adaptivebitrate.h.
    bool abr_location_remote = true;              // place of this session (Away = true)
    unsigned int abr_used_kbps = 0, abr_cap_kbps = 0; // requested this session / configured cap (0 = automatic)
    AbrSampler abr;
    QTimer *abr_timer = {};
    QString abr_start_line, abr_location_line;    // logged at session start and again at the first frame
    bool abr_start_relogged = false;
    bool abr_active = false;                      // first frame seen: the session is evaluated at quit
    int abr_ticks = 0;                            // seconds since the first frame
    bool location_hint_watch = false;             // "home network over PSN" check, seconds 5-35
    QAtomicInt abr_first_frame_pending;           // set by createSession, taken by the frame thread
    void evaluateAutoBitrate();
    void abrFirstFrame();
    void abrTick();
    SystemdInhibit *sleep_inhibit = {};
    NetworkWatch *network_watch = {};
#ifdef Q_OS_MACOS
    MacWakeSleep *mac_wake_sleep = {};
#elif defined(Q_OS_WINDOWS)
    WindowsWakeSleep *windows_wake_sleep = {};
#endif
    bool controller_mapping_default_mapping = false;
    bool controller_mapping_altered = false;
    bool updating_psn_hosts = false;
    QFutureWatcher<PsnHostsResult> psn_hosts_watcher;
    bool disable_zero_copy = false;
    // Even frame cadence (framepacer.h), every OS. smooth_frames_wanted stays false off Windows (Smooth
    // 30 -> 60 is D3D11 compute).
    bool smooth_frames_wanted = false;
    std::unique_ptr<FramePacer> frame_pacer;
    void setupFramePacer(unsigned int stream_fps);
    mutable QVariantMap caps_map;           // caps(), filled on first use
    QVariantMap system_info;                // systemInfo(), filled on first use / refreshSystemInfo()
#ifdef Q_OS_WIN
    bool intelRenderGpu() const;            // Intel decode choices: the Vulkan device, else DXGI adapter 0
    std::unique_ptr<IntelVpp> intel_vpp = std::make_unique<IntelVpp>();
    std::unique_ptr<FrameInterp> frame_interp = std::make_unique<FrameInterp>();
    // D3D11 -> Vulkan zero-copy (see d3d11vkbridge.h). zc_* without atomics: frame thread only.
    QAtomicInteger<int> zc_bridge_wanted = 0;   // set per session on the main thread
    QAtomicInteger<int> zc_new_session = 0;     // main thread -> frame thread: a new session started
    std::shared_ptr<D3D11VkBridge> zc_bridge;
    bool zc_path_logged = false;
    QString zc_cpu_reason;                      // why the last d3d11 frame did not go over the bridge
    QString zc_off_reason;                      // why zc_bridge_wanted is 0 (set with it)
#endif
    QMutex hw_transfer_state_mutex;
    QSet<int> logged_hw_transfer_formats;
    QSet<int> logged_hw_transfer_failures;
    QAtomicInteger<int> pending_recovered_frame = 0;
    Controller *controller_mapping_controller = {};
    QMap<QString, QStringList> controller_guids_to_update = {};
    int controller_mapping_id = -1;
    QString controller_mapping_controller_guid = "";
    QString controller_mapping_controller_vid_pid = "";
    QString controller_mapping_controller_type = "";
    QMap<QString, QStringList> controller_mapping_controller_mappings = {};
    QMap<QString, QStringList> controller_mapping_applied_controller_mappings = {};
    QMap<QString, QString> controller_mapping_physical_button_mappings = {};
    QMap<QString, QString> controller_mapping_original_controller_mappings = {};
    bool controller_mapping_reset_requested = false;
    bool controller_mapping_in_progress = false;
    bool enable_analog_stick_mapping = false;
    bool resume_session = false;
    bool settings_allocd = false;
    HostMAC auto_connect_mac = {};
    QString auto_connect_nickname = "";
    QString wakeup_nickname = "";
    bool wakeup_start = false;
    QMap<QString, PsnHost> psn_hosts = {};
    QMap<QString, PsnHost> psn_nickname_hosts = {};

    // ---- UI overhaul (U3) state ----
    QVariantList psn_devices_raw;               // every PS5 on the account (duid, name, ps5, remotePlayEnabled)
    bool psn_devices_loading = false;
    bool psn_token_refreshing = false;          // refreshAuth() runs; the devices are loaded after it
    QDateTime psn_devices_updated_at;
    bool psn_hosts_refresh_again = false;       // a refresh was requested while one was running
    QVariantMap connect_progress;
    QTimer *countdown_timer = {};               // 1 s ticks for connectProgress.secondsLeft
    int countdown_left = 0;
    QString last_connect_id;                    // retryLastConnect()
    QString last_connect_route;                 // the route chosen for it (DisplayServer::route)
    QString last_connect_address;               // empty over PSN
    QString current_host_id, current_host_name; // the console the current connect / session is for
    bool current_host_ps5 = true;
    bool reconnecting_session = false;
    bool connect_canceled = false;              // a PSN connect was cancelled: no failure state
    bool session_started = false;               // session->Start() ran (sessionChanged(session) was emitted)
    quint64 connect_generation = 0;             // bumps on cancel; async steps of an older connect give up
    bool reconnect_pending = false;             // waiting for the old session to quit
    int reconnect_pause_ms = 0;                 // from then until the new connect
    PsnReconnect psn_reconnect;
    StreamSessionConnectInfo reconnect_info = {};
    QString psn_signin_stage, psn_signin_message;
    QString psn_signin_url;                     // the one login URL of the running sign-in
    QTimer *psn_signin_timer = {};              // 10 min clipboard watch
    bool psn_signin_exchanging = false;
    QString psn_signin_last_code;
    QmlRegist *active_regist = {};
    bool regist_active = false;
    bool regist_play_after = false;
    bool regist_broadcast = false;
    QString regist_address;
    QString regist_reason;                      // derived from the library log
    QString regist_message;
    bool auto_regist_play_after = false;
    bool auto_regist_pending = false;           // a PSN link (autoRegister) runs: token refresh .. AutoRegistSucceeded
    bool play_after_psn_requested = false;
    QHash<QString, QString> probe_macs;         // address -> MAC from probeConsole (addManualHostAddress links it)
    bool auto_regist_running = false;
    QString play_after_id;                      // connect to this host once it is resolvable
    QTimer *play_after_timer = {};
    QString last_video_pipeline, video_path_detail;
    VideoPathState video_path; // plan of this session, main thread; the counters are added per window
    QVariantMap session_start_settings;
    int fec_failures = 0;
    bool last_input_from_controller = false;
#ifdef CHIAKI_HAVE_WEBENGINE
    SecUaRequestInterceptor * request_interceptor = {};
#endif
};

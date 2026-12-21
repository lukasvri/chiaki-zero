#pragma once

#include "streamsession.h"
#include "settings.h"
#include "displayrefresh.h"
#include "picturelogic.h"

#include <QMutex>
#include <QAtomicInteger>
#include <QWindow>
#include <QQuickWindow>
#include <QLoggingCategory>
#include <deque>
#include <atomic>
#include <memory>

#include "d3d11vkbridge.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext_vulkan.h>
#include <libplacebo/opengl.h>
#include <libplacebo/options.h>
#include <libplacebo/vulkan.h>
#include <libplacebo/renderer.h>
#include <libplacebo/shaders/custom.h>
#include <libplacebo/utils/frame_queue.h>
#include <libplacebo/log.h>
#include <libplacebo/cache.h>
}

#include <vulkan/vulkan.h>
#if defined(Q_OS_LINUX)
#include <xcb/xcb.h>
#include <vulkan/vulkan_xcb.h>
#include <vulkan/vulkan_wayland.h>
#elif defined(Q_OS_MACOS)
#include <vulkan/vulkan_metal.h>
#elif defined(Q_OS_WIN)
#include <vulkan/vulkan_win32.h>
#endif

Q_DECLARE_LOGGING_CATEGORY(chiakiGui);

class Settings;
class StreamSession;
class QmlBackend;
class QOffscreenSurface;
class QOpenGLContext;
class QOpenGLFramebufferObject;
class QWidget;
class QLabel;
class QVBoxLayout;
class QHBoxLayout;
class QFrame;
class QTimer;
class StatsOverlayWidget;
class BufferedPlaybackPacerThread;
class DeferredPresentPacerThread;
class DeferredSwapThread;

class QmlMainWindow : public QWindow
{
    Q_OBJECT
public:
    // A saved window geometry, moved and shrunk so it lies on a connected screen's available area
    // (a monitor that is gone, another DPI or a too large saved size left the window off-screen).
    static QRect FitToScreens(const QRect &geometry);
private:
    Q_PROPERTY(bool hasVideo READ hasVideo NOTIFY hasVideoChanged)
    Q_PROPERTY(int droppedFrames READ droppedFrames NOTIFY droppedFramesChanged)
    Q_PROPERTY(bool keepVideo READ keepVideo WRITE setKeepVideo NOTIFY keepVideoChanged)
    Q_PROPERTY(bool loadingTransitionComplete READ loadingTransitionComplete NOTIFY loadingTransitionCompleteChanged)
    Q_PROPERTY(VideoMode videoMode READ videoMode WRITE setVideoMode NOTIFY videoModeChanged)
    Q_PROPERTY(float ZoomFactor READ zoomFactor WRITE setZoomFactor NOTIFY zoomFactorChanged)
    Q_PROPERTY(VideoPreset videoPreset READ videoPreset WRITE setVideoPreset NOTIFY videoPresetChanged)
    // Picture mode (Ctrl+R cycles, F1 panel): 0 = normal (preset processing), 1 = no filter (fills the window like
    // normal, plain spline16 scaling, no sharpening / deband / hooks / Intel VPP / smooth), 2 = original 1:1 (as 1 but
    // pixel for pixel, centred). originalView = mode != 0. Not saved: every session starts with the normal picture.
    Q_PROPERTY(bool originalView READ originalView WRITE setOriginalView NOTIFY originalViewChanged)
    Q_PROPERTY(int pictureMode READ pictureMode WRITE setPictureMode NOTIFY originalViewChanged)
    Q_PROPERTY(bool directStream READ directStream NOTIFY directStreamChanged)
    Q_PROPERTY(int runtimeRendererBackend READ runtimeRendererBackend CONSTANT)
    Q_PROPERTY(QString rendererFallbackReason READ rendererFallbackReason CONSTANT)
    Q_PROPERTY(double queueDepthAverage READ queueDepthAverage NOTIFY queueDepthAverageChanged)
    Q_PROPERTY(double pendingFrameAge READ pendingFrameAge NOTIFY pendingFrameAgeChanged)
    // Last mouse position in window coordinates, updated on every mouse move (also while the moves go
    // to the stream session, so QML hover UI such as the top bar still works). pointerNearTop is true
    // while the pointer is within the top 6 px of the window.
    Q_PROPERTY(QPointF streamPointerPos READ streamPointerPos NOTIFY streamPointerPosChanged)
    Q_PROPERTY(bool pointerNearTop READ pointerNearTop NOTIFY pointerNearTopChanged)
    // In-stream stats (updated once a second while a session runs, see presentStatsTimer):
    // presentedFps = swaps per second, displayRefreshHz = refresh of the window's screen,
    // displayRefreshMatched = the monitor was switched to match the stream (DisplayRefreshMatcher),
    // pipelineStats = PipelineStats::Snapshot() (last completed 5 s window, ms per stage).
    Q_PROPERTY(double presentedFps READ presentedFps NOTIFY presentStatsChanged)
    Q_PROPERTY(int displayRefreshHz READ displayRefreshHz NOTIFY presentStatsChanged)
    Q_PROPERTY(bool displayRefreshMatched READ displayRefreshMatched NOTIFY presentStatsChanged)
    Q_PROPERTY(QVariantMap pipelineStats READ pipelineStats NOTIFY presentStatsChanged)

public:
    enum class UpdateRequestReason {
        Unknown,
        SceneChanged,
        RenderRequested,
        Timer,
        QueueStoredFrame,
        QueueReset,
        PendingFrame,
        Replay,
        PlaceboReset,
        FinalizePending,
        NoSwapchain,
        VSync
    };
    Q_ENUM(UpdateRequestReason);

    enum class VideoMode {
        Normal,
        Stretch,
        Zoom
    };
    Q_ENUM(VideoMode);

    enum class VideoPreset {
        Fast,
        Default,
        HighQuality,
        HighQualitySpatial,
        HighQualityAdvancedSpatial,
        Custom
    };
    Q_ENUM(VideoPreset);

    QmlMainWindow(Settings *settings,  bool exit_app_on_stream_exit = false);
    QmlMainWindow(const StreamSessionConnectInfo &connect_info);
    ~QmlMainWindow();
    void updateWindowType(WindowType type);
    void setSettings(Settings *new_settings);

    bool hasVideo() const;
    int droppedFrames() const;
    void increaseDroppedFrames();

    bool directStream() const;
    int runtimeRendererBackend() const { return static_cast<int>(render_backend); }
    QString rendererFallbackReason() const { return renderer_fallback_reason; }
    bool loadingTransitionComplete() const { return loading_transition_complete.loadAcquire() != 0; }

    bool keepVideo() const;
    void setKeepVideo(bool keep);

    VideoMode videoMode() const;
    void setVideoMode(VideoMode mode);

    float zoomFactor() const;
    void setZoomFactor(float factor);

    bool originalView() const { return picture_mode.load(std::memory_order_acquire) != 0; }
    void setOriginalView(bool on) { setPictureMode(on ? 2 : 0); }
    int pictureMode() const { return picture_mode.load(std::memory_order_acquire); }
    void setPictureMode(int mode);

    double queueDepthAverage() const;
    double pendingFrameAge() const;
    QPointF streamPointerPos() const { return stream_pointer_pos; }
    bool pointerNearTop() const { return pointer_near_top; }
    double presentedFps() const { return presented_fps; }
    int displayRefreshHz() const { return display_refresh_hz; }
    bool displayRefreshMatched() const { return display_refresh.Active(); }
    QVariantMap pipelineStats() const { return pipeline_stats; }
    QString describePlaceboDiscardReason(qint64 now_us) const;

    bool amdCard() const;
    bool nvidiaCard() const;
    // PCI vendor of the Vulkan device that renders (0x8086 Intel, 0x10de NVIDIA, 0x1002 AMD); 0 before the
    // Vulkan device exists or with the OpenGL renderer.
    quint32 vulkanVendorId() const { return vk_device_props.vendorID; }
    QString vulkanDeviceName() const { return QString::fromUtf8(vk_device_props.deviceName); }
    bool wasMaximized() const { return was_maximized; };
    bool isWindowAdjustable() const { return is_window_adjustable; }
    void setWindowAdjustable(bool adjustable) { is_window_adjustable = adjustable; }

    void fullscreenTime();
    void normalTime();

    bool isStreamWindowAdjustable() { return is_stream_window_adjustable; }
    void setStreamWindowAdjustable(bool adjustable) { is_stream_window_adjustable = adjustable; }

    QmlBackend *getBackend();

    VideoPreset videoPreset() const;
    int rcasAppliedPct() const { return balanced_rcas_applied_pct.load(std::memory_order_acquire); }
    // What render() really ran in the last frame (scaler, colour edges, deband, RCAS), for the stats overlays;
    // falls back to the preset's plan before the first frame.
    Q_INVOKABLE QString renderChainLabel() const;
    // Re-reads the Upscaling preset from the current Settings (profile switch, settings import).
    void syncVideoPresetFromSettings();
    void setVideoPreset(VideoPreset mode);

    Q_INVOKABLE void grabInput();
    Q_INVOKABLE void releaseInput();
    Q_INVOKABLE void requestOverlayUpdate();
    Q_INVOKABLE void setOverlayInteractionActive(bool active);
    Q_INVOKABLE void setStatsOverlayActive(bool active);
    Q_INVOKABLE void noteLoadingTransitionComplete();
    Q_INVOKABLE void presentStartupWarmupFrame(unsigned width, unsigned height, bool hdr);
    // Re-applies (or restores) the monitor refresh match, e.g. after settings.matchRefresh changed.
    Q_INVOKABLE void refreshDisplayMatch();
    // Same as F11.
    Q_INVOKABLE void toggleFullscreen();
    // While a session has the mouse (not grabbed), mouse events inside this rectangle (window
    // coordinates) go to QML instead of the stream, e.g. the top hover bar. Empty rect = none.
    Q_INVOKABLE void setQmlMouseRegion(const QRectF &rect);
    void armVerbosePlaceboQuietWindow();
    bool startupWarmupFrameActive() const { return startup_warmup_frame_active; }

public slots:
    void resetPlaceboQueue();
    void schedulePlaceboReset();
    void queuePlaceboReset(bool preserve_timeline);

    void updatePlacebo();
    void updateUpscaleSharpness();
    void updateVSync();
    void updateVulkanDeferredSwap();
    void show();
    void presentFrame(ChiakiFfmpegFrame frame, int32_t frames_lost, qint64 decoder_delivery_us = 0);

    AVBufferRef *vulkanHwDeviceCtx();
    // Set per session by QmlBackend::createSession: Intel "auto" picked Vulkan video decode.
    void setIntelAutoVulkanDecode(bool on) { intel_auto_vulkan_decode.store(on); }
    // D3D11VA decoder device on the same adapter as the Vulkan renderer (Windows + Vulkan only, else nullptr).
    // Owned by the window; the decoder takes its own reference.
    AVBufferRef *d3d11HwDeviceCtx();
    // D3D11 -> Vulkan zero-copy bridge (Windows + Vulkan only, else nullptr). Created on first use; safe to
    // call from the frame thread.
    std::shared_ptr<D3D11VkBridge> d3d11VkBridge();
    void disableD3D11VkBridge(const char *reason);

signals:
    void hasVideoChanged();
    void droppedFramesChanged();
    void keepVideoChanged();
    void videoModeChanged();
    void zoomFactorChanged();
    void originalViewChanged();
    void videoPresetChanged();
    void menuRequested();
    // F2 from the keyboard during a stream (StreamView cycles statsLevel 0 -> 1 -> 2 -> 0)
    void statsCycleRequested();
    void presentStatsChanged();
    void directStreamChanged();
    void queueDepthAverageChanged();
    void pendingFrameAgeChanged();
    void loadingTransitionCompleteChanged();
    void statsOverlayActiveChanged();
    void streamPointerPosChanged();
    void pointerNearTopChanged();

private:
    friend class BufferedPlaybackPacerThread;
    friend class DeferredPresentPacerThread;
    friend class DeferredSwapThread;

    struct PendingFrameEntry;

    bool makeOpenGLContextCurrent();
    void doneOpenGLContextCurrent();

    void init(Settings *settings, bool exit_app_on_stream_exit = false);
    pl_gpu placeboGpu() const;
    void update();
    void scheduleUpdate(bool force = false);
    void scheduleUpdate(bool force, UpdateRequestReason reason);
    void scheduleBufferedUpdate();
    void scheduleBufferedUpdate(UpdateRequestReason reason);
    void updateStatsOverlayGeometry();
    bool statsOverlayActive() const { return stats_overlay_visible; }
    void armQuickNeedSync(const char *reason);
    void scheduleRenderIfBacklog(UpdateRequestReason reason = UpdateRequestReason::PendingFrame);
    void handleBufferedPlaybackWake(qint64 timer_fire_us);
    void completeStartupVideoVisibility(quint64 generation);
    bool throttleFramePresentation(double interval_s);
    void handleDeferredPresentWake(qint64 timer_fire_us);
    bool enqueueDeferredSwap(qint64 submit_begin_us,
                             int queue_depth_at_submit,
                             int depth_limit,
                             bool pending_frame_waiting,
                             bool pending_overflow_waiting,
                             qint64 present_interval_us,
                             qint64 present_submit_interval_us);
    void finalizeDeferredPresentIfIdle();
    void processDeferredSwapTask(qint64 submit_begin_us,
                                 int queue_depth_at_submit,
                                 int depth_limit,
                                 bool pending_frame_waiting,
                                 bool pending_overflow_waiting,
                                 qint64 present_interval_us,
                                 qint64 present_submit_interval_us);
    void drainDeferredSwaps();
    void setStreamMaxFPS(unsigned int max_fps);
    // QmlBackend: a FramePacer spaces this session's frames, so the present throttle is skipped
    // (CHIAKI_EXP_THROTTLE=1 keeps it). Without a pacer the upstream throttle stays.
    void setFramePacerActive(bool active);
    // Matches the monitor refresh to the stream while a session runs (see displayrefresh.h)
    void updateDisplayRefresh();
    void createSwapchain();
    void destroySwapchain();
    void resizeSwapchain();
    void updateSwapchain();
    void drainRenderThread();
    void sync();
    void beginFrame();
    void handleQuickHoldFailure(VkResult result, bool submitted, qint64 begin_us);
    void retryQuickHold();
    void endProcessSoon();
    void endFrame();
    void render();
    // Clears the Vulkan startup marker once Vulkan has presented a frame; callable from any thread
    void confirmVulkanStartup();
    void guardVulkanVideoStartup();
    void finishVulkanVideoStartup();
    void handleVulkanDeviceLost(const QString &reason);
    // relaunch_with_opengl false: the renderer was fine (the decoder lost the device), relaunch with Vulkan
    // and show fallback_reason as a notice there (CHIAKI_DECODER_FALLBACK_NOTICE).
    void handleVulkanRendererFallback(const QString &title, const QString &message, const QString &fallback_reason,
                                      bool relaunch_with_opengl = true);
    void applyPendingFrame();
    void queuePendingFrameRelease();
    bool applyPendingFrameIfQueueHasCapacity();
    bool hasPendingFrame() const;
    bool hasPendingFrameOverflow();
    bool pendingFrameOverflowEnabled() const;
    int effectiveQueueDepthLimit() const;
    int pendingFrameOverflowLimit(int submission_depth_limit) const;
    void clearPendingFrameStateLocked();
    void prunePendingFramesBeforeLocked(double cutoff_pts);
    void insertPendingOverflowLocked(PendingFrameEntry entry);
    bool takePendingFrameLocked(PendingFrameEntry &entry);
    bool dropPendingFrameLocked();
    void resetQueueDepthTracking();
    bool promotePendingFrameFromOverflowLocked();
    bool storePendingFrame(ChiakiFfmpegFrame &frame, bool take_ownership = false, bool synthetic_warmup = false);
    bool storeResetSeedFrame(const AVFrame *frame, double pts, float duration, quint64 generation);
    bool storeResetSeedFromPendingFrame(quint64 generation);
    bool cloneNewestPendingFrameLocked(AVFrame *&clone, double &pts, float &duration, uint64_t *stored_us = nullptr);
    bool applyKeptFrameSnapshot();
    bool applyResetSeedFrame(quint64 generation);
    bool queueStoredFrame(AVFrame *frame, double pts, float duration,
                          void (*discard_cb)(const struct pl_source_frame *),
                          bool synthetic_warmup = false);
    void refreshPendingFrameAge();
    void snapshotPendingFrame();
    bool handleShortcut(QKeyEvent *event);
    // A real keyboard key (not one synthesized by QmlController for a gamepad button).
    static bool isPhysicalKeyEvent(const QKeyEvent *event);
    // Session running and the mouse captured for mouse aim (see StreamSession::MouseCaptured).
    bool streamMouseCaptured() const;
    void updateStreamPointer(const QPointF &pos, bool inside);
    QPointF stream_pointer_pos;
    bool pointer_near_top = false;
    QRectF qml_mouse_region;
    bool qml_mouse_pressed = false;   // a press inside qml_mouse_region went to QML: its release follows
    bool qml_mouse_hover = false;     // the last move went to QML (inside qml_mouse_region)
    void updatePresentStats();
    void refreshBalancedScalerCache(bool log_always = false);
    QTimer *present_stats_timer = nullptr;
    quint64 present_stats_last_count = 0;
    qint64 present_stats_last_us = 0;
    double presented_fps = 0.0;
    int display_refresh_hz = 0;
    QVariantMap pipeline_stats;
    // Balanced preset scalers, from settings (balancedUpscaler / balancedChromaLanczos, chiaki_exp
    // override-aware). Written on the GUI thread (updatePlacebo, session start), read per frame by render().
    std::atomic<const struct pl_filter_config *> balanced_upscaler_cfg{nullptr};
    std::atomic<bool> balanced_chroma_lanczos{false};
    std::atomic<bool> balanced_deband{true};
    std::atomic<int> picture_mode{0};
    // Balanced sharpening percent (settings upscaleSharpness / CHIAKI_EXP_UPSCALE_SHARPNESS). Written on the
    // GUI thread by refreshBalancedScalerCache (debounced 250 ms on slider changes), read by render().
    std::atomic<int> balanced_sharpness_pct{100};
    // Percent of the RCAS hook actually in use (set by render() only after a successful rebuild), for the
    // stats overlay label, so a failed parse never shows a percent that is not applied.
    std::atomic<int> balanced_rcas_applied_pct{100};
    // The filter of that hook. Not always the one from the settings, see DetailFilterFor in picturelogic.h.
    std::atomic<DetailFilter> applied_detail_filter{DetailFilter::ZeroWave};
    // Published by render() for every frame with a picture: RenderFlag bits + the main scaler it used.
    enum RenderFlag { RenderValid = 1, RenderCfl = 2, RenderDeband = 4, RenderRcas = 8, RenderOtherHook = 16, RenderAntiring = 32 };
    std::atomic<int> render_flags{0};
    std::atomic<const char *> render_scaler_name{nullptr};
    QTimer *upscale_sharpness_debounce = nullptr;
    bool event(QEvent *event) override;
    QObject *focusObject() const override;
    void updateQueueDepthAverage(int depth);
    void updatePendingFrameAge(double age);
    void snapshotLastFrame(AVFrame *frame, double pts, float duration, bool take_ownership = false);
    void clearSnapshotFrame();
    bool hasBufferedWork();
    bool enqueueKeptFrame(double queue_pts_origin_hint, bool deinterlace_enabled, double &used_origin);
    double queuePtsOriginCached() const;
    void setQueuePtsOriginCached(double queue_pts_origin);
    const struct pl_filter_config *effectiveFrameMixerConfig(const struct pl_render_params *render_params = nullptr) const;
    bool effectiveFrameMixerEnabled(const struct pl_render_params *render_params = nullptr) const;
    bool configuredFrameMixerEnabledForScheduling() const;
    bool has_video = false;
    struct pl_queue_params qparams;
    struct pl_frame_mix frame_mix;
    // frame_mix points at frames owned by placebo_queue, and pl_queue_reset frees them, so
    // render() marks the mix in use until it returns; both guarded by placebo_state_mutex
    bool frame_mix_in_use = false;
    // A timestamp rollback that arrived while frame_mix was in use; the next stored frame resets
    // the queue for it. Guarded by placebo_state_mutex
    bool queue_rollback_pending = false;
    quint64 placebo_queue_resets = 0;
    // Direct rendering retains the displayed mapping and replaces only pending input.
    bool bypass_frame_queue = true;
    QMutex direct_frame_mutex;
    AVFrame *direct_pending_frame = nullptr;
    struct pl_frame direct_frame = {};
    QAtomicInteger<int> direct_frame_reset = 0;
    uint64_t ts_start = 0;
    double queue_pts_origin = -1.0;
    double newest_queued_frame_pts = -1.0;
    bool playback_started = false;
    bool preserve_playback_timeline = false;
    bool was_maximized = false;
    bool amd_card = false;
    bool nvidia_card = false;
    bool direct_stream = false;
    std::atomic<qint64> queue_pts_origin_cached_us = -1;
    uint64_t next_frame_target_us = 0;
    double last_throttle_interval_s = 0.0;
    QAtomicInteger<int> present_backpressure_active = 0;
    QAtomicInteger<int> present_pace_timer_rearm = 0;
    QAtomicInteger<int> present_pacing_reset_pending = 0;
    QAtomicInteger<int> ui_priority_update_pending = 0;
    QAtomicInteger<int> overlay_interaction_active = 0;
    bool keep_video = false;
    RenderBackend render_backend = RenderBackend::Vulkan;
    int grab_input = 0;
    int dropped_frames = 0;
    bool is_window_adjustable = false;
    bool is_stream_window_adjustable = false;
    QAtomicInteger<int> dropped_frames_current = 0;
    bool going_full = false;
    VideoMode video_mode = VideoMode::Normal;
    float zoom_factor = 0;
    VideoPreset video_preset = VideoPreset::HighQuality;
    Settings *settings = {};

    QmlBackend *backend = {};
    StreamSession *session = {};
    AVBufferRef *vulkan_hw_dev_ctx = nullptr;
    AVBufferRef *d3d11_hw_dev_ctx = nullptr;
    QMutex d3d11_vk_bridge_mutex;
    std::shared_ptr<D3D11VkBridge> d3d11_vk_bridge;
    bool d3d11_vk_bridge_tried = false; // guarded by d3d11_vk_bridge_mutex
    bool d3d11_vk_bridge_dead = false;  // device lost / shut down: never hand it out again
    void shutdownD3D11VkBridge();
    std::atomic<double> queue_depth_average{0.0};
    QAtomicInteger<int> queue_depth_cached = 0;
    double pending_frame_age = 0.0;
    uint64_t last_placebo_reset_ts = 0;
    uint64_t pending_frame_stored_us = 0;
    mutable QMutex pending_frame_age_mutex;
    bool startup_warmup_preserve_next_session_change = false;

    pl_cache placebo_cache = {};
    pl_log placebo_log = {};
    pl_vk_inst placebo_vk_inst = {};
    pl_vulkan placebo_vulkan = {};
    pl_opengl placebo_opengl = {};
    pl_swapchain placebo_swapchain = {};
    pl_renderer placebo_renderer = {};
    pl_queue placebo_queue = {};
    std::array<pl_tex, 8> placebo_tex{};
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    int vk_decode_queue_index = -1;
    QSize swapchain_size;
    QThread *render_thread = {};
    bool owns_render_thread = false;
    QMutex render_schedule_mutex;
    QMutex placebo_state_mutex;
    QMutex placebo_swapchain_mutex;
    bool render_scheduled = false;
    bool render_pending = false;
    QAtomicInteger<int> render_pending_during_cycle = 0;
    QAtomicInteger<int> last_update_request_reason = 0;
    QAtomicInteger<int> queue_stored_frame_pending = 0;
    QAtomicInteger<int> pending_frame_submission_active = 0;
    QMutex pending_frame_mutex;
    struct PendingFrameEntry {
        AVFrame *frame = nullptr;
        double pts = 0.0;
        float duration = 0.0f;
        double queue_origin = 0.0;
        uint64_t stored_us = 0;
        bool synthetic_warmup = false;
    };
    AVFrame *pending_frame = nullptr;
    std::deque<PendingFrameEntry> pending_frame_overflow;
    bool pending_frame_synthetic_warmup = false;
    double pending_pts = 0.0;
    float pending_duration = 0.0f;
    double pending_frame_queue_origin = 0.0;
    QAtomicInteger<int> pending_frame_present = 0;
    QAtomicInteger<int> pending_frame_release_queued = 0;
    QAtomicInteger<qint64> pending_frame_release_queued_us = 0;
    QMutex reset_seed_mutex;
    AVFrame *reset_seed_frame = nullptr;
    double reset_seed_pts = 0.0;
    float reset_seed_duration = 0.0f;
    quint64 reset_seed_generation = 0;
    QAtomicInteger<quint64> snapshot_generation = 0;
    QAtomicInteger<quint64> pending_reset_snapshot_generation = 0;
    QAtomicInteger<quint64> last_reset_snapshot_generation = 0;
    QAtomicInteger<int> stream_session_active = 0;
    QMutex kept_frame_mutex;
    AVFrame *kept_frame = nullptr;
    double kept_frame_pts = 0.0;
    float kept_frame_duration = 0.0f;
    AVFrame *fallback_frame = nullptr;
    QAtomicInteger<int> swapchain_recreate_pending = 0;
    QAtomicInteger<int> vulkan_device_lost = 0; // any Vulkan renderer fallback (device lost or stalled swapchain/surface)
    std::atomic<bool> intel_auto_vulkan_decode{false}; // read on the render thread (handleVulkanDeviceLost)
    QAtomicInteger<int> vulkan_device_lost_for_real = 0; // VK_ERROR_DEVICE_LOST itself (handleVulkanDeviceLost)
    QAtomicInteger<int> renderer_cache_flush_pending = 0;
    QAtomicInteger<int> placebo_reset_pending = 0;
    QAtomicInteger<int> placebo_reset_preserve_timeline = 0;
    QAtomicInteger<int> reset_seed_capture_active = 0;
    QAtomicInteger<quint64> reset_seed_capture_generation = 0;
    QAtomicInteger<quint64> placebo_reset_throttle_generation = 0;
    QAtomicInteger<int> render_active = 0;
    QAtomicInteger<int> deferred_present_in_flight = 0;
    QAtomicInteger<int> startup_video_visible_pending = 0;
    QAtomicInteger<int> startup_first_real_frame_queued_pending_visibility = 0;
    QAtomicInteger<int> loading_transition_complete = 0;
    QAtomicInteger<int> startup_video_visible_refresh_pending = 0;
    QAtomicInteger<int> stats_overlay_active = 0;
    StatsOverlayWidget *stats_overlay_widget = nullptr;
    bool stats_overlay_visible = false;
    QAtomicInteger<quint64> startup_video_visible_generation = 0;
    bool startup_warmup_frame_active = false;
    bool vulkan_deferred_swap_enabled = false;
    bool present_vsync_enabled = true;

    QVulkanInstance *qt_vk_inst = {};
    QOpenGLContext *qt_gl_context = {};
    QOffscreenSurface *qt_gl_offscreen_surface = {};
    QQmlEngine *qml_engine = {};
    QQuickWindow *quick_window = {};
    QQuickRenderControl *quick_render = {};
    QQuickItem *quick_item = {};
    BufferedPlaybackPacerThread *buffered_pace_thread = {};
    DeferredPresentPacerThread *present_pace_thread = {};
    DeferredSwapThread *deferred_swap_thread = {};
    VkFormat quick_vk_format = VK_FORMAT_UNDEFINED;
    pl_tex quick_tex = {};
    QOpenGLFramebufferObject *quick_fbo = {};
    VkSemaphore quick_sem = VK_NULL_HANDLE;
    uint64_t quick_sem_value = 0;
    QAtomicInteger<int> quick_hold_timed_out = 0; // the GPU has not finished the hand-over that signals quick_sem_value
    int quick_hold_failures = 0; // in a row, render thread only (beginFrame)
    qint64 quick_hold_failure_first_us = 0;
    VkImage quick_vk_image = VK_NULL_HANDLE;
    bool quick_frame = false;
    QAtomicInteger<int> quick_need_sync = 0;
    QAtomicInteger<int> quick_need_render = 0;
    qint64 quick_begin_wait_last_us = 0;
    int quick_render_skip_next = 0;
    QAtomicInteger<int> update_pending = 0;
    QAtomicInteger<int> schedule_frame_mixer_active = 0;
    double source_frame_interval_ms = 16.6667;
    double stream_configured_frame_interval_ms = 16.6667;
    DisplayRefreshMatcher display_refresh;
    QAtomicInteger<qint64> last_schedule_update_us = 0;
    QAtomicInteger<qint64> last_render_dispatch_us = 0;
    QAtomicInteger<qint64> last_render_entry_us = 0;
    QAtomicInteger<qint64> last_render_idle_us = 0;
    QAtomicInteger<qint64> last_swap_return_us = 0;
    QAtomicInteger<qint64> last_present_complete_us = 0;
    QAtomicInteger<qint64> last_present_target_us = 0;
    QAtomicInteger<qint64> last_present_wakeup_target_us = 0;
    QAtomicInteger<qint64> swap_to_start_gap_estimate_us = 0;
    QAtomicInteger<qint64> start_frame_block_estimate_us = 0;
    QAtomicInteger<qint64> render_submit_estimate_us = 0;
    QAtomicInteger<int> surface_create_failures = 0;
    qint64 surface_create_failure_first_us = 0;
    QAtomicInteger<int> swapchain_start_failures = 0;
    qint64 swapchain_start_failure_first_us = 0;
    QAtomicInteger<int> buffered_timer_fired = 0;
    qint64 last_update_us = 0;
    qint64 next_buffered_update_us = 0;
    qint64 last_buffered_interval_us = 0;
    QString renderer_fallback_reason;
    QString startup_notice; // Vulkan is tried again after an unclean exit, shown by show()
    QTimer *vulkan_video_startup_timer = nullptr;
    QTimer *vulkan_video_proven_timer = nullptr; // runs from the first picture of a stream
    QAtomicInteger<int> vulkan_startup_confirmed = 0;
    VkPhysicalDeviceProperties vk_device_props = {};
    VkPhysicalDeviceDriverProperties vk_device_driver_props = {};
    pl_options renderparams_opts = {};
    bool renderparams_changed = false;
    const struct pl_hook *rcas_hook = nullptr;
    // Chroma-from-luma 4:2:0 chroma upsampling (Balanced and Best presets, gui/res/shaders/CfL.glsl)
    const struct pl_hook *cfl_hook = nullptr;
    // Optional user-supplied mpv/libplacebo .glsl hook (CHIAKI_EXP_EXTRA_HOOK, e.g. SSimSuperRes.glsl).
    const struct pl_hook *extra_post_hook = nullptr;
    // Detail filter setting: 0 = ZeroWave-43, 1 = RCAS
    std::atomic<int> sharpen_mode_idx{0};
    // Balanced-only sharpen hook with substituted SHARPNESS (render thread only).
    const struct pl_hook *balanced_rcas_hook = nullptr;
    int balanced_rcas_built_pct = 100;
    DetailFilter detail_filter_built = DetailFilter::ZeroWave;

    struct {
        PFN_vkGetDeviceProcAddr vkGetDeviceProcAddr;
#if defined(Q_OS_LINUX)
        PFN_vkCreateXcbSurfaceKHR vkCreateXcbSurfaceKHR;
        PFN_vkCreateWaylandSurfaceKHR vkCreateWaylandSurfaceKHR;
#elif defined(Q_OS_MACOS)
        PFN_vkCreateMetalSurfaceEXT vkCreateMetalSurfaceEXT;
#elif defined(Q_OS_WIN)
        PFN_vkCreateWin32SurfaceKHR vkCreateWin32SurfaceKHR;
#endif
        PFN_vkDestroySurfaceKHR vkDestroySurfaceKHR;
        PFN_vkWaitSemaphores vkWaitSemaphores;
        PFN_vkGetPhysicalDeviceQueueFamilyProperties vkGetPhysicalDeviceQueueFamilyProperties;
        PFN_vkGetPhysicalDeviceProperties2 vkGetPhysicalDeviceProperties2;
    } vk_funcs;

    friend class QmlBackend;
};

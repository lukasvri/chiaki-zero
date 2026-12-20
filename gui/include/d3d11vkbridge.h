// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// D3D11 -> Vulkan zero-copy handoff for d3d11va-decoded frames (Windows only).
//
// Today a d3d11va frame is copied to system memory (av_hwframe_transfer_data) and uploaded again by
// libplacebo. The bridge instead copies the decoded NV12 surface on the GPU into one slot of a small
// pool of shared NV12 textures that are imported into the libplacebo Vulkan device once:
//   - D3D11 -> Vulkan: a shared ID3D11Fence, imported as a Vulkan timeline semaphore, is signalled after
//     the copy; libplacebo waits for it (pl_frame.acquire -> pl_vulkan_release_ex).
//   - Vulkan -> D3D11: a libplacebo-local timeline semaphore is signalled when rendering is done with a
//     slot (pl_frame.release -> pl_vulkan_hold_ex). Before a slot is reused the CPU checks its counter;
//     D3D11 never waits on a Vulkan-signalled fence.
// Submit() never blocks: without a free slot it returns nullptr and the caller does the old readback.
//
// The result of Submit() is a "ticket" frame: a metadata-only AVFrame (format NV12, data[0] == nullptr,
// no hw_frames_ctx) whose buf[0] refers to the slot. It survives av_frame_clone (the slot stays reserved
// until the last reference is gone) and is recognised with IsTicket(). Map it with MapTicket() instead of
// pl_map_avframe_ex() and unmap every pl_frame with UnmapFrame() instead of pl_unmap_avframe().
//
// On other platforms everything compiles to no-op stubs (Create returns nullptr, IsTicket returns false).
// The class has no Qt dependency so offline test harnesses can link it directly.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

extern "C" {
#include <libavutil/frame.h>
}
#include <libplacebo/vulkan.h>

struct pl_frame;

class D3D11VkBridge
{
public:
    // level: 0 = info, 1 = warning
    using LogFn = void (*)(int level, const char *msg);

    static constexpr int kPoolSize = 8;           // shared NV12 slots per (D3D11 device, frame size)
    static constexpr int kSelfCheckFrames = 3;    // bridge frames compared byte-exact against readback per session
    static constexpr int64_t kFenceLagLimitUs = 100000; // D3D11 fence completion lag that disables the bridge
    // During the self-check frames, Submit() queues this many 4K texture copies on the decoder's D3D11 context in
    // front of the slot copy. The copy then finishes well after Vulkan starts waiting for it, so a missing or
    // broken D3D11 -> Vulkan fence wait shows up as a mismatch in SelfCheck() instead of passing by luck.
    static constexpr int kSelfCheckDelayCopies = 6;

    // nullptr when unsupported (not Windows, missing Vulkan extensions, no LUID); *why gets the reason.
    static std::shared_ptr<D3D11VkBridge> Create(pl_vulkan vk, LogFn log, std::string *why);
    ~D3D11VkBridge();
    D3D11VkBridge(const D3D11VkBridge &) = delete;
    D3D11VkBridge &operator=(const D3D11VkBridge &) = delete;

    // Value of the CHIAKI_D3D11_VK_BRIDGE switch: unset/empty or anything else -> on (default);
    // "0", "off", "false", "no" (any case) -> off.
    static bool EnabledBySwitch(const char *value);
    // EnabledBySwitch(getenv("CHIAKI_D3D11_VK_BRIDGE")); the client reads the switch via chiaki_exp_get instead.
    static bool EnabledByEnvironment();

    // A D3D11VA AVHWDeviceContext on the DXGI adapter whose LUID matches the Vulkan device (so the decoder's
    // surfaces can be copied into the shared slots). nullptr on failure; *info gets a one-line description.
    static AVBufferRef *CreateMatchingD3D11Device(pl_vulkan vk, std::string *info);
    // false if the D3D11 device behind a D3D11VA AVHWDeviceContext was removed (TDR) and must be recreated.
    static bool D3D11DeviceUsable(AVBufferRef *hw_device_ctx);

    // Ticket frames (see above).
    static bool IsTicket(const AVFrame *frame);
    // Fills *out like pl_map_avframe_ex would (colour/crop from the frame, planes = imported textures,
    // acquire/release = cross-API sync). false if the ticket's pool is gone.
    static bool MapTicket(pl_gpu gpu, const AVFrame *ticket, struct pl_frame *out);
    // Ticket-aware replacement for pl_unmap_avframe().
    static void UnmapFrame(pl_gpu gpu, struct pl_frame *frame);

    // Frame thread: start of a stream session (re-enables after a per-session disable, restarts the self-check).
    void BeginSession();
    // Submit() is worth calling (not disabled for this session, not shut down).
    bool Active() const;
    // Frame thread: GPU copy of an AV_PIX_FMT_D3D11 / NV12 frame into a free slot. Returns a ticket frame
    // (caller owns it) or nullptr with the reason in *why_not (when given). Never waits on the GPU.
    AVFrame *Submit(const AVFrame *hw, std::string *why_not = nullptr);
    // The first kSelfCheckFrames tickets of a session (and of every new pool) still need SelfCheck().
    bool SelfCheckPending() const;
    // Frame thread, blocking (startup / new pool only). hw is the AV_PIX_FMT_D3D11 frame the ticket was made from.
    // Order matters: first the ticket's Vulkan planes are downloaded (that GPU copy must wait on the D3D11 fence,
    // and Submit() delayed the slot copy behind kSelfCheckDelayCopies of D3D11 work), only then hw is read back
    // with av_hwframe_transfer_data and both are compared byte by byte. So the check covers the import (layout,
    // format, memory) and the D3D11 -> Vulkan wait. It also requires the ticket to cover its whole slot and the
    // rectangle the renderer shows for it (pl_frame crop) to equal the readback path's, so a crop / size mix-up
    // (cut-out or magnified picture with correct bytes) fails too. On any difference or error the bridge is disabled for the
    // session. *readback gets the readback frame (NV12, caller frees) when the transfer worked, else nullptr.
    // Returns true when identical; *result describes the outcome.
    bool SelfCheck(const AVFrame *ticket, const AVFrame *hw, AVFrame **readback, std::string *result);
    int SelfCheckPassed() const { return self_check_passed.load(); }
    // Turn the bridge off for the rest of the session (logged once unless quiet).
    void Disable(const char *reason, bool quiet = false);
    // Frees all Vulkan and D3D11 objects (waits for the GPU). Must run before pl_vulkan_destroy and with no
    // pl_render_* call in flight. Outstanding tickets stay valid as frames but no longer map.
    void Shutdown();
    // For VK_ERROR_DEVICE_LOST: like Shutdown() but without waiting for the GPU (no pl_gpu_finish); the
    // imported images, memory and semaphores are destroyed directly, which Vulkan permits on a lost device.
    // Must run before pl_vulkan_destroy and with no pl_render_* call in flight.
    void Abandon();

    std::string DisabledReason() const;
    std::string Describe() const; // e.g. "8 x 1920x1080 NV12"
    // Submit() calls that found no free slot since the last call (frame fell back to readback).
    uint64_t TakeNoSlotCount() { return no_slot_count.exchange(0); }

    // Test hook (offline harness only): pick the lowest free slot instead of round-robin, so a slot is reused
    // right after Vulkan released it. That makes the Vulkan -> D3D11 reuse guard (sem_vk >= vk_done) decide.
    void SetTestReuseLowestSlot(bool on) { test_lowest_slot.store(on); }

    struct Pool;

private:
    D3D11VkBridge() = default;
    void LogF(int level, const char *fmt, ...);
#ifdef _WIN32
    bool EnsurePool(const AVFrame *hw, std::string *why);
    void CollectRetired(bool force);
#endif

    struct Impl;
    std::unique_ptr<Impl> impl;
    LogFn log = nullptr;

    mutable std::mutex mutex;            // pools, submit, shutdown
    std::shared_ptr<Pool> pool;          // current pool
    std::vector<std::shared_ptr<Pool>> retired;
    std::atomic<bool> shut_down{false};
    std::atomic<bool> session_disabled{false};
    std::string disabled_reason;         // guarded by mutex
    std::atomic<int> self_check_left{0};
    std::atomic<int> self_check_passed{0};
    std::atomic<uint64_t> no_slot_count{0};
    std::atomic<bool> test_lowest_slot{false};
};

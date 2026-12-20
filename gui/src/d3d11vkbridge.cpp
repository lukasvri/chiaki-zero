// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// D3D11 -> Vulkan zero-copy handoff, see d3d11vkbridge.h.
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef VK_USE_PLATFORM_WIN32_KHR
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#include <windows.h>
#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_win32.h>
#endif

#include "d3d11vkbridge.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>

extern "C" {
#include <libavutil/buffer.h>
#include <libavutil/hwcontext.h>
#include <libavutil/pixdesc.h>
#ifdef _WIN32
#include <libavutil/hwcontext_d3d11va.h>
#endif
}

#define PL_LIBAV_IMPLEMENTATION 0
#include <libplacebo/utils/libav.h>
#include <libplacebo/renderer.h>

// Tag stored as the AVBuffer opaque of a ticket's buf[0]; its address identifies ticket frames.
static const int kTicketTag = 0x7a637462; // "zctb"

bool D3D11VkBridge::EnabledBySwitch(const char *v)
{
    if (!v)
        return true;
    while (*v == ' ' || *v == '\t')
        v++;
    std::string s(v);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n'))
        s.pop_back();
    for (char &c : s)
        c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    return !(s == "0" || s == "off" || s == "false" || s == "no");
}

bool D3D11VkBridge::EnabledByEnvironment()
{
    return EnabledBySwitch(getenv("CHIAKI_D3D11_VK_BRIDGE"));
}

bool D3D11VkBridge::IsTicket(const AVFrame *frame)
{
    return frame && frame->buf[0] && !frame->hw_frames_ctx
        && av_buffer_get_opaque(frame->buf[0]) == static_cast<const void *>(&kTicketTag);
}

void D3D11VkBridge::LogF(int level, const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (log)
        log(level, buf);
    else
        fprintf(stderr, "%s\n", buf);
}

std::string D3D11VkBridge::DisabledReason() const
{
    std::lock_guard<std::mutex> lk(mutex);
    return disabled_reason;
}

bool D3D11VkBridge::Active() const
{
    return !shut_down.load(std::memory_order_acquire) && !session_disabled.load(std::memory_order_acquire);
}

bool D3D11VkBridge::SelfCheckPending() const
{
    return self_check_left.load(std::memory_order_acquire) > 0;
}

void D3D11VkBridge::Disable(const char *reason, bool quiet)
{
    {
        std::lock_guard<std::mutex> lk(mutex);
        if (session_disabled.exchange(true))
            return;
        disabled_reason = reason ? reason : "unknown";
    }
    if (!quiet)
        LogF(1, "[zerocopy] D3D11->Vulkan bridge disabled for this session: %s; frames use the CPU readback path",
         reason ? reason : "unknown");
}

#ifndef _WIN32
// ------------------------------------------------------------------------------------------------
// Stubs for other platforms.
struct D3D11VkBridge::Impl {};
struct D3D11VkBridge::Pool {};

std::shared_ptr<D3D11VkBridge> D3D11VkBridge::Create(pl_vulkan, LogFn, std::string *why)
{
    if (why)
        *why = "D3D11->Vulkan bridge is Windows-only";
    return nullptr;
}
AVBufferRef *D3D11VkBridge::CreateMatchingD3D11Device(pl_vulkan, std::string *info)
{
    if (info)
        *info = "D3D11 is Windows-only";
    return nullptr;
}
bool D3D11VkBridge::D3D11DeviceUsable(AVBufferRef *) { return false; }
D3D11VkBridge::~D3D11VkBridge() = default;
bool D3D11VkBridge::MapTicket(pl_gpu, const AVFrame *, struct pl_frame *) { return false; }
void D3D11VkBridge::UnmapFrame(pl_gpu gpu, struct pl_frame *frame) { pl_unmap_avframe(gpu, frame); }
void D3D11VkBridge::BeginSession() {}
AVFrame *D3D11VkBridge::Submit(const AVFrame *, std::string *why_not)
{
    if (why_not)
        *why_not = "not supported on this platform";
    return nullptr;
}
bool D3D11VkBridge::SelfCheck(const AVFrame *, const AVFrame *, AVFrame **readback, std::string *result)
{
    if (readback)
        *readback = nullptr;
    if (result)
        *result = "not supported on this platform";
    return false;
}
void D3D11VkBridge::Shutdown() { shut_down.store(true); }
void D3D11VkBridge::Abandon() { shut_down.store(true); }
std::string D3D11VkBridge::Describe() const { return std::string(); }

#else
// ------------------------------------------------------------------------------------------------
namespace {

struct VkFns {
    PFN_vkGetPhysicalDeviceProperties2 GetPhysicalDeviceProperties2 = nullptr;
    PFN_vkGetPhysicalDeviceMemoryProperties GetPhysicalDeviceMemoryProperties = nullptr;
    PFN_vkGetDeviceProcAddr GetDeviceProcAddr = nullptr;
    PFN_vkCreateImage CreateImage = nullptr;
    PFN_vkDestroyImage DestroyImage = nullptr;
    PFN_vkGetImageMemoryRequirements2 GetImageMemoryRequirements2 = nullptr;
    PFN_vkAllocateMemory AllocateMemory = nullptr;
    PFN_vkFreeMemory FreeMemory = nullptr;
    PFN_vkBindImageMemory BindImageMemory = nullptr;
    PFN_vkGetMemoryWin32HandlePropertiesKHR GetMemoryWin32HandlePropertiesKHR = nullptr;
    PFN_vkCreateSemaphore CreateSemaphore = nullptr;
    PFN_vkDestroySemaphore DestroySemaphore = nullptr;
    PFN_vkImportSemaphoreWin32HandleKHR ImportSemaphoreWin32HandleKHR = nullptr;
    PFN_vkGetSemaphoreCounterValue GetSemaphoreCounterValue = nullptr;
};

int64_t now_us()
{
    return std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool has_ext(pl_vulkan vk, const char *e)
{
    for (int i = 0; i < vk->num_extensions; i++)
        if (!strcmp(vk->extensions[i], e))
            return true;
    return false;
}

template <typename T> void release_com(T *&p)
{
    if (p) {
        p->Release();
        p = nullptr;
    }
}

} // namespace

struct D3D11VkBridge::Impl {
    pl_vulkan vk = nullptr;
    pl_gpu gpu = nullptr;
    VkFns f;
    uint8_t luid[VK_LUID_SIZE] = {};
    std::vector<uint32_t> qfs; // queue families for CONCURRENT sharing
    VkPhysicalDeviceMemoryProperties mem_props = {};
};

struct D3D11VkBridge::Pool {
    struct Slot {
        ID3D11Texture2D *d3d = nullptr;
        HANDLE handle = nullptr;
        VkImage img = VK_NULL_HANDLE;
        VkDeviceMemory mem = VK_NULL_HANDLE;
        pl_tex tex = nullptr;
        std::atomic<bool> busy{false};       // a ticket for this slot exists
        std::atomic<bool> held{false};       // libplacebo does not own the image (D3D11 may write after vk_done)
        std::atomic<uint64_t> vk_done{0};    // sem_vk value after which Vulkan is done with the current content
        int acquired = 0;                    // nested pl_frame.acquire count, guarded by hold_mutex
    };

    // Set at creation, constant afterwards
    pl_gpu gpu = nullptr;
    VkDevice device = VK_NULL_HANDLE;
    const VkFns *f = nullptr;
    AVBufferRef *device_ref = nullptr;           // the decoder's AVHWDeviceContext (D3D11VA)
    AVD3D11VADeviceContext *dhw = nullptr;
    ID3D11DeviceContext4 *ctx4 = nullptr;
    int w = 0, h = 0;
    Slot slots[kPoolSize];
    ID3D11Fence *fence = nullptr;                // D3D11 -> Vulkan, shared
    HANDLE fence_handle = nullptr;
    VkSemaphore sem_d3d = VK_NULL_HANDLE;        // imported fence
    VkSemaphore sem_vk = VK_NULL_HANDLE;         // libplacebo-local timeline, Vulkan -> CPU check

    std::atomic<bool> alive{false};
    std::mutex hold_mutex;                       // orders sem_vk signal values with their submissions
    uint64_t vk_val = 0;                         // last sem_vk value handed out, guarded by hold_mutex

    // Frame thread only (under the bridge mutex)
    uint64_t d3d_val = 0;
    int next_slot = 0;
    struct Signal { uint64_t value; int64_t t_us; };
    Signal signals[16] = {};
    int signal_pos = 0;
    ID3D11Texture2D *delay_tex[2] = {};          // self-check frames only: D3D11 work queued in front of the slot copy
    bool geometry_logged = false;                // first frame of this pool: source / slot / crop geometry logged

    uint64_t CounterValue() const
    {
        uint64_t v = 0;
        if (f->GetSemaphoreCounterValue(device, sem_vk, &v) != VK_SUCCESS)
            return 0;
        return v;
    }

    // Caller holds hold_mutex. libplacebo owns the image again after this (Vulkan waits for D3D11's copy).
    void ReleaseToPlacebo(Slot &s, uint64_t ready)
    {
        struct pl_vulkan_release_params rp = {};
        rp.tex = s.tex;
        rp.layout = VK_IMAGE_LAYOUT_GENERAL;
        rp.qf = VK_QUEUE_FAMILY_EXTERNAL;
#ifndef D3D11VKBRIDGE_TEST_BREAK_D3D11_WAIT
        rp.semaphore.sem = sem_d3d;
        rp.semaphore.value = ready;
#else
        (void) ready; // negative control for the offline harness: Vulkan does not wait for D3D11's copy
#endif
        pl_vulkan_release_ex(gpu, &rp);
        s.held.store(false, std::memory_order_release);
    }

    // Caller holds hold_mutex. Takes the image back from libplacebo; sem_vk reaches vk_done when the GPU is done.
    bool HoldFromPlacebo(Slot &s)
    {
        struct pl_vulkan_hold_params hp = {};
        hp.tex = s.tex;
        hp.layout = VK_IMAGE_LAYOUT_GENERAL;
        hp.qf = VK_QUEUE_FAMILY_EXTERNAL;
        hp.semaphore.sem = sem_vk;
        hp.semaphore.value = vk_val + 1;
        if (!pl_vulkan_hold_ex(gpu, &hp))
            return false;
        vk_val++;
        s.vk_done.store(vk_val, std::memory_order_release);
        s.held.store(true, std::memory_order_release);
        return true;
    }

    bool AllIdle() const
    {
        for (const Slot &s : slots)
            if (s.busy.load(std::memory_order_acquire) || (s.tex && !s.held.load(std::memory_order_acquire)))
                return false;
        return true;
    }

    void ReleaseDelayTextures()
    {
        release_com(delay_tex[0]);
        release_com(delay_tex[1]);
    }

    // Frees everything. The GPU must be idle with respect to this pool (pl_gpu_finish done by the caller).
    // device_lost: VK_ERROR_DEVICE_LOST, skip the GPU wait (destroying the objects is still allowed).
    void Destroy(bool device_lost = false)
    {
        alive.store(false, std::memory_order_release);
        for (Slot &s : slots) {
            if (s.tex)
                pl_tex_destroy(gpu, &s.tex);
        }
        if (gpu && !device_lost)
            pl_gpu_finish(gpu); // wrapped textures may be destroyed lazily; images go after this
        ReleaseDelayTextures();
        for (Slot &s : slots) {
            if (s.img)
                f->DestroyImage(device, s.img, nullptr);
            if (s.mem)
                f->FreeMemory(device, s.mem, nullptr);
            s.img = VK_NULL_HANDLE;
            s.mem = VK_NULL_HANDLE;
            if (s.handle)
                CloseHandle(s.handle);
            s.handle = nullptr;
            release_com(s.d3d);
        }
        if (sem_d3d)
            f->DestroySemaphore(device, sem_d3d, nullptr);
        sem_d3d = VK_NULL_HANDLE;
        if (sem_vk)
            pl_vulkan_sem_destroy(gpu, &sem_vk);
        if (fence_handle)
            CloseHandle(fence_handle);
        fence_handle = nullptr;
        release_com(fence);
        release_com(ctx4);
        dhw = nullptr;
        av_buffer_unref(&device_ref);
    }
};

namespace {

struct Ticket {
    std::shared_ptr<D3D11VkBridge::Pool> pool;
    int slot = 0;
    uint64_t ready = 0;
};

void ticket_free(void *opaque, uint8_t *data)
{
    (void) opaque;
    Ticket *t = reinterpret_cast<Ticket *>(data);
    t->pool->slots[t->slot].busy.store(false, std::memory_order_release);
    delete t;
}

Ticket *ticket_of(const AVFrame *frame)
{
    return D3D11VkBridge::IsTicket(frame) ? reinterpret_cast<Ticket *>(frame->buf[0]->data) : nullptr;
}

bool ticket_acquire(pl_gpu, struct pl_frame *frame)
{
    AVBufferRef *ref = static_cast<AVBufferRef *>(frame->user_data);
    Ticket *t = reinterpret_cast<Ticket *>(ref->data);
    D3D11VkBridge::Pool &p = *t->pool;
    std::lock_guard<std::mutex> lk(p.hold_mutex);
    if (!p.alive.load(std::memory_order_acquire))
        return false;
    D3D11VkBridge::Pool::Slot &s = p.slots[t->slot];
    if (s.acquired++ == 0 && s.held.load(std::memory_order_acquire))
        p.ReleaseToPlacebo(s, t->ready);
    return true;
}

void ticket_release(pl_gpu, struct pl_frame *frame)
{
    AVBufferRef *ref = static_cast<AVBufferRef *>(frame->user_data);
    Ticket *t = reinterpret_cast<Ticket *>(ref->data);
    D3D11VkBridge::Pool &p = *t->pool;
    std::lock_guard<std::mutex> lk(p.hold_mutex);
    D3D11VkBridge::Pool::Slot &s = p.slots[t->slot];
    if (s.acquired > 0 && --s.acquired == 0 && p.alive.load(std::memory_order_acquire)
        && !s.held.load(std::memory_order_acquire)) {
        // On failure the slot stays un-held and is never reused (Submit skips it).
        p.HoldFromPlacebo(s);
    }
}

} // namespace

bool D3D11VkBridge::MapTicket(pl_gpu gpu, const AVFrame *ticket, struct pl_frame *out)
{
    (void) gpu;
    Ticket *t = ticket_of(ticket);
    if (!t || !t->pool || !t->pool->alive.load(std::memory_order_acquire))
        return false;
    const Pool::Slot &s = t->pool->slots[t->slot];
    if (!s.tex || s.tex->params.format->num_planes != 2)
        return false;

    pl_frame_from_avframe(out, ticket);
    if (out->num_planes != 2)
        return false;
    struct pl_plane_data data[4] = {};
    pl_plane_data_from_pixfmt(data, &out->repr.bits, static_cast<AVPixelFormat>(ticket->format));
    out->planes[0].texture = s.tex->planes[0];
    out->planes[1].texture = s.tex->planes[1];
    out->acquire = ticket_acquire;
    out->release = ticket_release;
    out->user_data = av_buffer_ref(ticket->buf[0]);
    if (!out->user_data) {
        *out = {};
        return false;
    }
    return true;
}

void D3D11VkBridge::UnmapFrame(pl_gpu gpu, struct pl_frame *frame)
{
    if (!frame)
        return;
    if (frame->acquire == ticket_acquire) {
        AVBufferRef *ref = static_cast<AVBufferRef *>(frame->user_data);
        av_buffer_unref(&ref);
        *frame = {};
        return;
    }
    pl_unmap_avframe(gpu, frame);
}

std::shared_ptr<D3D11VkBridge> D3D11VkBridge::Create(pl_vulkan vk, LogFn log, std::string *why)
{
    auto fail = [why](const char *msg) -> std::shared_ptr<D3D11VkBridge> {
        if (why)
            *why = msg;
        return nullptr;
    };
    if (!vk || !vk->gpu)
        return fail("no Vulkan device");
    if (!has_ext(vk, VK_KHR_EXTERNAL_MEMORY_WIN32_EXTENSION_NAME))
        return fail("VK_KHR_external_memory_win32 not enabled");
    if (!has_ext(vk, VK_KHR_EXTERNAL_SEMAPHORE_WIN32_EXTENSION_NAME))
        return fail("VK_KHR_external_semaphore_win32 not enabled");

    std::shared_ptr<D3D11VkBridge> b(new D3D11VkBridge());
    b->log = log;
    b->impl = std::make_unique<Impl>();
    Impl &im = *b->impl;
    im.vk = vk;
    im.gpu = vk->gpu;
    VkFns &f = im.f;
#define BRIDGE_LI(n) f.n = reinterpret_cast<PFN_vk##n>(vk->get_proc_addr(vk->instance, "vk" #n)); \
    if (!f.n) return fail("missing vk" #n);
    BRIDGE_LI(GetPhysicalDeviceProperties2)
    BRIDGE_LI(GetPhysicalDeviceMemoryProperties)
    BRIDGE_LI(GetDeviceProcAddr)
#undef BRIDGE_LI
#define BRIDGE_LD(n) f.n = reinterpret_cast<PFN_vk##n>(f.GetDeviceProcAddr(vk->device, "vk" #n)); \
    if (!f.n) return fail("missing vk" #n);
    BRIDGE_LD(CreateImage)
    BRIDGE_LD(DestroyImage)
    BRIDGE_LD(GetImageMemoryRequirements2)
    BRIDGE_LD(AllocateMemory)
    BRIDGE_LD(FreeMemory)
    BRIDGE_LD(BindImageMemory)
    BRIDGE_LD(GetMemoryWin32HandlePropertiesKHR)
    BRIDGE_LD(CreateSemaphore)
    BRIDGE_LD(DestroySemaphore)
    BRIDGE_LD(ImportSemaphoreWin32HandleKHR)
    BRIDGE_LD(GetSemaphoreCounterValue)
#undef BRIDGE_LD

    VkPhysicalDeviceIDProperties idp = {};
    idp.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES;
    VkPhysicalDeviceProperties2 p2 = {};
    p2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    p2.pNext = &idp;
    f.GetPhysicalDeviceProperties2(vk->phys_device, &p2);
    if (!idp.deviceLUIDValid)
        return fail("Vulkan device has no LUID");
    memcpy(im.luid, idp.deviceLUID, sizeof(im.luid));
    f.GetPhysicalDeviceMemoryProperties(vk->phys_device, &im.mem_props);

    // pl_vulkan_wrap requires the image to be usable by every queue family libplacebo has a pool for
    // (pl_vulkan->queues, which also lists the video-decode family the client requests via extra_queues), and
    // libplacebo's barriers treat an image as CONCURRENT whenever it has more than one pool. Mirror that exactly.
    // The field is marked deprecated but is still filled in by libplacebo 7.x.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
    const int num_queues = vk->num_queues;
    const struct pl_vulkan_queue *queues = vk->queues;
#pragma GCC diagnostic pop
    for (int i = 0; i < num_queues; i++) {
        if (queues[i].count == 0)
            continue;
        const uint32_t idx = static_cast<uint32_t>(queues[i].index);
        bool dup = false;
        for (uint32_t x : im.qfs)
            dup |= x == idx;
        if (!dup)
            im.qfs.push_back(idx);
    }
    if (im.qfs.empty())
        return fail("libplacebo reports no queue families");
    if (num_queues > 1 && im.qfs.size() < 2)
        return fail("libplacebo uses several queue pools on one family; CONCURRENT sharing is not possible");
    return b;
}

AVBufferRef *D3D11VkBridge::CreateMatchingD3D11Device(pl_vulkan vk, std::string *info)
{
    auto fail = [info](const char *msg) -> AVBufferRef * {
        if (info)
            *info = msg;
        return nullptr;
    };
    if (!vk)
        return fail("no Vulkan device");
    auto props2 = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(
        vk->get_proc_addr(vk->instance, "vkGetPhysicalDeviceProperties2"));
    if (!props2)
        return fail("missing vkGetPhysicalDeviceProperties2");
    VkPhysicalDeviceIDProperties idp = {};
    idp.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES;
    VkPhysicalDeviceProperties2 p2 = {};
    p2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    p2.pNext = &idp;
    props2(vk->phys_device, &p2);
    if (!idp.deviceLUIDValid)
        return fail("Vulkan device has no LUID");

    IDXGIFactory1 *factory = nullptr;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(&factory))))
        return fail("CreateDXGIFactory1 failed");
    int index = -1;
    char name[128] = {};
    IDXGIAdapter1 *ad = nullptr;
    for (UINT i = 0; index < 0 && factory->EnumAdapters1(i, &ad) != DXGI_ERROR_NOT_FOUND; i++) {
        DXGI_ADAPTER_DESC1 d = {};
        if (SUCCEEDED(ad->GetDesc1(&d)) && memcmp(&d.AdapterLuid, idp.deviceLUID, VK_LUID_SIZE) == 0) {
            index = static_cast<int>(i);
            WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, name, sizeof(name) - 1, nullptr, nullptr);
        }
        release_com(ad);
    }
    release_com(factory);
    if (index < 0)
        return fail("no DXGI adapter has the Vulkan device's LUID");

    char dev[16];
    snprintf(dev, sizeof(dev), "%d", index);
    AVBufferRef *ctx = nullptr;
    const int r = av_hwdevice_ctx_create(&ctx, AV_HWDEVICE_TYPE_D3D11VA, dev, nullptr, 0);
    if (r < 0 || !ctx)
        return fail("av_hwdevice_ctx_create(d3d11va) failed");
    if (info) {
        char buf[200];
        snprintf(buf, sizeof(buf), "DXGI adapter %d (%s), same LUID as the Vulkan device", index, name);
        *info = buf;
    }
    return ctx;
}

bool D3D11VkBridge::D3D11DeviceUsable(AVBufferRef *hw_device_ctx)
{
    if (!hw_device_ctx)
        return false;
    const AVHWDeviceContext *dc = reinterpret_cast<const AVHWDeviceContext *>(hw_device_ctx->data);
    if (dc->type != AV_HWDEVICE_TYPE_D3D11VA)
        return false;
    const AVD3D11VADeviceContext *d = static_cast<const AVD3D11VADeviceContext *>(dc->hwctx);
    return d->device && d->device->GetDeviceRemovedReason() == S_OK;
}

D3D11VkBridge::~D3D11VkBridge()
{
    // Shutdown() is expected before pl_vulkan_destroy. If it never ran (e.g. the device was lost and the
    // process is exiting), leak the GPU objects rather than touch a possibly destroyed device.
}

void D3D11VkBridge::BeginSession()
{
    std::lock_guard<std::mutex> lk(mutex);
    session_disabled.store(false, std::memory_order_release);
    disabled_reason.clear();
    self_check_left.store(kSelfCheckFrames, std::memory_order_release);
    self_check_passed.store(0, std::memory_order_release);
    no_slot_count.store(0);
}

std::string D3D11VkBridge::Describe() const
{
    std::lock_guard<std::mutex> lk(mutex);
    if (!pool)
        return std::string("no pool");
    char buf[128];
    snprintf(buf, sizeof(buf), "%d x %dx%d NV12 shared slots, %s", kPoolSize, pool->w, pool->h,
             impl && impl->qfs.size() > 1 ? "CONCURRENT" : "EXCLUSIVE");
    return buf;
}

// Caller holds mutex. Destroys retired pools whose tickets are gone and whose GPU work has finished.
void D3D11VkBridge::CollectRetired(bool force)
{
    for (auto it = retired.begin(); it != retired.end();) {
        Pool &p = **it;
        if (force || (p.AllIdle() && p.CounterValue() >= p.vk_val)) {
            if (!force)
                pl_gpu_finish(impl->gpu);
            p.Destroy();
            it = retired.erase(it);
        } else {
            ++it;
        }
    }
}

// Caller holds mutex. Makes `pool` match the frame's D3D11 device and size.
bool D3D11VkBridge::EnsurePool(const AVFrame *hw, std::string *why)
{
    const AVHWFramesContext *fc = reinterpret_cast<const AVHWFramesContext *>(hw->hw_frames_ctx->data);
    AVBufferRef *dev_ref = fc->device_ref;
    if (pool && pool->device_ref && pool->device_ref->data == dev_ref->data && pool->w == hw->width && pool->h == hw->height)
        return true;
    const bool replacing = pool != nullptr;
    if (pool) {
        retired.push_back(pool);
        pool.reset();
    }
    if (replacing) {
        // New shared textures / fence (size or decoder device changed): verify the new import as at session start
        self_check_left.store(kSelfCheckFrames, std::memory_order_release);
        self_check_passed.store(0, std::memory_order_release);
        LogF(0, "[zerocopy] D3D11->Vulkan bridge: new slot pool for %dx%d, startup self-check re-armed", hw->width, hw->height);
    }

    Impl &im = *impl;
    const VkFns &f = im.f;
    const VkDevice dev = im.vk->device;
    auto p = std::make_shared<Pool>();
    p->gpu = im.gpu;
    p->device = dev;
    p->f = &im.f;
    p->w = hw->width;
    p->h = hw->height;
    p->device_ref = av_buffer_ref(dev_ref);
    p->dhw = static_cast<AVD3D11VADeviceContext *>(reinterpret_cast<AVHWDeviceContext *>(dev_ref->data)->hwctx);
    auto fail = [&](const char *msg, long code) {
        if (why) {
            char buf[160];
            snprintf(buf, sizeof(buf), "%s (0x%08lx)", msg, static_cast<unsigned long>(code));
            *why = buf;
        }
        p->Destroy();
        return false;
    };
    if (!p->device_ref || !p->dhw || !p->dhw->device || !p->dhw->device_context)
        return fail("no D3D11 device", 0);
    ID3D11Device *d3d = p->dhw->device;

    // Same adapter as Vulkan
    {
        IDXGIDevice *dxgi = nullptr;
        IDXGIAdapter *ad = nullptr;
        DXGI_ADAPTER_DESC desc = {};
        HRESULT hr = d3d->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void **>(&dxgi));
        if (SUCCEEDED(hr))
            hr = dxgi->GetAdapter(&ad);
        if (SUCCEEDED(hr))
            hr = ad->GetDesc(&desc);
        release_com(ad);
        release_com(dxgi);
        if (FAILED(hr))
            return fail("cannot query the D3D11 adapter", hr);
        static_assert(sizeof(desc.AdapterLuid) == VK_LUID_SIZE, "LUID size");
        if (memcmp(&desc.AdapterLuid, im.luid, VK_LUID_SIZE) != 0)
            return fail("decoder D3D11 device is on a different adapter than Vulkan (LUID mismatch)", 0);
    }

    ID3D11Device5 *dev5 = nullptr;
    HRESULT hr = d3d->QueryInterface(__uuidof(ID3D11Device5), reinterpret_cast<void **>(&dev5));
    if (FAILED(hr))
        return fail("ID3D11Device5 unavailable", hr);
    hr = p->dhw->device_context->QueryInterface(__uuidof(ID3D11DeviceContext4), reinterpret_cast<void **>(&p->ctx4));
    if (FAILED(hr)) {
        release_com(dev5);
        return fail("ID3D11DeviceContext4 unavailable", hr);
    }
    hr = dev5->CreateFence(0, D3D11_FENCE_FLAG_SHARED, __uuidof(ID3D11Fence), reinterpret_cast<void **>(&p->fence));
    release_com(dev5);
    if (FAILED(hr))
        return fail("CreateFence(SHARED) failed", hr);
    hr = p->fence->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &p->fence_handle);
    if (FAILED(hr))
        return fail("fence CreateSharedHandle failed", hr);

    {
        VkSemaphoreTypeCreateInfo ti = {};
        ti.sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
        ti.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
        VkSemaphoreCreateInfo sci = {};
        sci.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        sci.pNext = &ti;
        VkResult vr = f.CreateSemaphore(dev, &sci, nullptr, &p->sem_d3d);
        if (vr != VK_SUCCESS)
            return fail("vkCreateSemaphore failed", vr);
        VkImportSemaphoreWin32HandleInfoKHR ii = {};
        ii.sType = VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_WIN32_HANDLE_INFO_KHR;
        ii.semaphore = p->sem_d3d;
        ii.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_D3D12_FENCE_BIT;
        ii.handle = p->fence_handle;
        vr = f.ImportSemaphoreWin32HandleKHR(dev, &ii);
        if (vr != VK_SUCCESS)
            return fail("importing the D3D11 fence into Vulkan failed", vr);
    }
    {
        struct pl_vulkan_sem_params sp = {};
        sp.type = VK_SEMAPHORE_TYPE_TIMELINE;
        sp.initial_value = 0;
        p->sem_vk = pl_vulkan_sem_create(im.gpu, &sp);
        if (!p->sem_vk)
            return fail("pl_vulkan_sem_create failed", 0);
    }

    const VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    for (int i = 0; i < kPoolSize; i++) {
        Pool::Slot &s = p->slots[i];
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = static_cast<UINT>(p->w);
        td.Height = static_cast<UINT>(p->h);
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_NV12;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        td.MiscFlags = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE;
        hr = d3d->CreateTexture2D(&td, nullptr, &s.d3d);
        if (FAILED(hr))
            return fail("CreateTexture2D(NV12, shared NT handle) failed", hr);
        IDXGIResource1 *res = nullptr;
        hr = s.d3d->QueryInterface(__uuidof(IDXGIResource1), reinterpret_cast<void **>(&res));
        if (SUCCEEDED(hr))
            hr = res->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, nullptr, &s.handle);
        release_com(res);
        if (FAILED(hr))
            return fail("texture CreateSharedHandle failed", hr);

        VkMemoryWin32HandlePropertiesKHR hp = {};
        hp.sType = VK_STRUCTURE_TYPE_MEMORY_WIN32_HANDLE_PROPERTIES_KHR;
        const VkResult hpr = f.GetMemoryWin32HandlePropertiesKHR(dev, VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT, s.handle, &hp);

        VkExternalMemoryImageCreateInfo emi = {};
        emi.sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO;
        emi.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT;
        VkImageCreateInfo ici = {};
        ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        ici.pNext = &emi;
        ici.flags = VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT; // per-plane R8 / RG8 views
        ici.imageType = VK_IMAGE_TYPE_2D;
        ici.format = VK_FORMAT_G8_B8R8_2PLANE_420_UNORM;
        ici.extent = { static_cast<uint32_t>(p->w), static_cast<uint32_t>(p->h), 1 };
        ici.mipLevels = 1;
        ici.arrayLayers = 1;
        ici.samples = VK_SAMPLE_COUNT_1_BIT;
        ici.tiling = VK_IMAGE_TILING_OPTIMAL;
        ici.usage = usage;
        ici.sharingMode = im.qfs.size() > 1 ? VK_SHARING_MODE_CONCURRENT : VK_SHARING_MODE_EXCLUSIVE;
        ici.queueFamilyIndexCount = static_cast<uint32_t>(im.qfs.size());
        ici.pQueueFamilyIndices = im.qfs.data();
        ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        VkResult vr = f.CreateImage(dev, &ici, nullptr, &s.img);
        if (vr != VK_SUCCESS)
            return fail("vkCreateImage(external NV12) failed", vr);

        VkMemoryDedicatedRequirements dr = {};
        dr.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS;
        VkMemoryRequirements2 mr = {};
        mr.sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2;
        mr.pNext = &dr;
        VkImageMemoryRequirementsInfo2 mri = {};
        mri.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2;
        mri.image = s.img;
        f.GetImageMemoryRequirements2(dev, &mri, &mr);
        const uint32_t bits = mr.memoryRequirements.memoryTypeBits
            & (hpr == VK_SUCCESS && hp.memoryTypeBits ? hp.memoryTypeBits : ~0u);
        int mt = -1;
        for (uint32_t t = 0; t < im.mem_props.memoryTypeCount && mt < 0; t++)
            if ((bits & (1u << t)) && (im.mem_props.memoryTypes[t].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
                mt = static_cast<int>(t);
        for (uint32_t t = 0; t < im.mem_props.memoryTypeCount && mt < 0; t++)
            if (bits & (1u << t))
                mt = static_cast<int>(t);
        if (mt < 0)
            return fail("no memory type for the imported texture", static_cast<long>(bits));

        VkImportMemoryWin32HandleInfoKHR imp = {};
        imp.sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_WIN32_HANDLE_INFO_KHR;
        imp.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT;
        imp.handle = s.handle;
        VkMemoryDedicatedAllocateInfo ded = {};
        ded.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO;
        ded.pNext = &imp;
        ded.image = s.img;
        VkMemoryAllocateInfo mai = {};
        mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        mai.pNext = &ded;
        mai.allocationSize = mr.memoryRequirements.size;
        mai.memoryTypeIndex = static_cast<uint32_t>(mt);
        vr = f.AllocateMemory(dev, &mai, nullptr, &s.mem);
        if (vr != VK_SUCCESS)
            return fail("importing the D3D11 texture into Vulkan failed", vr);
        vr = f.BindImageMemory(dev, s.img, s.mem, 0);
        if (vr != VK_SUCCESS)
            return fail("vkBindImageMemory failed", vr);

        struct pl_vulkan_wrap_params wp = {};
        wp.image = s.img;
        wp.width = p->w;
        wp.height = p->h;
        wp.format = VK_FORMAT_G8_B8R8_2PLANE_420_UNORM;
        wp.usage = usage;
        wp.debug_tag = PL_DEBUG_TAG;
        s.tex = pl_vulkan_wrap(im.gpu, &wp);
        if (!s.tex)
            return fail("pl_vulkan_wrap failed", 0);
        // Wrapped images start "held" (each plane). Release once as UNDEFINED and hold again in GENERAL:
        // the only layout change that may discard happens before D3D11 ever writes. Submit() does not use
        // the slot before sem_vk reaches vk_done.
        struct pl_vulkan_release_params rp0 = {};
        rp0.tex = s.tex;
        rp0.layout = VK_IMAGE_LAYOUT_UNDEFINED;
        rp0.qf = VK_QUEUE_FAMILY_IGNORED;
        pl_vulkan_release_ex(im.gpu, &rp0);
        std::lock_guard<std::mutex> lk(p->hold_mutex);
        if (!p->HoldFromPlacebo(s))
            return fail("initial pl_vulkan_hold_ex failed", 0);
    }
    pl_gpu_flush(im.gpu);
    p->alive.store(true, std::memory_order_release);
    pool = p;
    return true;
}

AVFrame *D3D11VkBridge::Submit(const AVFrame *hw, std::string *why_not)
{
    auto no = [why_not](const char *msg) -> AVFrame * {
        if (why_not)
            *why_not = msg;
        return nullptr;
    };
    if (!hw || hw->format != AV_PIX_FMT_D3D11 || !hw->hw_frames_ctx)
        return no("not a D3D11 frame");
    const AVHWFramesContext *fc = reinterpret_cast<const AVHWFramesContext *>(hw->hw_frames_ctx->data);
    if (fc->sw_format != AV_PIX_FMT_NV12)
        return no("frame format is not NV12 (P010/HDR is not validated for the bridge)");
    if (hw->width <= 0 || hw->height <= 0 || !hw->data[0])
        return no("frame has no D3D11 texture");

    std::lock_guard<std::mutex> lk(mutex);
    if (shut_down.load(std::memory_order_acquire))
        return no("bridge shut down");
    if (session_disabled.load(std::memory_order_acquire))
        return no("bridge disabled for this session");
    if (!retired.empty())
        CollectRetired(false);
    std::string why;
    if (!EnsurePool(hw, &why)) {
        // Init / import failure: off for the session (logged by Disable after the lock is gone).
        session_disabled.store(true, std::memory_order_release);
        disabled_reason = "pool init failed: " + why;
        LogF(1, "[zerocopy] D3D11->Vulkan bridge disabled for this session: %s; frames use the CPU readback path",
             disabled_reason.c_str());
        return no("pool init failed");
    }
    Pool &p = *pool;

    // Source geometry. The slot is the frame's display size (hw->width/height, FFmpeg has already taken the
    // right/bottom SPS crop off: 1080 for an H.264 stream coded as 1088) and gets the top-left p.w x p.h of the
    // decoder surface's array slice data[1]. The surface itself is the padded size (hw_frames_ctx, e.g. 1088 or
    // 1152 rows) and is never used for sizing. A box outside the surface makes CopySubresourceRegion a silent
    // no-op (the slot would keep old content), so check it instead of relying on the self-check's first frames.
    ID3D11Texture2D *src = reinterpret_cast<ID3D11Texture2D *>(hw->data[0]);
    const UINT src_index = static_cast<UINT>(reinterpret_cast<intptr_t>(hw->data[1]));
    {
        D3D11_TEXTURE2D_DESC sd = {};
        src->GetDesc(&sd);
        const size_t cl = hw->crop_left, ct = hw->crop_top, cr = hw->crop_right, cb = hw->crop_bottom;
        const char *bad = nullptr;
        if (sd.Format != DXGI_FORMAT_NV12)
            bad = "decoder surface is not DXGI_FORMAT_NV12";
        else if (sd.Width < static_cast<UINT>(p.w) || sd.Height < static_cast<UINT>(p.h))
            bad = "decoder surface is smaller than the frame";
        else if (src_index >= sd.ArraySize)
            bad = "decoder surface array index out of range";
        else if (cl + cr >= static_cast<size_t>(p.w) || ct + cb >= static_cast<size_t>(p.h))
            bad = "frame crop leaves no picture";
        if (bad) {
            char buf[256];
            snprintf(buf, sizeof(buf), "%s (surface %ux%u array %u fmt %d, slice %u, frame %dx%d crop l/t/r/b %zu/%zu/%zu/%zu)",
                     bad, sd.Width, sd.Height, sd.ArraySize, static_cast<int>(sd.Format), src_index, p.w, p.h, cl, ct, cr, cb);
            session_disabled.store(true, std::memory_order_release);
            disabled_reason = buf;
            LogF(1, "[zerocopy] D3D11->Vulkan bridge disabled for this session: %s; frames use the CPU readback path", buf);
            return no("unexpected decoder surface geometry");
        }
        if (!p.geometry_logged) {
            p.geometry_logged = true;
            LogF(0, "[zerocopy] D3D11->Vulkan bridge geometry: decoder surface %ux%u (array %u, hw_frames_ctx %dx%d), "
                    "frame %dx%d crop l/t/r/b %zu/%zu/%zu/%zu -> slot %dx%d = surface rect (0,0)-(%d,%d) of slice %u, "
                    "shown rect (%zu,%zu)-(%zu,%zu)",
                 sd.Width, sd.Height, sd.ArraySize, fc->width, fc->height, hw->width, hw->height, cl, ct, cr, cb,
                 p.w, p.h, p.w, p.h, src_index, cl, ct, static_cast<size_t>(p.w) - cr, static_cast<size_t>(p.h) - cb);
        }
    }

    // Watchdog: a D3D11 fence value signalled more than kFenceLagLimitUs ago that has not completed.
    const int64_t t_now = now_us();
    {
        const uint64_t completed = p.fence->GetCompletedValue();
        if (completed == UINT64_MAX) {
            session_disabled.store(true, std::memory_order_release);
            disabled_reason = "D3D11 device removed";
            LogF(1, "[zerocopy] D3D11->Vulkan bridge disabled for this session: %s", disabled_reason.c_str());
            return no("D3D11 device removed");
        }
        for (const auto &sig : p.signals) {
            if (sig.value > completed && sig.t_us && t_now - sig.t_us > kFenceLagLimitUs) {
                char buf[160];
                snprintf(buf, sizeof(buf), "D3D11 fence lags %lld ms behind (value %llu signalled, %llu completed)",
                         static_cast<long long>((t_now - sig.t_us) / 1000), static_cast<unsigned long long>(sig.value),
                         static_cast<unsigned long long>(completed));
                session_disabled.store(true, std::memory_order_release);
                disabled_reason = buf;
                LogF(1, "[zerocopy] D3D11->Vulkan bridge disabled for this session: %s", buf);
                return no("D3D11 fence lag");
            }
        }
    }

    // Free slot: no ticket, image held by us, Vulkan finished with its previous content.
    const uint64_t counter = p.CounterValue();
    const int first = test_lowest_slot.load(std::memory_order_relaxed) ? 0 : p.next_slot;
    int slot = -1;
    for (int k = 0; k < kPoolSize; k++) {
        const int i = (first + k) % kPoolSize;
        const Pool::Slot &s = p.slots[i];
#ifndef D3D11VKBRIDGE_TEST_BREAK_REUSE_GUARD
        const bool vk_finished = counter >= s.vk_done.load(std::memory_order_acquire);
#else
        const bool vk_finished = true; // negative control for the offline harness: no Vulkan -> D3D11 guard
        (void) counter;
#endif
        if (!s.busy.load(std::memory_order_acquire) && s.held.load(std::memory_order_acquire) && vk_finished) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        no_slot_count.fetch_add(1);
        return no("no free slot");
    }

    Ticket *t = new Ticket;
    t->pool = pool;
    t->slot = slot;
    AVBufferRef *buf = av_buffer_create(reinterpret_cast<uint8_t *>(t), sizeof(Ticket), ticket_free,
                                        const_cast<int *>(&kTicketTag), 0);
    AVFrame *out = buf ? av_frame_alloc() : nullptr;
    if (!out) {
        if (buf)
            av_buffer_unref(&buf); // frees t, clears busy (not set yet)
        else
            delete t;
        return no("out of memory");
    }

    Pool::Slot &s = p.slots[slot];
    s.busy.store(true, std::memory_order_release);
    // Self-check frames: GPU work in front of the slot copy (see kSelfCheckDelayCopies). Afterwards freed again.
    const bool self_check_frame = self_check_left.load(std::memory_order_acquire) > 0;
    if (self_check_frame && !p.delay_tex[0]) {
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = 3840;
        td.Height = 2160;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(p.dhw->device->CreateTexture2D(&td, nullptr, &p.delay_tex[0]))
            || FAILED(p.dhw->device->CreateTexture2D(&td, nullptr, &p.delay_tex[1])))
            p.ReleaseDelayTextures(); // check runs without the delay (it then mostly covers the import)
    } else if (!self_check_frame && p.delay_tex[0]) {
        p.ReleaseDelayTextures(); // queued copies keep their own references
    }
    p.dhw->lock(p.dhw->lock_ctx);
    if (self_check_frame && p.delay_tex[0]) {
        for (int k = 0; k < kSelfCheckDelayCopies; k++)
            p.dhw->device_context->CopyResource(p.delay_tex[k & 1], p.delay_tex[(k & 1) ^ 1]);
    }
    D3D11_BOX box = { 0, 0, 0, static_cast<UINT>(p.w), static_cast<UINT>(p.h), 1 };
    p.dhw->device_context->CopySubresourceRegion(s.d3d, 0, 0, 0, 0, src, src_index, &box);
    const HRESULT hr = p.ctx4->Signal(p.fence, ++p.d3d_val);
    p.dhw->device_context->Flush();
    p.dhw->unlock(p.dhw->lock_ctx);
    t->ready = p.d3d_val;
    p.signals[p.signal_pos] = { p.d3d_val, t_now };
    p.signal_pos = (p.signal_pos + 1) % static_cast<int>(sizeof(p.signals) / sizeof(p.signals[0]));
    p.next_slot = (slot + 1) % kPoolSize;
    if (FAILED(hr)) {
        av_buffer_unref(&buf);
        av_frame_free(&out);
        session_disabled.store(true, std::memory_order_release);
        disabled_reason = "ID3D11DeviceContext4::Signal failed";
        LogF(1, "[zerocopy] D3D11->Vulkan bridge disabled for this session: %s (0x%08lx)", disabled_reason.c_str(),
             static_cast<unsigned long>(hr));
        return no("fence signal failed");
    }

    av_frame_copy_props(out, hw);
    out->format = AV_PIX_FMT_NV12;
    out->width = hw->width;
    out->height = hw->height;
#ifdef D3D11VKBRIDGE_TEST_BREAK_CROP
    // Negative control for the offline harness: the ticket shows only the top-left quarter (2x magnified on
    // screen) while the slot bytes stay correct. The self-check's geometry comparison has to catch this.
    out->crop_right = static_cast<size_t>(hw->width) / 2;
    out->crop_bottom = static_cast<size_t>(hw->height) / 2;
#endif
    out->buf[0] = buf;
    return out;
}

bool D3D11VkBridge::SelfCheck(const AVFrame *ticket, const AVFrame *hw, AVFrame **readback, std::string *result)
{
    if (readback)
        *readback = nullptr;
    auto finish = [&](bool ok, const char *msg) {
        if (result)
            *result = msg;
        if (ok) {
            self_check_passed.fetch_add(1);
            self_check_left.fetch_sub(1);
        } else {
            self_check_left.store(0);
            // The caller logs the one line about it.
            Disable((std::string("startup self-check failed: ") + msg).c_str(), true);
        }
        return ok;
    };
    Ticket *t = ticket_of(ticket);
    if (!t || !t->pool || !t->pool->alive.load())
        return finish(false, "ticket has no live pool");
    Pool &p = *t->pool;
    Pool::Slot &s = p.slots[t->slot];
    const int w = ticket->width, h = ticket->height;
    // The byte comparison below covers w x h; require that to be the whole slot (the pool is made per frame size),
    // so nothing of what the renderer can sample is left unchecked.
    if (w != p.w || h != p.h)
        return finish(false, "ticket size differs from its slot pool");
    const int cw = (w + 1) / 2, ch = (h + 1) / 2;
    if (!s.tex || s.tex->params.format->num_planes != 2 || s.tex->planes[0]->params.w != w
        || s.tex->planes[0]->params.h != h || s.tex->planes[1]->params.w != cw || s.tex->planes[1]->params.h != ch)
        return finish(false, "imported plane textures do not match the frame size");
    std::vector<uint8_t> y(static_cast<size_t>(w) * h), uv(static_cast<size_t>(cw) * 2 * ch);

    // 1) Vulkan download of the imported planes. It has to wait on sem_d3d for D3D11's slot copy, which Submit()
    //    queued behind extra D3D11 work, so it runs while the copy may still be pending on the D3D11 side.
    //    hold_mutex is only held for the ownership changes, not across the blocking downloads: the render thread
    //    takes it for every bridge frame it draws. Nobody else can acquire this slot meanwhile (the ticket has not
    //    been handed out); acquired > 0 keeps ticket_release from holding it back early.
    {
        std::lock_guard<std::mutex> lk(p.hold_mutex);
        if (s.acquired != 0 || !s.held.load())
            return finish(false, "slot already in use by the renderer");
        s.acquired++;
        p.ReleaseToPlacebo(s, t->ready);
    }
    bool dl_ok = true;
    {
        struct pl_tex_transfer_params tp = {};
        tp.tex = s.tex->planes[0];
        tp.rc = { 0, 0, 0, w, h, 1 };
        tp.row_pitch = static_cast<size_t>(w);
        tp.ptr = y.data();
        dl_ok &= pl_tex_download(p.gpu, &tp);
        tp = {};
        tp.tex = s.tex->planes[1];
        tp.rc = { 0, 0, 0, cw, ch, 1 };
        tp.row_pitch = static_cast<size_t>(cw) * 2;
        tp.ptr = uv.data();
        dl_ok &= pl_tex_download(p.gpu, &tp);
    }
    {
        std::lock_guard<std::mutex> lk(p.hold_mutex);
        if (--s.acquired == 0 && p.alive.load(std::memory_order_acquire)) {
            if (!p.HoldFromPlacebo(s))
                dl_ok = false; // slot stays un-held and is never reused
            pl_gpu_flush(p.gpu);
        }
    }
    if (!dl_ok)
        return finish(false, "pl_tex_download of the imported planes failed");

    // 2) Only now the reference: the old CPU readback of the same decoder surface.
    AVFrame *sw = av_frame_alloc();
    if (!sw || av_hwframe_transfer_data(sw, hw, 0) < 0) {
        av_frame_free(&sw);
        return finish(false, "the CPU readback of the same frame failed");
    }
    av_frame_copy_props(sw, hw);
    if (readback)
        *readback = sw;
    struct FreeUnlessReturned {
        AVFrame *f;
        bool keep;
        ~FreeUnlessReturned() { if (!keep) av_frame_free(&f); }
    } guard{ sw, readback != nullptr };
    if (sw->format != AV_PIX_FMT_NV12 || !sw->data[0] || !sw->data[1])
        return finish(false, "readback frame is not NV12");
    if (sw->width != w || sw->height != h)
        return finish(false, "readback size differs from the bridge frame");
    // Render geometry: the rectangle libplacebo shows for the ticket (MapTicket -> pl_frame_from_avframe) must be
    // the one the CPU readback path would show for the same frame, and lie inside the slot. Identical slot bytes
    // with a different crop would still display a cut-out / magnified picture, which the byte comparison misses.
    {
        struct pl_frame tf = {}, rf = {};
        pl_frame_from_avframe(&tf, ticket);
        pl_frame_from_avframe(&rf, sw);
        const pl_rect2df &a = tf.crop, &b = rf.crop;
        if (tf.num_planes != rf.num_planes || a.x0 != b.x0 || a.y0 != b.y0 || a.x1 != b.x1 || a.y1 != b.y1
            || a.x0 < 0 || a.y0 < 0 || a.x1 > w || a.y1 > h || a.x1 <= a.x0 || a.y1 <= a.y0) {
            char buf[200];
            snprintf(buf, sizeof(buf), "bridge frame shows rect (%g,%g)-(%g,%g), readback path (%g,%g)-(%g,%g), slot %dx%d",
                     a.x0, a.y0, a.x1, a.y1, b.x0, b.y0, b.x1, b.y1, w, h);
            return finish(false, buf);
        }
    }

    // 3) Compare
    size_t diff = 0;
    int max_d = 0;
    for (int r = 0; r < h; r++) {
        const uint8_t *a = y.data() + static_cast<size_t>(r) * w, *b = sw->data[0] + static_cast<ptrdiff_t>(r) * sw->linesize[0];
        for (int x = 0; x < w; x++) {
            const int d = a[x] > b[x] ? a[x] - b[x] : b[x] - a[x];
            diff += d != 0;
            max_d = d > max_d ? d : max_d;
        }
    }
    for (int r = 0; r < ch; r++) {
        const uint8_t *a = uv.data() + static_cast<size_t>(r) * cw * 2, *b = sw->data[1] + static_cast<ptrdiff_t>(r) * sw->linesize[1];
        for (int x = 0; x < cw * 2; x++) {
            const int d = a[x] > b[x] ? a[x] - b[x] : b[x] - a[x];
            diff += d != 0;
            max_d = d > max_d ? d : max_d;
        }
    }
    if (diff) {
        char buf[160];
        snprintf(buf, sizeof(buf), "%zu of %zu bytes differ from the readback (max diff %d)", diff, y.size() + uv.size(), max_d);
        return finish(false, buf);
    }
    char buf[128];
    snprintf(buf, sizeof(buf), "byte-exact (%zu bytes, Vulkan copy taken before the readback), same shown rect", y.size() + uv.size());
    return finish(true, buf);
}

void D3D11VkBridge::Abandon()
{
    // VK_ERROR_DEVICE_LOST: no GPU waits, but the child objects of the VkDevice still have to go before
    // pl_vulkan_destroy (vkDestroyImage / vkFreeMemory / vkDestroySemaphore are allowed on a lost device).
    std::lock_guard<std::mutex> lk(mutex);
    if (shut_down.exchange(true))
        return;
    if (!impl)
        return;
    if (pool) {
        retired.push_back(pool);
        pool.reset();
    }
    for (auto &p : retired)
        p->Destroy(true);
    retired.clear();
}

void D3D11VkBridge::Shutdown()
{
    std::lock_guard<std::mutex> lk(mutex);
    if (shut_down.exchange(true))
        return;
    if (!impl)
        return;
    if (pool) {
        retired.push_back(pool);
        pool.reset();
    }
    if (!retired.empty()) {
        pl_gpu_finish(impl->gpu);
        CollectRetired(true);
    }
}
#endif // _WIN32

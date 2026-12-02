#include "Backends/Vulkan/VkDebugDiag.hpp"
#include "Utils.hpp"

#include <atomic>
#include <cstring>
#include <mutex>
#include <unordered_set>

namespace SplatPortEngine::Renderer::Vulkan::DebugDiag {

namespace Detail {
std::mutex Mutex;
std::unordered_set<uint64_t> Seen;
std::atomic<uint64_t> DummyTexCount{0};
std::atomic<uint64_t> NullVertexCount{0};
std::atomic<uint64_t> ZeroUboCount{0};
std::atomic<uint64_t> DrawSkipCount{0};
std::atomic<uint64_t> ClearCount{0};
std::atomic<uint64_t> PresentFrames{0};
std::atomic<bool> CaptureActive{false};
std::unordered_set<uint64_t> CaptureSeen;
uint32_t CaptureCount{0};
uint64_t LastDraws{0};

static bool SeenOnce(uint64_t Key) {
    std::lock_guard Lock(Mutex);
    return Seen.insert(Key).second;
}

static uint64_t MixKey(uint64_t A, uint64_t B, uint64_t C, uint64_t D = 0u) {
    uint64_t H = A * 0x9E3779B97F4A7C15ull ^ (B * 0xBF58476D1CE4E5B9ull);
    H = (H ^ C) * 0x94D049BB133111EBull ^ D;
    return H ^ (H >> 31);
}
} // namespace Detail

bool Enabled() {
    static const bool Flag = [] {
        const std::string V = Utils::GetEnv("SPLAT_VK_DEBUG");
        return !V.empty() && V != "0";
    }();
    return Flag;
}

bool IsCaptureFrame() {
    return Enabled() && Detail::CaptureActive.load(std::memory_order_relaxed);
}

bool ValidationEnabledByDefault() {
    const std::string V = Utils::GetEnv("SPLAT_VK_VALIDATION");
    if (!V.empty()) return V != "0";
#if !defined(NDEBUG)
    return true;
#else
    return false;
#endif
}

void NoteDummyTexture(uint32_t ProgId, uint32_t Stage, uint32_t Unit, uint32_t Dim, bool Integer, bool Shadow,
                      uint32_t TexAddr, uint32_t Fmt, uint32_t W, uint32_t H, const char* Reason) {
    Detail::DummyTexCount.fetch_add(1u, std::memory_order_relaxed);
    if (!Enabled()) return;
    const uint64_t K = Detail::MixKey(
        1u, ProgId, (uint64_t(Stage) << 32) | (Unit << 16) | (Dim << 8) | (uint64_t(Integer) << 1) | uint64_t(Shadow),
        Fmt);
    if (Detail::SeenOnce(K)) {
        Utils::TraceLog(Utils::LogLevel::Warning, "vkdbg",
                        "DummyTexture[%s] prog=%u stg=%u unit=%u dim=%u int=%d shd=%d addr=%08X fmt=%04X %ux%u",
                        Reason ? Reason : "?", ProgId, Stage, Unit, Dim, Integer ? 1 : 0, Shadow ? 1 : 0, TexAddr, Fmt,
                        W, H);
    }
}

void NoteNullVertex(uint32_t ProgId, uint32_t Sem, int32_t Loc, uint32_t BufSlot, uint32_t GuestFmt, uint32_t Addr,
                    uint32_t Size, uint32_t Stride, const char* Reason) {
    Detail::NullVertexCount.fetch_add(1u, std::memory_order_relaxed);
    if (!Enabled()) return;
    const uint64_t K = Detail::MixKey(2u, ProgId, (uint64_t(uint32_t(Loc)) << 32) | (Sem << 16) | BufSlot, GuestFmt);
    if (Detail::SeenOnce(K)) {
        Utils::TraceLog(Utils::LogLevel::Warning, "vkdbg",
                        "NullVertex[%s] prog=%u sem=%u loc=%d buf=%u gfmt=%04X addr=%08X size=%u stride=%u",
                        Reason ? Reason : "?", ProgId, Sem, Loc, BufSlot, GuestFmt, Addr, Size, Stride);
    }
}

void NoteZeroUbo(uint32_t ProgId, uint32_t Stage, uint32_t Bank, uint32_t Addr, uint32_t Size, const char* Reason) {
    Detail::ZeroUboCount.fetch_add(1u, std::memory_order_relaxed);
    if (!Enabled()) return;
    const uint64_t K = Detail::MixKey(3u, ProgId, (uint64_t(Stage) << 8) | Bank, Addr);
    if (Detail::SeenOnce(K)) {
        Utils::TraceLog(Utils::LogLevel::Warning, "vkdbg", "ZeroUbo[%s] prog=%u stg=%u bank=%u addr=%08X size=%u",
                        Reason ? Reason : "?", ProgId, Stage, Bank, Addr, Size);
    }
}

void NoteDrawSkip(const char* Reason, uint32_t ProgId, uint32_t Prim, uint32_t Count, uint32_t FboId) {
    Detail::DrawSkipCount.fetch_add(1u, std::memory_order_relaxed);
    if (!Enabled()) return;
    const uint64_t K = Detail::MixKey(4u, ProgId, (uint64_t(Prim) << 32) | FboId,
                                      Reason ? Utils::HashBytes(Reason, std::strlen(Reason)) : 0u);
    if (Detail::SeenOnce(K)) {
        Utils::TraceLog(Utils::LogLevel::Warning, "vkdbg", "DrawSkip[%s] prog=%u prim=0x%02X cnt=%u fbo=%u",
                        Reason ? Reason : "?", ProgId, Prim, Count, FboId);
    }
}

void NoteProgramFail(const char* Reason, uint32_t AddrA, uint32_t AddrB, uint32_t ExtraA, uint32_t ExtraB) {
    if (!Enabled()) return;
    const uint64_t K = Detail::MixKey(5u, (uint64_t(AddrA) << 32) | AddrB, (uint64_t(ExtraA) << 32) | ExtraB,
                                      Reason ? Utils::HashBytes(Reason, std::strlen(Reason)) : 0u);
    if (Detail::SeenOnce(K)) {
        Utils::TraceLog(Utils::LogLevel::Warning, "vkdbg", "ProgFail[%s] a=%08X b=%08X x=%08X y=%08X",
                        Reason ? Reason : "?", AddrA, AddrB, ExtraA, ExtraB);
    }
}

void NoteTexUploadSkip(const char* Reason, uint32_t TexAddr, uint32_t Slot, uint32_t Fmt, uint32_t Dim, uint32_t W,
                       uint32_t H) {
    if (!Enabled()) return;
    const uint64_t K = Detail::MixKey(6u, (uint64_t(TexAddr) << 32) | (Slot << 16) | Dim, Fmt,
                                      Reason ? Utils::HashBytes(Reason, std::strlen(Reason)) : 0u);
    if (Detail::SeenOnce(K)) {
        Utils::TraceLog(Utils::LogLevel::Warning, "vkdbg", "TexSkip[%s] addr=%08X slot=%u fmt=%04X dim=%u %ux%u",
                        Reason ? Reason : "?", TexAddr, Slot, Fmt, Dim, W, H);
    }
}

void NoteClear(const char* Kind, uint32_t FboId, bool Valid, uint32_t ColorMask, bool HasDepth, float R, float G,
               float B, float A, double Depth, uint32_t W, uint32_t H) {
    const uint64_t N = Detail::ClearCount.fetch_add(1u, std::memory_order_relaxed) + 1u;
    if (!Enabled()) return;
    if (N <= 80u || !Valid || IsCaptureFrame()) {
        Utils::TraceLog(Utils::LogLevel::Info, "vkdbg",
                        "Clear[%s] #%llu fbo=%u valid=%d cmask=%08X depth=%d rgba=(%.2f,%.2f,%.2f,%.2f) z=%.3f %ux%u",
                        Kind ? Kind : "?", static_cast<unsigned long long>(N), FboId, Valid ? 1 : 0, ColorMask,
                        HasDepth ? 1 : 0, R, G, B, A, Depth, W, H);
    }
}

void NoteTargetCreate(const char* Kind, uint32_t Addr, uint32_t Gx2Fmt, uint32_t VkFmt, uint32_t W, uint32_t H,
                      uint32_t Pw, uint32_t Ph) {
    if (!Enabled()) return;
    Utils::TraceLog(Utils::LogLevel::Info, "vkdbg", "Target[%s] addr=%08X gx2=%04X vk=%u %ux%u (phys %ux%u)",
                    Kind ? Kind : "?", Addr, Gx2Fmt, VkFmt, W, H, Pw, Ph);
}

void NoteFramePresent(uint64_t Draws, uint64_t ValErrors, uint64_t ValWarnings) {
    const uint64_t Frame = Detail::PresentFrames.fetch_add(1u, std::memory_order_relaxed) + 1u;
    if (!Enabled()) return;
    const uint64_t FrameDraws = Draws - Detail::LastDraws;
    Detail::LastDraws = Draws;
    const bool WasCapturing = Detail::CaptureActive.load(std::memory_order_relaxed);
    const bool NextCapture = (Frame == 120u || (Frame % 300u) == 0u);
    if (WasCapturing || NextCapture) {
        std::lock_guard Lock(Detail::Mutex);
        Detail::CaptureSeen.clear();
        Detail::CaptureCount = 0;
        Detail::CaptureActive.store(NextCapture, std::memory_order_relaxed);
    }
    if (Frame <= 5u || (Frame % 60u) == 0u) {
        Utils::TraceLog(Utils::LogLevel::Info, "vkdbg",
                        "Frame #%llu draws=%llu dummy_tex=%llu null_vtx=%llu zero_ubo=%llu skips=%llu clears=%llu "
                        "val_err=%llu val_warn=%llu",
                        static_cast<unsigned long long>(Frame), static_cast<unsigned long long>(FrameDraws),
                        static_cast<unsigned long long>(Detail::DummyTexCount.load()),
                        static_cast<unsigned long long>(Detail::NullVertexCount.load()),
                        static_cast<unsigned long long>(Detail::ZeroUboCount.load()),
                        static_cast<unsigned long long>(Detail::DrawSkipCount.load()),
                        static_cast<unsigned long long>(Detail::ClearCount.load()),
                        static_cast<unsigned long long>(ValErrors), static_cast<unsigned long long>(ValWarnings));
    }
}

void NoteDrawSummary(const DrawDiagInfo& D) {
    if (!IsCaptureFrame()) return;
    std::lock_guard Lock(Detail::Mutex);
    const uint64_t Key = Detail::MixKey(
        D.FboId, (uint64_t(D.ProgId) << 32) | (uint64_t(D.BlendMask) << 8) | D.ColorMask0,
        (uint64_t(D.DepthTest) << 24) | (uint64_t(D.DepthWrite) << 16) | (uint64_t(D.CullFace) << 8) | D.FrontFace);
    if (!Detail::CaptureSeen.insert(Key).second || Detail::CaptureCount >= 48u) return;
    ++Detail::CaptureCount;
    Utils::TraceLog(Utils::LogLevel::Info, "vkdbg",
                    "Draw fbo=%u(cb0=%u:%04X,db=%u:%04X) prog=%u prim=%u cnt=%u vp=(%d,%d,%dx%d) sc=%d(%d,%d,%dx%d) "
                    "ul=%d hz=%d z=(%d/%d/%u) cull=%d:%u ff=%u bl=%02X cm=%X in=%u",
                    D.FboId, D.Cb0Id, D.Cb0Fmt, D.DbId, D.DbFmt, D.ProgId, D.Prim, D.Count, D.VpX, D.VpY, D.VpW, D.VpH,
                    D.ScissorTest ? 1 : 0, D.ScX, D.ScY, D.ScW, D.ScH, D.ClipUpperLeft ? 1 : 0, D.HalfZ ? 1 : 0,
                    D.DepthTest ? 1 : 0, D.DepthWrite ? 1 : 0, D.DepthFunc, D.Cull ? 1 : 0, D.CullFace, D.FrontFace,
                    D.BlendMask, D.ColorMask0, D.InputCount);
}

void NoteScanCopy(bool Gamepad, uint32_t CbAddr, uint32_t TargetId, uint32_t W, uint32_t H, uint32_t Fmt) {
    if (!IsCaptureFrame()) return;
    Utils::TraceLog(Utils::LogLevel::Info, "vkdbg", "ScanCopy[%s] cb=%08X id=%u %ux%u fmt=%04X", Gamepad ? "DRC" : "TV",
                    CbAddr, TargetId, W, H, Fmt);
}

void NoteModHook(const char* Kind, uint32_t ColorId, uint32_t DepthId, uint32_t W, uint32_t H, uint32_t Count) {
    if (!IsCaptureFrame()) return;
    Utils::TraceLog(Utils::LogLevel::Info, "vkdbg", "ModHook[%s] cb=%u db=%u %ux%u cnt=%u", Kind ? Kind : "?", ColorId,
                    DepthId, W, H, Count);
}

void Reset() {
    std::lock_guard Lock(Detail::Mutex);
    Detail::Seen.clear();
    Detail::CaptureSeen.clear();
    Detail::CaptureCount = 0;
    Detail::CaptureActive = false;
    Detail::DummyTexCount = 0;
    Detail::NullVertexCount = 0;
    Detail::ZeroUboCount = 0;
    Detail::DrawSkipCount = 0;
    Detail::ClearCount = 0;
    Detail::PresentFrames = 0;
    Detail::LastDraws = 0;
}

} // namespace SplatPortEngine::Renderer::Vulkan::DebugDiag

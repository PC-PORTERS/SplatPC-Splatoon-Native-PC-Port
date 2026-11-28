#include "Addresses/Gx2Addrs.hpp"
#include "Cafe/Gx2/Gx2Detail.hpp"
#include "Core/BenchmarkInput.hpp"
#include "Core/ControlDefaults.hpp"
#include "Core/HostBridgeWiring.hpp"
#include "Core/HostTiming.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/ScreenMode.hpp"
#include "GameRevision.hpp"
#include "Gx2/FrameInterp.hpp"
#include "Gx2/Surface.hpp"
#include "Hooks/PlazaFrameRate.hpp"
#include "Mods/ModLoader.hpp"
#include "Online/OnlineBoot.hpp"
#include "Ui/ImGuiOverlay.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>

#if defined(SPLATPORT_HAVE_SDL3) || defined(HAVE_SDL3)
#include <SDL3/SDL.h>
#endif

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

static std::atomic<uint32_t> SwapCounter{0};
static std::atomic<uint32_t> FlipCounter{0};
static std::atomic<uint64_t> LastFlipTicks{0};
static std::atomic<uint64_t> LastVsyncTicks{0};
static std::atomic<uint32_t> PacerFlagAddr{0};
static std::atomic<uint32_t> SwapIntervalVal{1};
static std::atomic<float> LastVsyncWaitMs{0.0f};
static std::atomic<float> LastPresentWaitMs{0.0f};

std::atomic<uint32_t>& SwapCountAtomic() {
    return SwapCounter;
}
std::atomic<uint32_t>& FlipCountAtomic() {
    return FlipCounter;
}
std::atomic<uint64_t>& LastFlipTicksAtomic() {
    return LastFlipTicks;
}
std::atomic<uint64_t>& LastVsyncTicksAtomic() {
    return LastVsyncTicks;
}
std::atomic<uint32_t>& PacerFlagAddressAtomic() {
    return PacerFlagAddr;
}
std::atomic<uint32_t>& SwapIntervalAtomic() {
    return SwapIntervalVal;
}
std::atomic<float>& LastVsyncWaitMsAtomic() {
    return LastVsyncWaitMs;
}
std::atomic<float>& LastPresentWaitMsAtomic() {
    return LastPresentWaitMs;
}

static void GX2DrawDone(CPUState* Cpu) {
    PumpWindowMessages();
    Ret(Cpu) = Renderer::Gx2::FinishGpuSync() ? 1u : 0u;
}

static void GX2Flush(CPUState* Cpu) {
    (void)Cpu;
    PumpWindowMessages();
    Renderer::Gx2::FlushGpuAsync();
}

static void GX2CopyColorBufferToScanBuffer(CPUState* Cpu) {
    const uint32_t Addr = Arg(Cpu, 0), Target = Arg(Cpu, 1);
    if (Addr && MemoryAccessible(Cpu->mem, Addr, Renderer::Gx2::ColorBufferOffset::SizeOf) &&
        Renderer::Gx2::IsAsyncQueueActive()) {
        struct ScanCopy final : Renderer::Gx2::AsyncWork {
            uint32_t Addr, Target;
            uint8_t* Mem;
            std::array<uint8_t, Renderer::Gx2::ColorBufferOffset::SizeOf> Desc{};
            ScanCopy(uint32_t A, uint32_t T, uint8_t* M) : Addr(A), Target(T), Mem(M) {}
            void Run() override { Renderer::Gx2::CopyToScanBuffer(Addr, Target, Mem, Desc.data()); }
        };
        auto Work = std::make_unique<ScanCopy>(Addr, Target, Cpu->mem);
        std::copy_n(Cpu->mem + Addr, Renderer::Gx2::ColorBufferOffset::SizeOf, Work->Desc.data());
        Renderer::Gx2::PostAsyncWork(std::move(Work), ThreadCoreSlot);
        return;
    }
    Renderer::Gx2::RunOnRenderThread(
        true, [&]() { Renderer::Gx2::CopyToScanBuffer(Addr, Target, Cpu->mem); }, ThreadCoreSlot);
}

static void GX2SwapScanBuffers(CPUState* Cpu) {
    static const bool RegulatorReady = [] {
        Hooks::RegisterPlazaFrameRateHook();
        return true;
    }();
    (void)RegulatorReady;
    static float PrevGuestWorkMs = 0.0f;
    Hooks::PlazaFrameRateUpdate(Cpu->mem, PrevGuestWorkMs);

    if (Cpu) {
        const bool Plaza = ControlDefaults::ActiveSceneType(Cpu->mem) == 2;
        Renderer::Gx2::FrameInterp::SetWanted(true);
        Renderer::Gx2::FrameInterp::SetPlazaMode(Plaza);
    }
    Renderer::Gx2::FlushPerfFrame();

    static std::chrono::steady_clock::time_point PrevSwapTp{};
    const uint64_t SwapNum = SwapCounter.fetch_add(1u) + 1u;
    Benchmark::FrameCounter.store(static_cast<uint32_t>(SwapNum), std::memory_order_relaxed);
    Benchmark::FrameDraws.store(Benchmark::GuestDraws.exchange(0u, std::memory_order_relaxed),
                                std::memory_order_relaxed);
    if (Cpu) Mods::OnFrameSwap(Cpu->mem, SwapNum);
    PollPlatformEvents();

    if (SwapNum == 1u) {
        Utils::TraceLog(Utils::LogLevel::Info, "gx2", "GX2SwapScanBuffers called for the first time\n");
#if defined(SPLATPORT_HAVE_SDL3) || defined(HAVE_SDL3)
        if (SdlWindowHandle() && Online::NeedsStartupLogin()) {
            SyncStartupLoginModal();
            SDL_SetWindowRelativeMouseMode(static_cast<SDL_Window*>(SdlWindowHandle()), false);
            SDL_ShowCursor();
            while (Renderer::Ui::IsStartupModalActive()) {
                PollPlatformEvents();
                PresentToWindow(false);
                SDL_Delay(16u);
            }
            SyncOverlayMouseMode();
        }
#endif
    }

    const auto PresStart = std::chrono::steady_clock::now();
    PresentToWindow(CurrentScreenMode.load(std::memory_order_relaxed) == ScreenMode::Gamepad);
    LastPresentWaitMs.store(
        std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - PresStart).count(),
        std::memory_order_relaxed);

    uint32_t TimingFlags = 0;
    const uint32_t Owner = Read32(Cpu->mem, Manifest::Globals::RenderManager);
    if (Owner && MemoryAccessible(Cpu->mem, Owner + 0x304u, 4u)) TimingFlags = Read32(Cpu->mem, Owner + 0x304u);

    PaceFlip();
    FlipCounter.store(SwapCounter.load());
    LastFlipTicks.store(SystemTicks());

    const auto SwapEndTp = std::chrono::steady_clock::now();
    const float FrameDeltaMs = PrevSwapTp == std::chrono::steady_clock::time_point{}
                                   ? 0.0f
                                   : std::chrono::duration<float, std::milli>(SwapEndTp - PrevSwapTp).count();
    PrevSwapTp = SwapEndTp;
    const float VsyncWait = LastVsyncWaitMs.exchange(0.0f, std::memory_order_relaxed);
    const float PresentWait = LastPresentWaitMs.exchange(0.0f, std::memory_order_relaxed);
    const float GuestWork = std::max(0.0f, FrameDeltaMs - (VsyncWait + PresentWait));
    Hooks::SpeedKeeperUpdate(Cpu->mem, FrameDeltaMs, TimingFlags, SwapIntervalVal.load(std::memory_order_relaxed));
    PrevGuestWorkMs = GuestWork;
}

static void GX2SetTVEnable(CPUState* Cpu) {
    (void)Cpu;
}
static void GX2SetDRCEnable(CPUState* Cpu) {
    (void)Cpu;
}
static void GX2GetSystemTVScanMode(CPUState* Cpu) {
    Ret(Cpu) = 4u;
}
static void GX2GetSystemDRCScanMode(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}
static void GX2SetTVGamma(CPUState* Cpu) {
    (void)Cpu;
}
static void GX2SetDRCScale(CPUState* Cpu) {
    (void)Cpu;
}
static void GX2GetLastFrame(CPUState* Cpu) {
    (void)Cpu;
}
static void GX2GetLastFrameGamma(CPUState* Cpu) {
    Cpu->f[1] = 2.2;
}

void RegisterSwapAndSync(CPUState* Cpu) {
    RegisterVsync(Cpu);
#ifdef ADDR_GX2DrawDone
    OsRegister(Cpu, ADDR_GX2DrawDone, GX2DrawDone);
#endif
#ifdef ADDR_GX2Flush
    OsRegister(Cpu, ADDR_GX2Flush, GX2Flush);
#endif
#ifdef ADDR_GX2CopyColorBufferToScanBuffer
    OsRegister(Cpu, ADDR_GX2CopyColorBufferToScanBuffer, GX2CopyColorBufferToScanBuffer);
#endif
#ifdef ADDR_GX2SwapScanBuffers
    OsRegister(Cpu, ADDR_GX2SwapScanBuffers, GX2SwapScanBuffers);
#endif
#ifdef ADDR_GX2SetTVEnable
    OsRegister(Cpu, ADDR_GX2SetTVEnable, GX2SetTVEnable);
#endif
#ifdef ADDR_GX2SetDRCEnable
    OsRegister(Cpu, ADDR_GX2SetDRCEnable, GX2SetDRCEnable);
#endif
#ifdef ADDR_GX2SetTVGamma
    OsRegister(Cpu, ADDR_GX2SetTVGamma, GX2SetTVGamma);
#endif
#ifdef ADDR_GX2SetDRCScale
    OsRegister(Cpu, ADDR_GX2SetDRCScale, GX2SetDRCScale);
#endif
#ifdef ADDR_GX2GetLastFrame
    OsRegister(Cpu, ADDR_GX2GetLastFrame, GX2GetLastFrame);
#endif
#ifdef ADDR_GX2GetLastFrameGamma
    OsRegister(Cpu, ADDR_GX2GetLastFrameGamma, GX2GetLastFrameGamma);
#endif
#ifdef ADDR_GX2GetSystemTVScanMode
    OsRegister(Cpu, ADDR_GX2GetSystemTVScanMode, GX2GetSystemTVScanMode);
#endif
#ifdef ADDR_GX2GetSystemDRCScanMode
    OsRegister(Cpu, ADDR_GX2GetSystemDRCScanMode, GX2GetSystemDRCScanMode);
#endif
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail

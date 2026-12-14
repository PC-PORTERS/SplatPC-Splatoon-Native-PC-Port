#include "Addresses/Gx2Addrs.hpp"
#include "Cafe/Gx2/Gx2Detail.hpp"
#include "Core/BenchmarkInput.hpp"
#include "Core/ControlDefaults.hpp"
#include "Core/HostBridgeWiring.hpp"
#include "Core/HostTiming.hpp"
#include "GameManager/Events.hpp"
#include "GameManager/Vsync.hpp"
#include "GameManager/Window.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/ScreenMode.hpp"
#include "GameRevision.hpp"
#include "Gx2/FrameInterp.hpp"
#include "Gx2/Surface.hpp"
#include "Mods/ModLoader.hpp"
#include "Online/OnlineManager.hpp"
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

static void GX2DrawDone(CPUState* Cpu) {
    GameManager::PumpWindowMessages();
    Renderer::Gx2::DrainGpuAsync();
    Ret(Cpu) = 1u;
}

static void GX2Flush(CPUState* Cpu) {
    (void)Cpu;
    GameManager::PumpWindowMessages();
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
    if (Cpu) {
        const bool Plaza = ControlDefaults::ActiveSceneType(Cpu->mem) == 2;
        Renderer::Gx2::FrameInterp::SetWanted(true);
        Renderer::Gx2::FrameInterp::SetPlazaMode(Plaza);
    }

    static std::chrono::steady_clock::time_point PrevSwapTp{};
    const uint64_t SwapNum = GameManager::SwapCountAtomic().fetch_add(1u) + 1u;
    Benchmark::FrameCounter.store(static_cast<uint32_t>(SwapNum), std::memory_order_relaxed);
    Benchmark::FrameDraws.store(Benchmark::GuestDraws.exchange(0u, std::memory_order_relaxed),
                                std::memory_order_relaxed);
    if (Cpu) Mods::OnFrameSwap(Cpu->mem, SwapNum);
    GameManager::PollPlatformEvents();

    if (SwapNum == 1u) {
        Utils::TraceLog(Utils::LogLevel::Info, "gx2", "GX2SwapScanBuffers called for the first time\n");
#if defined(SPLATPORT_HAVE_SDL3) || defined(HAVE_SDL3)
        if (GameManager::SdlWindowHandle() && Online::OnlineManager::NeedsStartupPrompt()) {
            SyncStartupLoginModal();
            SDL_SetWindowRelativeMouseMode(static_cast<SDL_Window*>(GameManager::SdlWindowHandle()), false);
            SDL_ShowCursor();
            while (Renderer::Ui::IsStartupModalActive()) {
                GameManager::PollPlatformEvents();
                GameManager::PresentToWindow(false);
                SDL_Delay(16u);
            }
            GameManager::SyncOverlayMouseMode();
        }
#endif
    }

    GameManager::PresentToWindow(CurrentScreenMode.load(std::memory_order_relaxed) == ScreenMode::Gamepad);
    Renderer::Gx2::FlushPerfFrame();

    GameManager::PaceFlip();
    GameManager::FlipCountAtomic().store(GameManager::SwapCountAtomic().load());
    GameManager::LastFlipTicksAtomic().store(SystemTicks());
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

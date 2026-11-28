#pragma once

#include "Cafe/Gx2.hpp"
#include "Core/OsCommon.hpp"
#include "Gx2/AsyncContext.hpp"
#include "Gx2/Perf.hpp"
#include "Gx2/RenderApi.hpp"

#include <atomic>
#include <cstdint>
#include <span>
#include <vector>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

using CommandFn = void (*)(CPUState*);
using DescriptorFn = void (*)(CPUState*, const uint8_t*);

struct BakedHotCommands {
    CommandFn SetAttribBuffer{nullptr};
    CommandFn SetVsUbo{nullptr};
    CommandFn SetPsUbo{nullptr};
    CommandFn SetVs{nullptr};
    CommandFn SetPs{nullptr};
    DescriptorFn SetPsTex{nullptr};
    DescriptorFn SetVsTex{nullptr};
    DescriptorFn SetPsSampler{nullptr};
    DescriptorFn SetVsSampler{nullptr};
};

void RegisterContext(CPUState* Cpu);
void RegisterSwapAndSync(CPUState* Cpu);
void RegisterVsync(CPUState* Cpu);
void RegisterDisplayList(CPUState* Cpu);
void RegisterStateBuffers(CPUState* Cpu);
void RegisterStateMasks(CPUState* Cpu);
void RegisterSurfaces(CPUState* Cpu);
void RegisterShaders(CPUState* Cpu);
void RegisterUniforms(CPUState* Cpu);
void RegisterQueries(CPUState* Cpu);

uint32_t Gx2Arg(CPUState* Cpu, unsigned Index);
uint32_t FloatToWord(double F);
uint32_t FloatToU32Sat(double Value);
uint32_t ReadBeWord(const uint8_t* Ptr);
const uint8_t* GuestDesc(const CPUState* Cpu, uint32_t Addr, uint32_t Bytes);
void ApplyRegisterWords(uint32_t Base, const uint32_t* Words, unsigned Count);
void ApplyDescriptorRegisters(const CPUState* Cpu, const uint8_t* Descriptor, uint32_t Base, unsigned Count);
void ApplyNativeDefaultState(CPUState* Cpu);

bool DisplayListRecording();
bool DisplayListOpen();
void DisplayListRecord(CommandFn Fn, const CPUState* Cpu);
void DisplayListRecordDescriptor(DescriptorFn Fn, const CPUState* Cpu, uint32_t Bytes);
void DisplayListRecordSnapshot(DescriptorFn Fn, const CPUState* Cpu, std::span<const uint8_t> Bytes);
void DisplayListRecordUniformWords(bool IsPixel, uint32_t Index, std::vector<uint32_t> Words);
void DisplayListCall(CPUState* Cpu, uint32_t List, uint32_t Size);
uint32_t DisplayListCreateSnapshot(CPUState* Cpu, uint32_t Buffer, uint32_t Capacity, DescriptorFn Fn,
                                   std::span<const uint8_t> Snapshot);

void RegisterDrawCommands(CommandFn DrawIndexed, CommandFn DrawIndexed2, CommandFn DrawEx);
void RegisterHotCommands(const BakedHotCommands& Hot);
void DescriptorCommand(CPUState* Cpu, DescriptorFn Fn, uint32_t Bytes);

CommandFn QueryBeginCommand();
void QueryListIssued(uint32_t Address);
bool QueryListCounting();

bool OpenPlatformWindow();
void ClosePlatformWindow();
void PumpWindowMessages();
[[noreturn]] void CloseRequested();
void SyncOverlayMouseMode();
void ApplyScreenMode(int Mode);
void SetWindowFullscreen(bool Full);
void SetWindowBorderless(bool Borderless);
bool IsWindowFullscreen();
void UpdateWindowTitle();
void PollPlatformEvents();
void PresentToWindow(bool GamepadMode);
void* SdlWindowHandle();
bool IsWindowThread();
bool IsBorderlessWindow();

std::atomic<uint32_t>& SwapCountAtomic();
std::atomic<uint32_t>& FlipCountAtomic();
std::atomic<uint64_t>& LastFlipTicksAtomic();
std::atomic<uint64_t>& LastVsyncTicksAtomic();
std::atomic<uint32_t>& PacerFlagAddressAtomic();
std::atomic<uint32_t>& SwapIntervalAtomic();
std::atomic<float>& LastVsyncWaitMsAtomic();
std::atomic<float>& LastPresentWaitMsAtomic();
void PaceFlip();

template <CommandFn Function, bool Command, bool RecordsItself, bool AccessNone, bool Sync>
void Gx2Call(CPUState* Cpu) {
    if constexpr (Command || RecordsItself) {
        if (Sync ? DisplayListOpen() : DisplayListRecording()) {
            if constexpr (Command)
                DisplayListRecord(Function, Cpu);
            else
                Function(Cpu);
            return;
        }
    }
    if constexpr (AccessNone) {
        Function(Cpu);
    } else {
        const uint64_t Start = Renderer::Gx2::IsPerfEnabled() ? Renderer::Gx2::PerfNowNs() : 0u;
        Renderer::Gx2::RunOnRenderThread(true, [&]() { Function(Cpu); }, ThreadCoreSlot);
        if (Start) {
            Renderer::Gx2::RecordPerfFunction(1u, reinterpret_cast<const void*>(Function),
                                              Renderer::Gx2::PerfNowNs() - Start);
        }
    }
}

void RegisterSurfaceLayout(CPUState* Cpu);

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail

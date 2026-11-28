#pragma once

#include "AnimTypes.hpp"
#include "SplatModApi.hpp"

#include <atomic>
#include <cstdio>
#include <initializer_list>
#include <mutex>
#include <string>
#include <unordered_map>

namespace SplatPortEngine::Mods::IdleLookAround {

struct ControllerHookSlot {
    uint32_t GuestAddr{0};
    SplatModHookHandle Handle{0};
    SplatModGuestOrig Orig{nullptr};
};

struct ModState {
    const SplatModHost* Host{nullptr};
    AnimHookAddresses Addrs{};
    std::atomic<bool> LookAroundEnabled{false};
    bool HooksArmed{false};
    bool HooksComplete{false};

    std::FILE* LogFile{nullptr};
    std::mutex LogMutex;
    std::mutex IdleMutex;
    unsigned LogLines{0};
    std::atomic<unsigned> CtorCalls{0};
    SteadyClock::time_point StartTime{SteadyClock::now()};

    std::unordered_map<uint32_t, WaitHoldRegistration> WaitHoldMap;
    std::unordered_map<uint32_t, IdleState> IdleMap;

    SplatModHookHandle MotionCtorHandle{0};
    SplatModGuestOrig MotionCtorOrig{nullptr};
    SplatModHookHandle MotionUpdateHandle{0};
    SplatModGuestOrig MotionUpdateOrig{nullptr};
    std::array<ControllerHookSlot, ControllerFuncCount> ControllerSlots{};
    size_t ActiveControllerSlotCount{0};
    SplatModHookHandle MenuHandle{0};
};

ModState& GetModState();

void WriteLogLine(const char* Format, ...);
void FlushLogFile();

uint32_t ReadGuestWord(const CPUState* Cpu, uint32_t Address);
std::string ReadGuestText(const CPUState* Cpu, uint32_t Address);
std::string ResolveAnimName(const CPUState* Cpu, uint32_t Index);
std::string DumpGuestWords(const CPUState* Cpu, uint32_t Address, unsigned ByteCount);
std::string FormatCpuRegisters(const CPUState* Cpu);

uint32_t CallGuestWithFloat(CPUState* Cpu, uint32_t Address, std::initializer_list<uint32_t> Args,
                            double FloatArg = 0.0);

void SelectSkeletalClip(CPUState* Cpu, const WaitHoldRegistration& Reg, bool Alternate);
bool PrepareLookAround(CPUState* Cpu, uint32_t Controller, WaitHoldRegistration& Reg);
void PlayWaitHold(CPUState* Cpu, uint32_t Controller);

bool ArmGuestHooks();
void UnhookAnimHooks();

} // namespace SplatPortEngine::Mods::IdleLookAround

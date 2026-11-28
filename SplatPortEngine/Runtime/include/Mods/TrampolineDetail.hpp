#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

namespace SplatPortEngine::Runtime::Mods::TrampolineDetail {

inline constexpr size_t SlabSize = 64u * 1024u;
inline constexpr size_t PatchSize = 5u;
inline constexpr intptr_t MaxNearDistance = 0x50000000;

enum class RelocKind { None, RipDisp32, Rel32, Rel8Jmp, Rel8Jcc };

struct ExecSlab {
    uint8_t* Base{nullptr};
    size_t Capacity{0};
    size_t Used{0};
};

struct ActiveTrampoline {
    uint64_t Id{0};
    uint8_t* Target{nullptr};
    uint8_t SavedBytes[32]{};
    size_t PatchLen{0};
    void* Trampoline{nullptr};
};

struct DecodedInstr {
    size_t Len{0};
    RelocKind Kind{RelocKind::None};
    size_t DispOffset{0};
    uint8_t JccCc{0};
    bool Terminator{false};
    bool Valid{false};
};

std::mutex& TrampolineMutex();
std::vector<ActiveTrampoline>& ActiveTrampolines();
uint64_t AllocateTrampolineId();

bool InRel32Range(const void* FromEnd, const void* To);
bool WithinSearchWindow(const void* A, const void* B);
uint8_t* AllocExecBytes(const void* NearTarget, size_t Bytes);
bool WriteCodeBytes(uint8_t* Dst, const uint8_t* Src, size_t Len);
void WriteAbsJump(std::vector<uint8_t>& Buf, const void* Target);
DecodedInstr DecodeX64Instr(const uint8_t* P, size_t MaxLen);

} // namespace SplatPortEngine::Runtime::Mods::TrampolineDetail

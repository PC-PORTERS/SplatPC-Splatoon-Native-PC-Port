#include "Cafe/Gx2/Gx2Detail.hpp"
#include "Core/MemoryAccess.hpp"
#include "Utils/Binary.hpp"

#include <cstring>
#include <vector>

namespace SplatPortEngine::Runtime::Cafe {
namespace Gx2Detail {

uint32_t Gx2Arg(CPUState* Cpu, unsigned Index) {
    return Index < 8u ? Cpu->r[3u + Index] : Read32(Cpu->mem, Cpu->r[1] + 8u + (Index - 8u) * 4u);
}

uint32_t FloatToWord(double F) {
    const float Val = static_cast<float>(F);
    uint32_t W = 0;
    std::memcpy(&W, &Val, 4);
    return W;
}

uint32_t FloatToU32Sat(double Value) {
    auto SignedWord = [](double V) -> uint32_t {
        if (!(V == V) || V < -2147483648.0) return 0x80000000u;
        if (V > 2147483647.0) return 0x7FFFFFFFu;
        return static_cast<uint32_t>(static_cast<int32_t>(V));
    };
    return Value >= 2147483648.0 ? SignedWord(Value - 2147483648.0) + 0x80000000u : SignedWord(Value);
}

uint32_t ReadBeWord(const uint8_t* Ptr) {
    return Utils::ReadBe32(Ptr);
}

const uint8_t* GuestDesc(const CPUState* Cpu, uint32_t Addr, uint32_t Bytes) {
    return (Addr && MemoryAccessible(Cpu->mem, Addr, Bytes)) ? (Cpu->mem + Addr) : nullptr;
}

void ApplyRegisterWords(uint32_t Base, const uint32_t* Words, unsigned Count) {
    Renderer::Gx2::RegisterWrite StackWrites[16];
    if (Count <= std::size(StackWrites)) {
        for (unsigned I = 0; I < Count; ++I) StackWrites[I] = {Base + I, Words[I]};
        Renderer::Gx2::ApplyRegisters(StackWrites, Count);
    } else {
        std::vector<Renderer::Gx2::RegisterWrite> Writes(Count);
        for (unsigned I = 0; I < Count; ++I) Writes[I] = {Base + I, Words[I]};
        Renderer::Gx2::ApplyRegisters(Writes.data(), Count);
    }
}

void ApplyDescriptorRegisters(const CPUState* Cpu, const uint8_t* Descriptor, uint32_t Base, unsigned Count) {
    const uint8_t* D = Descriptor ? Descriptor : GuestDesc(Cpu, Cpu->r[3], Count * 4u);
    if (!D) return;
    Renderer::Gx2::RegisterWrite StackWrites[16];
    if (Count <= std::size(StackWrites)) {
        for (unsigned I = 0; I < Count; ++I) StackWrites[I] = {Base + I, ReadBeWord(D + I * 4u)};
        Renderer::Gx2::ApplyRegisters(StackWrites, Count);
    } else {
        std::vector<Renderer::Gx2::RegisterWrite> Writes(Count);
        for (unsigned I = 0; I < Count; ++I) Writes[I] = {Base + I, ReadBeWord(D + I * 4u)};
        Renderer::Gx2::ApplyRegisters(Writes.data(), Count);
    }
}

void DescriptorCommand(CPUState* Cpu, DescriptorFn Fn, uint32_t Bytes) {
    if (DisplayListRecording())
        DisplayListRecordDescriptor(Fn, Cpu, Bytes);
    else
        Fn(Cpu, nullptr);
}

} // namespace Gx2Detail

void RegisterGx2(CPUState* Cpu) {
    Gx2Detail::RegisterContext(Cpu);
    Gx2Detail::RegisterSwapAndSync(Cpu);
    Gx2Detail::RegisterDisplayList(Cpu);
    Gx2Detail::RegisterStateBuffers(Cpu);
    Gx2Detail::RegisterStateMasks(Cpu);
    Gx2Detail::RegisterSurfaces(Cpu);
    Gx2Detail::RegisterShaders(Cpu);
    Gx2Detail::RegisterUniforms(Cpu);
    Gx2Detail::RegisterQueries(Cpu);
}

} // namespace SplatPortEngine::Runtime::Cafe

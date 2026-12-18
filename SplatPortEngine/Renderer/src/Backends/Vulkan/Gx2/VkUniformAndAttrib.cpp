#include "Gx2/RenderApi.hpp"
#include "Gx2/ShaderTranslator.hpp"
#include "Gx2/ShaderProgram.hpp"
#include "MemoryLayout.hpp"
#include "Backends/Vulkan/Gx2/RenderInternal.hpp"

#include <cstring>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2 {

void SaveFetchShader(uint32_t FsAddr, uint32_t AttribCount, uint32_t StreamsGuestAddr, uint8_t* Mem) {
    if (!FsAddr || AttribCount > 32u ||
        !Internal::MemoryAccessible(Mem, StreamsGuestAddr, uint64_t(AttribCount) * 32u)) {
        return;
    }
    std::vector<Renderer::Gx2::R700FetchAttribute> Attrs;
    Attrs.reserve(AttribCount);
    for (uint32_t I = 0; I < AttribCount; ++I) {
        const uint32_t Base = StreamsGuestAddr + I * 32u;
        Renderer::Gx2::R700FetchAttribute A{};
        A.Semantic = Internal::ReadGuestU32(Mem, Base);
        A.Buffer = Internal::ReadGuestU32(Mem, Base + 4u);
        A.Offset = Internal::ReadGuestU32(Mem, Base + 8u);
        A.Format = Internal::ReadGuestU32(Mem, Base + 12u);
        A.Divisor = Internal::ReadGuestU32(Mem, Base + 20u);
        A.Endian = Internal::ReadGuestU32(Mem, Base + 28u);
        A.DestinationSelect = Internal::ReadGuestU32(Mem, Base + 24u);
        A.PerInstance = Internal::ReadGuestU32(Mem, Base + 16u) == 1u;
        Attrs.push_back(A);
    }
    const uint32_t ProgSize = 16u + AttribCount * 16u;
    // Qualified to the engine implementation: the public Gx2 overloads are also
    // visible through argument-dependent lookup and would make the call ambiguous.
    if (Internal::MemoryAccessible(Mem, FsAddr, ProgSize))
        ::SplatPortEngine::Renderer::Backends::Gx2::StoreFetchAttributes(FsAddr, Attrs, Mem + FsAddr, ProgSize);
    else
        ::SplatPortEngine::Renderer::Backends::Gx2::StoreFetchAttributes(FsAddr, Attrs);
}

void SetActiveFetchShader(uint32_t FsAddr) {
    auto& S = Internal::State();
    if (S.ActiveFetch == FsAddr) return;
    S.ActiveFetch = FsAddr;
    ++S.ShaderGeneration;
}

uint32_t GetActiveFetchShader() {
    return Internal::State().ActiveFetch;
}

void StoreFetchAttributes(uint32_t Program, const std::vector<Renderer::Gx2::R700FetchAttribute>& Attributes) {
    if (!Program || Attributes.empty()) return;
    auto& S = Internal::State();
    auto& Fetch = S.FetchShaders[Program];
    Fetch.Attributes = Attributes;
    Fetch.Revision = S.NextFetchRevision++;
    Fetch.Program.clear();
    S.InvalidateFetchCache();
}

void StoreFetchAttributes(uint32_t Program, const std::vector<Renderer::Gx2::R700FetchAttribute>& Attributes,
                          const uint8_t* Bytes, uint32_t Size) {
    if (!Program) return;
    auto& S = Internal::State();
    auto It = S.FetchShaders.find(Program);
    if (Attributes.empty()) {
        if (It != S.FetchShaders.end()) It->second.Program.assign(Bytes, Bytes + Size);
        return;
    }
    auto& Fetch = S.FetchShaders[Program];
    Fetch.Attributes = Attributes;
    Fetch.Revision = S.NextFetchRevision++;
    Fetch.Program.assign(Bytes, Bytes + Size);
    S.InvalidateFetchCache();
}

bool IsFetchProgramCurrent(uint32_t Program, const uint8_t* Bytes, uint32_t Size) {
    const auto* Info = Internal::State().FindFetchInfo(Program);
    if (!Info || Info->Attributes.empty()) return false;
    return Info->Program.empty() ||
           (Info->Program.size() == Size && std::memcmp(Info->Program.data(), Bytes, Size) == 0);
}

uint32_t GetActiveFetchAttributeCount() {
    const auto* Info = Internal::State().FindFetchInfo(Internal::State().ActiveFetch);
    return Info ? static_cast<uint32_t>(Info->Attributes.size()) : 0u;
}

void SetAttribBuffer(uint32_t Slot, uint32_t GuestAddr, uint32_t Size, uint32_t Stride) {
    auto& S = Internal::State();
    if (Slot >= 32u) return;
    auto& A = S.Attrib[Slot];
    if (A.GuestAddr == GuestAddr && A.Size == Size && A.Stride == Stride) return;
    A = {GuestAddr, Size, Stride};
    ++S.AttribGen;
}

void SetVertexShader(uint32_t VsAddr, uint8_t* Mem) {
    auto& S = Internal::State();
    if (!VsAddr || (S.CurVs == VsAddr && !S.VsFromRegs && S.CurVsInfo)) return;
    S.CurVs = VsAddr;
    S.VsFromRegs = false;
    const auto Info = Renderer::Gx2::ReadShaderProgramInfo({Mem, Common::MemoryLayout::ArenaEnd}, VsAddr, false);
    S.CurVsInfo = Info;
    S.CurVsAttribs = Info.AttributeCount;
    Renderer::Gx2::ExtractShaderRegisters(S.Regs.data(), Mem + VsAddr, false);
    ++S.ShaderGeneration;
    ++S.RegGeneration;
    ++S.TranslatorRegGen;
}

void SetPixelShader(uint32_t PsAddr, uint8_t* Mem) {
    auto& S = Internal::State();
    if (!PsAddr || (S.CurPs == PsAddr && !S.PsFromRegs && S.CurPsInfo)) return;
    S.CurPs = PsAddr;
    S.PsFromRegs = false;
    S.CurPsInfo = Renderer::Gx2::ReadShaderProgramInfo({Mem, Common::MemoryLayout::ArenaEnd}, PsAddr, true);
    Renderer::Gx2::ExtractShaderRegisters(S.Regs.data(), Mem + PsAddr, true);
    ++S.ShaderGeneration;
    ++S.RegGeneration;
    ++S.TranslatorRegGen;
}

void SetUniformReg(bool IsPixel, uint32_t Index, uint32_t SrcAddr, uint32_t Count, uint8_t* Mem) {
    if (!SrcAddr || !Count || Count > 1024u || !Internal::MemoryAccessible(Mem, SrcAddr, uint64_t(Count) * 4u)) return;
    Index &= 0x7FFFu;
    if (Index >= 1024u || Count > 1024u - Index) return;
    auto& S = Internal::State();
    for (uint32_t I = 0; I < Count; ++I)
        S.UniformWords[IsPixel][Index + I] = Internal::ReadGuestU32(Mem, SrcAddr + I * 4u);
    const unsigned Stg = IsPixel ? 1u : 0u;
    ++S.UniformGeneration[Stg];
    ++S.UniformRegGen[Stg];
}

void SetUniformWords(bool IsPixel, uint32_t Index, const uint32_t* Words, uint32_t Count) {
    Index &= 0x7FFFu;
    if (!Words || !Count || Index >= 1024u || Count > 1024u - Index) return;
    auto& S = Internal::State();
    uint32_t* Dst = S.UniformWords[IsPixel].data() + Index;
    if (std::memcmp(Dst, Words, Count * sizeof(uint32_t)) == 0) return;
    std::memcpy(Dst, Words, Count * sizeof(uint32_t));
    const unsigned Stg = IsPixel ? 1u : 0u;
    ++S.UniformGeneration[Stg];
    ++S.UniformRegGen[Stg];
}

uint32_t GetUniformWord(bool IsPixel, uint32_t Index) {
    const auto& S = Internal::State();
    return Index < 1024u ? S.UniformWords[IsPixel][Index] : 0u;
}

void SetUniformBlock(bool IsPixel, uint32_t BlockIndex, uint32_t SrcAddr, uint32_t Size, uint8_t* Mem) {
    if (BlockIndex >= 16u || !SrcAddr || !Size || (Size & 3u) || !Internal::MemoryAccessible(Mem, SrcAddr, Size))
        return;
    auto& S = Internal::State();
    auto& Blk = S.UniformBlocks[IsPixel][BlockIndex];
    if (Blk.Address == SrcAddr && Blk.Size == Size) return;
    Blk.Address = SrcAddr;
    Blk.Size = Size;
    ++S.UniformGeneration[IsPixel ? 1u : 0u];
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2

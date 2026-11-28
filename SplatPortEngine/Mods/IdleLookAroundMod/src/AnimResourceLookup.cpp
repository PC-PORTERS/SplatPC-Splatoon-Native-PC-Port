#include "IdleLookAroundState.hpp"

namespace SplatPortEngine::Mods::IdleLookAround {

// Resolve an exact dictionary key in the model's already loaded FRES resources.
static uint32_t FindSkeletalClip(CPUState* Cpu, uint32_t Controller, const char* Name) {
    constexpr uint32_t Missing = 0xFFFFFFFFu;
    const ModState& State = GetModState();
    if (!Cpu || !Cpu->mem || !State.Host || !State.Host->memory_accessible) return Missing;

    const uint32_t Model = ReadGuestWord(Cpu, Controller + 0x90u);
    WriteLogLine("lookaround lookup controller=%08X name=%s model=%08X", Controller, Name, Model);
    if (!Model || !State.Host->memory_accessible(Cpu->mem, Model, 0xA8u)) return Missing;

    const uint32_t Resources = ReadGuestWord(Cpu, Model + 0xA4u);
    if (!Resources || !State.Host->memory_accessible(Cpu->mem, Resources, 0x80u)) return Missing;

    const uint32_t Count = ReadGuestWord(Cpu, Resources + 0x74u);
    const uint32_t Files = ReadGuestWord(Cpu, Resources + 0x7Cu);
    WriteLogLine("lookaround resources=%08X files=%08X count=%u", Resources, Files, Count);
    if (!Files || Count > 64u || !State.Host->memory_accessible(Cpu->mem, Files, uint64_t{Count} * 4u)) {
        return Missing;
    }

    uint32_t BaseIndex = 0u;
    for (uint32_t File = 0u; File < Count; ++File) {
        const uint32_t Wrapper = ReadGuestWord(Cpu, Files + File * 4u);
        if (!Wrapper || !State.Host->memory_accessible(Cpu->mem, Wrapper, 0x20u)) return Missing;

        const uint32_t Fres = ReadGuestWord(Cpu, Wrapper + 0x1Cu);
        WriteLogLine("lookaround file=%u wrapper=%08X fres=%08X magic=%08X", File, Wrapper, Fres,
                     ReadGuestWord(Cpu, Fres));
        if (!Fres || !State.Host->memory_accessible(Cpu->mem, Fres, 0x58u) || ReadGuestWord(Cpu, Fres) != 0x46524553u) {
            return Missing;
        }

        const uint32_t Clips = splatmod_read16(Cpu->mem, Fres + 0x54u);
        const uint32_t Relative = ReadGuestWord(Cpu, Fres + 0x28u);
        if (Relative) {
            const uint32_t Dictionary = Fres + 0x28u + Relative;
            if (!State.Host->memory_accessible(Cpu->mem, Dictionary, uint64_t{Clips} * 16u + 24u) ||
                ReadGuestWord(Cpu, Dictionary + 4u) != Clips) {
                return Missing;
            }

            for (uint32_t Clip = 0u; Clip < Clips; ++Clip) {
                const uint32_t Node = Dictionary + 24u + Clip * 16u;
                const uint32_t KeyOffset = ReadGuestWord(Cpu, Node + 8u);
                if (!KeyOffset || ReadGuestText(Cpu, Node + 8u + KeyOffset) != Name) continue;

                const uint32_t DataOffset = ReadGuestWord(Cpu, Node + 12u);
                if (!DataOffset || ReadGuestWord(Cpu, Node + 12u + DataOffset) != 0x46534B41u ||
                    BaseIndex + Clip >= 0xFFFFu) {
                    return Missing;
                }

                // Skeletal handles have type 0 in the upper half; lower half is cumulative across files.
                return BaseIndex + Clip;
            }
        }

        BaseIndex += Clips;
        if (BaseIndex >= 0xFFFFu) return Missing;
    }

    return Missing;
}

static bool ReadSlot(CPUState* Cpu, uint32_t Controller, SlotArray& Slot) {
    const ModState& State = GetModState();
    if (!Cpu || !Cpu->mem || !State.Host || !State.Host->memory_accessible) return false;

    const uint32_t Tracks = ReadGuestWord(Cpu, Controller + 0x98u);
    if (Tracks < 1u || Tracks > 3u) return false;

    for (size_t I = 0u; I < Slot.size(); ++I) {
        const uint32_t ArrayAddr = ReadGuestWord(Cpu, Controller + SlotFieldOffsets[I]);
        if (!ArrayAddr) {
            if (I < 2u + Tracks || I == 5u) return false;
            Slot[I] = 0u;
            continue;
        }

        if (uint64_t{ArrayAddr} + WaitHoldSlot * 4u + 4u > UINT32_MAX ||
            !State.Host->memory_accessible(Cpu->mem, ArrayAddr + WaitHoldSlot * 4u, 4u)) {
            return false;
        }

        Slot[I] = ReadGuestWord(Cpu, ArrayAddr + WaitHoldSlot * 4u);
    }

    return true;
}

void SelectSkeletalClip(CPUState* Cpu, const WaitHoldRegistration& Reg, bool Alternate) {
    const ModState& State = GetModState();
    if (!Cpu || !Cpu->mem || !State.Host || !State.Host->write_memory) return;

    const uint32_t Value = Alternate ? Reg.Alternate : Reg.Skeletal;
    const uint8_t Bytes[4] = {
        static_cast<uint8_t>(Value >> 24),
        static_cast<uint8_t>(Value >> 16),
        static_cast<uint8_t>(Value >> 8),
        static_cast<uint8_t>(Value),
    };
    State.Host->write_memory(Cpu->mem, Reg.Normal[0], Bytes, sizeof(Bytes));
}

bool PrepareLookAround(CPUState* Cpu, uint32_t Controller, WaitHoldRegistration& Reg) {
    if (Reg.Prepared) return Reg.Available;

    Reg.Prepared = true;
    const ModState& State = GetModState();
    if (!Cpu || !Cpu->mem || !State.Host || !State.Host->memory_accessible) return false;

    if (!ReadSlot(Cpu, Controller, Reg.Normal) || Reg.Normal[1] != 1u || !Reg.Normal[0] ||
        !State.Host->memory_accessible(Cpu->mem, Reg.Normal[0], 4u)) {
        WriteLogLine("lookaround controller=%08X invalid original slot count=%u handles=%08X", Controller,
                     Reg.Normal[1], Reg.Normal[0]);
        return false;
    }

    Reg.Skeletal = ReadGuestWord(Cpu, Reg.Normal[0]);
    const uint32_t Normal = FindSkeletalClip(Cpu, Controller, WaitHoldClipName);
    Reg.Alternate = FindSkeletalClip(Cpu, Controller, LookAroundClipName);
    Reg.Available = Normal != 0xFFFFFFFFu && Normal == Reg.Skeletal && Reg.Alternate != 0xFFFFFFFFu;

    WriteLogLine(
        "lookaround controller=%08X direct normal=%08X registered=%08X alternate=%08X handles=%08X available=%u",
        Controller, Normal, Reg.Skeletal, Reg.Alternate, Reg.Normal[0], static_cast<unsigned>(Reg.Available));
    FlushLogFile();
    return Reg.Available;
}

void PlayWaitHold(CPUState* Cpu, uint32_t Controller) {
    const ModState& State = GetModState();
    CallGuestWithFloat(Cpu, State.Addrs.PlaySlot, {Controller, WaitHoldSlot, 1u, 1u, 0u}, BlendFrames);
}

} // namespace SplatPortEngine::Mods::IdleLookAround

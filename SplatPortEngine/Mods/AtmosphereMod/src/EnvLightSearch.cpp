#include "EnvLightInternal.hpp"
#include "Log.hpp"
#include "SplatModMacros.hpp"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace SplatPortEngine::Mods::Atmosphere {

uint32_t ReadGuest32(const uint8_t* Mem, uint32_t Addr) {
    return splatmod_read32(Mem, Addr);
}
float ReadGuestFloat(const uint8_t* Mem, uint32_t Addr) {
    return splatmod_read_f32(Mem, Addr);
}

void WriteGuestByte(uint8_t* Mem, uint32_t Addr, uint8_t Value) {
    const SplatModHost* Host = GetHostHandle();
    if (Host && Host->write_memory) {
        Host->write_memory(Mem, Addr, &Value, 1u);
        return;
    }
    splatmod_write8(Mem, Addr, Value);
}

void WriteGuestFloat(uint8_t* Mem, uint32_t Addr, float Value) {
    uint32_t Bits = 0;
    std::memcpy(&Bits, &Value, 4);
    const uint8_t Bytes[4] = {static_cast<uint8_t>(Bits >> 24), static_cast<uint8_t>(Bits >> 16),
                              static_cast<uint8_t>(Bits >> 8), static_cast<uint8_t>(Bits)};
    const SplatModHost* Host = GetHostHandle();
    if (Host && Host->write_memory) {
        Host->write_memory(Mem, Addr, Bytes, 4u);
        return;
    }
    std::memcpy(Mem + Addr, Bytes, 4u);
}

template <class Fn> static void ForEachHeapRegion(const uint8_t* Mem, Fn&& Callback) {
    const SplatModHost* Host = GetHostHandle();
    if (!Host || !Host->memory_accessible || !Mem) return;

    constexpr uint32_t Chunk = 0x10000u;
    uint32_t RunStart = 0;
    bool InRun = false;

    for (uint32_t Addr = HeapBase; Addr < HeapEnd; Addr += Chunk) {
        const bool Ok = Host->memory_accessible(Mem, Addr, Chunk);
        if (Ok && !InRun) {
            RunStart = Addr;
            InRun = true;
        } else if (!Ok && InRun) {
            Callback(RunStart, Addr);
            InRun = false;
        }
    }
    if (InRun) Callback(RunStart, HeapEnd);
}

const EnvParam* FindEnvParam(const EnvObject& Obj, uint32_t Hash) {
    for (const auto& Param : Obj.Params) {
        if (Param.Hash == Hash) return &Param;
    }
    return nullptr;
}

bool HasEnvParams(const EnvObject& Obj, const char* First, const char* Second) {
    return FindEnvParam(Obj, Crc32(First)) && FindEnvParam(Obj, Crc32(Second));
}

static std::string ReadGuestString(const uint8_t* Mem, uint32_t At) {
    const SplatModHost* Host = GetHostHandle();
    const uint32_t Text = ReadGuest32(Mem, At + 12u);
    std::string Out;
    if (Text < HeapBase || Text >= HeapEnd || !Host || !Host->memory_accessible ||
        !Host->memory_accessible(Mem, Text, 64u)) {
        return Out;
    }
    for (int I = 0; I < 64 && Mem[Text + I]; ++I) Out += static_cast<char>(Mem[Text + I]);
    return Out;
}

FoundEnvData SearchEnvObjects(const uint8_t* Mem, const char* Group) {
    FoundEnvData Found{};
    constexpr uint32_t HashEnable = Crc32("enable");
    constexpr uint32_t HashName = Crc32("name");
    constexpr uint32_t HashGroup = Crc32("group");
    constexpr uint32_t HashBake = Crc32("bake_light_intensity");

    ForEachHeapRegion(Mem, [&](uint32_t Lo, uint32_t Hi) {
        for (uint32_t Addr = Lo; Addr + 32u <= Hi; Addr += 4u) {
            const uint32_t Hash = ReadGuest32(Mem, Addr);
            if (Hash == HashBake && ReadGuest32(Mem, Addr + 8u) == VtFloat) {
                Found.BakeIntensity.push_back({Addr, Hash, VtFloat});
                continue;
            }
            if (Hash != HashEnable || ReadGuest32(Mem, Addr + 8u) != VtBool) continue;

            EnvObject Obj{};
            for (uint32_t At = Addr, Step = 0; At >= Lo && At + 32u <= Hi && Step < 64u;
                 At = ReadGuest32(Mem, At + 4u), ++Step) {
                const EnvParam Param{At, ReadGuest32(Mem, At), ReadGuest32(Mem, At + 8u)};
                if (Param.Vtable < VtableLo || Param.Vtable >= VtableHi) break;
                Obj.Params.push_back(Param);
                if (Param.Hash == HashName)
                    Obj.Name = ReadGuestString(Mem, At);
                else if (Param.Hash == HashGroup)
                    Obj.Group = ReadGuestString(Mem, At);
                if (!Param.At || ReadGuest32(Mem, At + 4u) == 0u) break;
            }

            const bool CharacterLighting = Group && std::strcmp(Group, "PlazaDay") == 0 && Obj.Group == "DefaultDay" &&
                                           (Obj.Name == "Main" || Obj.Name == "Amb" || Obj.Name == "Chara_Amb");
            if (!Obj.Name.empty() && (CharacterLighting || (Group ? Obj.Group == Group : !Obj.Group.empty()))) {
                Found.Objects.push_back(std::move(Obj));
            }
        }
    });

    if (!Group) {
        std::string Chosen;
        for (const auto& Obj : Found.Objects) {
            if (Obj.Name == "Main" && HasEnvParams(Obj, "Direction", "BacksideColor")) {
                Chosen = Obj.Group;
                break;
            }
        }
        std::vector<EnvObject> Kept;
        for (auto& Obj : Found.Objects) {
            if (!Chosen.empty() && Obj.Group == Chosen) Kept.push_back(std::move(Obj));
        }
        Found.Objects = std::move(Kept);
        LogInfo("env", "scene light group: %s", Chosen.empty() ? "(none)" : Chosen.c_str());
    }

    for (const auto& Obj : Found.Objects) {
        if (Obj.Name != "Main" || !HasEnvParams(Obj, "Direction", "BacksideColor")) continue;
        const uint32_t Dir = FindEnvParam(Obj, Crc32("Direction"))->At + 12u;
        const uint32_t Base = Dir - 0x11Cu;
        ForEachHeapRegion(Mem, [&](uint32_t Lo, uint32_t Hi) {
            for (uint32_t Addr = Lo + 0x1198u; Addr + 4u <= Hi && !Found.Shadow; Addr += 4u) {
                if (ReadGuest32(Mem, Addr) != Base) continue;
                const uint32_t ShadowObj = Addr - 0x1198u;
                if (ShadowObj + 0x1200u > Hi) continue;
                float Diff = 0.0f;
                for (int I = 0; I < 3; ++I) {
                    Diff +=
                        std::fabs(ReadGuestFloat(Mem, ShadowObj + 0xF10u + 4u * I) - ReadGuestFloat(Mem, Dir + 4u * I));
                }
                if (Diff < 0.02f && (Mem[ShadowObj + 0x391u] & 1u)) Found.Shadow = ShadowObj;
            }
        });
    }
    return Found;
}

void RunEnvDiagnostics(const uint8_t* Mem, uint64_t Frame) {
    static const uint64_t ScanFrame = GetEnvU64("SPLATPORT_ENV_SCAN", 0u);
    if (ScanFrame && Frame == ScanFrame) {
        const std::string OutPath = GetEnvString("SPLATPORT_ENV_SCAN_OUT");
        if (FILE* Out = std::fopen(OutPath.empty() ? "env_scan.txt" : OutPath.c_str(), "w")) {
            ForEachHeapRegion(Mem, [&](uint32_t Lo, uint32_t Hi) {
                for (uint32_t A = Lo; A + 64u <= Hi; A += 4u) {
                    if (ReadGuest32(Mem, A) != Crc32("enable") || ReadGuest32(Mem, A + 8u) != VtBool) continue;
                    std::fprintf(Out, "obj %08X\n", A);
                    for (uint32_t Q = A, N = 0; Q >= Lo && Q + 64u <= Hi && N < 80u;
                         Q = ReadGuest32(Mem, Q + 4u), ++N) {
                        std::fprintf(Out, "  p %08X %08X %08X", Q, ReadGuest32(Mem, Q), ReadGuest32(Mem, Q + 8u));
                        for (int I = 0; I < 16; ++I) std::fprintf(Out, " %02x", Mem[Q + 12u + I]);
                        std::fputc('\n', Out);
                        if (!ReadGuest32(Mem, Q + 4u)) break;
                    }
                }
            });
            std::fclose(Out);
        }
    }
}

} // namespace SplatPortEngine::Mods::Atmosphere

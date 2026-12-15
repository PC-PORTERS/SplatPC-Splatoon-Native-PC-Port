#include "Core/ControlDefaults.hpp"
#include "Core/MemoryAccess.hpp"
#include "GameRevision.hpp"
#include "MemoryLayout.hpp"

namespace SplatPortEngine::Runtime::ControlDefaults {

FileResult ApplySaveFile(const std::filesystem::path& Path) noexcept {
#if defined(SPLATPORT_GAME_REVISION) && SPLATPORT_GAME_REVISION == 288
    (void)Path;
    return FileResult::Unchanged;
#else
    try {
        std::error_code Ec;
        if (!std::filesystem::exists(Path, Ec)) return Ec ? FileResult::Failed : FileResult::Unchanged;
        const auto Size = std::filesystem::file_size(Path, Ec);
        if (Ec) return FileResult::Failed;
        if (Size != SaveSize) return FileResult::Unchanged;
        std::vector<uint8_t> Image(SaveSize);
        {
            std::ifstream Input(Path, std::ios::binary);
            if (!Input.read(reinterpret_cast<char*>(Image.data()), Image.size())) return FileResult::Failed;
        }
        if (!PatchImage(Image)) return FileResult::Unchanged;
        auto Backup = Path;
        Backup += ".before-control-defaults";
        if (!std::filesystem::exists(Backup, Ec)) {
            if (Ec || !std::filesystem::copy_file(Path, Backup, Ec) || Ec) return FileResult::Failed;
        } else if (Ec) {
            return FileResult::Failed;
        }
        auto Temp = Path;
        Temp += ".control-defaults.tmp";
        {
            std::ofstream Output(Temp, std::ios::binary | std::ios::trunc);
            Output.write(reinterpret_cast<const char*>(Image.data()), Image.size());
            Output.flush();
            if (!Output) return FileResult::Failed;
        }
#if defined(_WIN32)
        if (!MoveFileExW(Temp.c_str(), Path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            return FileResult::Failed;
#else
        std::filesystem::rename(Temp, Path, Ec);
        if (Ec) return FileResult::Failed;
#endif
        return FileResult::Updated;
    } catch (...) {
        return FileResult::Failed;
    }
#endif
}

int ActiveSceneType(uint8_t* Mem, int* Id) {
#if defined(SPLATPORT_GAME_REVISION) && SPLATPORT_GAME_REVISION == 288
    constexpr uint32_t SceneManagerAddr = 0x101E6770u;
    constexpr uint32_t SceneTypesAddr = 0x101DCED0u;
#else
    constexpr uint32_t SceneManagerAddr = 0x101C9578u;
    constexpr uint32_t SceneTypesAddr = 0x101C0F28u;
#endif
    if (Id) *Id = -1;
    if (!Mem) return -1;
    const uint32_t SceneMgr = Read32(Mem, SceneManagerAddr);
    const uint32_t SceneTypes = Read32(Mem, SceneTypesAddr);
    if (!SceneMgr || !SceneTypes || uint64_t(SceneMgr) + 0x160u > Common::MemoryLayout::ArenaEnd ||
        uint64_t(SceneTypes) + 0x118u > Common::MemoryLayout::ArenaEnd ||
        !MemoryAccessible(Mem, SceneMgr + 0x15Cu, 4u) || !MemoryAccessible(Mem, SceneTypes + 0x18u, 0x100u)) {
        return -1;
    }
    const uint32_t SceneId = Read32(Mem, SceneMgr + 0x15Cu);
    if (SceneId >= 0x40u) return -1;
    const uint32_t Type = Read32(Mem, SceneTypes + 0x18u + SceneId * 4u);
    if (!(Type > 0u && Type < 18u)) return -1;
    if (Id) *Id = static_cast<int>(SceneId);
    return static_cast<int>(Type);
}

void ApplyLiveControls(uint8_t* Mem) {
#if defined(SPLATPORT_GAME_REVISION) && SPLATPORT_GAME_REVISION == 288
    (void)Mem;
#else
    if (!Mem) return;
    const int SceneType = ActiveSceneType(Mem);
    if (SceneType < 0) return;
    const bool Tutorial = (SceneType == 5 || SceneType == 6);
    const uint32_t SaveMgr = Read32(Mem, 0x101C9564u);
    const uint8_t* Saved = nullptr;
    if (SaveMgr && MemoryAccessible(Mem, SaveMgr + 0x0Cu, 4u)) {
        const uint32_t Img = Read32(Mem, SaveMgr + 0x0Cu);
        if (Img && MemoryAccessible(Mem, Img, SaveSize)) {
            PatchImage(std::span<uint8_t>(Mem + Img, SaveSize));
            if (Utils::ReadBe32(Mem + Img + 4u) == 6u) Saved = Mem + Img;
        }
    }

    const uint32_t CtrlMgr = Read32(Mem, 0x101C1D34u);
    if (!CtrlMgr || !MemoryAccessible(Mem, CtrlMgr + 0x17Cu, 8u)) return;
    uint32_t Sens = TutorialSensitivityBits;
    uint8_t Motion = 1u;
    if (!Tutorial) {
        if (!Saved) return;
        Sens = Utils::ReadBe32(Saved + SensitivityOffset);
        Motion = Saved[0x1Au];
    }
    if (Read32(Mem, CtrlMgr + 0x17Cu) != Sens) Write32(Mem, CtrlMgr + 0x17Cu, Sens);
    if (Mem[CtrlMgr + 0x182u] != Motion) Write8(Mem, CtrlMgr + 0x182u, Motion);
#endif
}

} // namespace SplatPortEngine::Runtime::ControlDefaults

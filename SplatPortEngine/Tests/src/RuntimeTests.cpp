#include "Cafe/NnAct.hpp"
#include "Cafe/NnNfp.hpp"
#include "Cafe/Stubs.hpp"
#include "Core/Dispatch.hpp"
#include "Core/KeybindMenu.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/Paths.hpp"
#include "Core/PpcMath.hpp"
#include "Core/Reservations.hpp"
#include "Core/Settings.hpp"
#include "Hooks/CameraAutoPitch.hpp"
#include "Mods/ModLoader.hpp"
#include "Ui/DisplaySettings.hpp"
#include "Ui/ImGuiOverlay.hpp"

#include <SDL3/SDL.h>
#include <array>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

namespace SplatPortEngine::Tests {

static void TestBaseGuestFn(CPUState* Cpu) {
    if (Cpu) Cpu->r[3] += 10u;
}

TEST_CASE("Runtime big-endian memory access and reservations", "[runtime][memory]") {
    using namespace Runtime;
    std::vector<uint8_t> Mem(0x10000u, 0u);
    Write32(Mem.data(), 0x100u, 0xCAFEBABEu);
    Write16(Mem.data(), 0x104u, 0x1234u);
    WriteF32(Mem.data(), 0x108u, 3.5);
    REQUIRE(Read32(Mem.data(), 0x100u) == 0xCAFEBABEu);
    REQUIRE(Read16(Mem.data(), 0x104u) == 0x1234u);
    REQUIRE(ReadF32(Mem.data(), 0x108u) == 3.5);

    CPUState Cpu{};
    Cpu.mem = Mem.data();
    Cpu.guest_memory_size = static_cast<uint32_t>(Mem.size());
    Write32(Mem.data(), 0x200u, 42u);
    REQUIRE(Lwarx(&Cpu, 0x200u) == 42u);
    Stwcx(&Cpu, 0x200u, 99u);
    REQUIRE((Cpu.cr[0] & 2u) != 0u);
    REQUIRE(Read32(Mem.data(), 0x200u) == 99u);
}

TEST_CASE("Runtime PPC math and settings normalization", "[runtime][math][settings]") {
    REQUIRE(Runtime::DivW(0x80000000u, 0xFFFFFFFFu) == 0xFFFFFFFFu);
    REQUIRE(Runtime::Clz32(0u) == 32u);
    REQUIRE(Runtime::PopCount32(0xF0F00F0Fu) == 16u);
    REQUIRE(Runtime::Rlwinm(0x12345678u, 8u, 24u, 31u) == 0x12u);

    Runtime::Settings::Values V;
    V.FrameRate = 75;
    V.CameraFov = 5;
    V.Volume = 999;
    Runtime::Settings::Normalize(V);
    REQUIRE(V.FrameRate == 60);
    REQUIRE(V.CameraFov == 40);
    REQUIRE(V.Volume == 100);
}

TEST_CASE("Cafe Mii CRC16, Nfp dump parser, and ModLoader guest hooks", "[runtime][cafe][mods]") {
    const auto Mii = Runtime::Cafe::ActDefaultMii(u"Inkling");
    REQUIRE(Runtime::Cafe::FflCrc16(Mii.data(), Mii.size()) == 0u);

    std::vector<uint8_t> BadDump(16u, 0u);
    Runtime::Cafe::NfpTag Tag;
    std::string Err;
    REQUIRE_FALSE(Runtime::Cafe::NfpParseDump(BadDump, u"Test", Tag, Err));
    REQUIRE_FALSE(Err.empty());

    std::vector<uint8_t> Mem(0x20000u, 0u);
    std::vector<HostFunc> Table(Runtime::DispatchEntries, nullptr);
    CPUState Cpu{};
    Cpu.mem = Mem.data();
    Cpu.dispatch_table = Table.data();
    Cpu.dispatch_size = static_cast<uint32_t>(Table.size());
    Cpu.guest_memory_size = Mem.size();

    Runtime::RegisterFunc(&Cpu, 0x02000100u, &TestBaseGuestFn);
    Runtime::Mods::SetDispatchCpuForTest(&Cpu);
    REQUIRE(Runtime::Mods::LoadModFromPath(SPLATPORT_TEST_MOD_PATH, 288u));
    REQUIRE(Runtime::Mods::HasMods());

    Cpu.r[3] = 5u;
    Runtime::Dispatch(&Cpu, 0x02000100u);
    REQUIRE(Cpu.r[3] == 22u); // +10 from TestBaseGuestFn, +7 from TestMod hook

    Runtime::Mods::UnloadModsForTest();
    Cpu.r[3] = 5u;
    Runtime::Dispatch(&Cpu, 0x02000100u);
    REQUIRE(Cpu.r[3] == 15u);
}

TEST_CASE("Keybind menu metadata, formatting, conflict swap, and reset", "[runtime][settings][keybinds]") {
    using namespace Runtime;
    using namespace Runtime::Detail;

    const auto& Order = KeybindActionOrder();
    REQUIRE(Order.size() == static_cast<size_t>(Settings::ActionCount));
    std::array<bool, Settings::ActionCount> Seen{};
    for (const auto& Entry : Order) {
        const int Idx = static_cast<int>(Entry.Act);
        REQUIRE(Idx >= 0);
        REQUIRE(Idx < Settings::ActionCount);
        REQUIRE_FALSE(Seen[Idx]);
        Seen[Idx] = true;
        REQUIRE(Entry.Label != nullptr);
        REQUIRE(Entry.Section != nullptr);
    }

    REQUIRE(FormatKeyBinding(Settings::Unbound) == "Unbound");
    REQUIRE(FormatKeyBinding(Settings::MouseBase + 1) == "Mouse Left");
    REQUIRE(FormatKeyBinding(Settings::MouseBase + 3) == "Mouse Right");
    REQUIRE(FormatKeyBinding(SDL_SCANCODE_SPACE) == "Space");

    REQUIRE(FormatPadBinding(Settings::Unbound) == "Unbound");
    REQUIRE(FormatPadBinding(Settings::PadTriggerLeft) == "Left Trigger (LT / L2)");
    REQUIRE(FormatPadBinding(Settings::PadTriggerRight) == "Right Trigger (RT / R2)");
    REQUIRE(FormatPadBinding(0) == "A / Cross");
    REQUIRE(FormatPadBinding(Settings::PadTouchpad) == "Unbound");

    REQUIRE_FALSE(IsValidKeyBinding(600));
    REQUIRE_FALSE(IsValidKeyBinding(Settings::MouseBase));
    REQUIRE(IsValidKeyBinding(Settings::MouseBase + 5));
    REQUIRE_FALSE(IsValidPadBinding(Settings::PadTouchpad));
    REQUIRE(IsValidPadBinding(Settings::PadTriggerLeft));

    Settings::Values V;
    const int OrigA = V.Keys[static_cast<int>(Settings::Action::A)];
    const int OrigB = V.Keys[static_cast<int>(Settings::Action::B)];
    Settings::Action Swapped = Settings::Action::Count;

    REQUIRE(AssignKeyBinding(V, Settings::Action::A, OrigB, &Swapped));
    REQUIRE(Swapped == Settings::Action::B);
    REQUIRE(V.Keys[static_cast<int>(Settings::Action::A)] == OrigB);
    REQUIRE(V.Keys[static_cast<int>(Settings::Action::B)] == OrigA);

    // Clearing works and does not touch other bindings.
    REQUIRE(AssignKeyBinding(V, Settings::Action::A, Settings::Unbound, &Swapped));
    REQUIRE(Swapped == Settings::Action::Count);
    REQUIRE(V.Keys[static_cast<int>(Settings::Action::A)] == Settings::Unbound);

    // Assigning a controller action rejects movement actions and touchpad.
    REQUIRE_FALSE(AssignPadBinding(V, Settings::Action::MoveUp, 0));
    REQUIRE_FALSE(AssignPadBinding(V, Settings::Action::A, Settings::PadTouchpad));

    const int OrigPadA = V.Pad[static_cast<int>(Settings::Action::A)];
    const int OrigPadX = V.Pad[static_cast<int>(Settings::Action::X)];
    REQUIRE(AssignPadBinding(V, Settings::Action::A, OrigPadX, &Swapped));
    REQUIRE(Swapped == Settings::Action::X);
    REQUIRE(V.Pad[static_cast<int>(Settings::Action::A)] == OrigPadX);
    REQUIRE(V.Pad[static_cast<int>(Settings::Action::X)] == OrigPadA);

    // Resetting keys preserves pad bindings, and vice versa.
    ResetKeyBindingsToDefaults(V);
    REQUIRE(V.Keys[static_cast<int>(Settings::Action::A)] == OrigA);
    REQUIRE(V.Pad[static_cast<int>(Settings::Action::A)] == OrigPadX);

    ResetPadBindingsToDefaults(V);
    REQUIRE(V.Pad[static_cast<int>(Settings::Action::A)] == OrigPadA);
}

TEST_CASE("Overlay input capture intercepts Escape and trigger edges without closing menu", "[runtime][ui][keybinds]") {
    using namespace Renderer::Ui;

    SetMenuOpen(true);
    REQUIRE(IsMenuOpen());
    SetInputCaptureActive(true);
    REQUIRE(IsInputCaptureActive());

    SDL_Event Esc{};
    Esc.type = SDL_EVENT_KEY_DOWN;
    Esc.key.repeat = false;
    Esc.key.scancode = SDL_SCANCODE_ESCAPE;
    REQUIRE(HandleMenuSdlEvent(Esc));
    // Menu must remain open while input capture is active.
    REQUIRE(IsMenuOpen());

    SDL_Event Captured{};
    REQUIRE(PollCapturedSdlEvent(Captured));
    REQUIRE(Captured.type == SDL_EVENT_KEY_DOWN);
    REQUIRE(Captured.key.scancode == SDL_SCANCODE_ESCAPE);

    // Trigger rising edge captures once, while repeat motion while held does not duplicate.
    SDL_Event Trig{};
    Trig.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
    Trig.gaxis.axis = SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
    Trig.gaxis.value = 20000;
    REQUIRE(HandleMenuSdlEvent(Trig));
    REQUIRE(PollCapturedSdlEvent(Captured));
    REQUIRE(Captured.type == SDL_EVENT_GAMEPAD_AXIS_MOTION);
    REQUIRE(Captured.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);

    Trig.gaxis.value = 25000;
    HandleMenuSdlEvent(Trig);
    REQUIRE_FALSE(PollCapturedSdlEvent(Captured));

    // Releasing trigger resets edge detection; closing menu disables capture.
    Trig.gaxis.value = 0;
    HandleMenuSdlEvent(Trig);
    SetMenuOpen(false);
    REQUIRE_FALSE(IsInputCaptureActive());
}

TEST_CASE("Camera auto-pitch guard suppresses gradual downward pull while preserving input and snaps",
          "[runtime][camera]") {
    using namespace Runtime::Hooks::CameraAutoPitch;
    using Catch::Approx;

    REQUIRE(FilterGyroTarget(0.25f, 0.0f, false, false) == Approx(0.0f));
    REQUIRE(FilterGyroTarget(0.25f, 0.0f, true, false) == Approx(0.25f));
    REQUIRE(FilterGyroTarget(0.25f, 0.45f, true, false) == Approx(0.45f));
    REQUIRE(FilterGyroTarget(0.25f, 0.0f, true, true) == Approx(0.0f));

    AutoPitchGuard Guard;
    // First observation latches camera address without restoring.
    const auto R0 = Guard.PostUpdate(0x12340000u, 0.30f, 0.20f, 10.0f, 8.0f, true, false);
    REQUIRE_FALSE(R0.RestoreAim);
    REQUIRE_FALSE(R0.RestoreStick);

    // Gradual downward auto-tilt while moving without input -> restored.
    const auto R1 = Guard.PostUpdate(0x12340000u, 0.30f, 0.27f, 10.0f, 9.2f, true, false);
    REQUIRE(R1.RestoreAim);
    REQUIRE(R1.Aim == Approx(0.30f));
    REQUIRE(R1.RestoreStick);
    REQUIRE(R1.Stick == Approx(10.0f));

    // Disabled -> never restores.
    const auto R2 = Guard.PostUpdate(0x12340000u, 0.30f, 0.27f, 10.0f, 9.2f, false, false);
    REQUIRE_FALSE(R2.RestoreAim);
    REQUIRE_FALSE(R2.RestoreStick);

    // Manual input or Y reset active -> allows downward movement.
    const auto R3 = Guard.PostUpdate(0x12340000u, 0.30f, 0.27f, 10.0f, 9.2f, true, true);
    REQUIRE_FALSE(R3.RestoreAim);
    REQUIRE_FALSE(R3.RestoreStick);

    // Instantaneous big jump (cutscene/respawn) -> allowed.
    const auto R4 = Guard.PostUpdate(0x12340000u, 0.40f, -0.20f, 20.0f, 0.0f, true, false);
    REQUIRE_FALSE(R4.RestoreAim);
    REQUIRE_FALSE(R4.RestoreStick);
}

TEST_CASE("Graphics and camera QoL settings normalize and round-trip through settings.ini", "[runtime][settings]") {
    using namespace Runtime;

    const std::filesystem::path SettingsFile = ResolveSettingsPath();
    const std::optional<std::string> OriginalContents = [&]() -> std::optional<std::string> {
        std::ifstream In(SettingsFile, std::ios::binary);
        if (!In) return std::nullopt;
        return std::string(std::istreambuf_iterator<char>(In), std::istreambuf_iterator<char>());
    }();
    struct FileRestore {
        std::filesystem::path Path;
        std::optional<std::string> Contents;
        ~FileRestore() {
            std::error_code Ec;
            if (Contents) {
                std::ofstream Out(Path, std::ios::binary | std::ios::trunc);
                Out.write(Contents->data(), static_cast<std::streamsize>(Contents->size()));
            } else {
                std::filesystem::remove(Path, Ec);
            }
        }
    } Guard{SettingsFile, OriginalContents};

    Settings::Values V;
    V.ResolutionIndex = static_cast<int>(Settings::Resolution::P8K);
    V.AnisotropicFiltering = 12;
    Settings::Normalize(V);
    REQUIRE(V.ResolutionIndex == static_cast<int>(Settings::Resolution::P8K));
    REQUIRE(V.AnisotropicFiltering == 16);

    V.AnisotropicFiltering = 1;
    Settings::Normalize(V);
    REQUIRE(V.AnisotropicFiltering == 0);

    V.AaMode = static_cast<int>(Renderer::Ui::AntiAliasingMode::Smaa);
    V.Upscaler = static_cast<int>(Renderer::Ui::UpscalerMode::Fsr);
    V.UpscalerSharpness = 150;
    V.DisableAutoPitch = true;
    Settings::Normalize(V);
    REQUIRE(V.UpscalerSharpness == 100);
    REQUIRE(V.AntiAliasing);

    Settings::Set(V);
    Settings::Load();
    const Settings::Values Reloaded = Settings::Get();
    REQUIRE(Reloaded.ResolutionIndex == static_cast<int>(Settings::Resolution::P8K));
    REQUIRE(Reloaded.AnisotropicFiltering == 0);
    REQUIRE(Reloaded.AntiAliasing);
    REQUIRE(Reloaded.AaMode == static_cast<int>(Renderer::Ui::AntiAliasingMode::Smaa));
    REQUIRE(Reloaded.Upscaler == static_cast<int>(Renderer::Ui::UpscalerMode::Fsr));
    REQUIRE(Reloaded.UpscalerSharpness == 100);
    REQUIRE(Reloaded.DisableAutoPitch);
}

} // namespace SplatPortEngine::Tests

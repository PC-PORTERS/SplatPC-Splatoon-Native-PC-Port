#include "Cafe/NnAct.hpp"
#include "Cafe/NnNfp.hpp"
#include "Cafe/Stubs.hpp"
#include "Core/Dispatch.hpp"
#include "Core/KeybindMenu.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/PairedSingles.hpp"
#include "Core/PpcMath.hpp"
#include "Core/Reservations.hpp"
#include "Core/Settings.hpp"
#include "Mods/ModLoader.hpp"
#include "Ui/ImGuiOverlay.hpp"

#include <SDL3/SDL.h>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <vector>

extern "C" uint32_t SplatTestC11Smoke(void);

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
    REQUIRE(SplatTestC11Smoke() == 0x11223344u);

    {
        std::vector<uint8_t> Mem(0x1000u, 0u);
        CPUState CpuA{};
        CPUState CpuB{};
        CpuA.mem = CpuB.mem = Mem.data();
        CpuA.guest_memory_size = CpuB.guest_memory_size = static_cast<uint32_t>(Mem.size());
        Runtime::InitThreadGqrs(&CpuA);
        Runtime::InitThreadGqrs(&CpuB);
        CpuA.f[1] = CpuB.f[1] = 2.5;
        CpuA.ps1[1] = CpuB.ps1[1] = 1.5;
        CpuA.f[2] = CpuB.f[2] = 3.0;
        CpuA.ps1[2] = CpuB.ps1[2] = 4.0;
        CpuA.f[3] = CpuB.f[3] = 5.0;
        CpuA.ps1[3] = CpuB.ps1[3] = 6.0;
        // ps_madd f4, f1, f3, f2 -> 0x108110FA (a=1, b=2, c=3, xo=29, d=4)
        Runtime::PsConstant<0x108110FAu>(&CpuA, Mem.data());
        SplatPsMadd(&CpuB, Mem.data(), 0x108110FAu, 4u, 1u, 2u, 3u, 0);
        REQUIRE(CpuA.f[4] == CpuB.f[4]);
        REQUIRE(CpuA.ps1[4] == CpuB.ps1[4]);
    }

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

TEST_CASE("Mod live enable/disable, persistence, delete, rescan, and menu requests", "[runtime][mods][lifecycle]") {
    namespace fs = std::filesystem;
    using namespace Runtime;

    std::vector<uint8_t> Mem(0x20000u, 0u);
    std::vector<HostFunc> Table(DispatchEntries, nullptr);
    CPUState Cpu{};
    Cpu.mem = Mem.data();
    Cpu.dispatch_table = Table.data();
    Cpu.dispatch_size = static_cast<uint32_t>(Table.size());
    Cpu.guest_memory_size = Mem.size();

    Mods::UnloadModsForTest();
    RegisterFunc(&Cpu, 0x02000100u, &TestBaseGuestFn);
    Mods::SetDispatchCpuForTest(&Cpu);

    const fs::path SrcPath(SPLATPORT_TEST_MOD_PATH);
    const fs::path TmpDir = fs::temp_directory_path() / "splatport_mod_lifecycle_test";
    std::error_code Ec;
    fs::remove_all(TmpDir, Ec);
    fs::create_directories(TmpDir, Ec);
    const fs::path InstalledPath = TmpDir / SrcPath.filename();
    REQUIRE(fs::copy_file(SrcPath, InstalledPath, fs::copy_options::overwrite_existing));

    const std::string TmpDirStr = TmpDir.string();
    Mods::SetModsDirForTest(TmpDirStr.c_str());

    const char* ArgvExit[] = {"test", "--test-mod-early-exit"};
    REQUIRE(Mods::LoadAndEarlyInit(2, const_cast<char**>(ArgvExit), 288u) == 42);
    Mods::InitMods(&Cpu);

    REQUIRE(Mods::HasMods());
    REQUIRE(Mods::IsModEnabled("splatport.testmod"));
    {
        const auto List = Mods::ListMods();
        REQUIRE(List.size() == 1u);
        REQUIRE(List[0].Enabled);
        REQUIRE(List[0].Initialized);
    }
    REQUIRE(Mods::Detail::HasFrameSwapHooksFlag.load(std::memory_order_acquire));

    const auto Pages = Mods::ListMenuPages();
    REQUIRE(Pages.size() == 1u);
    const SplatModHost* Host = Mods::HostApi();
    REQUIRE(Host != nullptr);
    REQUIRE(Host->open_menu_page != nullptr);
    REQUIRE(Host->close_menu != nullptr);

    Host->open_menu_page(Pages[0].Handle);
    uint64_t RequestedPage = 0u;
    REQUIRE(Mods::ConsumeOpenMenuPageRequest(&RequestedPage));
    REQUIRE(RequestedPage == Pages[0].Handle);
    Host->close_menu();
    REQUIRE(Mods::ConsumeCloseMenuRequest());

    Cpu.r[3] = 5u;
    Dispatch(&Cpu, 0x02000100u);
    REQUIRE(Cpu.r[3] == 22u);

    // Disable live: cleans up hooks, menu page, and leaked frame-swap hook, and writes mods_state.ini.
    std::string ToggleErr;
    REQUIRE(Mods::SetModEnabled("splatport.testmod", false, &ToggleErr));
    REQUIRE_FALSE(Mods::IsModEnabled("splatport.testmod"));
    REQUIRE(Mods::ListMenuPages().empty());
    REQUIRE_FALSE(Mods::Detail::HasFrameSwapHooksFlag.load(std::memory_order_acquire));
    REQUIRE(fs::exists(TmpDir / "mods_state.ini"));
    Cpu.r[3] = 5u;
    Dispatch(&Cpu, 0x02000100u);
    REQUIRE(Cpu.r[3] == 15u);

    // Restart loader: persisted disabled state skips early_init and init.
    Mods::UnloadModsForTest();
    Mods::SetDispatchCpuForTest(&Cpu);
    Mods::SetModsDirForTest(TmpDirStr.c_str());
    REQUIRE(Mods::LoadAndEarlyInit(2, const_cast<char**>(ArgvExit), 288u) == -1);
    Mods::InitMods(&Cpu);
    REQUIRE_FALSE(Mods::IsModEnabled("splatport.testmod"));
    Cpu.r[3] = 5u;
    Dispatch(&Cpu, 0x02000100u);
    REQUIRE(Cpu.r[3] == 15u);

    // Re-enable live restores hooks & extensions.
    REQUIRE(Mods::SetModEnabled("splatport.testmod", true, &ToggleErr));
    REQUIRE(Mods::IsModEnabled("splatport.testmod"));
    REQUIRE(Mods::ListMenuPages().size() == 1u);
    REQUIRE(Mods::Detail::HasFrameSwapHooksFlag.load(std::memory_order_acquire));
    Cpu.r[3] = 5u;
    Dispatch(&Cpu, 0x02000100u);
    REQUIRE(Cpu.r[3] == 22u);

    // Delete live unloads library, removes file, and cleans up hooks.
    REQUIRE(Mods::DeleteMod("splatport.testmod", &ToggleErr));
    REQUIRE_FALSE(fs::exists(InstalledPath));
    REQUIRE_FALSE(Mods::HasMods());
    REQUIRE(Mods::ListMenuPages().empty());
    Cpu.r[3] = 5u;
    Dispatch(&Cpu, 0x02000100u);
    REQUIRE(Cpu.r[3] == 15u);

    // Rescan loads newly copied plugin live.
    REQUIRE(fs::copy_file(SrcPath, InstalledPath, fs::copy_options::overwrite_existing));
    REQUIRE(Mods::RescanMods() == 1u);
    REQUIRE(Mods::HasMods());
    Cpu.r[3] = 5u;
    Dispatch(&Cpu, 0x02000100u);
    REQUIRE(Cpu.r[3] == 22u);

    Mods::UnloadModsForTest();
    fs::remove_all(TmpDir, Ec);
}

TEST_CASE("Menu and startup modal block mouse, wheel, keyboard, and gamepad events", "[runtime][ui][input]") {
    using namespace Renderer::Ui;

    SetMenuOpen(true);
    REQUIRE(DoesMenuBlockInput(false));

    SDL_Event Motion{};
    Motion.type = SDL_EVENT_MOUSE_MOTION;
    REQUIRE(HandleMenuSdlEvent(Motion));

    SDL_Event Click{};
    Click.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    Click.button.button = SDL_BUTTON_LEFT;
    REQUIRE(HandleMenuSdlEvent(Click));

    SDL_Event Wheel{};
    Wheel.type = SDL_EVENT_MOUSE_WHEEL;
    REQUIRE(HandleMenuSdlEvent(Wheel));

    SDL_Event TabKey{};
    TabKey.type = SDL_EVENT_KEY_DOWN;
    TabKey.key.scancode = SDL_SCANCODE_TAB;
    REQUIRE(HandleMenuSdlEvent(TabKey));

    SDL_Event F11Key{};
    F11Key.type = SDL_EVENT_KEY_DOWN;
    F11Key.key.scancode = SDL_SCANCODE_F11;
    REQUIRE_FALSE(HandleMenuSdlEvent(F11Key));

    SDL_Event QuitEv{};
    QuitEv.type = SDL_EVENT_QUIT;
    REQUIRE_FALSE(HandleMenuSdlEvent(QuitEv));

    SetMenuOpen(false);
    REQUIRE(DoesMenuBlockInput(true));
    REQUIRE_FALSE(DoesMenuBlockInput(false));
    REQUIRE_FALSE(HandleMenuSdlEvent(Motion));
}

} // namespace SplatPortEngine::Tests

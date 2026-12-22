#include "Cafe/NnAct.hpp"
#include "Cafe/NnNfp.hpp"
#include "Cafe/Stubs.hpp"
#include "Core/Dispatch.hpp"
#include "Core/KeybindMenu.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/PairedSingles.hpp"
#include "Core/Paths.hpp"
#include "Core/PpcMath.hpp"
#include "Core/Reservations.hpp"
#include "Core/Settings.hpp"
#include "Hooks/CameraAutoPitch.hpp"
#include "ModRenderBridge.hpp"
#include "Mods/ModHookState.hpp"
#include "Mods/ModLoader.hpp"
#include "Ui/DisplaySettings.hpp"
#include "Ui/ImGuiOverlay.hpp"

#include <SDL3/SDL.h>
#include <array>
#include <bit>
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

TEST_CASE("Resolution and anisotropic filtering settings normalize and round-trip through settings.ini",
          "[runtime][settings]") {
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

    Settings::Set(V);
    Settings::Load();
    const Settings::Values Reloaded = Settings::Get();
    REQUIRE(Reloaded.ResolutionIndex == static_cast<int>(Settings::Resolution::P8K));
    REQUIRE(Reloaded.AnisotropicFiltering == 0);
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

TEST_CASE("DisableAutoPitch setting persists and round-trips through settings.ini", "[runtime][settings][camera]") {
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
    REQUIRE_FALSE(V.DisableAutoPitch);
    V.DisableAutoPitch = true;
    V.ImGuiScale = 1.75f;
    Settings::Set(V);
    Settings::Load();
    REQUIRE(Settings::Get().DisableAutoPitch);
    REQUIRE(Settings::GDisableAutoPitch.load(std::memory_order_relaxed));
    REQUIRE(Settings::Get().ImGuiScale == 1.75f);
    REQUIRE(Renderer::Ui::GetDisplayConfig().ImGuiScale.load(std::memory_order_relaxed) == 1.75f);
}

TEST_CASE("Render hook unhook enforces owner isolation and preserves GPU teardown tracking",
          "[runtime][mods][render_bridge]") {
    using namespace Runtime;

    Mods::UnloadModsForTest();
    Renderer::ModRenderBridge::Clear();

    static std::function<void()> DeferredCleanup;
    DeferredCleanup = nullptr;
    Renderer::ModRenderBridge::SetDeferCleanupHook([](std::function<void()> Fn) { DeferredCleanup = std::move(Fn); });
    struct BridgeCleanup {
        ~BridgeCleanup() {
            DeferredCleanup = nullptr;
            Renderer::ModRenderBridge::SetDeferCleanupHook(nullptr);
            Renderer::ModRenderBridge::Clear();
            Mods::UnloadModsForTest();
        }
    } CleanupGuard;

    const SplatModHost* Host = Mods::HostApi();
    REQUIRE(Host != nullptr);
    REQUIRE(Host->set_render_hook != nullptr);
    REQUIRE(Host->unhook_extension != nullptr);

    SplatModRenderCallbacks Cb{};
    Cb.on_present = [](const SplatModPresentInfo*, SplatModPresentOutput*, void*) -> bool { return false; };

    SplatModHookHandle HandleA = 0u;
    SplatModHookHandle HandleB = 0u;
    {
        Mods::ModDetail::ActiveModScope Scope("mod_a");
        HandleA = Host->set_render_hook(&Cb, nullptr);
    }
    {
        Mods::ModDetail::ActiveModScope Scope("mod_b");
        HandleB = Host->set_render_hook(&Cb, nullptr);
    }
    REQUIRE(HandleA != 0u);
    REQUIRE(HandleB != 0u);
    REQUIRE(HandleA != HandleB);
    REQUIRE(Renderer::ModRenderBridge::HasActiveCallbacks());

    // mod_a must not be able to unhook mod_b's handle or clear mod_b's hook via set_render_hook(nullptr).
    {
        Mods::ModDetail::ActiveModScope Scope("mod_a");
        REQUIRE_FALSE(Host->unhook_extension(HandleB));
        REQUIRE(Renderer::ModRenderBridge::HasActiveCallbacks());
        Host->set_render_hook(nullptr, nullptr);
    }
    REQUIRE(Renderer::ModRenderBridge::HasActiveCallbacks());

    // mod_b can unhook its own handle, and teardown tracking stays pending until GPU drain completes.
    {
        Mods::ModDetail::ActiveModScope Scope("mod_b");
        REQUIRE(Host->unhook_extension(HandleB));
    }
    REQUIRE_FALSE(Renderer::ModRenderBridge::HasActiveCallbacks());
    REQUIRE(DeferredCleanup != nullptr);
    REQUIRE(Mods::ModDetail::ResetExtensionsByOwner("mod_b"));

    auto Fn = std::move(DeferredCleanup);
    DeferredCleanup = nullptr;
    Fn();
    REQUIRE_FALSE(Mods::ModDetail::ResetExtensionsByOwner("mod_b"));

    // Callback-time scope restoration: on_present runs under its registering owner's scope.
    struct CallbackState {
        const SplatModHost* Host{nullptr};
        SplatModHookHandle ForeignHandle{0u};
        SplatModHookHandle OwnHandle{0u};
        SplatModHookHandle RegisteredFromCallback{0u};
        bool ForeignUnhookResult{true};
        bool OwnUnhookResult{false};
    } CbState{Host};

    SplatModRenderCallbacks CbOther{};
    CbOther.on_present = [](const SplatModPresentInfo*, SplatModPresentOutput*, void*) -> bool { return false; };
    {
        Mods::ModDetail::ActiveModScope Scope("mod_other");
        CbState.ForeignHandle = Host->set_render_hook(&CbOther, nullptr);
    }
    REQUIRE(CbState.ForeignHandle != 0u);

    SplatModRenderCallbacks CbSelf{};
    CbSelf.on_present = [](const SplatModPresentInfo*, SplatModPresentOutput*, void* User) -> bool {
        auto* St = static_cast<CallbackState*>(User);
        St->ForeignUnhookResult = St->Host->unhook_extension(St->ForeignHandle);
        SplatModRenderCallbacks Inner{};
        Inner.on_present = [](const SplatModPresentInfo*, SplatModPresentOutput*, void*) -> bool { return false; };
        St->RegisteredFromCallback = St->Host->set_render_hook(&Inner, nullptr);
        St->OwnUnhookResult = St->Host->unhook_extension(St->OwnHandle);
        return false;
    };
    {
        Mods::ModDetail::ActiveModScope Scope("mod_self");
        CbState.OwnHandle = Host->set_render_hook(&CbSelf, &CbState);
    }
    REQUIRE(CbState.OwnHandle != 0u);

    SplatModPresentInfo PresentInfo{};
    SplatModPresentOutput PresentOut{};
    REQUIRE_FALSE(Renderer::ModRenderBridge::NotifyPresent(PresentInfo, PresentOut));
    REQUIRE_FALSE(CbState.ForeignUnhookResult);
    REQUIRE(CbState.RegisteredFromCallback != 0u);
    REQUIRE(CbState.OwnUnhookResult);
    REQUIRE(Renderer::ModRenderBridge::HasActiveCallbacks());

    // The hook registered from inside mod_self's on_present belongs to mod_self and is cleaned up by owner.
    REQUIRE(Mods::ModDetail::ResetExtensionsByOwner("mod_self"));
    REQUIRE(Renderer::ModRenderBridge::HasActiveCallbacks());
    REQUIRE(Mods::ModDetail::ResetExtensionsByOwner("mod_other"));
    REQUIRE_FALSE(Renderer::ModRenderBridge::HasActiveCallbacks());
}

TEST_CASE("PairedSingles inline constant path matches PsMem and OverlayAccessible lock-free path",
          "[runtime][paired]") {
    using namespace Runtime;

    std::vector<uint8_t> Mem(0x2000u, 0u);
    std::vector<uint8_t> MemRef(0x2000u, 0u);

    auto MakeState = [&](std::vector<uint8_t>& Arena) {
        CPUState Cpu{};
        Cpu.mem = Arena.data();
        InitThreadGqrs(&Cpu);
        Cpu.f[2] = -3.25;
        Cpu.ps1[2] = 7.5;
        Cpu.f[3] = 2.5;
        Cpu.ps1[3] = -1.25;
        Cpu.f[4] = 1.75;
        Cpu.ps1[4] = 4.0;
        Cpu.r[2] = 0x100u;
        Cpu.r[3] = 0x20u;
        Cpu.r[5] = 0x00040004u;
        Cpu.fpscr = 0x90000000u;
        WriteF32(Arena.data(), 0x120u, 5.5);
        WriteF32(Arena.data(), 0x124u, -9.25);
        return Cpu;
    };

    auto CheckParity = [&]<uint32_t Word>() {
        MemRef = Mem;
        CPUState Fast = MakeState(Mem);
        CPUState Ref = MakeState(MemRef);
        PsConstant<Word>(&Fast, Fast.mem);
        PsMem(&Ref, Ref.mem, Word);
        REQUIRE(std::bit_cast<uint64_t>(Fast.f[1]) == std::bit_cast<uint64_t>(Ref.f[1]));
        REQUIRE(std::bit_cast<uint64_t>(Fast.ps1[1]) == std::bit_cast<uint64_t>(Ref.ps1[1]));
        REQUIRE(Fast.r[2] == Ref.r[2]);
        REQUIRE(Fast.r[6] == Ref.r[6]);
        REQUIRE(std::memcmp(Fast.gqr, Ref.gqr, sizeof(Fast.gqr)) == 0);
        REQUIRE(std::memcmp(Fast.cr, Ref.cr, sizeof(Fast.cr)) == 0);
        REQUIRE(Fast.fpscr == Ref.fpscr);
        REQUIRE(Mem == MemRef);
    };

    CheckParity.template operator()<(4u << 26) | (1u << 21) | (2u << 16) | (3u << 11) | (4u << 6) | (18u << 1) | 1u>();
    CheckParity.template operator()<(4u << 26) | (1u << 21) | (2u << 16) | (3u << 11) | (4u << 6) | (23u << 1)>();
    CheckParity.template operator()<(4u << 26) | (1u << 21) | (3u << 11) | (24u << 1)>();
    CheckParity.template operator()<(4u << 26) | (1u << 21) | (3u << 11) | (26u << 1)>();
    CheckParity.template operator()<(4u << 26) | (1u << 21) | (2u << 16) | (3u << 11) | (4u << 6) | (30u << 1)>();
    CheckParity.template operator()<(4u << 26) | (1u << 21) | (2u << 16) | (3u << 11) | (4u << 6) | (31u << 1)>();
    CheckParity.template operator()<(4u << 26) | (3u << 23) | (2u << 16) | (3u << 11) | (0u << 1)>();
    CheckParity.template operator()<(4u << 26) | (4u << 23) | (2u << 16) | (3u << 11) | (32u << 1)>();
    CheckParity.template operator()<(4u << 26) | (5u << 23) | (2u << 16) | (3u << 11) | (64u << 1)>();
    CheckParity.template operator()<(4u << 26) | (6u << 23) | (2u << 16) | (3u << 11) | (96u << 1)>();
    CheckParity.template operator()<(4u << 26) | (1u << 21) | (3u << 11) | (72u << 1)>();
    CheckParity.template operator()<(4u << 26) | (1u << 21) | (3u << 11) | (40u << 1)>();
    CheckParity.template operator()<(4u << 26) | (1u << 21) | (3u << 11) | (264u << 1)>();
    CheckParity.template operator()<(4u << 26) | (1u << 21) | (3u << 11) | (136u << 1)>();
    CheckParity.template operator()<(4u << 26) | (1u << 21) | (2u << 16) | (3u << 11) | (528u << 1)>();
    CheckParity.template operator()<(4u << 26) | (1u << 21) | (2u << 16) | (3u << 11) | (560u << 1)>();
    CheckParity.template operator()<(4u << 26) | (1u << 21) | (2u << 16) | (3u << 11) | (592u << 1)>();
    CheckParity.template operator()<(4u << 26) | (1u << 21) | (2u << 16) | (3u << 11) | (624u << 1)>();
    CheckParity.template operator()<(4u << 26) | (1u << 21) | (2u << 16) | (3u << 11) | (6u << 1)>();
    CheckParity.template operator()<(4u << 26) | (1u << 21) | (2u << 16) | (3u << 11) | (1u << 10) | (38u << 1)>();
    CheckParity.template operator()<(4u << 26) | (2u << 21) | (2u << 16) | (3u << 11) | (7u << 1)>();
    CheckParity.template operator()<(4u << 26) | (2u << 21) | (2u << 16) | (3u << 11) | (4u << 7) | (39u << 1)>();
    CheckParity
        .template operator()<(31u << 26) | (5u << 21) | ((914u & 31u) << 16) | ((914u >> 5) << 11) | (467u << 1)>();
    CheckParity
        .template operator()<(31u << 26) | (6u << 21) | ((914u & 31u) << 16) | ((914u >> 5) << 11) | (339u << 1)>();

    uint8_t ArenaA = 0u, ArenaB = 0u;
    REQUIRE_FALSE(OverlayAccessible(&ArenaA));
    SetOverlayAccess(&ArenaA, true);
    REQUIRE(OverlayAccessible(&ArenaA));
    REQUIRE_FALSE(OverlayAccessible(&ArenaB));
    SetOverlayAccess(&ArenaB, true);
    REQUIRE(OverlayAccessible(&ArenaA));
    REQUIRE(OverlayAccessible(&ArenaB));
    SetOverlayAccess(&ArenaA, false);
    REQUIRE_FALSE(OverlayAccessible(&ArenaA));
    REQUIRE(OverlayAccessible(&ArenaB));
    SetOverlayAccess(&ArenaB, false);
    REQUIRE_FALSE(OverlayAccessible(&ArenaB));
}

} // namespace SplatPortEngine::Tests

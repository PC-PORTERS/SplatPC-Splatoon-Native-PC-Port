#include "SplatModApi.hpp"

#include <cstring>

namespace SplatPortEngine::Tests::TestMod {

static const SplatModHost* HostPtr = nullptr;
static SplatModHookHandle GuestHookHandle = 0;
static SplatModGuestOrig GuestOriginal = nullptr;
static SplatModHookHandle MenuHandle = 0;
static SplatModHookHandle SwapHandle = 0;

static const SplatModInfo ModMeta = {
    SPLATMOD_ABI_VERSION, "splatport.testmod", "TestMod", "1.0.0", "SplatPortEngine",
};

static void OnTestGuestCall(CPUState* Cpu, uint32_t) {
    if (GuestOriginal) GuestOriginal(Cpu);
    if (Cpu) Cpu->r[3] += 7u;
}

static void OnTestFrameSwap(uint8_t*, uint64_t, void*) {}

static int DrawTestPage(const SplatModUi* Ui, void*) {
    if (Ui && Ui->text) Ui->text(Ui->user, "TestMod active");
    return SPLATMOD_MENU_STAY;
}

} // namespace SplatPortEngine::Tests::TestMod

SPLATMOD_EXPORT const SplatModInfo* splatmod_info(void) {
    return &SplatPortEngine::Tests::TestMod::ModMeta;
}

SPLATMOD_EXPORT int splatmod_early_init(const SplatModEarlyHost*, int Argc, char** Argv) {
    for (int I = 1; I < Argc; ++I) {
        if (Argv[I] && std::strcmp(Argv[I], "--test-mod-early-exit") == 0) return 42;
    }
    return -1;
}

SPLATMOD_EXPORT bool splatmod_init(const SplatModHost* Host) {
    using namespace SplatPortEngine::Tests::TestMod;
    if (!Host || Host->abi_version != SPLATMOD_ABI_VERSION || Host->struct_size < sizeof(SplatModHost)) return false;
    HostPtr = Host;
    GuestHookHandle = Host->hook_guest(0x02000100u, &OnTestGuestCall, &GuestOriginal, SPLATMOD_PRIORITY_HIGH);
    MenuHandle = Host->add_menu_page("TestModPage", &DrawTestPage, nullptr, nullptr);
    SwapHandle = Host->add_frame_swap_hook(&OnTestFrameSwap, nullptr);
    Host->log(SPLATMOD_LOG_INFO, "testmod", "initialized rev=%u", Host->game_revision);
    return GuestHookHandle != 0 && MenuHandle != 0 && SwapHandle != 0;
}

SPLATMOD_EXPORT void splatmod_shutdown(void) {
    using namespace SplatPortEngine::Tests::TestMod;
    // Deliberately leave SwapHandle registered to verify per-mod owner cleanup in ModLoader.
    if (HostPtr) {
        if (MenuHandle) HostPtr->unhook_extension(MenuHandle);
        if (GuestHookHandle) HostPtr->unhook_guest(GuestHookHandle);
    }
    GuestHookHandle = 0;
    GuestOriginal = nullptr;
    MenuHandle = 0;
    SwapHandle = 0;
    HostPtr = nullptr;
}

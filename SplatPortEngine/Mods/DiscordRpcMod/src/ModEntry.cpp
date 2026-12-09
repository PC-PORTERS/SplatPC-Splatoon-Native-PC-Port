#include "PresenceClient.hpp"
#include "SceneMapper.hpp"
#include "SplatModApi.hpp"

#include <cstdint>

namespace SplatPortEngine::Mods::DiscordRpc {

static const SplatModHost* ActiveHost = nullptr;
static SplatModHookHandle FrameSwapHook = 0;
static int LastSceneType = -999;
static bool LastBootingState = true;
// Managed explicitly in splatmod_init/splatmod_shutdown so dlclose never leaves a __cxa_atexit entry behind.
static PresenceClient* ClientInstance = nullptr;

static SplatModLogLevel ToSdkLogLevel(RpcLogLevel Level) {
    switch (Level) {
    case RpcLogLevel::Info: return SPLATMOD_LOG_INFO;
    case RpcLogLevel::Warning: return SPLATMOD_LOG_WARN;
    case RpcLogLevel::Error: return SPLATMOD_LOG_ERROR;
    case RpcLogLevel::Debug: return SPLATMOD_LOG_DEBUG;
    }
    return SPLATMOD_LOG_INFO;
}

static void ForwardLog(RpcLogLevel Level, const char* Message) {
    if (ActiveHost && ActiveHost->log && Message) {
        ActiveHost->log(ToSdkLogLevel(Level), "discord_rpc", "%s", Message);
    }
}

static void OnFrameSwap(uint8_t* Mem, uint64_t SwapCount, void* User) {
    (void)User;
    if (!ActiveHost || !ClientInstance || !ClientInstance->IsRunning()) {
        return;
    }

    // Poll once per ~60 frames (~1 Hz at 60 FPS) to dispatch callbacks and avoid per-frame guest memory checks.
    if (SwapCount % 60 != 0) {
        return;
    }

    ClientInstance->PollCallbacks();

    if (!ActiveHost->active_scene_type) {
        return;
    }

    int SceneId = -1;
    const int SceneType = ActiveHost->active_scene_type(Mem, &SceneId);
    const bool IsBooting = (SceneType < 1 || SceneType > 17) ? (SwapCount < 300) : false;

    if (SceneType == LastSceneType && IsBooting == LastBootingState) {
        return;
    }
    LastSceneType = SceneType;
    LastBootingState = IsBooting;

    const SceneActivity Mapped = MapSceneActivity(SceneType, SwapCount);
    ClientInstance->UpdateActivity({Mapped.State, Mapped.Details, Mapped.LargeImage, Mapped.LargeText});
}

static const SplatModInfo ModMetadata = {
    SPLATMOD_ABI_VERSION, "com.splatport.discord_rpc", "Discord Rich Presence", "1.0.0", "SplatPortEngine",
};

} // namespace SplatPortEngine::Mods::DiscordRpc

SPLATMOD_EXPORT const SplatModInfo* splatmod_info(void) {
    return &SplatPortEngine::Mods::DiscordRpc::ModMetadata;
}

SPLATMOD_EXPORT bool splatmod_init(const SplatModHost* Host) {
    using namespace SplatPortEngine::Mods::DiscordRpc;

    if (!Host || Host->abi_version != SPLATMOD_ABI_VERSION || Host->struct_size < sizeof(SplatModHost)) {
        return false;
    }

    ActiveHost = Host;
    LastSceneType = -999;
    LastBootingState = true;

    if (!ClientInstance) {
        ClientInstance = new PresenceClient();
    }
    if (!ClientInstance->Start(&ForwardLog)) {
        delete ClientInstance;
        ClientInstance = nullptr;
        return true;
    }

    if (Host->add_frame_swap_hook) {
        FrameSwapHook = Host->add_frame_swap_hook(&OnFrameSwap, nullptr);
    }

    return true;
}

SPLATMOD_EXPORT void splatmod_shutdown(void) {
    using namespace SplatPortEngine::Mods::DiscordRpc;

    if (ActiveHost && ActiveHost->unhook_extension && FrameSwapHook != 0) {
        ActiveHost->unhook_extension(FrameSwapHook);
        FrameSwapHook = 0;
    }

    if (ClientInstance) {
        ClientInstance->Shutdown();
        delete ClientInstance;
        ClientInstance = nullptr;
    }
    ActiveHost = nullptr;
}

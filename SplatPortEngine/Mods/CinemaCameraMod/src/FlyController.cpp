#include "FlyController.hpp"
#include "CameraSearch.hpp"
#include "CameraState.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>

#if __has_include(<SDL3/SDL_events.h>)
#include <SDL3/SDL_events.h>
#define SPLATPORT_CINEMA_HAS_SDL 1
#elif __has_include(<SDL_events.h>)
#include <SDL_events.h>
#define SPLATPORT_CINEMA_HAS_SDL 1
#elif __has_include(<SDL2/SDL_events.h>)
#include <SDL2/SDL_events.h>
#define SPLATPORT_CINEMA_HAS_SDL 1
#else
#define SPLATPORT_CINEMA_HAS_SDL 0
#endif

namespace SplatPortEngine::Mods::CinemaCamera {

#if SPLATPORT_CINEMA_HAS_SDL
static std::mutex KeyStateMutex;
static std::array<bool, SDL_SCANCODE_COUNT> KeyDown{};

static bool IsKeyHeld(SDL_Scancode Code) {
    const size_t Index = static_cast<size_t>(Code);
    return Index < KeyDown.size() && KeyDown[Index];
}
#endif

static void RunPendingRequests() {
    const SplatModHost* Host = GetHost();
    for (const auto& [Kind, Value] : DrainRequests()) {
        switch (Kind) {
        case CameraRequestKind::FlyCamera: SetFlyCameraActive(Value != 0); break;
        case CameraRequestKind::FlyZoom: SetFlyFov(static_cast<float>(Value)); break;
        case CameraRequestKind::SaveFlySpot: SaveFlySpot(Value); break;
        case CameraRequestKind::GoFlySpot: GoFlySpot(Value); break;
        case CameraRequestKind::SaveSpawn: SaveSpawnSpot(Value); break;
        case CameraRequestKind::SpawnAt: SpawnAtSpot(Value); break;
        case CameraRequestKind::SpawnAtCamera: SpawnAtCamera(); break;
        case CameraRequestKind::Photo:
            if (Host && Host->request_photo) Host->request_photo();
            break;
        case CameraRequestKind::CinemaMode: {
            CameraSettings Next = CopySettings();
            Next.CinemaMode = (Value != 0);
            ApplySettings(Next);
            SetFlyCameraActive(Next.CinemaMode);
            break;
        }
        }
    }
}

static void UpdateFlyStep(uint64_t SwapCount, bool Plaza) {
#if SPLATPORT_CINEMA_HAS_SDL
    static const int FlyTestMode = [] {
        const std::string Env = Utils::GetEnv("SPLATPORT_FLY_TEST");
        if (Env.empty()) return 0;
        if (Env[0] == '2') return 2;
        return Env[0] == '1' ? 1 : 0;
    }();
    if (FlyTestMode != 0 && Plaza && !IsFlyCameraActive()) SetFlyCameraActive(true);
    if (!IsFlyCameraActive()) return;

    std::lock_guard KeyLock(KeyStateMutex);
    std::lock_guard FlyLock(State().FlyMutex);
    FlyPose& Fly = State().FlyState;
    if (!Fly.Started) return;

    FlyInputState& Input = State().FlyInput;
    if (FlyTestMode == 2) {
        Input.Yaw += 0.004f;
        Input.Up = 0.08f;
    } else if (FlyTestMode == 1) {
        Input.Move = -0.4f;
        Input.Up = 0.25f;
        Input.Yaw += 0.004f;
    } else {
        Input.Move = (IsKeyHeld(SDL_SCANCODE_W) ? 1.0f : 0.0f) - (IsKeyHeld(SDL_SCANCODE_S) ? 1.0f : 0.0f);
        Input.Side = (IsKeyHeld(SDL_SCANCODE_D) ? 1.0f : 0.0f) - (IsKeyHeld(SDL_SCANCODE_A) ? 1.0f : 0.0f);
        const bool CtrlHeld = IsKeyHeld(SDL_SCANCODE_LCTRL) || IsKeyHeld(SDL_SCANCODE_RCTRL);
        Input.Up = (IsKeyHeld(SDL_SCANCODE_SPACE) ? 1.0f : 0.0f) - (CtrlHeld ? 1.0f : 0.0f);
        Input.Fast = IsKeyHeld(SDL_SCANCODE_LSHIFT) || IsKeyHeld(SDL_SCANCODE_RSHIFT);
    }

    if (IsKeyHeld(SDL_SCANCODE_E)) ZoomFlyFov(0.25f);
    if (IsKeyHeld(SDL_SCANCODE_Q)) ZoomFlyFov(-0.25f);

    const float Speed = Input.Fast ? 6.0f : 1.5f;
    const float TurnStep = 0.03f;

    Fly.Yaw += Input.Yaw;
    Fly.Pitch = std::clamp(Fly.Pitch + Input.Pitch, -1.5f, 1.5f);
    Input.Yaw = 0.0f;
    Input.Pitch = 0.0f;

    const float CosY = std::cos(Fly.Yaw);
    const float SinY = std::sin(Fly.Yaw);
    const float CosP = std::cos(Fly.Pitch);
    const float SinP = std::sin(Fly.Pitch);
    const float MoveDist = Input.Move * Speed;
    const float SideDist = Input.Side * Speed;
    Fly.Pos[0] += SinY * CosP * MoveDist + CosY * SideDist;
    Fly.Pos[1] += SinP * MoveDist + Input.Up * Speed;
    Fly.Pos[2] += -CosY * CosP * MoveDist + SinY * SideDist;

    if (IsKeyHeld(SDL_SCANCODE_KP_4)) Fly.Yaw -= TurnStep;
    if (IsKeyHeld(SDL_SCANCODE_KP_6)) Fly.Yaw += TurnStep;
    if (IsKeyHeld(SDL_SCANCODE_KP_8)) Fly.Pitch = std::min(Fly.Pitch + TurnStep, 1.5f);
    if (IsKeyHeld(SDL_SCANCODE_KP_2)) Fly.Pitch = std::max(Fly.Pitch - TurnStep, -1.5f);

    const float FwdX = std::sin(Fly.Yaw);
    const float FwdZ = -std::cos(Fly.Yaw);
    const float ArrowMove = (IsKeyHeld(SDL_SCANCODE_UP) ? 1.0f : 0.0f) - (IsKeyHeld(SDL_SCANCODE_DOWN) ? 1.0f : 0.0f);
    const float ArrowSide =
        (IsKeyHeld(SDL_SCANCODE_RIGHT) ? 1.0f : 0.0f) - (IsKeyHeld(SDL_SCANCODE_LEFT) ? 1.0f : 0.0f);
    const float PageUpDown =
        (IsKeyHeld(SDL_SCANCODE_PAGEUP) ? 1.0f : 0.0f) - (IsKeyHeld(SDL_SCANCODE_PAGEDOWN) ? 1.0f : 0.0f);

    Fly.Pos[0] += (FwdX * ArrowMove - FwdZ * ArrowSide) * Speed;
    Fly.Pos[2] += (FwdZ * ArrowMove + FwdX * ArrowSide) * Speed;
    Fly.Pos[1] += PageUpDown * Speed;
    (void)SwapCount;
#else
    (void)SwapCount;
    (void)Plaza;
#endif
}

bool OnCinemaSdlEvent(const void* SdlEventPtr, void*) {
#if SPLATPORT_CINEMA_HAS_SDL
    if (!SdlEventPtr) return false;
    const auto* Ev = static_cast<const SDL_Event*>(SdlEventPtr);

    if (Ev->type == SDL_EVENT_KEY_DOWN) {
        const size_t Sc = static_cast<size_t>(Ev->key.scancode);
        if (Sc < KeyDown.size()) {
            std::lock_guard Lock(KeyStateMutex);
            KeyDown[Sc] = true;
        }
        if (!Ev->key.repeat && Ev->key.scancode == SDL_SCANCODE_F7) {
            const SplatModHost* Host = GetHost();
            const bool Online = Host && Host->is_online_mode && Host->is_online_mode();
            if (!Online) {
                const bool Next = !IsFlyCameraActive();
                SetFlyCameraActive(Next);
                if (Host && Host->log) {
                    Host->log(SPLATMOD_LOG_INFO, "camera", "fly camera %s", Next ? "on" : "off");
                }
                return true;
            }
        }
        return false;
    }

    if (Ev->type == SDL_EVENT_KEY_UP) {
        const size_t Sc = static_cast<size_t>(Ev->key.scancode);
        if (Sc < KeyDown.size()) {
            std::lock_guard Lock(KeyStateMutex);
            KeyDown[Sc] = false;
        }
        return false;
    }

    if (Ev->type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        ResetFlyInputState();
        return false;
    }

    if (Ev->type == SDL_EVENT_MOUSE_MOTION && IsFlyCameraActive()) {
        const float Scale = State().MouseScale.load(std::memory_order_relaxed);
        std::lock_guard Lock(State().FlyMutex);
        State().FlyInput.Yaw += Ev->motion.xrel * 0.0022f * Scale;
        State().FlyInput.Pitch -= Ev->motion.yrel * 0.0022f * Scale;
        return true;
    }

    if (Ev->type == SDL_EVENT_MOUSE_WHEEL && IsFlyCameraActive()) {
        float Steps = Ev->wheel.y;
        if (Ev->wheel.direction == SDL_MOUSEWHEEL_FLIPPED) Steps = -Steps;
        ZoomFlyFov(Steps);
        return true;
    }
#else
    (void)SdlEventPtr;
#endif
    return false;
}

void OnCinemaFrameSwap(uint8_t* Mem, uint64_t SwapCount, void*) {
    if (!Mem) return;
    const SplatModHost* Host = GetHost();
    RunPendingRequests();

    int SceneId = -1;
    const int SceneType = (Host && Host->active_scene_type) ? Host->active_scene_type(Mem, &SceneId) : -1;
    const bool Online = Host && Host->is_online_mode && Host->is_online_mode();
    const bool Plaza = (SceneType == 2);
    const bool AllowedInScene = (SceneType == 2 || SceneType == 3 || SceneType == 5 || SceneType == 6);
    const bool World = (!Online || AllowedInScene) && AllowedInScene;
    const bool CameraScene = World || (!Online && SceneType == 1);

    static uint64_t WorldFrames = 0;
    static int LastSceneId = -2;
    static int LastSceneType = -2;
    if (!CameraScene || SceneId != LastSceneId || SceneType != LastSceneType) {
        WorldFrames = 0;
        LastSceneId = SceneId;
        LastSceneType = SceneType;
    }
    if (CameraScene) ++WorldFrames;

    const CameraSettings Settings = CopySettings();
    UpdateFovAndSpawn(Host, Mem, SwapCount, WorldFrames, CameraScene, Settings);

    State().CamDistance.store(World ? static_cast<float>(Settings.CameraDistance) / 100.0f : 1.0f,
                              std::memory_order_relaxed);
    State().CamHeight.store(World ? static_cast<float>(Settings.CameraHeight) : 0.0f, std::memory_order_relaxed);

    const float Wiggle =
        (World && Settings.CameraMotion && !IsFlyCameraActive()) ? (0.012f * Settings.SwayStrength / 100.0f) : 0.0f;
    State().WiggleStrength.store(Wiggle, std::memory_order_relaxed);
    State().WiggleTime.store(static_cast<double>(SwapCount) / 60.0, std::memory_order_relaxed);
    State().ViewClock.store(SwapCount, std::memory_order_relaxed);

    UpdateFlyStep(SwapCount, Plaza);
}

void ResetFlyInputState() {
#if SPLATPORT_CINEMA_HAS_SDL
    {
        std::lock_guard Lock(KeyStateMutex);
        KeyDown.fill(false);
    }
#endif
    std::lock_guard FlyLock(State().FlyMutex);
    State().FlyInput = {};
}

} // namespace SplatPortEngine::Mods::CinemaCamera

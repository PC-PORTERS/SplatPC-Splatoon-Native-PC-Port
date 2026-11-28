#include "Cafe/Vpad/VpadDetail.hpp"
#include "Core/Paths.hpp"
#include "Utils.hpp"

#include <filesystem>

namespace SplatPortEngine::Runtime::Cafe::VpadDetail {

#if defined(SPLATPORT_HAVE_SDL2)

void ApplyControllerMappings() {
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS4, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS4_RUMBLE, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5_RUMBLE, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_SWITCH, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_JOY_CONS, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_RAWINPUT, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_THREAD, "1");

    std::error_code Ec;
    const std::filesystem::path DbPath = ResolveUserFile("gamecontrollerdb.txt");
    if (std::filesystem::exists(DbPath, Ec)) {
        const int Added = SDL_GameControllerAddMappingsFromFile(DbPath.string().c_str());
        if (Added < 0) {
            Utils::TraceLog(Utils::LogLevel::Warning, "controller", "Failed to load %s: %s", DbPath.string().c_str(),
                            SDL_GetError());
        } else {
            Utils::TraceLog(Utils::LogLevel::Info, "controller", "Loaded %d mappings from %s", Added,
                            DbPath.string().c_str());
        }
    }

    // Windows fallback mappings for PS4 DualShock 4 and PS5 DualSense.
    static constexpr const char* FallbackMappings[] = {
        "030000004c050000c405000000007701,PS4 "
        "Controller,a:b1,b:b2,back:b8,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,dpup:h0.1,guide:b12,leftshoulder:b4,"
        "leftstick:b10,lefttrigger:a3,leftx:a0,lefty:a1,rightshoulder:b5,rightstick:b11,righttrigger:a4,rightx:a2,"
        "righty:a5,start:b9,x:b0,y:b3,platform:Windows,",
        "030000004c050000cc09000000007701,PS4 "
        "Controller,a:b1,b:b2,back:b8,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,dpup:h0.1,guide:b12,leftshoulder:b4,"
        "leftstick:b10,lefttrigger:a3,leftx:a0,lefty:a1,rightshoulder:b5,rightstick:b11,righttrigger:a4,rightx:a2,"
        "righty:a5,start:b9,x:b0,y:b3,platform:Windows,",
        "030000004c050000c405000000000000,PS4 "
        "Controller,a:b1,b:b2,back:b8,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,dpup:h0.1,guide:b12,leftshoulder:b4,"
        "leftstick:b10,lefttrigger:a3,leftx:a0,lefty:a1,rightshoulder:b5,rightstick:b11,righttrigger:a4,rightx:a2,"
        "righty:a5,start:b9,x:b0,y:b3,platform:Windows,",
        "030000004c050000cc09000000000000,PS4 "
        "Controller,a:b1,b:b2,back:b8,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,dpup:h0.1,guide:b12,leftshoulder:b4,"
        "leftstick:b10,lefttrigger:a3,leftx:a0,lefty:a1,rightshoulder:b5,rightstick:b11,righttrigger:a4,rightx:a2,"
        "righty:a5,start:b9,x:b0,y:b3,platform:Windows,",
        "4c05c405000000000000504944564944,PS4 Controller "
        "(DInput),a:b1,b:b2,back:b8,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,dpup:h0.1,guide:b12,leftshoulder:b4,"
        "leftstick:b10,lefttrigger:a3,leftx:a0,lefty:a1,rightshoulder:b5,rightstick:b11,righttrigger:a4,rightx:a2,"
        "righty:a5,start:b9,x:b0,y:b3,platform:Windows,",
        "4c05cc09000000000000504944564944,PS4 Controller "
        "(DInput),a:b1,b:b2,back:b8,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,dpup:h0.1,guide:b12,leftshoulder:b4,"
        "leftstick:b10,lefttrigger:a3,leftx:a0,lefty:a1,rightshoulder:b5,rightstick:b11,righttrigger:a4,rightx:a2,"
        "righty:a5,start:b9,x:b0,y:b3,platform:Windows,",
        "030000004c050000e60c000000007701,PS5 "
        "DualSense,a:b1,b:b2,back:b8,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,dpup:h0.1,guide:b12,leftshoulder:b4,"
        "leftstick:b10,lefttrigger:a3,leftx:a0,lefty:a1,rightshoulder:b5,rightstick:b11,righttrigger:a4,rightx:a2,"
        "righty:a5,start:b9,x:b0,y:b3,platform:Windows,",
        "4c05e60c000000000000504944564944,PS5 DualSense "
        "(DInput),a:b1,b:b2,back:b8,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,dpup:h0.1,guide:b12,leftshoulder:b4,"
        "leftstick:b10,lefttrigger:a3,leftx:a0,lefty:a1,rightshoulder:b5,rightstick:b11,righttrigger:a4,rightx:a2,"
        "righty:a5,start:b9,x:b0,y:b3,platform:Windows,",
    };

    for (const char* Mapping : FallbackMappings) {
        SDL_GameControllerAddMapping(Mapping);
    }
}

#else

void ApplyControllerMappings() {}

#endif

} // namespace SplatPortEngine::Runtime::Cafe::VpadDetail

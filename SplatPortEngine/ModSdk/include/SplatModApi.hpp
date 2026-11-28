#pragma once

// Public C/C++ Modding SDK for SplatPortEngine (zero host linkage required).
#include "CpuState.hpp"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define SPLATMOD_ABI_VERSION 2u

#ifdef __cplusplus
#if defined(_WIN32)
#define SPLATMOD_EXPORT extern "C" __declspec(dllexport)
#else
#define SPLATMOD_EXPORT extern "C" __attribute__((visibility("default")))
#endif
#else
#if defined(_WIN32)
#define SPLATMOD_EXPORT __declspec(dllexport)
#else
#define SPLATMOD_EXPORT __attribute__((visibility("default")))
#endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum SplatModLogLevel {
    SPLATMOD_LOG_INFO = 0,
    SPLATMOD_LOG_WARN = 1,
    SPLATMOD_LOG_ERROR = 2,
    SPLATMOD_LOG_DEBUG = 3,
} SplatModLogLevel;

typedef enum SplatModMenuResult {
    SPLATMOD_MENU_STAY = 0,
    SPLATMOD_MENU_BACK = 1,
    SPLATMOD_MENU_QUIT = 2,
} SplatModMenuResult;

typedef enum SplatModScreenMode {
    SPLATMOD_SCREEN_TV = 0,
    SPLATMOD_SCREEN_GAMEPAD = 1,
} SplatModScreenMode;

typedef enum SplatModHookPriority {
    SPLATMOD_PRIORITY_LOW = 0u,
    SPLATMOD_PRIORITY_MEDIUM = 100u,
    SPLATMOD_PRIORITY_HIGH = 200u,
    SPLATMOD_PRIORITY_ULTRA_HIGH = 300u,
} SplatModHookPriority;

typedef struct SplatModInfo {
    uint32_t abi_version;
    const char* id;
    const char* name;
    const char* version;
    const char* author;
} SplatModInfo;

typedef struct SplatModProPad {
    uint32_t hold;
    float lx;
    float ly;
    float rx;
    float ry;
} SplatModProPad;

typedef struct SplatModUi {
    void* user;
    void (*text)(void* user, const char* text);
    void (*text_colored)(void* user, float r, float g, float b, float a, const char* text);
    void (*text_wrapped)(void* user, const char* text);
    void (*separator)(void* user);
    void (*separator_text)(void* user, const char* label);
    void (*spacing)(void* user);
    void (*same_line)(void* user);
    bool (*button)(void* user, const char* label, float width);
    bool (*checkbox)(void* user, const char* label, bool* value);
    bool (*slider_int)(void* user, const char* label, int* value, int min_val, int max_val, const char* format);
    bool (*input_text)(void* user, const char* label, const char* hint, char* buf, size_t buf_size);
    void (*begin_disabled)(void* user, bool disabled);
    void (*end_disabled)(void* user);
    void (*set_clipboard_text)(void* user, const char* text);
} SplatModUi;

// Vulkan context & draw hooks exposed to rendering mods (e.g. AtmosphereMod).
typedef struct SplatModVulkanContext {
    void* instance;        // VkInstance
    void* physical_device; // VkPhysicalDevice
    void* device;          // VkDevice
    void* queue;           // VkQueue
    uint32_t queue_family;
    uint32_t api_version;
} SplatModVulkanContext;

typedef struct SplatModDrawInfo {
    uint8_t* mem;
    void* command_buffer; // VkCommandBuffer
    uint32_t primitive;
    uint32_t count;
    uint32_t color_format;
    uint32_t depth_format;
    bool has_stencil;
    uint32_t width;
    uint32_t height;
    uint32_t attrib0_addr;
    uint32_t attrib0_size;
    uint32_t attrib0_stride;
    bool depth_test;
    bool blend_enable;
    uint32_t target_masks;
    uint32_t depth_func;
    float depth_range_min;
    float depth_range_max;
    int32_t viewport_x;
    int32_t viewport_y;
    uint32_t viewport_w;
    uint32_t viewport_h;
    bool is_scan_tv_target;
    bool has_active_depth;
    const uint32_t* vs_uniform_addrs; // 16 entries
    const uint32_t* vs_uniform_sizes; // 16 entries
    const uint32_t* color_formats;    // 8 VkFormat entries
} SplatModDrawInfo;

typedef struct SplatModPostProcessInfo {
    void* command_buffer; // VkCommandBuffer
    void* color_image;    // VkImage
    void* color_view;     // VkImageView
    uint32_t color_format;
    void* depth_image; // VkImage
    void* depth_view;  // VkImageView
    uint32_t depth_format;
    uint32_t width;
    uint32_t height;
    double elapsed_seconds;
    uint8_t* mem;
    const uint32_t* vs_uniform_addrs; // 16 entries
    const uint32_t* vs_uniform_sizes; // 16 entries
    float depth_range_min;
    float depth_range_max;
    uint32_t depth_func;
} SplatModPostProcessInfo;

typedef struct SplatModRenderCallbacks {
    void (*on_init)(const SplatModVulkanContext* ctx, void* user);
    bool (*on_pre_draw)(const SplatModDrawInfo* draw, void* user); // return true to skip original draw
    void (*on_post_draw)(const SplatModDrawInfo* draw, void* user);
    void (*on_post_process)(const SplatModPostProcessInfo* info, void* user);
    void (*on_shutdown)(void* user);
} SplatModRenderCallbacks;

typedef uint64_t SplatModHookHandle;
typedef void (*SplatModGuestHook)(CPUState* cpu, uint32_t guest_addr);
typedef void (*SplatModGuestOrig)(CPUState* cpu);
typedef void (*SplatModVpadCallback)(uint8_t* mem, void* user);
typedef bool (*SplatModKpadProvider)(uint32_t chan, SplatModProPad* out_pad, void* user);
typedef void (*SplatModAudioCallback)(const float* stereo_frames, uint32_t frame_count, void* user);
typedef bool (*SplatModCaptureQuery)(uint32_t* out_view, uint32_t* out_width, uint32_t* out_height, void* user);
typedef void (*SplatModCaptureSubmit)(const uint8_t* rgba, uint32_t width, uint32_t height, void* user);
typedef int (*SplatModMenuPageCallback)(const SplatModUi* ui, void* user);
typedef const char* (*SplatModMenuStatusCallback)(void* user);
typedef void (*SplatModFrameSwapCallback)(uint8_t* mem, uint64_t swap_count, void* user);
typedef bool (*SplatModSdlEventCallback)(const void* sdl_event, void* user);

typedef struct SplatModEarlyHost {
    uint32_t abi_version;
    uint32_t struct_size;
    uint32_t game_revision;
    void (*log)(SplatModLogLevel level, const char* tag, const char* fmt, ...);
    const char* (*mods_dir)(void);
} SplatModEarlyHost;

typedef struct SplatModHost {
    uint32_t abi_version;
    uint32_t struct_size;
    uint32_t game_revision;

    void (*log)(SplatModLogLevel level, const char* tag, const char* fmt, ...);
    const char* (*mods_dir)(void);

    SplatModHookHandle (*hook_guest)(uint32_t guest_addr, SplatModGuestHook hook, SplatModGuestOrig* out_orig,
                                     unsigned int priority);
    bool (*unhook_guest)(SplatModHookHandle handle);
    SplatModHookHandle (*hook_native)(void* target, void* detour, void** out_orig, unsigned int priority);
    bool (*unhook_native)(SplatModHookHandle handle);

    bool (*call_guest)(CPUState* cpu, uint32_t guest_addr, const uint32_t* args, uint32_t arg_count, uint32_t* out_r3);
    int (*active_scene_type)(uint8_t* mem, int* out_scene_id);
    bool (*memory_accessible)(const uint8_t* mem, uint32_t addr, uint64_t size);
    void (*write_memory)(uint8_t* mem, uint32_t addr, const void* bytes, uint32_t size);
    bool (*is_online_mode)(void);

    SplatModHookHandle (*add_menu_page)(const char* title, SplatModMenuPageCallback draw,
                                        SplatModMenuStatusCallback status, void* user);
    SplatModHookHandle (*add_vpad_hook)(SplatModVpadCallback cb, void* user);
    SplatModHookHandle (*add_kpad_provider)(SplatModKpadProvider provider, void* user);
    SplatModHookHandle (*add_audio_tap)(SplatModAudioCallback cb, void* user);
    SplatModHookHandle (*set_frame_capture)(SplatModCaptureQuery query, SplatModCaptureSubmit submit, void* user);
    SplatModHookHandle (*add_frame_swap_hook)(SplatModFrameSwapCallback cb, void* user);
    SplatModHookHandle (*add_sdl_event_hook)(SplatModSdlEventCallback cb, void* user);
    SplatModHookHandle (*set_render_hook)(const SplatModRenderCallbacks* callbacks, void* user);
    bool (*unhook_extension)(SplatModHookHandle handle);

    void (*set_dual_view_active)(bool active);
    void (*set_suppress_cinema_hud)(bool suppress);
    void (*set_relative_mouse_in_gamepad)(bool enable);
    void (*set_window_title)(const char* title);
    void (*request_screen_mode)(int screen_mode);
    int (*current_screen_mode)(void);
    void (*request_photo)(void);
    void (*request_quit)(void);
} SplatModHost;

typedef const SplatModInfo* (*SplatModInfoFn)(void);
typedef int (*SplatModEarlyInitFn)(const SplatModEarlyHost* host, int argc, char** argv);
typedef bool (*SplatModInitFn)(const SplatModHost* host);
typedef void (*SplatModShutdownFn)(void);

#ifdef __cplusplus
} // extern "C"
#endif

#include "SplatModMacros.hpp"

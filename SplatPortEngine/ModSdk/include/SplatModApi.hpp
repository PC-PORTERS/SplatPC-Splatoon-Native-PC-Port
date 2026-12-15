#pragma once

// Public C/C++ Modding SDK for SplatPortEngine (zero host linkage required).
#include "CpuState.hpp"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define SPLATMOD_ABI_VERSION 3u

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
    SPLATMOD_MENU_CLOSE = 3,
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

typedef enum SplatModUiCol {
    SPLATMOD_COL_TEXT = 0,
    SPLATMOD_COL_TEXT_DISABLED = 1,
    SPLATMOD_COL_WINDOW_BG = 2,
    SPLATMOD_COL_CHILD_BG = 3,
    SPLATMOD_COL_BORDER = 4,
    SPLATMOD_COL_FRAME_BG = 5,
    SPLATMOD_COL_BUTTON = 6,
    SPLATMOD_COL_BUTTON_HOVERED = 7,
    SPLATMOD_COL_BUTTON_ACTIVE = 8,
    SPLATMOD_COL_SCROLLBAR_BG = 9,
    SPLATMOD_COL_SCROLLBAR_GRAB = 10,
    SPLATMOD_COL_SCROLLBAR_GRAB_HOVERED = 11,
} SplatModUiCol;

typedef enum SplatModUiVar {
    SPLATMOD_VAR_WINDOW_PADDING = 0,
    SPLATMOD_VAR_WINDOW_ROUNDING = 1,
    SPLATMOD_VAR_WINDOW_BORDER_SIZE = 2,
    SPLATMOD_VAR_CHILD_ROUNDING = 3,
    SPLATMOD_VAR_FRAME_PADDING = 4,
    SPLATMOD_VAR_FRAME_ROUNDING = 5,
    SPLATMOD_VAR_FRAME_BORDER_SIZE = 6,
    SPLATMOD_VAR_ITEM_SPACING = 7,
    SPLATMOD_VAR_SCROLLBAR_ROUNDING = 8,
} SplatModUiVar;

// Extended rich-UI & texture API (optional; check ui->ex && ui->ex->struct_size >= sizeof(SplatModUiEx)).
typedef struct SplatModUiEx {
    uint32_t struct_size;
    uint64_t (*texture_epoch)(void* user);
    uint64_t (*create_rgba_texture)(void* user, const uint8_t* rgba, uint32_t w, uint32_t h);
    void (*destroy_texture)(void* user, uint64_t tex_id);
    bool (*detile_gx2_mip0)(void* user, uint32_t w_elem, uint32_t h_elem, uint32_t pitch_elem, uint32_t bpe,
                            uint32_t tile_mode, uint32_t swizzle, const uint8_t* tiled, size_t tiled_size,
                            uint8_t* out);
    void (*get_viewport_size)(void* user, float* out_w, float* out_h);
    void (*get_avail_size)(void* user, float* out_w, float* out_h);
    double (*get_time)(void* user);
    bool (*consume_back_pressed)(void* user);
    void (*set_font_scale)(void* user, float scale);
    void (*push_style_color)(void* user, int col_id, float r, float g, float b, float a);
    void (*pop_style_color)(void* user, int count);
    void (*push_style_var_f)(void* user, int var_id, float val);
    void (*push_style_var_v2)(void* user, int var_id, float x, float y);
    void (*pop_style_var)(void* user, int count);
    bool (*begin_child)(void* user, const char* id, float w, float h, bool border);
    void (*end_child)(void* user);
    void (*same_line_ex)(void* user, float offset_x, float spacing);
    void (*dummy)(void* user, float w, float h);
    void (*set_cursor_x)(void* user, float x);
    void (*set_cursor_y)(void* user, float y);
    float (*get_cursor_x)(void* user);
    float (*get_cursor_y)(void* user);
    void (*set_focus_here)(void* user);
    bool (*button_ex)(void* user, const char* label, float w, float h);
    void (*image_rounded)(void* user, uint64_t tex_id, float w, float h, float rounding, float border_r, float border_g,
                          float border_b, float border_a);
    void (*draw_rect_filled)(void* user, float x, float y, float w, float h, float r, float g, float b, float a,
                             float rounding);
    bool (*stage_card)(void* user, const char* id, uint64_t tex_id, const char* title, const char* badge, bool selected,
                       float w, float h, float accent_r, float accent_g, float accent_b);
    bool (*option_card)(void* user, const char* id, const char* title, const char* subtitle, const char* badge,
                        bool selected, float w, float h, float accent_r, float accent_g, float accent_b);
    void (*text_centered)(void* user, float width, float r, float g, float b, float a, const char* text);
    bool (*combo)(void* user, const char* label, int* current_item, const char* const* items, int item_count);
} SplatModUiEx;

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
    const SplatModUiEx* ex;
} SplatModUi;

// Vulkan context & draw hooks exposed to rendering mods.
typedef struct SplatModVulkanContext {
    void* instance;        // VkInstance
    void* physical_device; // VkPhysicalDevice
    void* device;          // VkDevice
    void* queue;           // VkQueue
    uint32_t queue_family;
    uint32_t api_version;
    uint32_t struct_size;
    void* vk_get_instance_proc_addr;
    bool (*compile_glsl)(uint32_t vk_shader_stage, const char* glsl_source, uint32_t** out_words,
                         size_t* out_word_count, char* out_log, size_t out_log_size);
    void (*free_spirv)(uint32_t* words);
    uint64_t (*get_recording_serial)(void);
    uint64_t (*get_completed_serial)(void);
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

typedef struct SplatModPresentInfo {
    void* command_buffer;
    void* src_image;
    void* src_view;
    uint32_t src_format;
    uint32_t src_width;
    uint32_t src_height;
    uint32_t dst_width;
    uint32_t dst_height;
    uint32_t src_tex_width;
    uint32_t src_tex_height;
} SplatModPresentInfo;

typedef struct SplatModPresentOutput {
    void* image;
    void* view;
    uint32_t format;
    uint32_t width;
    uint32_t height;
    uint32_t tex_width;
    uint32_t tex_height;
} SplatModPresentOutput;

typedef struct SplatModRenderCallbacks {
    void (*on_init)(const SplatModVulkanContext* ctx, void* user);
    bool (*on_pre_draw)(const SplatModDrawInfo* draw, void* user); // return true to skip original draw
    void (*on_post_draw)(const SplatModDrawInfo* draw, void* user);
    void (*on_post_process)(const SplatModPostProcessInfo* info, void* user);
    void (*on_shutdown)(void* user);
    bool (*on_present)(const SplatModPresentInfo* info, SplatModPresentOutput* out, void* user);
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
    void (*open_menu_page)(SplatModHookHandle page_handle);
    void (*close_menu)(void);
} SplatModHost;

typedef const SplatModInfo* (*SplatModInfoFn)(void);
typedef int (*SplatModEarlyInitFn)(const SplatModEarlyHost* host, int argc, char** argv);
typedef bool (*SplatModInitFn)(const SplatModHost* host);
typedef void (*SplatModShutdownFn)(void);

#ifdef __cplusplus
} // extern "C"
#endif

#include "SplatModMacros.hpp"

// shader_preload: parsed from settings.ini, written back by set(), and never
// replaced by the RBREW_SHADER_PRELOAD override (which only the renderer reads).
#include "runtime/port_settings.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>

#if defined(_WIN32)
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace {
namespace rs = rbrew_settings;

void require(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    std::exit(1);
}
void put_env(const char* name, const char* value) {
#if defined(_WIN32)
    _putenv_s(name, value ? value : "");
#else
    if (value)
        setenv(name, value, 1);
    else
        unsetenv(name);
#endif
}
// Where port_settings reads settings.ini (next to the executable on Windows).
std::filesystem::path settings_file() {
#if defined(_WIN32)
    wchar_t module[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, module, MAX_PATH);
    return std::filesystem::path(module).parent_path() / "settings.ini";
#else
    return "settings.ini";
#endif
}
// Without carriage returns: settings.ini is written in text mode (CRLF on Windows).
std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    std::erase(text, '\r');
    return text;
}
void write_file(const std::filesystem::path& path, const std::string& text) {
    std::ofstream(path, std::ios::binary) << text;
}

// Puts back the settings.ini that was there (byte for byte) and removes the
// scratch folder. Static, so it also runs when require() calls std::exit.
struct Restore {
    std::filesystem::path path, scratch;
    std::optional<std::string> previous;
    ~Restore() {
        std::error_code ec;
        if (previous)
            write_file(path, *previous);
        else
            std::filesystem::remove(path, ec);
        if (!scratch.empty()) {
            std::filesystem::current_path(scratch.parent_path(), ec);
            std::filesystem::remove_all(scratch, ec);
        }
    }
};
} // namespace

int main() {
    // Work on a scratch settings.ini, keeping any file already there.
    static Restore restore;
#if !defined(_WIN32)
    restore.scratch = std::filesystem::temp_directory_path() /
                      ("rbrew-shader-preload-setting-" + std::to_string(static_cast<long>(getpid())));
    std::filesystem::create_directories(restore.scratch);
    std::filesystem::current_path(restore.scratch);
#endif
    const auto path = settings_file();
    restore.path = path;
    if (std::filesystem::exists(path)) {
        std::ifstream in(path, std::ios::binary);
        restore.previous = std::string{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    }

    // The override decides the mode this session starts with, but is never saved.
    write_file(path, "shader_preload=all\n");
    put_env("RBREW_SHADER_PRELOAD", "seen");
    rs::load();
    require(rs::get().shader_preload == rs::kShaderPreloadAll, "the environment override replaced the saved value");
    require(rs::active_shader_preload() == rs::kShaderPreloadSeen, "the active mode ignores the environment override");
    rs::set(rs::get()); // what F3, F11 and the menu do
    require(read_file(path).find("shader_preload=all\n") != std::string::npos,
            "set() saved the environment override to settings.ini");

    // A menu choice is saved but takes effect at the next start.
    put_env("RBREW_SHADER_PRELOAD", nullptr);
    rs::load();
    require(rs::active_shader_preload() == rs::kShaderPreloadAll, "the active mode is not the saved one");
    auto values = rs::get();
    values.shader_preload = rs::kShaderPreloadSeen;
    rs::set(values);
    require(read_file(path).find("shader_preload=seen\n") != std::string::npos, "set() did not save the menu choice");
    require(rs::active_shader_preload() == rs::kShaderPreloadAll, "a menu change took effect before a restart");
    rs::load();
    require(rs::get().shader_preload == rs::kShaderPreloadSeen, "the saved value did not load");

    // An override that is not a mode name is ignored.
    put_env("RBREW_SHADER_PRELOAD", "SEEN");
    require(rs::shader_preload_override() == -1, "an unknown override was accepted");
    rs::load();
    require(rs::active_shader_preload() == rs::kShaderPreloadSeen, "an unknown override replaced the saved mode");
    put_env("RBREW_SHADER_PRELOAD", nullptr);

    write_file(path, "shader_preload=bogus\n");
    rs::load();
    require(rs::get().shader_preload == rs::kShaderPreloadAuto, "an unknown value did not fall back to auto");

    std::puts("shader_preload setting: saved values load, overrides are never saved");
    return 0;
}

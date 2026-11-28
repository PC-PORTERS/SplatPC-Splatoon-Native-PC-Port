// Included beside the production program and pipeline preparation state, whose
// types have internal linkage: keep these helpers internal too.
namespace {
namespace startup_preparation {
using render_stress::require;
constexpr const char* kVertex = "#version 450\nvoid main(){gl_Position=vec4(0.0,0.0,0.0,1.0);}\n";
constexpr const char* kPixel = "#version 450\nlayout(location=0)out vec4 c;void main(){c=vec4(1.0);}\n";
std::vector<double> s_reports;
void record_progress(double fraction) {
    s_reports.push_back(fraction);
}
void require_finished_progress() {
    require(!s_reports.empty() && s_reports.back() == 1.0, "startup preparation did not report completion");
    require(std::is_sorted(s_reports.begin(), s_reports.end()), "startup preparation progress moved backwards");
}

// An authored program compiled on its own queue, optionally held until released.
struct TestProgram {
    Program program;
    gx2vk::CompileQueue compiler{1};
    std::promise<void> release;
    TestProgram(uint64_t key, uint32_t id, bool succeed, bool gated) {
        program.id = id;
        program.warm_key = key;
        program.ps_source = kPixel;
        auto gate = release.get_future().share();
        if (!gated) release.set_value();
        program.compiled = compiler.post([this, gate, succeed] {
            gate.wait();
            if (!succeed) return false;
            program.vs = gx2vk::shader_module(VK_SHADER_STAGE_VERTEX_BIT, kVertex);
            VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
            program.valid =
                program.vs && vkCreatePipelineLayout(gx2vk::device(), &layout, nullptr, &program.layout) == VK_SUCCESS;
            return program.valid;
        });
    }
    void open() {
        try {
            release.set_value();
        } catch (const std::future_error&) {}
    }
    ~TestProgram() {
        open();
        (void)await_compile(program.compiled);
        // program.vs belongs to the shared shader-module cache.
        if (program.layout) vkDestroyPipelineLayout(gx2vk::device(), program.layout, nullptr);
    }
};

// Swaps the production warm-up state for an empty, started one and restores
// it afterwards, removing every program key and pipeline the case added.
// Declare after the programs it references so it is destroyed first.
class WarmScope {
public:
    WarmScope() : previous_(std::move(s_warm)) {
        s_warm = WarmState{};
        s_warm.started = true;
        s_reports.clear();
    }
    ~WarmScope() {
        for (const auto& key : pipelines_) {
            if (auto found = s_pipelines.find(key); found != s_pipelines.end()) {
                if (const auto pipeline = await_compile(found->second))
                    vkDestroyPipeline(gx2vk::device(), pipeline, nullptr);
                s_pipelines.erase(found);
            }
        }
        for (const auto key : programs_) s_prog_cache.erase(key);
        s_last_pipeline_lookup.reset();
        s_pipeline_req_mru = {};
        s_warm = std::move(previous_);
    }
    void add(TestProgram& test) {
        s_prog_cache.emplace(test.program.warm_key, &test.program);
        programs_.push_back(test.program.warm_key);
    }
    // Queues a recorded pipeline; returns its production lookup key.
    std::string record(const WarmPipelineRecord& record, const PipelineRequest& request,
                       const PipelineSwitches& switches) {
        s_warm.pending.push_back(record);
        pipelines_.emplace_back(pipeline_key(request, switches).view());
        return pipelines_.back();
    }

private:
    WarmState previous_;
    std::vector<uint64_t> programs_;
    std::vector<std::string> pipelines_;
};

PipelineRequest color_request(Program& program) {
    PipelineRequest request{};
    request.program = &program;
    request.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    request.colors[0] = VK_FORMAT_R8G8B8A8_UNORM;
    request.blend[0].colorWriteMask = 15;
    return request;
}

// Preparation must wait for held shader jobs and the pipelines they unlock.
void waits_for_programs_and_pipelines() {
    static std::atomic<unsigned> signal{0};
    signal.store(0);
    TestProgram test(0x12345678, UINT32_MAX - 1, true, true);
    std::thread unlock([&] {
        signal.wait(0);
        test.open();
    });
    struct Join {
        std::thread& thread;
        ~Join() {
            signal.store(2);
            signal.notify_all();
            thread.join();
        }
    } join{unlock};
    WarmScope scope;
    scope.add(test);
    const auto request = color_request(test.program);
    // The switches a draw would read from the current registers.
    const auto switches = pipeline_switches(test.program);
    const auto key = scope.record(warm_pipeline_record(request, switches), request, switches);
    gx2_render_vk_startup_warmup(+[](double fraction) {
        record_progress(fraction);
        signal.store(1);
        signal.notify_all();
    });
    const auto pipeline = s_pipelines.find(key);
    require(test.program.compiled.ready(), "startup preparation returned before its shader job finished");
    require(s_warm.pending.empty(), "startup preparation left pipeline recipes pending");
    require(pipeline != s_pipelines.end() && pipeline->second.ready(),
            "startup preparation returned before its graphics pipeline finished");
    const auto prepared = await_compile(pipeline->second);
    require(prepared != VK_NULL_HANDLE, "prepared pipeline creation failed");
    require_finished_progress();
    // The first draw finds the prepared pipeline instead of building another.
    const auto before = C.pipelines;
    require(get_pipeline(request) == prepared, "a draw did not reuse the prepared pipeline");
    require(C.pipelines == before, "a draw built a pipeline that startup preparation had prepared");
}

// A program already built when warm_start runs has its pipeline posted at
// once; preparation must still wait for that pipeline.
void waits_for_pipelines_of_built_programs() {
    TestProgram test(0x5555, UINT32_MAX - 4, true, false);
    require(await_compile(test.program.compiled), "authored program failed to compile");
    WarmScope scope;
    scope.add(test);
    const auto request = color_request(test.program);
    const auto switches = pipeline_switches(test.program);
    const auto key = scope.record(warm_pipeline_record(request, switches), request, switches);
    gx2_render_vk_startup_warmup(record_progress);
    const auto pipeline = s_pipelines.find(key);
    require(pipeline != s_pipelines.end() && pipeline->second.ready(),
            "startup preparation returned before a pipeline posted by the warm-up finished");
    require_finished_progress();
}

void empty_cache_completes() {
    WarmScope scope;
    gx2_render_vk_startup_warmup(record_progress);
    require_finished_progress();
}

// Unusable records are dropped rather than waited for or built.
void drops_unusable_records() {
    TestProgram failed(0x2222, UINT32_MAX - 2, false, false);
    TestProgram usable(0x3333, UINT32_MAX - 3, true, false);
    WarmScope scope;
    scope.add(failed);
    scope.add(usable);
    const auto switches = pipeline_switches(usable.program);
    const auto failed_request = color_request(failed.program);
    const auto failed_key = scope.record(warm_pipeline_record(failed_request, switches), failed_request, switches);
    // A record whose program is not in this cache.
    auto missing = warm_pipeline_record(color_request(usable.program), switches);
    missing.program_key = 0x4444;
    s_warm.pending.push_back(missing);
    // A record from another GPU: compressed formats are never color attachments.
    auto unsupported_request = color_request(usable.program);
    unsupported_request.colors[0] = VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
    const auto unsupported_key =
        scope.record(warm_pipeline_record(unsupported_request, switches), unsupported_request, switches);
    gx2_render_vk_startup_warmup(record_progress);
    require(s_warm.pending.empty(), "startup preparation kept unusable pipeline records");
    require(!s_pipelines.count(failed_key), "startup preparation built a pipeline for a failed program");
    require(!s_pipelines.count(unsupported_key), "startup preparation built a pipeline with unsupported formats");
    require(usable.program.compiled.ready() && failed.program.compiled.ready(),
            "startup preparation returned before its programs finished");
    require_finished_progress();
}

// --- Seen-only shader preparation (setting shader_preload) ---
// A cache directory of its own, with the renderer's previous one restored.
struct CacheDirScope {
    std::string previous = gx2vk::shader_cache_dir();
    std::filesystem::path dir;
    explicit CacheDirScope(const char* name) {
        dir = std::filesystem::temp_directory_path() /
              (std::string("rbrew-") + name + "-" +
               std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(dir);
        gx2vk::shader_set_cache_dir(dir.string());
    }
    ~CacheDirScope() {
        gx2vk::shader_set_cache_dir(previous);
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
};
struct EnvScope {
    const char* name;
    std::optional<std::string> previous;
    static void put(const char* n, const char* value) {
#if defined(_WIN32)
        _putenv_s(n, value ? value : "");
#else
        if (value)
            setenv(n, value, 1);
        else
            unsetenv(n);
#endif
    }
    EnvScope(const char* n, const char* value) : name(n) {
        if (const char* v = std::getenv(n)) previous = v;
        put(n, value);
    }
    ~EnvScope() { put(name, previous ? previous->c_str() : nullptr); }
};
// Replaces the warm-up state with a fresh, unstarted one (warm_start reads
// the cache directory); restores it and drops the case's programs afterwards.
struct FreshWarmScope {
    WarmState previous = std::move(s_warm);
    std::vector<uint64_t> keys;
    FreshWarmScope() { s_warm = WarmState{}; }
    ~FreshWarmScope() {
        for (const auto key : keys) {
            if (auto it = s_prog_cache.find(key); it != s_prog_cache.end() && it->second)
                (void)await_compile(it->second->compiled);
            s_prog_cache.erase(key);
        }
        warm_reset();
        s_warm = std::move(previous);
    }
};
// A cached translation of a distinct trivial program per key, and warm.bin
// program records for all of them.
void write_cached_programs(const std::vector<uint64_t>& keys, const std::vector<uint64_t>& recorded,
                           uint64_t pipeline_program = 0) {
    std::array<R700TranslationInfo, 2> info{};
    for (auto& stage : info) { // no attributes, buffers or textures
        stage.attribute_locations.fill(-1);
        stage.buffer_bindings.fill(-1);
        stage.vk.uniform_buffer_bindings.fill(-1);
        stage.vk.texture_bindings.fill(-1);
        stage.vk.offset_tex_scale.fill(-1);
    }
    for (const auto key : keys) {
        const std::string vs = std::string(kVertex) + "// key " + std::to_string(key) + "\n";
        store_translation(key, vs.c_str(), kPixel, info);
    }
    {
        auto& writer = translation_writer();
        std::unique_lock lock(writer.mutex);
        writer.idle.wait_for(lock, std::chrono::seconds(10), [&] { return writer.queue.empty() && !writer.writing; });
    }
    const auto translated = std::filesystem::path(translation_cache_dir());
    std::FILE* f = std::fopen((translated / (translation_cache_prefix() + "warm.bin")).string().c_str(), "wb");
    require(f != nullptr, "cannot write the test warm.bin");
    const uint32_t header[2] = {kWarmMagic, kWarmVersion};
    std::fwrite(header, 4, 2, f);
    for (const auto key : recorded) {
        const WarmProgramRecord record{key, 0, 0};
        const uint32_t tag[2] = {kWarmProgram, sizeof(record)};
        std::fwrite(tag, 4, 2, f);
        std::fwrite(&record, sizeof(record), 1, f);
    }
    if (pipeline_program) { // a recorded pipeline of that program
        WarmPipelineRecord record;
        std::memset(&record, 0, sizeof(record));
        record.program_key = pipeline_program;
        record.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        record.colors[0] = VK_FORMAT_R8G8B8A8_UNORM;
        record.blend[0].colorWriteMask = 15;
        const uint32_t tag[2] = {kWarmPipeline, sizeof(record)};
        std::fwrite(tag, 4, 2, f);
        std::fwrite(&record, sizeof(record), 1, f);
    }
    std::fclose(f);
}

SeenPrograms seen_of(std::initializer_list<uint64_t> keys) {
    SeenPrograms seen;
    for (const auto key : keys) seen.try_emplace(key, WarmProgramRecord{key, uint32_t(key % 3), uint32_t(key % 2)});
    return seen;
}
bool same_seen(const SeenPrograms& a, const SeenPrograms& b) {
    if (a.size() != b.size()) return false;
    for (const auto& [key, record] : a) {
        const auto it = b.find(key);
        if (it == b.end() || it->second.rect != record.rect || it->second.points != record.points) return false;
    }
    return true;
}
void seen_programs_file_round_trip() {
    CacheDirScope cache("seen-file");
    const std::string path = (cache.dir / "seen.bin").string();
    bool valid = true;
    require(read_seen_programs(path, &valid).empty() && !valid, "a missing seen file read as valid");
    require(write_seen_programs(path, seen_of({3, 1, 2})), "seen file rewrite failed");
    require(same_seen(read_seen_programs(path, &valid), seen_of({1, 2, 3})) && valid,
            "seen file round trip lost records");
    // A torn tail (a record cut short by an exit) keeps the complete records.
    if (std::FILE* f = std::fopen(path.c_str(), "ab")) {
        const WarmProgramRecord record{4, 1, 0};
        std::fwrite(&record, sizeof(record), 1, f);
        std::fwrite(&record, 5, 1, f);
        std::fclose(f);
    }
    require(same_seen(read_seen_programs(path, &valid), seen_of({1, 2, 3, 4})), "seen file torn tail lost records");
    require(!valid, "a seen file with a torn tail was treated as safe to append to");
    if (std::FILE* f = std::fopen(path.c_str(), "wb")) {
        const uint32_t header[2] = {0x12345678u, 1};
        std::fwrite(header, 4, 2, f);
        std::fclose(f);
    }
    require(read_seen_programs(path, &valid).empty() && !valid, "a seen file with a bad header was accepted");
}

void shader_preload_mode() {
    {
        EnvScope env("RBREW_SHADER_PRELOAD", "seen");
        require(shader_preload_seen_only(), "RBREW_SHADER_PRELOAD=seen did not select seen-only");
    }
    {
        EnvScope env("RBREW_SHADER_PRELOAD", "all");
        require(!shader_preload_seen_only(), "RBREW_SHADER_PRELOAD=all selected seen-only");
    }
    {
        EnvScope env("RBREW_SHADER_PRELOAD", "auto");
        require(shader_preload_seen_only() == auto_prefers_seen(gx2_host_total_ram()),
                "auto did not follow the machine's RAM");
    }
    // Auto: seen-only on 16 GB machines and when RAM is unknown, everything on
    // 32 GB machines (which report slightly less than 32 GiB).
    constexpr uint64_t GiB = 1ull << 30;
    require(auto_prefers_seen(0), "auto prepared everything with unknown RAM");
    require(auto_prefers_seen(16 * GiB) && auto_prefers_seen(24 * GiB), "auto prepared everything below 32 GB");
    require(!auto_prefers_seen(32 * GiB - 600 * (1ull << 20)), "auto chose seen-only on a 32 GB machine");
    require(!auto_prefers_seen(64 * GiB), "auto chose seen-only on a 64 GB machine");
}

// Seen-only links just the seen programs, including one warm.bin lacks (an
// ahead-of-time warm.bin need not list a session's keys), keeps every
// warm.bin record, reads only seen translations, and records new programs.
void seen_only_prepares_seen_programs() {
    CacheDirScope cache("seen-only");
    EnvScope env("RBREW_SHADER_PRELOAD", "seen");
    const uint64_t seen = 0x5EE0000000000001ull, unseen = 0x5EE0000000000002ull, unlisted = 0x5EE0000000000004ull,
                   later = 0x5EE0000000000003ull, piped = 0x5EE0000000000005ull;
    write_cached_programs({seen, unseen, unlisted, piped}, {seen, unseen, piped}, piped);
    const auto translated = std::filesystem::path(translation_cache_dir());
    const std::string seen_path = seen_keys_path(translated.string());
    require(write_seen_programs(seen_path, seen_of({seen, unlisted})), "cannot write the test seen.bin");
    {
        FreshWarmScope scope;
        scope.keys = {seen, unseen, unlisted, piped};
        warm_start();
        require(s_prog_cache.count(seen), "seen-only preparation skipped a seen program");
        require(s_prog_cache.count(unlisted), "seen-only preparation skipped a seen program warm.bin lacks");
        require(s_prog_cache.count(piped), "seen-only preparation skipped the program of a recorded pipeline");
        require(!s_prog_cache.count(unseen), "seen-only preparation linked a program no draw used");
        // The preload runs once per process: this must be the first case that starts it.
        auto& preload = translation_preload();
        require(preload.dir == translated.string(), "another case started the translation preload first");
        wait_translation_preload(preload.dir, nullptr);
        require(preload.expected == 3, "seen-only translation preload read unseen translations");
        {
            std::lock_guard lock(preload.mutex);
            const auto listed = preload.entries.find(unseen);
            require(listed != preload.entries.end() && !listed->second,
                    "an unseen translation was dropped or read by the preload");
        }
        // An unseen translation still loads at its first draw (not "absent").
        std::array<R700TranslationInfo, 2> info;
        char* vs = nullptr;
        char* ps = nullptr;
        require(load_translation(unseen, vs, ps, info), "an unread translation was treated as absent");
        std::free(vs);
        std::free(ps);
        warm_record_seen(later, later % 3, later % 2);
        warm_record_seen(seen, 2, 1); // already listed: not appended again
    }
    bool valid = false;
    require(same_seen(read_seen_programs(seen_path, &valid), seen_of({seen, unlisted, later})) && valid,
            "a newly seen program was not recorded");
    // warm.bin still lists both programs, for switching back to all.
    std::FILE* f = std::fopen((translated / (translation_cache_prefix() + "warm.bin")).string().c_str(), "rb");
    require(f != nullptr, "warm.bin missing after the warm-up");
    std::unordered_set<uint64_t> recorded;
    uint32_t header[2]{};
    std::fread(header, 4, 2, f);
    for (uint32_t rec[2]; std::fread(rec, 4, 2, f) == 2;) {
        std::vector<uint8_t> data(rec[1]);
        if (std::fread(data.data(), 1, data.size(), f) != data.size()) break;
        if (rec[0] == kWarmProgram && rec[1] == sizeof(WarmProgramRecord)) {
            WarmProgramRecord p;
            std::memcpy(&p, data.data(), sizeof(p));
            recorded.insert(p.key);
        }
    }
    std::fclose(f);
    require(recorded.count(seen) && recorded.count(unseen), "seen-only preparation dropped warm.bin program records");
}

void all_mode_prepares_every_program() {
    CacheDirScope cache("all-mode");
    EnvScope env("RBREW_SHADER_PRELOAD", "all");
    const uint64_t a = 0xA110000000000001ull, b = 0xA110000000000002ull;
    write_cached_programs({a, b}, {a, b});
    FreshWarmScope scope;
    scope.keys = {a, b};
    warm_start();
    require(s_prog_cache.count(a) && s_prog_cache.count(b), "all-mode preparation skipped a recorded program");
}
// A seen.bin with a torn tail that cannot be rewritten (here: its temporary
// path is a directory) is not appended to: records after the torn bytes
// would be misaligned and read back as other keys.
void torn_seen_file_is_not_appended_to() {
    CacheDirScope cache("seen-torn");
    EnvScope env("RBREW_SHADER_PRELOAD", "seen");
    const uint64_t first = 0x5EE0000000000011ull, later = 0x5EE0000000000012ull;
    write_cached_programs({first}, {first});
    const std::string seen_path = seen_keys_path(translation_cache_dir());
    require(write_seen_programs(seen_path, seen_of({first})), "cannot write the test seen.bin");
    if (std::FILE* f = std::fopen(seen_path.c_str(), "ab")) {
        std::fwrite("torn!", 5, 1, f);
        std::fclose(f);
    }
    std::filesystem::create_directory(seen_path + ".tmp");
    {
        FreshWarmScope scope;
        scope.keys = {first};
        warm_start();
        warm_record_seen(later, 1, 0);
    }
    require(same_seen(read_seen_programs(seen_path), seen_of({first})),
            "records were appended after a torn seen.bin tail");
}

// A job that never finishes must not hold the game at the splash: once no
// job finished for the stall limit, preparation stops waiting.
void stalled_preparation_stops_waiting() {
    TestProgram stuck(0x57A11ED000000001ull, UINT32_MAX - 7, true, true);
    // Safety net for a build without the stall limit: open the gate later.
    std::promise<void> finished;
    std::thread rescue([&stuck, done = finished.get_future()] {
        if (done.wait_for(std::chrono::seconds(5)) == std::future_status::timeout) stuck.open();
    });
    struct Join {
        std::promise<void>& finished;
        std::thread& thread;
        ~Join() {
            finished.set_value();
            thread.join();
        }
    } join{finished, rescue};
    WarmScope scope;
    scope.add(stuck);
    const auto limit = s_startup_stall_limit;
    s_startup_stall_limit = std::chrono::milliseconds(300);
    const auto start = std::chrono::steady_clock::now();
    gx2_render_vk_startup_warmup(record_progress);
    const auto waited = std::chrono::steady_clock::now() - start;
    s_startup_stall_limit = limit;
    require(!stuck.program.compiled.ready(), "startup preparation waited for a job that never finished");
    require(waited < std::chrono::seconds(3), "startup preparation did not stop waiting after the stall limit");
    require_finished_progress();
}
} // namespace startup_preparation
} // namespace

void gx2_render_vk_test_startup_preparation() {
    startup_preparation::waits_for_programs_and_pipelines();
    startup_preparation::waits_for_pipelines_of_built_programs();
    startup_preparation::empty_cache_completes();
    startup_preparation::drops_unusable_records();
    startup_preparation::seen_programs_file_round_trip();
    startup_preparation::shader_preload_mode();
    startup_preparation::seen_only_prepares_seen_programs();
    startup_preparation::all_mode_prepares_every_program();
    startup_preparation::torn_seen_file_is_not_appended_to(); // after the case that starts the preload
    startup_preparation::stalled_preparation_stops_waiting();
}

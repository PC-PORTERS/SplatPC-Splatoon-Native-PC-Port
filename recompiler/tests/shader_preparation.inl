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
} // namespace startup_preparation
} // namespace

void gx2_render_vk_test_startup_preparation() {
    startup_preparation::waits_for_programs_and_pipelines();
    startup_preparation::waits_for_pipelines_of_built_programs();
    startup_preparation::empty_cache_completes();
    startup_preparation::drops_unusable_records();
}

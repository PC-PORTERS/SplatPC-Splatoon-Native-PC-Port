#define main cache_prepare_main
#include "../port/tools/cache_prepare.cpp"
#undef main

namespace {

class CacheFixture {
public:
    CacheFixture() {
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        root = fs::temp_directory_path() / ("splatpc-aot-test-" + std::to_string(nonce));
        if (!fs::create_directory(root)) throw std::runtime_error("cannot create fixture directory");
        fs::create_directory(root / "content");
        translated = root / "cache" / "translated";
    }

    ~CacheFixture() {
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }

    void seed_program(std::initializer_list<WarmProgramRecord> programs = {{0x1234, 2, 0}}) {
        constexpr const char* vs = "#version 450\nvoid main(){gl_Position=vec4(0.0);}\n";
        constexpr const char* ps = "#version 450\nlayout(location=0) out vec4 color;\nvoid main(){color=vec4(1.0);}\n";
        std::array<R700TranslationInfo, 2> info{};
        const auto blob = serialize_translation_blob(0, vs, ps, info);
        AotCollector original;
        for (const auto& program : programs)
            original.import_existing_v2_blob(program.key, blob, program.rect, program.points, true);
        if (!original.write_outputs(translated)) throw std::runtime_error("cannot seed cache");
    }

    std::vector<std::pair<uint32_t, std::vector<uint8_t>>> records() const {
        std::ifstream file(translated / "v2_c1_warm.bin", std::ios::binary);
        std::array<uint32_t, 2> header{};
        if (!file.read(reinterpret_cast<char*>(header.data()), sizeof(header)) || header[0] != 0x4D574252 ||
            header[1] != 1)
            throw std::runtime_error("invalid warm header");
        std::vector<std::pair<uint32_t, std::vector<uint8_t>>> result;
        std::array<uint32_t, 2> record{};
        while (file.read(reinterpret_cast<char*>(record.data()), sizeof(record))) {
            if (record[1] > 1024 * 1024) throw std::runtime_error("invalid warm record size");
            std::vector<uint8_t> bytes(record[1]);
            if (!file.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size())))
                throw std::runtime_error("truncated warm record");
            result.emplace_back(record[0], std::move(bytes));
        }
        return result;
    }

    fs::path root, translated;
};

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

void preserves_pack_program_metadata() {
    CacheFixture fixture;
    fixture.seed_program({{0x1234, 2, 0}, {0x5678, 0, 1}});
    for (const auto& entry : fs::directory_iterator(fixture.translated))
        if (entry.path().extension() == ".tl") fs::remove(entry.path());
    require(run_aot(fixture.root / "content", fixture.root / "cache") == 0, "preparation failed");
    const std::vector<uint8_t> expected = {0x34, 0x12, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0};
    const std::vector<uint8_t> expected_point = {0x78, 0x56, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0};
    const auto records = fixture.records();
    require(std::count(records.begin(), records.end(), std::make_pair(1u, expected)) == 1,
            "pack-backed program key, rectangle or point metadata was lost");
    require(std::count(records.begin(), records.end(), std::make_pair(1u, expected_point)) == 1,
            "pack-backed point program metadata was lost");
}

void preserves_pipeline_records() {
    CacheFixture fixture;
    fixture.seed_program();
    // RBWM v1's native x64 pipeline record: 16 vertex inputs and eight blend attachments.
    std::vector<uint8_t> pipeline(656, 0);
    pipeline[0] = 0x34;
    pipeline[1] = 0x12;
    pipeline[16] = 8;   // line-list adjacency for the recorded quad geometry shader
    pipeline[344] = 37; // first color attachment: VK_FORMAT_R8G8B8A8_UNORM
    pipeline[424] = 15; // first blend attachment: write all four color components
    {
        std::ofstream file(fixture.translated / "v2_c1_warm.bin", std::ios::binary | std::ios::app);
        const std::array<uint32_t, 2> record = {3, uint32_t(pipeline.size())};
        file.write(reinterpret_cast<const char*>(record.data()), sizeof(record));
        file.write(reinterpret_cast<const char*>(pipeline.data()), std::streamsize(pipeline.size()));
        require(bool(file), "cannot seed pipeline record");
    }
    require(run_aot(fixture.root / "content", fixture.root / "cache") == 0, "preparation failed");
    const auto records = fixture.records();
    require(std::count(records.begin(), records.end(), std::make_pair(3u, pipeline)) == 1,
            "pipeline warm record was lost or changed");
}

void preserves_distinct_keys_with_colliding_old_tokens() {
    CacheFixture fixture;
    fixture.seed_program({{0x1234, 2, 0}, {0x1230, 0, 0}});
    require(run_aot(fixture.root / "content", fixture.root / "cache") == 0, "preparation failed");
    const auto records = fixture.records();
    require(std::count_if(records.begin(), records.end(), [](const auto& record) { return record.first == 1; }) == 2,
            "distinct program keys collided during warm-record deduplication");
}

void repeated_asset_submission_keeps_one_warm_program() {
    CacheFixture fixture;
    auto bytecode = [](bool pixel) {
        std::vector<uint32_t> words{2, (8u << 26) | (3u << 18), (1u << 15) | (pixel ? 0u : (1u << 13) | 60u),
                                    (0x28u << 23) | (1u << 21) | 0x688u};
        for (unsigned lane = 0; lane < 4; ++lane) {
            words.push_back(249u | (lane << 10) | (249u << 13) | (lane == 3 ? 1u << 31 : 0u));
            words.push_back((0x19u << 7) | (1u << 4) | (1u << 21) | (lane << 29));
        }
        return words;
    };
    const auto vs = bytecode(false), ps = bytecode(true);
    const auto vs_bytes = std::as_bytes(std::span(vs)), ps_bytes = std::as_bytes(std::span(ps));
    const std::span<const uint8_t> vertex(reinterpret_cast<const uint8_t*>(vs_bytes.data()), vs_bytes.size());
    const std::span<const uint8_t> pixel(reinterpret_cast<const uint8_t*>(ps_bytes.data()), ps_bytes.size());
    std::array<uint32_t, 0x10000> regs{};
    regs[0xA08F] = 15;
    regs[0xA206] = 0x43F;
    AotCollector first;
    require(first.submit_program(vertex, pixel, regs, {}, 0, 0, 0), "cannot translate authored shader");
    require(first.write_outputs(fixture.translated), "cannot seed asset translation");
    AotCollector repeated;
    harvest_existing_cache(fixture.translated, repeated);
    require(repeated.submit_program(vertex, pixel, regs, {}, 0, 0, 0), "cannot retranslate authored shader");
    require(repeated.write_outputs(fixture.translated), "cannot rewrite cache");
    const auto records = fixture.records();
    require(std::count_if(records.begin(), records.end(), [](const auto& record) { return record.first == 1; }) == 1,
            "repeated asset preparation duplicated its warm program");
}

} // namespace

int main() {
    unsigned failed = 0;
    for (const auto test :
         {preserves_pack_program_metadata, preserves_pipeline_records,
          preserves_distinct_keys_with_colliding_old_tokens, repeated_asset_submission_keeps_one_warm_program}) {
        try {
            test();
        } catch (const std::exception& e) {
            RBREW_LOG_ERROR("test", "%s\n", e.what());
            ++failed;
        }
    }
    RBREW_LOG_INFO("test", "AOT cache preservation: %u failed\n", failed);
    return failed ? 1 : 0;
}

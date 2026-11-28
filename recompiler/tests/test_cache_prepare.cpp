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

    void seed_program() {
        constexpr const char* vs = "#version 450\nvoid main(){gl_Position=vec4(0.0);}\n";
        constexpr const char* ps = "#version 450\nlayout(location=0) out vec4 color;\nvoid main(){color=vec4(1.0);}\n";
        std::array<R700TranslationInfo, 2> info{};
        const auto blob = serialize_translation_blob(0, vs, ps, info);
        AotCollector original;
        original.import_existing_v2_blob(0x1234, blob, 2, 0, true);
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
    fixture.seed_program();
    const auto original = fixture.records();
    for (const auto& entry : fs::directory_iterator(fixture.translated))
        if (entry.path().extension() == ".tl") fs::remove(entry.path());
    require(run_aot(fixture.root / "content", fixture.root / "cache") == 0, "preparation failed");
    require(fixture.records() == original, "pack-backed program warm metadata was lost");
}

void preserves_pipeline_records() {
    CacheFixture fixture;
    fixture.seed_program();
    const std::vector<uint8_t> pipeline = {0x34, 0x12, 0, 0, 0, 0, 0, 0, 0xAB, 0xCD, 0xEF, 0};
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

} // namespace

int main() {
    unsigned failed = 0;
    for (const auto test : {preserves_pack_program_metadata, preserves_pipeline_records}) {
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

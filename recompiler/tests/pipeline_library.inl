#include <fstream>

// Included beside the production pipeline-library state, whose types have
// internal linkage: keep these helpers internal too.
namespace {
namespace pipeline_library_test {
using render_stress::require;
// Same output declaration as translated pixel shaders, so integer variants apply.
constexpr const char* kPixel = "#version 450\nlayout(location = 0) out vec4 passPixelColor0;\n"
                               "void main()\n{\npassPixelColor0 = vec4(1.0);\n}\n";

// A full-screen white triangle program without inputs, uniforms or textures.
void make_program(Program& program, uint32_t id) {
    program.id = id;
    for (auto& info : program.info) {
        info.attribute_locations.fill(-1);
        info.buffer_bindings.fill(-1);
        info.vk.uniform_buffer_bindings.fill(-1);
        info.vk.texture_bindings.fill(-1);
    }
    program.info[1].vk.pixel_outputs = 1;
    program.vs = gx2vk::shader_module(VK_SHADER_STAGE_VERTEX_BIT,
                                      "#version 450\nvoid main(){vec2 p=vec2((gl_VertexIndex<<1)&2,gl_VertexIndex&2);"
                                      "gl_Position=vec4(p*2.-1.,0.25,1.);}");
    program.ps_source = kPixel;
    require(program.vs && create_program_layouts(program), "pipeline library shaders failed");
    S.regs[0xA204] = 0; // full-range Z, clipping on: the state startup preparation compiles
    S.regs[0xA2AC] = 0;
}

// Draws the program through the production path into an 8x8 target and
// requires every pixel to be white.
void draw_white(Program& program) {
    ColorTarget color;
    color.width = color.height = 8;
    gx2vk::ImageDesc desc;
    desc.width = desc.height = 8;
    desc.usage =
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    require(gx2vk::create_image(color.image, desc), "pipeline library color allocation failed");
    VkClearColorValue zero{};
    clear_image_color(color.image, zero);
    S.framebuffer = {};
    S.framebuffer.valid = true;
    S.framebuffer.colors[0] = &color;
    S.raster = RasterState{};
    S.raster.viewport[2] = S.raster.viewport[3] = 8;
    S.raster.cull = false;
    S.target_masks = 15;
    S.draw_instances = 1;
    S.draw_first_instance = 0;
    IndexStream indices;
    indices.indexed = true;
    indices.count = 3;
    indices.type = VK_INDEX_TYPE_UINT16;
    indices.span = gx2vk::upload(6, 2);
    require(indices.span.data, "pipeline library indices failed");
    const uint16_t values[3] = {0, 1, 2};
    std::memcpy(indices.span.data, values, sizeof(values));
    require(issue_draw_program(&program, nullptr, 4, 3, 0, indices, false, nullptr), "library draw failed");
    end_rendering();
    std::vector<uint8_t> pixels;
    require(gx2vk::read_image(color.image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 8, 8, pixels),
            "pipeline library readback failed");
    require(pixels.size() == 256 && std::all_of(pixels.begin(), pixels.end(), [](uint8_t v) { return v == 255; }),
            "the fast-linked pipeline drew wrong pixels");
    S.framebuffer = {};
    gx2vk::destroy_image(color.image);
}

void release(Program& program) {
    for (auto it = s_pipelines.begin(); it != s_pipelines.end();) {
        uint32_t id = 0;
        std::memcpy(&id, it->first.data(), sizeof(id));
        if (id != program.id) {
            ++it;
            continue;
        }
        if (const auto pipeline = await_compile(it->second)) vkDestroyPipeline(gx2vk::device(), pipeline, nullptr);
        it = s_pipelines.erase(it);
    }
    s_last_pipeline_lookup.reset();
    s_pipeline_req_mru = {};
    release_program_layouts(program);
    reset_command_tracking();
}

// Fast-links the three libraries of `r`. With pipelineCreationCacheControl a
// GPU must link without compiling. CPU implementations (lavapipe, used by CI)
// generate code at link time by design, so only a GPU is held to that.
VkPipeline strict_link(const PipelineRequest& r, const PipelineSwitches& s) {
    const VkPipeline libraries[] = {input_library(r.input, r.topology),
                                    shader_library(*r.program, r.ps_uint_mask, r.ps_sint_mask, s.half_z, s.z_clip),
                                    output_library(r)};
    for (const auto library : libraries) require(library != VK_NULL_HANDLE, "pipeline library creation failed");
    VkPhysicalDeviceProperties device{};
    vkGetPhysicalDeviceProperties(gx2vk::physical_device(), &device);
    const bool strict = gx2vk::caps().pipeline_cache_control && device.deviceType != VK_PHYSICAL_DEVICE_TYPE_CPU;
    VkPipelineLibraryCreateInfoKHR link{VK_STRUCTURE_TYPE_PIPELINE_LIBRARY_CREATE_INFO_KHR};
    link.libraryCount = uint32_t(std::size(libraries));
    link.pLibraries = libraries;
    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    info.pNext = &link;
    info.layout = r.program->layout;
    if (strict) info.flags = VK_PIPELINE_CREATE_FAIL_ON_PIPELINE_COMPILE_REQUIRED_BIT;
    VkPipeline pipeline = VK_NULL_HANDLE;
    const VkResult result =
        vkCreateGraphicsPipelines(gx2vk::device(), gx2vk::pipeline_cache(), 1, &info, nullptr, &pipeline);
    require(result != VK_PIPELINE_COMPILE_REQUIRED, "a fast link needed shader compilation");
    require(result == VK_SUCCESS && pipeline, "fast link failed");
    return pipeline;
}

void prepared_shaders_cover_unseen_draw_states() {
    Program program;
    make_program(program, UINT32_MAX - 6);
    const auto switches = pipeline_switches(program);
    require(shader_library(program, 0, 0, switches.half_z, switches.z_clip) != VK_NULL_HANDLE,
            "prepared shader library failed");
    const uint64_t builds = s_shader_library_builds;

    // Draw states never seen before: topology, vertex layout, formats, blending.
    PipelineRequest base{};
    base.program = &program;
    base.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    base.colors[0] = VK_FORMAT_R8G8B8A8_UNORM;
    base.blend[0].colorWriteMask = 15;
    std::vector<PipelineRequest> unseen(5, base);
    unseen[1].topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    unseen[2].colors[0] = VK_FORMAT_R16G16B16A16_SFLOAT;
    unseen[2].blend[0] = {VK_TRUE,
                          VK_BLEND_FACTOR_SRC_ALPHA,
                          VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
                          VK_BLEND_OP_ADD,
                          VK_BLEND_FACTOR_ONE,
                          VK_BLEND_FACTOR_ZERO,
                          VK_BLEND_OP_ADD,
                          15};
    unseen[3].depth = VK_FORMAT_D32_SFLOAT;
    unseen[4].input.count = 2;
    unseen[4].input.attrs[0] = {0, VK_FORMAT_R32G32B32A32_UINT, 16, 0, 1};
    unseen[4].input.attrs[1] = {1, VK_FORMAT_R16G16_UINT, 4, 1, 1};
    for (const auto& request : unseen) vkDestroyPipeline(gx2vk::device(), strict_link(request, switches), nullptr);
    require(s_shader_library_builds == builds, "a new draw state compiled the program's shaders again");

    // A production draw fast-links from the prepared library and renders.
    const uint64_t links = s_library_links;
    draw_white(program);
    require(s_library_links > links, "the draw did not use a fast-linked pipeline");
    require(s_shader_library_builds == builds, "the draw compiled prepared shaders again");

    // Integer render targets need their own shader variant; discard and
    // stream-out replay pipelines stay monolithic.
    auto integer = base;
    integer.colors[0] = VK_FORMAT_R8G8B8A8_UINT;
    integer.ps_uint_mask = 1;
    const auto integer_pipeline = create_pipeline(integer, switches);
    require(integer_pipeline != VK_NULL_HANDLE, "integer-output pipeline failed");
    require(s_shader_library_builds == builds + 1, "integer outputs did not get their own shader library");
    vkDestroyPipeline(gx2vk::device(), integer_pipeline, nullptr);
    const uint64_t links_before_discard = s_library_links;
    const auto discard = create_pipeline(base, {true, switches.half_z, switches.z_clip});
    require(discard != VK_NULL_HANDLE, "discard pipeline failed");
    require(s_library_links == links_before_discard, "a discard pipeline was linked from libraries");
    vkDestroyPipeline(gx2vk::device(), discard, nullptr);
    require(gx2vk::validation_error_count() == 0, "pipeline libraries reported validation errors");
    release(program);
}

// Startup preparation stores a program's library binaries once; a later
// session's first draw creates the library from them without compiling.
void stored_binaries_replace_compilation() {
    if (!gx2vk::caps().pipeline_binary) {
        std::puts("pipeline binaries unavailable: binary store skipped");
        return;
    }
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::temp_directory_path() / ("splatpc-libraries-" + std::to_string(nonce) + ".bin");
    struct RemoveFile {
        std::filesystem::path path;
        ~RemoveFile() {
            s_library_binaries.close();
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
        }
    } remove_file{path};
    const auto global = driver_key(nullptr);
    require(!global.empty() && s_library_binaries.open(path.string(), global), "binary store did not open");
    Program program;
    make_program(program, UINT32_MAX - 7);
    const uint64_t builds = s_shader_library_builds;
    require(prepare_shader_library(program), "startup preparation of a shader library failed");
    require(s_library_binaries.size() == 1 && s_shader_library_builds == builds + 1,
            "startup preparation did not compile and store exactly one library");
    require(prepare_shader_library(program) && s_shader_library_builds == builds + 1,
            "a stored library was compiled again");

    // Next session: the index comes back from the file.
    require(s_library_binaries.open(path.string(), global) && s_library_binaries.size() == 1,
            "stored binaries did not survive reopening");
    const uint64_t loads = s_library_binary_loads, links = s_library_links;
    draw_white(program);
    require(s_library_binary_loads == loads + 1, "the draw did not create its library from stored binaries");
    require(s_shader_library_builds == builds + 1, "the draw compiled a stored library");
    require(s_library_links > links, "the draw did not fast-link the stored library");
    if (gx2vk::validation_error_count() != 0)
        std::fprintf(stderr, "last validation error: %s\n", gx2vk::last_validation_error().c_str());
    require(gx2vk::validation_error_count() == 0, "pipeline binaries reported validation errors");
    release(program);

    // A record the driver rejects is compiled again and replaced.
    Program rejected;
    make_program(rejected, UINT32_MAX - 8);
    // Different code (still white), so a different driver key.
    rejected.ps_source = "#version 450\nlayout(location = 0) out vec4 passPixelColor0;\n"
                         "void main()\n{\npassPixelColor0 = vec4(1.0) + vec4(gl_FragCoord.x * 0.0);\n}\n";
    std::string rejected_key;
    {
        const ShaderLibraryState state(rejected, 0, 0, false, true);
        rejected_key = driver_key(&state.info);
    }
    require(!rejected_key.empty() && !s_library_binaries.contains(rejected_key),
            "no distinct driver key for the rejected library");
    s_library_binaries.add(rejected_key, {StoredBinary{global, {1, 2, 3, 4}}});
    const uint64_t builds_before_reject = s_shader_library_builds;
    draw_white(rejected);
    require(s_shader_library_builds == builds_before_reject + 1, "a rejected record was not compiled again");
    require(s_library_binaries.open(path.string(), global) && s_library_binaries.size() == 2,
            "the replaced record changed the number of stored libraries");
    {
        const ShaderLibraryState state(rejected, 0, 0, false, true);
        const auto stored = s_library_binaries.load(rejected_key);
        require(!stored.empty() && stored[0].data.size() > 4, "the rejected record was not replaced");
        const auto library = library_from_binaries(state, stored);
        require(library != VK_NULL_HANDLE, "the replacement record does not load");
        vkDestroyPipeline(gx2vk::device(), library, nullptr);
    }
    release(rejected);

    // A torn tail is dropped; earlier records stay.
    s_library_binaries.close();
    const auto intact = std::filesystem::file_size(path);
    {
        std::ofstream file(path, std::ios::binary | std::ios::app);
        file << "torn record";
    }
    require(s_library_binaries.open(path.string(), global) && s_library_binaries.size() == 2 &&
                std::filesystem::file_size(path) == intact,
            "a torn tail was not dropped");
    // Another driver's binaries are discarded.
    std::string other = global;
    other[0] = char(other[0] ^ 0xff);
    require(s_library_binaries.open(path.string(), other) && s_library_binaries.size() == 0,
            "binaries of another driver were kept");
}
} // namespace pipeline_library_test
} // namespace

void gx2_render_vk_test_pipeline_library() {
    if (!gx2vk::caps().pipeline_library) {
        std::puts("graphics pipeline libraries with fast linking unavailable: skipped");
        return;
    }
    pipeline_library_test::prepared_shaders_cover_unseen_draw_states();
    pipeline_library_test::stored_binaries_replace_compilation();
}

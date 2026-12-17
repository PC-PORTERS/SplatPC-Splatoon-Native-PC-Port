#include "Backends/Vulkan/VkShaderDetail.hpp"
#include "Utils.hpp"

#include <exception>
#include <filesystem>
#include <fstream>
#include <future>
#include <optional>
#include <unordered_map>

namespace SplatPortEngine::Renderer::Vulkan {

namespace Detail {

std::unordered_map<ShaderModuleKey, std::shared_future<VkShaderModule>, ShaderModuleKeyHash> Modules;
std::mutex ModuleMutex;
ShaderDeviceHooks DeviceHooks{};
std::mutex PipelineMutex;
VkPipelineCache PipelineCacheHandle{VK_NULL_HANDLE};

std::atomic<uint64_t> PendingCompileCount{0};
std::atomic<uint64_t> SkippedDrawCount{0};

static std::string PipelineCachePath() {
    return (std::filesystem::path(GlobalCacheDir) / "pipelines.bin").string();
}

static VkDevice ActiveDevice() {
    return DeviceHooks.GetDevice ? DeviceHooks.GetDevice() : VK_NULL_HANDLE;
}

} // namespace Detail

void SetShaderDeviceHooks(const ShaderDeviceHooks& Hooks) {
    Detail::DeviceHooks = Hooks;
}

namespace Detail {

VkShaderModule GetOrCreateShaderModuleImpl(const ShaderModuleKey& Key, VkShaderStageFlagBits Stage,
                                           const std::string* Source) {
    if (Key.Size == 0u || Key.Stage == 0u) return VK_NULL_HANDLE;
    std::shared_future<VkShaderModule> Existing;
    std::optional<std::promise<VkShaderModule>> Promise;
    {
        std::lock_guard Lock(ModuleMutex);
        const auto It = Modules.find(Key);
        if (It != Modules.end()) {
            Existing = It->second;
        } else {
            Promise.emplace();
            Modules.emplace(Key, Promise->get_future().share());
        }
    }
    if (Existing.valid()) return Existing.get();

    VkShaderModule Module = VK_NULL_HANDLE;
    try {
        std::vector<uint32_t> Spirv;
        bool HaveSpirv = false;
        if (Source != nullptr) {
            std::string Log;
            HaveSpirv = CompileGlslCached(Stage, *Source, Key, Spirv, &Log);
            if (!HaveSpirv) {
                Utils::TraceLog(Utils::LogLevel::Error, "vk", "Shader compilation failed (stage %d): %s",
                                static_cast<int>(Stage), Log.c_str());
            }
        } else {
            HaveSpirv = LoadCachedSpirv(Key, Spirv);
        }
        const VkDevice Device = HaveSpirv ? ActiveDevice() : VK_NULL_HANDLE;
        if (Device == VK_NULL_HANDLE) {
            Promise->set_value(VK_NULL_HANDLE);
            return VK_NULL_HANDLE;
        }

        VkShaderModuleCreateInfo Info{};
        Info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        Info.codeSize = Spirv.size() * 4u;
        Info.pCode = Spirv.data();
        if (vkCreateShaderModule(Device, &Info, nullptr, &Module) != VK_SUCCESS) {
            Promise->set_value(VK_NULL_HANDLE);
            return VK_NULL_HANDLE;
        }
        Promise->set_value(Module);
        return Module;
    } catch (...) {
        Promise->set_exception(std::current_exception());
        throw;
    }
}

} // namespace Detail

VkShaderModule GetOrCreateShaderModule(VkShaderStageFlagBits Stage, const std::string& Source) {
    const Detail::ShaderModuleKey Key = Detail::MakeModuleKey(Stage, Source);
    return Detail::GetOrCreateShaderModuleImpl(Key, Stage, &Source);
}

VkShaderModule GetOrCreateShaderModuleByKey(const ShaderModuleKey& Key) {
    return Detail::GetOrCreateShaderModuleImpl(Key, static_cast<VkShaderStageFlagBits>(Key.Stage), nullptr);
}

VkPipelineCache GetPipelineCache() {
    std::lock_guard Lock(Detail::PipelineMutex);
    if (Detail::PipelineCacheHandle != VK_NULL_HANDLE) return Detail::PipelineCacheHandle;
    const VkDevice Device = Detail::ActiveDevice();
    if (Device == VK_NULL_HANDLE) return VK_NULL_HANDLE;

    std::optional<std::vector<uint8_t>> Bytes;
    if (!Detail::GlobalCacheDir.empty()) Bytes = Utils::ReadBinaryFile(Detail::PipelineCachePath());

    VkPipelineCacheCreateInfo Info{};
    Info.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
    Info.initialDataSize = Bytes ? Bytes->size() : 0u;
    Info.pInitialData = (Bytes && !Bytes->empty()) ? Bytes->data() : nullptr;
    if (vkCreatePipelineCache(Device, &Info, nullptr, &Detail::PipelineCacheHandle) != VK_SUCCESS) {
        Info.initialDataSize = 0u;
        Info.pInitialData = nullptr;
        vkCreatePipelineCache(Device, &Info, nullptr, &Detail::PipelineCacheHandle);
    }
    return Detail::PipelineCacheHandle;
}

void FlushShaderCache() {
    std::lock_guard Lock(Detail::PipelineMutex);
    const VkDevice Device = Detail::ActiveDevice();
    if (Detail::GlobalCacheDir.empty() || Detail::PipelineCacheHandle == VK_NULL_HANDLE || Device == VK_NULL_HANDLE) {
        return;
    }
    size_t Size = 0u;
    if (vkGetPipelineCacheData(Device, Detail::PipelineCacheHandle, &Size, nullptr) != VK_SUCCESS || Size == 0u) return;

    std::vector<uint8_t> Data(Size);
    const VkResult Result = vkGetPipelineCacheData(Device, Detail::PipelineCacheHandle, &Size, Data.data());
    if ((Result != VK_SUCCESS && Result != VK_INCOMPLETE) || Size == 0u) return;

    Utils::WriteFileAtomic(Detail::PipelineCachePath(), Data.data(), Size);
}

void ShutdownShaderCache() {
    const VkDevice Device = Detail::ActiveDevice();
    if (Device != VK_NULL_HANDLE) {
        FlushShaderCache();
        for (auto& [Key, Future] : Detail::Modules) {
            try {
                if (VkShaderModule Handle = Future.get()) vkDestroyShaderModule(Device, Handle, nullptr);
            } catch (...) {}
        }
        if (Detail::PipelineCacheHandle != VK_NULL_HANDLE) {
            vkDestroyPipelineCache(Device, Detail::PipelineCacheHandle, nullptr);
        }
    }
    Detail::Modules.clear();
    Detail::PipelineCacheHandle = VK_NULL_HANDLE;
    // glslang lifetime is owned by SpirvCompiler (EnsureGlslang/ShutdownSpirvCompiler),
    // so the module cache shutdown must not finalize it here.
}

uint64_t GetShaderModuleCount() {
    std::lock_guard Lock(Detail::ModuleMutex);
    return Detail::Modules.size();
}

void AdjustPendingShaderCompileCount(int64_t Delta) {
    if (Delta > 0)
        Detail::PendingCompileCount.fetch_add(static_cast<uint64_t>(Delta), std::memory_order_relaxed);
    else if (Delta < 0)
        Detail::PendingCompileCount.fetch_sub(static_cast<uint64_t>(-Delta), std::memory_order_relaxed);
}

uint64_t GetPendingShaderCompileCount() {
    return Detail::PendingCompileCount.load(std::memory_order_relaxed);
}

void RecordAsyncSkippedDraw() {
    Detail::SkippedDrawCount.fetch_add(1u, std::memory_order_relaxed);
}

uint64_t GetAsyncSkippedDrawCount() {
    return Detail::SkippedDrawCount.load(std::memory_order_relaxed);
}

} // namespace SplatPortEngine::Renderer::Vulkan

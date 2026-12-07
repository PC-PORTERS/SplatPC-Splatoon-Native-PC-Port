#pragma once

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <volk.h>

#include <cstdint>
#include <string>

struct SDL_Window;

namespace SplatPortEngine::Renderer::Vulkan {

struct DeviceCaps {
    uint32_t ApiVersion{0};
    std::string DeviceName;
    VkPhysicalDeviceLimits Limits{};
    bool PushDescriptor{false};
    uint32_t MaxPushDescriptors{0};
    bool CustomBorderColor{false};
    bool ListRestart{false};
    bool TransformFeedback{false};
    bool VertexDivisor{false};
    bool VertexDivisorZero{false};
    bool MirrorClampToEdge{false};
    bool Anisotropy{false};
    bool DepthBiasClamp{false};
    bool PreciseOcclusion{false};
    bool GeometryShader{false};
    bool ImageCubeArray{false};
    bool RobustBufferAccess{false};
    bool LogicOp{false};
    bool D24S8{false};
    bool D32S8{false};
    bool NegativeOneToOne{false};
    bool ProvokingVertexLast{false};
    bool DepthClamp{false};
    bool DepthClipEnable{false};
    bool PipelineRobustness{false};
    bool PipelineCreationCacheControl{false};
    bool AttachmentFeedbackLoopLayout{false};
    bool AttachmentFeedbackLoopDynamicState{false};
    bool DepthRangeUnrestricted{false};
    bool PresentWait{false};
    bool Validation{false};
    bool SyncValidation{false};
    float MaxAnisotropy{1.0f};
    uint32_t TimestampValidBits{0};
};

bool InitDevice(SDL_Window* Window, bool NativeDepth = true);
void ShutdownDevice();
bool IsDeviceReady();

const DeviceCaps& GetCaps();
VkInstance GetInstance();
VkPhysicalDevice GetPhysicalDevice();
VkDevice GetDevice();
VkQueue GetQueue();
uint32_t GetQueueFamily();
VkSurfaceKHR GetSurface();
SDL_Window* GetWindow();

uint64_t GetValidationErrorCount();
uint64_t GetValidationWarningCount();
std::string GetLastValidationError();
void SetDebugName(VkObjectType Type, uint64_t Handle, const char* Name);

} // namespace SplatPortEngine::Renderer::Vulkan

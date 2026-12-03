#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Gx2/Perf.hpp"
#include "Backends/Vulkan/VkDevice.hpp"
#include "Backends/Vulkan/VkSync.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace SplatPortEngine::Renderer::Backends::Gx2::Internal {

void RetireActiveDescriptorPool(bool ReclaimCompleted);
VkDescriptorSet BuildAndUpdateDescriptorSet(VkDescriptorSetLayout SetLayout, uint64_t Serial,
                                            const VkWriteDescriptorSet* Writes, uint32_t WriteCount,
                                            const bool* IsDynamic);

namespace DescriptorPoolDetail {
struct SetKeyHash {
    using is_transparent = void;

    size_t operator()(std::string_view Key) const noexcept { return size_t(Utils::HashBytes(Key.data(), Key.size())); }
};

struct BoundDescriptor {
    uint32_t Binding{0};
    VkDescriptorType Type{VK_DESCRIPTOR_TYPE_MAX_ENUM};
    VkDescriptorBufferInfo Buffer{};
    VkDescriptorImageInfo Image{};
};

uint64_t CacheSerial{0};
std::unordered_map<std::string, VkDescriptorSet, SetKeyHash, std::equal_to<>> SetCache;

VkPipelineLayout BoundLayout{VK_NULL_HANDLE};
VkDescriptorSet BoundSet{VK_NULL_HANDLE};
uint64_t BoundSerial{0};
bool BoundPush{false};
uint32_t BoundCount{0};
std::array<BoundDescriptor, StageDescriptors::MaxWrites> BoundItems{};
} // namespace DescriptorPoolDetail

void ClearDescriptorSetCache() {
    DescriptorPoolDetail::SetCache.clear();
}

void ResetDescriptorBindings() {
    DescriptorPoolDetail::BoundLayout = VK_NULL_HANDLE;
    DescriptorPoolDetail::BoundSet = VK_NULL_HANDLE;
    DescriptorPoolDetail::BoundSerial = 0;
    DescriptorPoolDetail::BoundPush = false;
    DescriptorPoolDetail::BoundCount = 0;
}

static bool IsSingleDescriptor(const VkWriteDescriptorSet& W) noexcept {
    return !W.pNext && !W.dstArrayElement && W.descriptorCount == 1u &&
           (W.descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER ||
            W.descriptorType == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
}

static bool SameSingleDescriptor(const VkWriteDescriptorSet& W,
                                 const DescriptorPoolDetail::BoundDescriptor& Old) noexcept {
    if (!IsSingleDescriptor(W) || W.dstBinding != Old.Binding || W.descriptorType != Old.Type) return false;
    if (W.descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER) {
        const auto& B = *W.pBufferInfo;
        return B.buffer == Old.Buffer.buffer && B.offset == Old.Buffer.offset && B.range == Old.Buffer.range;
    }
    const auto& I = *W.pImageInfo;
    return I.sampler == Old.Image.sampler && I.imageView == Old.Image.imageView &&
           I.imageLayout == Old.Image.imageLayout;
}

static void SaveSingleDescriptor(const VkWriteDescriptorSet& W, DescriptorPoolDetail::BoundDescriptor& Out) noexcept {
    Out.Binding = W.dstBinding;
    Out.Type = W.descriptorType;
    if (W.descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER) {
        Out.Buffer = *W.pBufferInfo;
    } else if (W.descriptorType == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER) {
        Out.Image = *W.pImageInfo;
    }
}

static void RememberBindings(VkPipelineLayout Layout, const VkWriteDescriptorSet* Writes, uint32_t Count, bool Push,
                             VkDescriptorSet Set, uint64_t Serial) {
    DescriptorPoolDetail::BoundLayout = Layout;
    DescriptorPoolDetail::BoundSet = Set;
    DescriptorPoolDetail::BoundSerial = Serial;
    DescriptorPoolDetail::BoundPush = Push;
    DescriptorPoolDetail::BoundCount = Count <= DescriptorPoolDetail::BoundItems.size() ? Count : 0u;
    for (uint32_t I = 0u; I < DescriptorPoolDetail::BoundCount; ++I) {
        SaveSingleDescriptor(Writes[I], DescriptorPoolDetail::BoundItems[I]);
    }
}

bool BindStageDescriptors(VkCommandBuffer Cb, Program& Prog, VkWriteDescriptorSet* Writes, uint32_t WriteCount) {
    PerfScope Scope(PerfSlot::Stage);
    if (!WriteCount) {
        DescriptorPoolDetail::BoundLayout = VK_NULL_HANDLE;
        DescriptorPoolDetail::BoundCount = 0u;
        return true;
    }
    const uint64_t Serial = ::SplatPortEngine::Renderer::Vulkan::GetRecordingSerial();

    if (Prog.Push) {
        if (DescriptorPoolDetail::BoundPush && DescriptorPoolDetail::BoundSerial == Serial &&
            Prog.Layout == DescriptorPoolDetail::BoundLayout && WriteCount == DescriptorPoolDetail::BoundCount &&
            WriteCount <= DescriptorPoolDetail::BoundItems.size()) {
            std::array<VkWriteDescriptorSet, StageDescriptors::MaxWrites> DirtyWrites{};
            std::array<uint8_t, StageDescriptors::MaxWrites> DirtySlots{};
            uint32_t DirtyCount = 0u;
            bool Simple = true;
            for (uint32_t I = 0u; I < WriteCount; ++I) {
                if (!IsSingleDescriptor(Writes[I])) {
                    Simple = false;
                    break;
                }
                if (!SameSingleDescriptor(Writes[I], DescriptorPoolDetail::BoundItems[I])) {
                    DirtyWrites[DirtyCount] = Writes[I];
                    DirtySlots[DirtyCount] = uint8_t(I);
                    ++DirtyCount;
                }
            }
            if (Simple) {
                if (DirtyCount == 0u) return true;
                vkCmdPushDescriptorSetKHR(Cb, VK_PIPELINE_BIND_POINT_GRAPHICS, Prog.Layout, 0, DirtyCount,
                                          DirtyWrites.data());
                for (uint32_t I = 0u; I < DirtyCount; ++I) {
                    SaveSingleDescriptor(DirtyWrites[I], DescriptorPoolDetail::BoundItems[DirtySlots[I]]);
                }
                return true;
            }
        }
        vkCmdPushDescriptorSetKHR(Cb, VK_PIPELINE_BIND_POINT_GRAPHICS, Prog.Layout, 0, WriteCount, Writes);
        RememberBindings(Prog.Layout, Writes, WriteCount, true, VK_NULL_HANDLE, Serial);
        return true;
    }

    std::array<uint32_t, StageDescriptors::MaxBuffers> DynOffsets{};
    if (!DescriptorPoolDetail::BoundPush && Prog.Layout == DescriptorPoolDetail::BoundLayout &&
        DescriptorPoolDetail::BoundSerial == Serial && DescriptorPoolDetail::BoundSet != VK_NULL_HANDLE &&
        WriteCount == DescriptorPoolDetail::BoundCount && WriteCount <= DescriptorPoolDetail::BoundItems.size()) {
        bool AnyDiff = false, OnlyDyn = true;
        for (uint32_t I = 0u; I < WriteCount; ++I) {
            const auto& W = Writes[I];
            const auto& Old = DescriptorPoolDetail::BoundItems[I];
            if (!IsSingleDescriptor(W) || W.dstBinding != Old.Binding || W.descriptorType != Old.Type) {
                AnyDiff = true;
                OnlyDyn = false;
                break;
            }
            if (W.descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER) {
                const auto& B = *W.pBufferInfo;
                const int DynIdx = Prog.DynamicOffsetSlot(W.dstBinding);
                if (DynIdx >= 0) {
                    if (B.offset > UINT32_MAX || B.buffer != Old.Buffer.buffer || B.range != Old.Buffer.range) {
                        AnyDiff = true;
                        OnlyDyn = false;
                        break;
                    }
                    DynOffsets[size_t(DynIdx)] = uint32_t(B.offset);
                    if (B.offset != Old.Buffer.offset) AnyDiff = true;
                } else if (!SameSingleDescriptor(W, Old)) {
                    AnyDiff = true;
                    OnlyDyn = false;
                    break;
                }
            } else if (!SameSingleDescriptor(W, Old)) {
                AnyDiff = true;
                OnlyDyn = false;
                break;
            }
        }
        if (!AnyDiff) return true;
        if (OnlyDyn) {
            vkCmdBindDescriptorSets(Cb, VK_PIPELINE_BIND_POINT_GRAPHICS, Prog.Layout, 0, 1,
                                    &DescriptorPoolDetail::BoundSet, uint32_t(Prog.DynamicUniformBindings.size()),
                                    DynOffsets.data());
            for (uint32_t I = 0u; I < WriteCount; ++I) {
                if (Writes[I].descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER) {
                    DescriptorPoolDetail::BoundItems[I].Buffer.offset = Writes[I].pBufferInfo->offset;
                }
            }
            return true;
        }
        DynOffsets.fill(0u);
    }

    if (DescriptorPoolDetail::CacheSerial != Serial) {
        DescriptorPoolDetail::SetCache.clear();
        DescriptorPoolDetail::CacheSerial = Serial;
        RetireActiveDescriptorPool(true);
    }

    constexpr size_t KeyCap =
        sizeof(VkDescriptorSetLayout) + StageDescriptors::MaxWrites * (2 * sizeof(uint32_t) + 3 * sizeof(uint64_t));
    std::array<char, KeyCap> KeyBuf{};
    size_t KeySize = 0u;
    std::array<bool, StageDescriptors::MaxWrites> IsDynamic{};
    auto Append = [&](const auto& Val) {
        std::memcpy(KeyBuf.data() + KeySize, &Val, sizeof(Val));
        KeySize += sizeof(Val);
    };
    Append(Prog.SetLayout);
    for (uint32_t I = 0u; I < WriteCount; ++I) {
        const auto& W = Writes[I];
        if (!IsSingleDescriptor(W)) return false;
        Append(W.dstBinding);
        Append(W.descriptorType);
        if (W.descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER) {
            const auto& B = *W.pBufferInfo;
            const int DynIdx = Prog.DynamicOffsetSlot(W.dstBinding);
            IsDynamic[I] = (DynIdx >= 0);
            if (IsDynamic[I]) {
                if (B.offset > UINT32_MAX) return false;
                DynOffsets[size_t(DynIdx)] = uint32_t(B.offset);
            }
            Append(B.buffer);
            Append(IsDynamic[I] ? VkDeviceSize(0) : B.offset);
            Append(B.range);
        } else {
            const auto& B = *W.pImageInfo;
            Append(B.sampler);
            Append(B.imageView);
            Append(B.imageLayout);
        }
    }

    const std::string_view KeyView(KeyBuf.data(), KeySize);
    VkDescriptorSet Set = VK_NULL_HANDLE;
    if (const auto Found = DescriptorPoolDetail::SetCache.find(KeyView);
        Found != DescriptorPoolDetail::SetCache.end()) {
        Set = Found->second;
    } else {
        Set = BuildAndUpdateDescriptorSet(Prog.SetLayout, Serial, Writes, WriteCount, IsDynamic.data());
        if (!Set) return false;
        DescriptorPoolDetail::SetCache.emplace(std::string(KeyView), Set);
    }

    vkCmdBindDescriptorSets(Cb, VK_PIPELINE_BIND_POINT_GRAPHICS, Prog.Layout, 0, 1, &Set,
                            uint32_t(Prog.DynamicUniformBindings.size()), DynOffsets.data());
    RememberBindings(Prog.Layout, Writes, WriteCount, false, Set, Serial);
    return true;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal

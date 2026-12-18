#include "Backends/Vulkan/Gx2/RenderInternal.hpp"
#include "Backends/Vulkan/Gx2/VkDescriptorMatch.hpp"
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

uint64_t CacheSerial{0};
std::unordered_map<std::string, VkDescriptorSet, SetKeyHash, std::equal_to<>> SetCache;

VkPipelineLayout BoundLayout{VK_NULL_HANDLE};
VkDescriptorSet BoundSet{VK_NULL_HANDLE};
uint64_t BoundSerial{0};
bool BoundPush{false};
uint32_t BoundCount{0};
std::array<uint64_t, 2> BoundStageBuildId{0, 0};
std::array<BoundDescriptor, StageDescriptors::MaxWrites> BoundItems{};
std::array<VkWriteDescriptorSet, StageDescriptors::MaxWrites> DirtyWrites{};
std::array<uint8_t, StageDescriptors::MaxWrites> DirtySlots{};
} // namespace DescriptorPoolDetail

using DescriptorPoolDetail::IsSingleDescriptor;
using DescriptorPoolDetail::SameSingleDescriptor;
using DescriptorPoolDetail::SameSingleDescriptorChecked;
using DescriptorPoolDetail::SaveSingleDescriptor;

void ClearDescriptorSetCache() {
    DescriptorPoolDetail::SetCache.clear();
}

void ResetDescriptorBindings() {
    DescriptorPoolDetail::BoundLayout = VK_NULL_HANDLE;
    DescriptorPoolDetail::BoundSet = VK_NULL_HANDLE;
    DescriptorPoolDetail::BoundSerial = 0;
    DescriptorPoolDetail::BoundPush = false;
    DescriptorPoolDetail::BoundCount = 0;
    DescriptorPoolDetail::BoundStageBuildId = {0, 0};
}

static void RememberBindings(VkPipelineLayout Layout, const VkWriteDescriptorSet* Writes, uint32_t Count, bool Push,
                             VkDescriptorSet Set, uint64_t Serial, std::array<uint64_t, 2> BuildIds) {
    DescriptorPoolDetail::BoundLayout = Layout;
    DescriptorPoolDetail::BoundSet = Set;
    DescriptorPoolDetail::BoundSerial = Serial;
    DescriptorPoolDetail::BoundPush = Push;
    DescriptorPoolDetail::BoundStageBuildId = BuildIds;
    DescriptorPoolDetail::BoundCount = Count <= DescriptorPoolDetail::BoundItems.size() ? Count : 0u;
    for (uint32_t I = 0u; I < DescriptorPoolDetail::BoundCount; ++I) {
        SaveSingleDescriptor(Writes[I], DescriptorPoolDetail::BoundItems[I]);
    }
}

bool BindStageDescriptors(VkCommandBuffer Cb, Program& Prog, const StageDescriptors& D) {
    Renderer::Gx2::PerfScope Scope(Renderer::Gx2::PerfSlot::Stage);
    const VkWriteDescriptorSet* Writes = D.Writes.data();
    const uint32_t WriteCount = D.WriteCount;
    if (!WriteCount) {
        DescriptorPoolDetail::BoundLayout = VK_NULL_HANDLE;
        DescriptorPoolDetail::BoundCount = 0u;
        DescriptorPoolDetail::BoundStageBuildId = {0, 0};
        return true;
    }
    const uint64_t Serial = ::SplatPortEngine::Renderer::Vulkan::GetRecordingSerial();
    auto& P = DescriptorPoolDetail::BoundLayout;
    const bool SameLayout = (DescriptorPoolDetail::BoundSerial == Serial && Prog.Layout == P);
    if (Prog.Push) {
        if (DescriptorPoolDetail::BoundPush && SameLayout && D.StageBuildId[0] != 0u && D.StageBuildId[1] != 0u &&
            D.StageBuildId == DescriptorPoolDetail::BoundStageBuildId) {
            return true;
        }
        if (DescriptorPoolDetail::BoundPush && SameLayout && WriteCount == DescriptorPoolDetail::BoundCount &&
            WriteCount <= DescriptorPoolDetail::BoundItems.size()) {
            uint32_t DirtyCount = 0u;
            for (uint32_t I = 0u; I < WriteCount; ++I) {
                if (!SameSingleDescriptorChecked(Writes[I], DescriptorPoolDetail::BoundItems[I])) {
                    DescriptorPoolDetail::DirtyWrites[DirtyCount] = Writes[I];
                    DescriptorPoolDetail::DirtySlots[DirtyCount++] = uint8_t(I);
                }
            }
            if (DirtyCount > 0u) {
                vkCmdPushDescriptorSetKHR(Cb, VK_PIPELINE_BIND_POINT_GRAPHICS, Prog.Layout, 0, DirtyCount,
                                          DescriptorPoolDetail::DirtyWrites.data());
                for (uint32_t I = 0u; I < DirtyCount; ++I) {
                    SaveSingleDescriptor(DescriptorPoolDetail::DirtyWrites[I],
                                         DescriptorPoolDetail::BoundItems[DescriptorPoolDetail::DirtySlots[I]]);
                }
            }
            DescriptorPoolDetail::BoundStageBuildId = D.StageBuildId;
            return true;
        }
        vkCmdPushDescriptorSetKHR(Cb, VK_PIPELINE_BIND_POINT_GRAPHICS, Prog.Layout, 0, WriteCount, Writes);
        RememberBindings(Prog.Layout, Writes, WriteCount, true, VK_NULL_HANDLE, Serial, D.StageBuildId);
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
                } else if (!SameSingleDescriptorChecked(W, Old)) {
                    AnyDiff = true;
                    OnlyDyn = false;
                    break;
                }
            } else if (!SameSingleDescriptorChecked(W, Old)) {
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
    std::array<char, KeyCap> KeyBuf;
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
    RememberBindings(Prog.Layout, Writes, WriteCount, false, Set, Serial, D.StageBuildId);
    return true;
}

} // namespace SplatPortEngine::Renderer::Backends::Gx2::Internal

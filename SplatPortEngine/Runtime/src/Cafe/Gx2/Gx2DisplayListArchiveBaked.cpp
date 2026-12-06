#include "Cafe/Gx2/Gx2DisplayListArchiveDetail.hpp"

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

static bool IsTransientOrSnapshot(const BakedList& Baked) {
    if (Baked.Ops.empty()) return false;
    if (Baked.Ops.size() == 1u && Baked.Ops[0].Kind == BakedOpKind::Descriptor && Baked.CallPool.size() == 1u &&
        Baked.CallPool[0].Descriptor.size() >= 0x9000u) {
        return true;
    }
    for (const auto& Op : Baked.Ops) {
        if (Op.Kind != BakedOpKind::SetUniformBlock && Op.Kind != BakedOpKind::UniformWords &&
            Op.Kind != BakedOpKind::SetAttribBuffer) {
            return false;
        }
    }
    return true;
}

uint64_t ArchiveBaked(const BakedList& Baked, bool ExecutedAtOrigin, bool StillAtOrigin) {
    uint64_t EstBytes = sizeof(uint32_t) * 4u + Baked.Ops.size() * sizeof(BakedOp) +
                        Baked.WordPool.size() * sizeof(uint32_t) + Baked.DescPool.size();
    for (const auto& Cmd : Baked.CallPool) EstBytes += ArchiveDetail::EstimateCommandBytes(Cmd);
    const auto Kind = StillAtOrigin
                          ? ArchiveDetail::ArchiveKind::PinnedOrigin
                          : (ExecutedAtOrigin ? ArchiveDetail::ArchiveKind::Dynamic
                                              : (IsTransientOrSnapshot(Baked) ? ArchiveDetail::ArchiveKind::Transient
                                                                              : ArchiveDetail::ArchiveKind::Static));
    return ArchiveDetail::WritePayload(true, Kind, EstBytes, [&](std::FILE* File) {
        const uint32_t Sizes[4] = {uint32_t(Baked.Ops.size()), uint32_t(Baked.CallPool.size()),
                                   uint32_t(Baked.WordPool.size()), uint32_t(Baked.DescPool.size())};
        if (!ArchiveDetail::WritePod(File, Sizes) || !ArchiveDetail::WriteSpan(File, Baked.Ops) ||
            !ArchiveDetail::WriteSpan(File, Baked.WordPool) || !ArchiveDetail::WriteSpan(File, Baked.DescPool)) {
            return false;
        }
        for (const auto& Cmd : Baked.CallPool) {
            if (!ArchiveDetail::WritePackedCommand(File, Cmd)) return false;
        }
        return true;
    });
}

SharedBaked RestoreArchivedBaked(uint64_t Token) {
    return ArchiveDetail::ReadPayload(Token, true, [](std::FILE* File) -> SharedBaked {
        uint32_t Sizes[4]{};
        if (!ArchiveDetail::ReadPod(File, Sizes)) return nullptr;
        auto Out = std::make_shared<BakedList>();
        if (!ArchiveDetail::ReadVec(File, Sizes[0], Out->Ops) ||
            !ArchiveDetail::ReadVec(File, Sizes[2], Out->WordPool) ||
            !ArchiveDetail::ReadVec(File, Sizes[3], Out->DescPool)) {
            return nullptr;
        }
        Out->CallPool.resize(Sizes[1]);
        for (uint32_t I = 0u; I < Sizes[1]; ++I) {
            if (!ArchiveDetail::ReadPackedCommand(File, Out->CallPool[I])) return nullptr;
        }
        return Out;
    });
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail

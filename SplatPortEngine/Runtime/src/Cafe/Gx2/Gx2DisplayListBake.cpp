#include "Cafe/Gx2/Gx2DisplayListDetail.hpp"
#include "Utils.hpp"
#include "Utils/Binary.hpp"

#include <cstring>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

uint64_t HashCommands(const std::vector<RecordedCommand>& Commands) {
    uint64_t H = Utils::Fnv1a64Basis ^ (uint64_t(Commands.size()) * Utils::GoldenRatio64);
    auto Mix = [&](uint64_t V) { H = (H ^ V) * Utils::Fnv1a64Prime; };
    for (const RecordedCommand& C : Commands) {
        Mix(reinterpret_cast<uintptr_t>(C.Fn));
        Mix(reinterpret_cast<uintptr_t>(C.DescFn));
        Mix(Utils::HashBytes(C.R.data(), sizeof(C.R)));
        Mix(Utils::HashBytes(C.F.data(), sizeof(C.F)));
        if (!C.Words.empty()) Mix(Utils::HashBytes(C.Words.data(), C.Words.size() * sizeof(uint32_t)));
        if (!C.Descriptor.empty()) Mix(Utils::HashBytes(C.Descriptor.data(), C.Descriptor.size()));
    }
    return Utils::Avalanche64(H);
}

bool EqualCommands(const std::vector<RecordedCommand>& A, const std::vector<RecordedCommand>& B) {
    if (A.size() != B.size()) return false;
    for (size_t I = 0; I < A.size(); ++I) {
        const auto &X = A[I], &Y = B[I];
        if (X.Fn != Y.Fn || X.DescFn != Y.DescFn || X.R != Y.R ||
            std::memcmp(X.F.data(), Y.F.data(), sizeof(X.F)) != 0 || X.Words != Y.Words ||
            X.Descriptor != Y.Descriptor) {
            return false;
        }
    }
    return true;
}

uint64_t HashSnapshot(std::span<const uint8_t> Bytes) {
    return Bytes.empty() ? Utils::GoldenRatio64 : Utils::HashBytes(Bytes.data(), Bytes.size());
}

SharedBaked BakeCommandList(const std::vector<RecordedCommand>& Commands, const BakedHotCommands& Hot,
                            CommandFn DrawIndexed, CommandFn DrawIndexed2, CommandFn DrawEx) {
    auto Baked = std::make_shared<BakedList>();
    Baked->Ops.reserve(Commands.size());
    static constexpr std::array<double, 8> ZeroFloats{};
    for (const RecordedCommand& C : Commands) {
        BakedOp Op{};
        if (!C.Fn && !C.DescFn) {
            Op.Kind = BakedOpKind::UniformWords;
            Op.IsPixel = C.R[0] ? 1u : 0u;
            Op.Arg0 = C.R[1];
            Op.WordCount = static_cast<uint16_t>(C.Words.size());
            Op.Arg6 = static_cast<uint32_t>(Baked->WordPool.size());
            Baked->WordPool.insert(Baked->WordPool.end(), C.Words.begin(), C.Words.end());
        } else if (C.Fn && C.Fn == DrawIndexed) {
            Op.Kind = BakedOpKind::DrawIndexedEx;
            Op.Arg0 = C.R[0];
            Op.Arg1 = C.R[1];
            Op.Arg2 = C.R[2];
            Op.Arg3 = C.R[3];
            Op.Arg4 = C.R[4];
            Op.Arg5 = C.R[5];
        } else if (C.Fn && C.Fn == DrawIndexed2) {
            Op.Kind = BakedOpKind::DrawIndexedEx2;
            Op.Arg0 = C.R[0];
            Op.Arg1 = C.R[1];
            Op.Arg2 = C.R[2];
            Op.Arg3 = C.R[3];
            Op.Arg4 = C.R[4];
            Op.Arg5 = C.R[5];
            Op.Arg6 = C.R[6];
        } else if (C.Fn && C.Fn == DrawEx) {
            Op.Kind = BakedOpKind::DrawEx;
            Op.Arg0 = C.R[0];
            Op.Arg1 = C.R[1];
            Op.Arg2 = C.R[2];
            Op.Arg3 = C.R[3];
        } else if (C.Fn && C.Fn == Hot.SetAttribBuffer) {
            Op.Kind = BakedOpKind::SetAttribBuffer;
            Op.Arg0 = C.R[0];
            Op.Arg1 = C.R[1];
            Op.Arg2 = C.R[2];
            Op.Arg3 = C.R[3];
        } else if (C.Fn && (C.Fn == Hot.SetVsUbo || C.Fn == Hot.SetPsUbo)) {
            Op.Kind = BakedOpKind::SetUniformBlock;
            Op.IsPixel = (C.Fn == Hot.SetPsUbo) ? 1u : 0u;
            Op.Arg0 = C.R[0];
            Op.Arg1 = C.R[1];
            Op.Arg2 = C.R[2];
        } else if (C.Fn && (C.Fn == Hot.SetVs || C.Fn == Hot.SetPs)) {
            Op.Kind = BakedOpKind::SetShader;
            Op.IsPixel = (C.Fn == Hot.SetPs) ? 1u : 0u;
            Op.Arg0 = C.R[0];
        } else if (C.Fn && Hot.SetFetchShader && C.Fn == Hot.SetFetchShader) {
            Op.Kind = BakedOpKind::SetFetchShader;
            Op.Arg0 = C.R[0];
        } else if (C.Fn && (C.Fn == Hot.RegWrite || C.Fn == DisplayListRegWriteFn())) {
            Op.Kind = BakedOpKind::RegWrite;
            Op.Arg0 = C.R[0];
            Op.Arg1 = C.R[1];
        } else if (C.Fn && IsListCallFunction(C.Fn)) {
            Op.Kind = BakedOpKind::CallDisplayList;
            Op.Arg0 = C.R[0];
            Op.Arg1 = C.R[1];
        } else if (C.DescFn && (C.DescFn == Hot.SetPsSampler || C.DescFn == Hot.SetVsSampler) && C.R[1] < 18u &&
                   C.Descriptor.size() >= 12u) {
            const bool IsPs = (C.DescFn == Hot.SetPsSampler);
            Op.Kind = BakedOpKind::SetSampler;
            Op.IsPixel = IsPs ? 1u : 0u;
            Op.Arg0 = 0xF000u + ((IsPs ? 0u : 1u) * 18u + C.R[1]) * 3u;
            Op.Arg1 = ReadBeWord(C.Descriptor.data());
            Op.Arg2 = ReadBeWord(C.Descriptor.data() + 4u);
            Op.Arg3 = ReadBeWord(C.Descriptor.data() + 8u);
        } else if (C.DescFn && (C.DescFn == Hot.SetPsTex || C.DescFn == Hot.SetVsTex)) {
            Op.Kind = BakedOpKind::SetTexture;
            Op.IsPixel = (C.DescFn == Hot.SetPsTex) ? 1u : 0u;
            Op.Arg0 = C.R[0];
            Op.Arg1 = C.R[1];
            Op.Arg6 = static_cast<uint32_t>(Baked->DescPool.size());
            Baked->DescPool.insert(Baked->DescPool.end(), C.Descriptor.begin(), C.Descriptor.end());
        } else if (C.DescFn) {
            Op.Kind = BakedOpKind::Descriptor;
            Op.IsPixel = (std::memcmp(C.F.data(), ZeroFloats.data(), sizeof(C.F)) != 0) ? 1u : 0u;
            Op.Arg0 = static_cast<uint32_t>(Baked->CallPool.size());
            Baked->CallPool.push_back(C);
        } else {
            Op.Kind = BakedOpKind::Generic;
            Op.IsPixel = (std::memcmp(C.F.data(), ZeroFloats.data(), sizeof(C.F)) != 0) ? 1u : 0u;
            Op.Arg0 = static_cast<uint32_t>(Baked->CallPool.size());
            Baked->CallPool.push_back(C);
        }
        Baked->Ops.push_back(Op);
    }
    return Baked;
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail

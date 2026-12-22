#include "Cafe/Gx2/Gx2DisplayListArchiveDetail.hpp"
#include "Utils.hpp"
#include "Utils/Binary.hpp"

#include <cstring>

#if defined(SPLATPORT_HAVE_ZLIB)
#include <zlib.h>
#endif

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

#if defined(SPLATPORT_HAVE_ZLIB)
namespace BakedZlibDetail {

struct DeflateStream {
    z_stream Stream{};
    bool Ready{false};

    ~DeflateStream() {
        if (Ready) ::deflateEnd(&Stream);
    }

    bool Compress(const uint8_t* Src, size_t SrcSize, std::vector<uint8_t>& Dst) {
        if (!Ready) {
            // Reused stream with 32 KiB window and memLevel 6 keeps compression optimal without per-call allocs.
            if (::deflateInit2(&Stream, Z_BEST_SPEED, Z_DEFLATED, 15, 6, Z_DEFAULT_STRATEGY) != Z_OK) return false;
            Ready = true;
        } else if (::deflateReset(&Stream) != Z_OK) {
            return false;
        }
        const uLong Bound = ::deflateBound(&Stream, static_cast<uLong>(SrcSize));
        Dst.resize(Bound);
        Stream.next_in = const_cast<Bytef*>(Src);
        Stream.avail_in = static_cast<uInt>(SrcSize);
        Stream.next_out = Dst.data();
        Stream.avail_out = static_cast<uInt>(Bound);
        if (::deflate(&Stream, Z_FINISH) != Z_STREAM_END || Stream.total_out >= SrcSize) return false;
        Dst.resize(Stream.total_out);
        return true;
    }
};

struct InflateStream {
    z_stream Stream{};
    bool Ready{false};

    ~InflateStream() {
        if (Ready) ::inflateEnd(&Stream);
    }

    bool Decompress(const uint8_t* Src, size_t SrcSize, uint8_t* Dst, size_t DstSize) {
        if (!Ready) {
            if (::inflateInit(&Stream) != Z_OK) return false;
            Ready = true;
        } else if (::inflateReset(&Stream) != Z_OK) {
            return false;
        }
        Stream.next_in = const_cast<Bytef*>(Src);
        Stream.avail_in = static_cast<uInt>(SrcSize);
        Stream.next_out = Dst;
        Stream.avail_out = static_cast<uInt>(DstSize);
        return ::inflate(&Stream, Z_FINISH) == Z_STREAM_END && Stream.total_out == DstSize;
    }
};

} // namespace BakedZlibDetail
#endif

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

static void AppendPackedBakedOp(std::vector<uint8_t>& Buf, const BakedOp& Op) {
    const uint32_t Args[7] = {Op.Arg0, Op.Arg1, Op.Arg2, Op.Arg3, Op.Arg4, Op.Arg5, Op.Arg6};
    uint8_t Mask = Op.WordCount ? 0x80u : 0u;
    for (unsigned I = 0u; I < 7u; ++I) {
        if (Args[I] != 0u) Mask |= static_cast<uint8_t>(1u << I);
    }
    const uint8_t Header[3] = {static_cast<uint8_t>(Op.Kind), Op.IsPixel, Mask};
    ArchiveDetail::AppendPod(Buf, Header, sizeof(Header));
    if (Mask & 0x80u) ArchiveDetail::AppendValue(Buf, Op.WordCount);
    for (unsigned I = 0u; I < 7u; ++I) {
        if (Mask & (1u << I)) ArchiveDetail::AppendValue(Buf, Args[I]);
    }
}

static bool ReadPackedBakedOp(const uint8_t*& Ptr, const uint8_t* End, BakedOp& Op) {
    uint8_t Header[3]{};
    if (!ArchiveDetail::ReadFromBuf(Ptr, End, Header, sizeof(Header))) return false;
    Op = {};
    Op.Kind = static_cast<BakedOpKind>(Header[0]);
    Op.IsPixel = Header[1];
    const uint8_t Mask = Header[2];
    if ((Mask & 0x80u) && !ArchiveDetail::ReadValue(Ptr, End, Op.WordCount)) return false;
    uint32_t* Args[7] = {&Op.Arg0, &Op.Arg1, &Op.Arg2, &Op.Arg3, &Op.Arg4, &Op.Arg5, &Op.Arg6};
    for (unsigned I = 0u; I < 7u; ++I) {
        if ((Mask & (1u << I)) && !ArchiveDetail::ReadValue(Ptr, End, *Args[I])) return false;
    }
    return true;
}

static void SerializeBakedList(const BakedList& Baked, std::vector<uint8_t>& Out) {
    Out.clear();
    const uint32_t Sizes[4] = {uint32_t(Baked.Ops.size()), uint32_t(Baked.CallPool.size()),
                               uint32_t(Baked.WordPool.size()), uint32_t(Baked.DescPool.size())};
    ArchiveDetail::AppendPod(Out, Sizes, sizeof(Sizes));
    for (const auto& Op : Baked.Ops) AppendPackedBakedOp(Out, Op);
    ArchiveDetail::AppendPod(Out, Baked.WordPool.data(), Baked.WordPool.size() * sizeof(uint32_t));
    ArchiveDetail::AppendPod(Out, Baked.DescPool.data(), Baked.DescPool.size());
    for (const auto& Cmd : Baked.CallPool) ArchiveDetail::AppendPackedCommand(Out, Cmd);
}

static bool DeserializeBakedList(const uint8_t* Ptr, size_t Bytes, BakedList& Out) {
    const uint8_t* const End = Ptr + Bytes;
    uint32_t Sizes[4]{};
    if (!ArchiveDetail::ReadFromBuf(Ptr, End, Sizes, sizeof(Sizes))) return false;
    Out.Ops.resize(Sizes[0]);
    for (uint32_t I = 0u; I < Sizes[0]; ++I) {
        if (!ReadPackedBakedOp(Ptr, End, Out.Ops[I])) return false;
    }
    if (size_t(End - Ptr) < size_t(Sizes[2]) * sizeof(uint32_t)) return false;
    Out.WordPool.resize(Sizes[2]);
    if (Sizes[2] && !ArchiveDetail::ReadFromBuf(Ptr, End, Out.WordPool.data(), size_t(Sizes[2]) * sizeof(uint32_t))) {
        return false;
    }
    if (size_t(End - Ptr) < Sizes[3]) return false;
    Out.DescPool.resize(Sizes[3]);
    if (Sizes[3] && !ArchiveDetail::ReadFromBuf(Ptr, End, Out.DescPool.data(), Sizes[3])) return false;
    Out.CallPool.resize(Sizes[1]);
    for (uint32_t I = 0u; I < Sizes[1]; ++I) {
        if (!ArchiveDetail::ReadPackedCommand(Ptr, End, Out.CallPool[I])) return false;
    }
    return Ptr == End;
}

static bool ReadBakedRawFromFile(std::FILE* File, std::vector<uint8_t>& RawOut, std::vector<uint8_t>& CompScratch,
                                 const char** OutReason = nullptr) {
    uint32_t Header[2]{};
    if (!ArchiveDetail::ReadPod(File, Header)) {
        if (OutReason) *OutReason = "read_hdr_fail";
        return false;
    }
    const uint32_t RawSize = Header[0], CompSize = Header[1];
    if (CompSize == 0u) {
        if (!ArchiveDetail::ReadVec(File, RawSize, RawOut)) {
            if (OutReason) *OutReason = "read_body_fail";
            return false;
        }
        return true;
    }
#if defined(SPLATPORT_HAVE_ZLIB)
    if (!ArchiveDetail::ReadVec(File, CompSize, CompScratch)) {
        if (OutReason) *OutReason = "read_body_fail";
        return false;
    }
    RawOut.resize(RawSize);
    static thread_local BakedZlibDetail::InflateStream Inflater;
    if (!Inflater.Decompress(CompScratch.data(), CompSize, RawOut.data(), RawSize)) {
        if (OutReason) *OutReason = "inflate_fail";
        return false;
    }
    return true;
#else
    if (OutReason) *OutReason = "no_zlib";
    return false;
#endif
}

uint64_t ArchiveBaked(const BakedList& Baked, bool ExecutedAtOrigin, bool StillAtOrigin, bool StagingOrigin) {
    static thread_local std::vector<uint8_t> RawBuf;
    static thread_local std::vector<uint8_t> CompBuf;
    static thread_local std::vector<uint8_t> CheckRawBuf;
    static thread_local std::vector<uint8_t> CheckCompBuf;

    SerializeBakedList(Baked, RawBuf);
    const auto Kind = StillAtOrigin ? ArchiveDetail::ArchiveKind::PinnedOrigin
                                    : (ExecutedAtOrigin ? ArchiveDetail::ArchiveKind::Dynamic
                                                        : (IsTransientOrSnapshot(Baked)
                                                               ? ArchiveDetail::ArchiveKind::Transient
                                                               : (StagingOrigin ? ArchiveDetail::ArchiveKind::Staging
                                                                                : ArchiveDetail::ArchiveKind::Static)));
    const bool EnableDedup = Kind == ArchiveDetail::ArchiveKind::Static ||
                             Kind == ArchiveDetail::ArchiveKind::PinnedOrigin ||
                             Kind == ArchiveDetail::ArchiveKind::Staging;

    bool UseComp = false;
#if defined(SPLATPORT_HAVE_ZLIB)
    if (EnableDedup && RawBuf.size() >= 512u && RawBuf.size() <= static_cast<size_t>(UINT32_MAX)) {
        static thread_local BakedZlibDetail::DeflateStream Deflater;
        UseComp = Deflater.Compress(RawBuf.data(), RawBuf.size(), CompBuf);
    }
#endif
    const std::vector<uint8_t>& Payload = UseComp ? CompBuf : RawBuf;
    const uint32_t Header[2] = {static_cast<uint32_t>(RawBuf.size()),
                                UseComp ? static_cast<uint32_t>(CompBuf.size()) : 0u};
    const uint64_t EstBytes = sizeof(Header) + Payload.size();
    const uint64_t ContentHash = EnableDedup ? Utils::HashBytes(RawBuf.data(), RawBuf.size()) : 0ull;

    const uint64_t Token = ArchiveDetail::WritePayloadDedup(
        true, Kind, EstBytes, EnableDedup, ContentHash,
        [&](std::FILE* File) {
            return ReadBakedRawFromFile(File, CheckRawBuf, CheckCompBuf) && CheckRawBuf.size() == RawBuf.size() &&
                   std::memcmp(CheckRawBuf.data(), RawBuf.data(), RawBuf.size()) == 0;
        },
        [&](std::FILE* File) {
            return ArchiveDetail::WritePod(File, Header) && ArchiveDetail::WriteSpan(File, Payload);
        });

    if (RawBuf.capacity() > (1u << 20)) std::vector<uint8_t>{}.swap(RawBuf);
    if (CompBuf.capacity() > (1u << 20)) std::vector<uint8_t>{}.swap(CompBuf);
    if (CheckRawBuf.capacity() > (1u << 20)) std::vector<uint8_t>{}.swap(CheckRawBuf);
    if (CheckCompBuf.capacity() > (1u << 20)) std::vector<uint8_t>{}.swap(CheckCompBuf);
    return Token;
}

SharedBaked RestoreArchivedBaked(uint64_t Token, const char** OutReason) {
    return ArchiveDetail::ReadPayload(
        Token, true,
        [](std::FILE* File, const char** Reason) -> SharedBaked {
            static thread_local std::vector<uint8_t> Raw;
            static thread_local std::vector<uint8_t> Comp;
            if (!ReadBakedRawFromFile(File, Raw, Comp, Reason)) return nullptr;
            auto Out = std::make_shared<BakedList>();
            const bool Ok = DeserializeBakedList(Raw.data(), Raw.size(), *Out);
            if (!Ok && Reason) *Reason = "deserialize_fail";
            if (Raw.capacity() > (1u << 20)) std::vector<uint8_t>{}.swap(Raw);
            if (Comp.capacity() > (1u << 20)) std::vector<uint8_t>{}.swap(Comp);
            return Ok ? Out : nullptr;
        },
        OutReason);
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail

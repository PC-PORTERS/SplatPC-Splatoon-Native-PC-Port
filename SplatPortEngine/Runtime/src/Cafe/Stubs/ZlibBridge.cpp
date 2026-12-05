#include "Addresses/StubsAddrs.hpp"
#include "Cafe/Stubs.hpp"
#include "Core/MemoryAccess.hpp"
#include "Core/OsCommon.hpp"

#if defined(SPLATPORT_HAVE_ZLIB)
#include <zlib.h>
#endif

#include <memory>
#include <mutex>
#include <unordered_map>

namespace SplatPortEngine::Runtime::Cafe {

#if defined(SPLATPORT_HAVE_ZLIB)
// Guest z_stream offsets (zlib 1.2.5, 32-bit big-endian).
static constexpr uint32_t ZStreamNextIn = 0x00u;
static constexpr uint32_t ZStreamAvailIn = 0x04u;
static constexpr uint32_t ZStreamTotalIn = 0x08u;
static constexpr uint32_t ZStreamNextOut = 0x0Cu;
static constexpr uint32_t ZStreamAvailOut = 0x10u;
static constexpr uint32_t ZStreamTotalOut = 0x14u;
static constexpr uint32_t ZStreamMsg = 0x18u;
static constexpr uint32_t ZStreamState = 0x1Cu;
static constexpr uint32_t ZStreamDataType = 0x2Cu;
static constexpr uint32_t ZStreamAdler = 0x30u;

struct ZlibStream {
    z_stream Stream{};
    bool Deflating{false};

    ~ZlibStream() {
        if (Stream.state) {
            if (Deflating)
                ::deflateEnd(&Stream);
            else
                ::inflateEnd(&Stream);
        }
    }
};

struct ZlibStreamKey {
    const uint8_t* Mem{nullptr};
    uint32_t Address{0};
    bool operator==(const ZlibStreamKey&) const = default;
};

struct ZlibStreamKeyHash {
    size_t operator()(const ZlibStreamKey& Key) const {
        return std::hash<const void*>{}(Key.Mem) ^ (size_t(Key.Address) << 1);
    }
};

static std::mutex ZlibMutex;
static std::unordered_map<ZlibStreamKey, std::unique_ptr<ZlibStream>, ZlibStreamKeyHash> ZlibStreams;

static ZlibStream* FindStream(const uint8_t* Mem, uint32_t Strm) {
    const auto It = ZlibStreams.find({Mem, Strm});
    return It == ZlibStreams.end() ? nullptr : It->second.get();
}

static bool LoadGuestStream(CPUState* Cpu, uint32_t Strm, z_stream& Stream) {
    if (!MemoryAccessible(Cpu->mem, Strm, ZlibGuestStreamSize)) return false;

    const uint32_t In = Read32(Cpu->mem, Strm + ZStreamNextIn);
    const uint32_t AvailIn = Read32(Cpu->mem, Strm + ZStreamAvailIn);
    const uint32_t Out = Read32(Cpu->mem, Strm + ZStreamNextOut);
    const uint32_t AvailOut = Read32(Cpu->mem, Strm + ZStreamAvailOut);

    if ((AvailIn && (!In || !MemoryAccessible(Cpu->mem, In, AvailIn))) ||
        (AvailOut && (!Out || !MemoryAccessible(Cpu->mem, Out, AvailOut)))) {
        return false;
    }

    Stream.next_in = In ? Cpu->mem + In : Z_NULL;
    Stream.avail_in = AvailIn;
    Stream.next_out = Out ? Cpu->mem + Out : Z_NULL;
    Stream.avail_out = AvailOut;
    Stream.total_in = Read32(Cpu->mem, Strm + ZStreamTotalIn);
    Stream.total_out = Read32(Cpu->mem, Strm + ZStreamTotalOut);
    return true;
}

static void StoreGuestStream(CPUState* Cpu, uint32_t Strm, const z_stream& Stream, bool Open) {
    Write32(Cpu->mem, Strm + ZStreamNextIn, Stream.next_in ? static_cast<uint32_t>(Stream.next_in - Cpu->mem) : 0u);
    Write32(Cpu->mem, Strm + ZStreamAvailIn, Stream.avail_in);
    Write32(Cpu->mem, Strm + ZStreamTotalIn, static_cast<uint32_t>(Stream.total_in));
    Write32(Cpu->mem, Strm + ZStreamNextOut, Stream.next_out ? static_cast<uint32_t>(Stream.next_out - Cpu->mem) : 0u);
    Write32(Cpu->mem, Strm + ZStreamAvailOut, Stream.avail_out);
    Write32(Cpu->mem, Strm + ZStreamTotalOut, static_cast<uint32_t>(Stream.total_out));
    Write32(Cpu->mem, Strm + ZStreamMsg, 0u);
    Write32(Cpu->mem, Strm + ZStreamState, Open ? Strm : 0u);
    Write32(Cpu->mem, Strm + ZStreamDataType, static_cast<uint32_t>(Stream.data_type));
    Write32(Cpu->mem, Strm + ZStreamAdler, static_cast<uint32_t>(Stream.adler));
}

template <typename InitFn>
static void OpenZlibStream(CPUState* Cpu, uint32_t Strm, uint32_t StreamSize, bool Deflating, InitFn Init) {
    std::lock_guard Lock(ZlibMutex);
    if (StreamSize != ZlibGuestStreamSize) {
        Ret(Cpu) = static_cast<uint32_t>(Z_VERSION_ERROR);
        return;
    }

    auto Entry = std::make_unique<ZlibStream>();
    Entry->Deflating = Deflating;
    if (!LoadGuestStream(Cpu, Strm, Entry->Stream)) {
        Ret(Cpu) = static_cast<uint32_t>(Z_STREAM_ERROR);
        return;
    }

    const int Result = Init(Entry->Stream);
    if (Result != Z_OK) {
        Ret(Cpu) = static_cast<uint32_t>(Result);
        return;
    }

    StoreGuestStream(Cpu, Strm, Entry->Stream, true);
    ZlibStreams[{Cpu->mem, Strm}] = std::move(Entry);
    Ret(Cpu) = static_cast<uint32_t>(Z_OK);
}

template <typename StepFn> static void StepZlibStream(CPUState* Cpu, uint32_t Strm, bool Deflating, StepFn Step) {
    std::lock_guard Lock(ZlibMutex);
    ZlibStream* Entry = FindStream(Cpu->mem, Strm);
    if (!Entry || Entry->Deflating != Deflating || !LoadGuestStream(Cpu, Strm, Entry->Stream)) {
        Ret(Cpu) = static_cast<uint32_t>(Z_STREAM_ERROR);
        return;
    }

    const int Result = Step(Entry->Stream);
    StoreGuestStream(Cpu, Strm, Entry->Stream, true);
    Ret(Cpu) = static_cast<uint32_t>(Result);
}

static void CloseZlibStream(CPUState* Cpu, uint32_t Strm, bool Deflating) {
    std::lock_guard Lock(ZlibMutex);
    ZlibStream* Entry = FindStream(Cpu->mem, Strm);
    if (!Entry || Entry->Deflating != Deflating) {
        Ret(Cpu) = static_cast<uint32_t>(Z_STREAM_ERROR);
        return;
    }

    const int Result = Deflating ? ::deflateEnd(&Entry->Stream) : ::inflateEnd(&Entry->Stream);
    if (MemoryAccessible(Cpu->mem, Strm, ZlibGuestStreamSize)) Write32(Cpu->mem, Strm + ZStreamState, 0u);
    ZlibStreams.erase({Cpu->mem, Strm});
    Ret(Cpu) = static_cast<uint32_t>(Result);
}

void ZlibInflateInit2(CPUState* Cpu) {
    const int Bits = static_cast<int>(Arg(Cpu, 1));
    OpenZlibStream(Cpu, Arg(Cpu, 0), Arg(Cpu, 3), false, [Bits](z_stream& Z) { return ::inflateInit2(&Z, Bits); });
}

void ZlibInflateInit(CPUState* Cpu) {
    OpenZlibStream(Cpu, Arg(Cpu, 0), Arg(Cpu, 2), false, [](z_stream& Z) { return ::inflateInit(&Z); });
}

void ZlibInflate(CPUState* Cpu) {
    const int Flush = static_cast<int>(Arg(Cpu, 1));
    StepZlibStream(Cpu, Arg(Cpu, 0), false, [Flush](z_stream& Z) { return ::inflate(&Z, Flush); });
}

void ZlibInflateEnd(CPUState* Cpu) {
    CloseZlibStream(Cpu, Arg(Cpu, 0), false);
}

void ZlibDeflateInit2(CPUState* Cpu) {
    const int Level = static_cast<int>(Arg(Cpu, 1));
    const int Method = static_cast<int>(Arg(Cpu, 2));
    const int Bits = static_cast<int>(Arg(Cpu, 3));
    const int MemLevel = static_cast<int>(Arg(Cpu, 4));
    const int Strategy = static_cast<int>(Arg(Cpu, 5));
    OpenZlibStream(Cpu, Arg(Cpu, 0), Arg(Cpu, 7), true,
                   [=](z_stream& Z) { return ::deflateInit2(&Z, Level, Method, Bits, MemLevel, Strategy); });
}

void ZlibDeflate(CPUState* Cpu) {
    const int Flush = static_cast<int>(Arg(Cpu, 1));
    StepZlibStream(Cpu, Arg(Cpu, 0), true, [Flush](z_stream& Z) { return ::deflate(&Z, Flush); });
}

void ZlibDeflateEnd(CPUState* Cpu) {
    CloseZlibStream(Cpu, Arg(Cpu, 0), true);
}

void ZlibDeflateBound(CPUState* Cpu) {
    std::lock_guard Lock(ZlibMutex);
    ZlibStream* Entry = FindStream(Cpu->mem, Arg(Cpu, 0));
    Ret(Cpu) = static_cast<uint32_t>(Entry && Entry->Deflating ? ::deflateBound(&Entry->Stream, Arg(Cpu, 1))
                                                               : ::compressBound(Arg(Cpu, 1)));
}

size_t ZlibOpenStreams() {
    std::lock_guard Lock(ZlibMutex);
    return ZlibStreams.size();
}
#else
static void ZlibUnsupported(CPUState* Cpu) {
    Ret(Cpu) = static_cast<uint32_t>(-2);
}
void ZlibInflateInit2(CPUState* Cpu) {
    ZlibUnsupported(Cpu);
}
void ZlibInflateInit(CPUState* Cpu) {
    ZlibUnsupported(Cpu);
}
void ZlibInflate(CPUState* Cpu) {
    ZlibUnsupported(Cpu);
}
void ZlibInflateEnd(CPUState* Cpu) {
    ZlibUnsupported(Cpu);
}
void ZlibDeflateInit2(CPUState* Cpu) {
    ZlibUnsupported(Cpu);
}
void ZlibDeflate(CPUState* Cpu) {
    ZlibUnsupported(Cpu);
}
void ZlibDeflateEnd(CPUState* Cpu) {
    ZlibUnsupported(Cpu);
}
void ZlibDeflateBound(CPUState* Cpu) {
    Ret(Cpu) = 0u;
}
size_t ZlibOpenStreams() {
    return 0u;
}
#endif

} // namespace SplatPortEngine::Runtime::Cafe

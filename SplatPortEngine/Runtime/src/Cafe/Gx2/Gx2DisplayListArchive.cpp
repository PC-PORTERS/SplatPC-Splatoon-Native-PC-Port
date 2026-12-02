#include "Cafe/Gx2/Gx2DisplayListDetail.hpp"
#include "Utils.hpp"

#include <array>
#include <cstdio>
#include <memory>
#include <mutex>

namespace SplatPortEngine::Runtime::Cafe::Gx2Detail {

namespace ArchiveDetail {

struct FileDeleter {
    void operator()(std::FILE* File) const {
        if (File) std::fclose(File);
    }
};

struct CommandHeader {
    CommandFn Fn;
    DescriptorFn DescFn;
    std::array<uint32_t, 8> R;
    std::array<double, 8> F;
    uint32_t WordCount;
    uint32_t DescBytes;
};

std::mutex Mutex;
std::unique_ptr<std::FILE, FileDeleter> File;
std::array<char, 1u << 20> IoBuffer{};
uint64_t EndOffset{0};
bool AtEnd{true};

bool Seek(uint64_t Offset) {
#if defined(_WIN32)
    return ::_fseeki64(File.get(), static_cast<long long>(Offset), SEEK_SET) == 0;
#else
    return ::fseeko(File.get(), static_cast<off_t>(Offset), SEEK_SET) == 0;
#endif
}

bool EnsureOpenLocked() {
    if (File) return true;
    File.reset(std::tmpfile());
    if (!File) return false;
    std::setvbuf(File.get(), IoBuffer.data(), _IOFBF, IoBuffer.size());
    EndOffset = 0;
    AtEnd = true;
    return true;
}

template <typename T> bool WritePod(const T& Value) {
    return std::fwrite(&Value, sizeof(T), 1u, File.get()) == 1u;
}

template <typename T> bool ReadPod(T& Out) {
    return std::fread(&Out, sizeof(T), 1u, File.get()) == 1u;
}

} // namespace ArchiveDetail

uint64_t NotArchivedOffset() {
    return UINT64_MAX;
}

uint64_t ArchiveCommands(const std::vector<RecordedCommand>& Commands) {
    std::lock_guard Guard(ArchiveDetail::Mutex);
    if (!ArchiveDetail::EnsureOpenLocked()) return NotArchivedOffset();
    if (!ArchiveDetail::AtEnd && !ArchiveDetail::Seek(ArchiveDetail::EndOffset)) return NotArchivedOffset();

    const uint64_t Start = ArchiveDetail::EndOffset;
    const uint32_t Count = static_cast<uint32_t>(Commands.size());
    uint64_t BytesWritten = sizeof(Count);
    bool Ok = ArchiveDetail::WritePod(Count);

    for (const auto& Cmd : Commands) {
        if (!Ok) break;
        const ArchiveDetail::CommandHeader Hdr{
            Cmd.Fn,
            Cmd.DescFn,
            Cmd.R,
            Cmd.F,
            static_cast<uint32_t>(Cmd.Words.size()),
            static_cast<uint32_t>(Cmd.Descriptor.size()),
        };
        Ok = ArchiveDetail::WritePod(Hdr);
        BytesWritten += sizeof(Hdr);
        if (Ok && !Cmd.Words.empty()) {
            const size_t Bytes = Cmd.Words.size() * sizeof(uint32_t);
            Ok = std::fwrite(Cmd.Words.data(), 1u, Bytes, ArchiveDetail::File.get()) == Bytes;
            BytesWritten += Bytes;
        }
        if (Ok && !Cmd.Descriptor.empty()) {
            const size_t Bytes = Cmd.Descriptor.size();
            Ok = std::fwrite(Cmd.Descriptor.data(), 1u, Bytes, ArchiveDetail::File.get()) == Bytes;
            BytesWritten += Bytes;
        }
    }

    if (!Ok) {
        std::clearerr(ArchiveDetail::File.get());
        ArchiveDetail::AtEnd = false;
        return NotArchivedOffset();
    }
    ArchiveDetail::EndOffset = Start + BytesWritten;
    ArchiveDetail::AtEnd = true;
    return Start;
}

SharedCommands RestoreArchivedCommands(uint64_t Offset) {
    if (Offset == NotArchivedOffset()) return nullptr;
    std::lock_guard Guard(ArchiveDetail::Mutex);
    if (!ArchiveDetail::File) return nullptr;
    if (std::fflush(ArchiveDetail::File.get()) != 0 || !ArchiveDetail::Seek(Offset)) return nullptr;
    ArchiveDetail::AtEnd = false;

    uint32_t Count = 0;
    if (!ArchiveDetail::ReadPod(Count)) return nullptr;
    auto Out = std::make_shared<std::vector<RecordedCommand>>();
    Out->reserve(Count);

    for (uint32_t I = 0; I < Count; ++I) {
        ArchiveDetail::CommandHeader Hdr{};
        if (!ArchiveDetail::ReadPod(Hdr)) return nullptr;
        RecordedCommand Cmd;
        Cmd.Fn = Hdr.Fn;
        Cmd.DescFn = Hdr.DescFn;
        Cmd.R = Hdr.R;
        Cmd.F = Hdr.F;
        if (Hdr.WordCount) {
            Cmd.Words.resize(Hdr.WordCount);
            const size_t Bytes = size_t(Hdr.WordCount) * sizeof(uint32_t);
            if (std::fread(Cmd.Words.data(), 1u, Bytes, ArchiveDetail::File.get()) != Bytes) return nullptr;
        }
        if (Hdr.DescBytes) {
            Cmd.Descriptor.resize(Hdr.DescBytes);
            if (std::fread(Cmd.Descriptor.data(), 1u, Hdr.DescBytes, ArchiveDetail::File.get()) != Hdr.DescBytes)
                return nullptr;
        }
        Out->push_back(std::move(Cmd));
    }
    return Out;
}

} // namespace SplatPortEngine::Runtime::Cafe::Gx2Detail

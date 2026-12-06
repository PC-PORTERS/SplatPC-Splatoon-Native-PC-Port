#include "CollectorDetail.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

namespace SplatPortEngine::Tools::CachePrepare {

namespace Fs = std::filesystem;

bool AotCollector::WriteOutputs(const Fs::path& TranslatedDir) const {
    std::error_code Error;
    Fs::create_directories(TranslatedDir, Error);
    if (Error) return false;

    std::vector<std::pair<uint64_t, uint32_t>> Sorted(KeyToBody.begin(), KeyToBody.end());
    std::sort(Sorted.begin(), Sorted.end(), [](const auto& A, const auto& B) { return A.first < B.first; });

    std::atomic<size_t> Next{0u};
    std::atomic<size_t> Written{0u};
    std::atomic<bool> TlOk{true};
    const unsigned Workers = std::clamp(std::thread::hardware_concurrency(), 2u, 8u);
    std::vector<std::thread> Pool;
    {
        ProgressReporter Progress("Writing .tl cache", Written, Sorted.size());
        for (unsigned W = 0u; W < Workers; ++W) {
            Pool.emplace_back([&] {
                std::vector<uint8_t> Blob;
                char Name[64];
                for (size_t I = 0u; (I = Next.fetch_add(1u, std::memory_order_relaxed)) < Sorted.size();) {
                    const uint64_t Key = Sorted[I].first;
                    const auto& Body = Bodies[Sorted[I].second];
                    std::snprintf(Name, sizeof(Name), "%s%016llx.tl", CachePrefix,
                                  static_cast<unsigned long long>(Key));
                    const Fs::path P = TranslatedDir / Name;
                    std::error_code LocalErr;
                    if (Fs::exists(P, LocalErr) && !LocalErr && Fs::file_size(P, LocalErr) == Body.size() &&
                        !LocalErr) {
                        Written.fetch_add(1u, std::memory_order_relaxed);
                        continue;
                    }
                    Blob = Body;
                    if (Blob.size() >= 16u) std::memcpy(Blob.data() + 8u, &Key, 8u);
                    if (!WriteFileAtomic(P, Blob.data(), Blob.size())) TlOk.store(false);
                    Written.fetch_add(1u, std::memory_order_relaxed);
                }
            });
        }
        for (auto& T : Pool) T.join();
        Progress.Stop();
    }
    if (!TlOk.load()) return false;

    const Fs::path PackPath = TranslatedDir / (std::string(CachePrefix) + "pack.bin");
    const Fs::path PackTmp = PackPath.string() + ".tmp";
    {
        std::FILE* File = std::fopen(PackTmp.string().c_str(), "wb");
        if (!File) return false;
        std::setvbuf(File, nullptr, _IOFBF, 8u << 20);
        const uint32_t Hdr[4] = {TranslationPackMagic, TranslationPackVersion, static_cast<uint32_t>(Sorted.size()),
                                 static_cast<uint32_t>(Bodies.size())};
        bool Ok = std::fwrite(Hdr, 4u, 4u, File) == 4u;
        for (const auto& [Key, BodyId] : Sorted) {
            Ok = Ok && std::fwrite(&Key, 8u, 1u, File) == 1u && std::fwrite(&BodyId, 4u, 1u, File) == 1u;
        }
        for (const auto& Body : Bodies) {
            const uint32_t Sz = static_cast<uint32_t>(Body.size());
            Ok = Ok && std::fwrite(&Sz, 4u, 1u, File) == 1u;
        }
        for (const auto& Body : Bodies) Ok = Ok && std::fwrite(Body.data(), 1u, Body.size(), File) == Body.size();
        Ok = (std::fclose(File) == 0) && Ok;
        if (Ok) Fs::rename(PackTmp, PackPath, Error);
        if (!Ok || Error) {
            Fs::remove(PackTmp, Error);
            return false;
        }
    }

    const Fs::path WarmPath = TranslatedDir / (std::string(CachePrefix) + "warm.bin");
    const Fs::path WarmTmp = WarmPath.string() + ".tmp";
    {
        std::FILE* File = std::fopen(WarmTmp.string().c_str(), "wb");
        if (!File) return false;
        const uint32_t Hdr[2] = {WarmMagic, WarmVersion};
        bool Ok = std::fwrite(Hdr, 4u, 2u, File) == 2u;
        auto WriteRec = [&](uint32_t Tag, const void* Data, uint32_t Bytes) {
            Ok = Ok && std::fwrite(&Tag, 4u, 1u, File) == 1u && std::fwrite(&Bytes, 4u, 1u, File) == 1u &&
                 std::fwrite(Data, 1u, Bytes, File) == Bytes;
        };
        for (const auto& [Base, Reads] : Masks) {
            WarmMasksRecord M{Base, Reads};
            WriteRec(static_cast<uint32_t>(WarmTag::Masks), &M, sizeof(M));
        }
        for (const auto& Wp : WarmPrograms) WriteRec(static_cast<uint32_t>(WarmTag::Program), &Wp, sizeof(Wp));
        Ok = (std::fclose(File) == 0) && Ok;
        if (Ok) Fs::rename(WarmTmp, WarmPath, Error);
        if (!Ok || Error) {
            Fs::remove(WarmTmp, Error);
            return false;
        }
    }
    return true;
}

void HarvestExistingCache(const Fs::path& TranslatedDir, AotCollector& Collector) {
    if (!Fs::exists(TranslatedDir)) return;
    auto ReadPack = [&](const Fs::path& PackPath, bool IsV2) {
        std::vector<uint8_t> Bytes;
        if (!ReadFileBytes(PackPath, Bytes) || Bytes.size() < 16u) return;
        const uint32_t Magic = ReadU32Le(Bytes.data());
        const uint32_t Ver = ReadU32Le(Bytes.data() + 4u);
        const uint32_t Keys = ReadU32Le(Bytes.data() + 8u);
        const uint32_t Bodies = ReadU32Le(Bytes.data() + 12u);
        if (Magic != TranslationPackMagic || Ver != 2u) return;
        size_t Pos = 16u;
        if (Pos + size_t(Keys) * 12u + size_t(Bodies) * 4u > Bytes.size()) return;
        std::vector<std::vector<uint64_t>> Users(Bodies);
        for (uint32_t I = 0u; I < Keys; ++I) {
            uint64_t K = 0u;
            std::memcpy(&K, Bytes.data() + Pos, 8u);
            const uint32_t B = ReadU32Le(Bytes.data() + Pos + 8u);
            Pos += 12u;
            if (B < Bodies) Users[B].push_back(K);
        }
        std::vector<uint32_t> Sizes(Bodies);
        for (uint32_t B = 0u; B < Bodies; ++B) {
            Sizes[B] = ReadU32Le(Bytes.data() + Pos);
            Pos += 4u;
        }
        for (uint32_t B = 0u; B < Bodies; ++B) {
            if (Pos + Sizes[B] > Bytes.size()) break;
            const auto Blob = std::span<const uint8_t>(Bytes.data() + Pos, Sizes[B]);
            Pos += Sizes[B];
            if (IsV2) {
                for (uint64_t K : Users[B]) Collector.ImportExistingV2Blob(K, Blob, 0u, 0u, false);
            } else {
                Collector.ImportV1GlslForSpirv(Blob);
            }
        }
    };

    const Fs::path WarmPath = TranslatedDir / (std::string(CachePrefix) + "warm.bin");
    std::unordered_map<uint64_t, std::pair<uint32_t, uint32_t>> ExistingWarm;
    if (std::FILE* Wf = std::fopen(WarmPath.string().c_str(), "rb")) {
        uint32_t Hdr[2]{};
        if (std::fread(Hdr, 4u, 2u, Wf) == 2u && Hdr[0] == WarmMagic && Hdr[1] == WarmVersion) {
            for (uint32_t Rec[2]; std::fread(Rec, 4u, 2u, Wf) == 2u;) {
                if (Rec[1] > (1u << 20)) break;
                std::vector<uint8_t> D(Rec[1]);
                if (std::fread(D.data(), 1u, D.size(), Wf) != D.size()) break;
                if (Rec[0] == static_cast<uint32_t>(WarmTag::Program) && Rec[1] == sizeof(WarmProgramRecord)) {
                    WarmProgramRecord P{};
                    std::memcpy(&P, D.data(), sizeof(P));
                    ExistingWarm.try_emplace(P.Key, std::make_pair(P.Rect, P.Points));
                } else if (Rec[0] == static_cast<uint32_t>(WarmTag::Masks) && Rec[1] == sizeof(WarmMasksRecord)) {
                    WarmMasksRecord M{};
                    std::memcpy(&M, D.data(), sizeof(M));
                    Collector.AddMask(M.Base, M.Reads);
                }
            }
        }
        std::fclose(Wf);
    }

    ReadPack(TranslatedDir / (std::string(CachePrefix) + "pack.bin"), true);
    ReadPack(TranslatedDir / "v1_c1_pack.bin", false);

    std::error_code Error;
    for (Fs::directory_iterator It(TranslatedDir, Error), End; !Error && It != End; It.increment(Error)) {
        const auto& Path = It->path();
        if (Path.extension() != ".tl") continue;
        const std::string Name = Path.filename().string();
        if (Name.starts_with(CachePrefix) && Name.size() == std::strlen(CachePrefix) + 19u) {
            const uint64_t K = std::strtoull(Name.substr(std::strlen(CachePrefix), 16u).c_str(), nullptr, 16);
            if (Collector.KeyToBody.count(K) != 0u) continue;
            std::vector<uint8_t> Blob;
            if (!ReadFileBytes(Path, Blob)) continue;
            const auto Wit = ExistingWarm.find(K);
            Collector.ImportExistingV2Blob(K, Blob, Wit != ExistingWarm.end() ? Wit->second.first : 0u,
                                           Wit != ExistingWarm.end() ? Wit->second.second : 0u,
                                           Wit != ExistingWarm.end());
        }
    }
}

} // namespace SplatPortEngine::Tools::CachePrepare

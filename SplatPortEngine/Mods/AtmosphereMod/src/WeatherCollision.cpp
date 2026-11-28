#include "WeatherCollision.hpp"
#include "Log.hpp"
#include "Utils/Binary.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace SplatPortEngine::Mods::Atmosphere {

static Point3 AddPoint(Point3 A, Point3 B) {
    return {A.X + B.X, A.Y + B.Y, A.Z + B.Z};
}
static Point3 ScalePoint(Point3 A, float S) {
    return {A.X * S, A.Y * S, A.Z * S};
}
static float DotPoint(Point3 A, Point3 B) {
    return A.X * B.X + A.Y * B.Y + A.Z * B.Z;
}
static Point3 CrossPoint(Point3 A, Point3 B) {
    return {A.Y * B.Z - A.Z * B.Y, A.Z * B.X - A.X * B.Z, A.X * B.Y - A.Y * B.X};
}

using Utils::ReadBe16;
using Utils::ReadBe32;

bool UnpackYaz0(std::span<const uint8_t> Source, std::vector<uint8_t>& Out) {
    Out.clear();
    if (Source.size() < 16 || std::memcmp(Source.data(), "Yaz0", 4) != 0) return false;
    const size_t Size = ReadBe32(Source, 4);
    if (!Size || Size > (128u << 20)) return false;

    Out.reserve(Size);
    size_t At = 16;
    while (Out.size() < Size) {
        if (At >= Source.size()) return false;
        const uint8_t Flags = Source[At++];
        for (int Bit = 7; Bit >= 0 && Out.size() < Size; --Bit) {
            if (Flags & (1 << Bit)) {
                if (At >= Source.size()) return false;
                Out.push_back(Source[At++]);
            } else {
                if (At + 2 > Source.size()) return false;
                const unsigned Pair = ReadBe16(Source, At);
                At += 2;
                unsigned Length = Pair >> 12;
                if (!Length) {
                    if (At >= Source.size()) return false;
                    Length = Source[At++] + 18;
                } else {
                    Length += 2;
                }
                const size_t Distance = (Pair & 4095) + 1;
                if (Distance > Out.size() || Length > Size - Out.size()) return false;
                for (unsigned I = 0; I < Length; ++I) Out.push_back(Out[Out.size() - Distance]);
            }
        }
    }
    return true;
}

std::span<const uint8_t> FindSarcMember(std::span<const uint8_t> Bytes, std::string_view Name) {
    if (Bytes.size() < 32 || std::memcmp(Bytes.data(), "SARC", 4) != 0 || ReadBe16(Bytes, 6) != 0xFEFF) return {};
    const size_t Header = ReadBe16(Bytes, 4);
    const size_t Data = ReadBe32(Bytes, 12);
    if (Header < 20 || Header > Bytes.size() - 12 || std::memcmp(Bytes.data() + Header, "SFAT", 4) != 0 ||
        Data > Bytes.size()) {
        return {};
    }

    const size_t Count = ReadBe16(Bytes, Header + 6);
    const size_t Nodes = Header + 12;
    if (Count > (Bytes.size() - Nodes) / 16) return {};
    const size_t Strings = Nodes + Count * 16;
    if (Strings > Bytes.size() - 8 || std::memcmp(Bytes.data() + Strings, "SFNT", 4) != 0) return {};

    for (size_t I = 0; I < Count; ++I) {
        const size_t Node = Nodes + I * 16;
        const uint32_t Attrs = ReadBe32(Bytes, Node + 4);
        if ((Attrs >> 24) != 1) continue;
        const size_t At = Strings + 8 + size_t(Attrs & 0xFFFFFF) * 4;
        if (At >= Data) continue;
        const auto* End = static_cast<const uint8_t*>(std::memchr(Bytes.data() + At, 0, Data - At));
        if (!End) continue;
        const std::string_view MemberName(reinterpret_cast<const char*>(Bytes.data() + At),
                                          static_cast<size_t>(End - (Bytes.data() + At)));
        if (MemberName != Name) continue;
        const size_t First = ReadBe32(Bytes, Node + 8);
        const size_t Last = ReadBe32(Bytes, Node + 12);
        if (First > Last || Last > Bytes.size() - Data) return {};
        return Bytes.subspan(Data + First, Last - First);
    }
    return {};
}

bool ParseCollisionTriangles(std::span<const uint8_t> Bytes, std::vector<RoofTriangle>& Out) {
    // Big-endian Wii U KCL v2 header magic (0x02020000) and defensive triangle cap for malformed assets.
    constexpr uint32_t KclVersion2Be = 0x02020000u;
    constexpr size_t MaxCollisionTriangles = 1'000'000u;
    Out.clear();
    if (Bytes.size() < 56 || ReadBe32(Bytes, 0) != KclVersion2Be) return false;
    const size_t Table = ReadBe32(Bytes, 8);
    const size_t Models = ReadBe32(Bytes, 12);
    if (!Models || Models > 64 || Table > Bytes.size() || Models > (Bytes.size() - Table) / 4) return false;

    auto Number = [&](size_t At) { return std::bit_cast<float>(ReadBe32(Bytes, At)); };
    auto ReadPoint = [&](size_t At) { return Point3{Number(At), Number(At + 4), Number(At + 8)}; };
    auto Valid = [](Point3 P) {
        return std::isfinite(P.X) && std::isfinite(P.Y) && std::isfinite(P.Z) &&
               std::max({std::abs(P.X), std::abs(P.Y), std::abs(P.Z)}) < 1e6f;
    };

    for (size_t Model = 0; Model < Models; ++Model) {
        const size_t Base = ReadBe32(Bytes, Table + Model * 4);
        if (Base > Bytes.size() || Bytes.size() - Base < 60) return false;
        const size_t Positions = ReadBe32(Bytes, Base);
        const size_t Normals = ReadBe32(Bytes, Base + 4);
        const size_t Faces = ReadBe32(Bytes, Base + 8);
        const size_t End = ReadBe32(Bytes, Base + 12);
        if (Positions < 56 || Normals < Positions || Faces < Normals || End < Faces || End > Bytes.size() - Base ||
            (Normals - Positions) % 12 || (Faces - Normals) % 12 || (End - Faces) % 20) {
            return false;
        }
        const size_t PosCount = (Normals - Positions) / 12;
        const size_t NormCount = (Faces - Normals) / 12;
        if (Out.size() + (End - Faces) / 20 > MaxCollisionTriangles) return false;

        for (size_t At = Base + Faces; At < Base + End; At += 20) {
            const float Length = Number(At);
            const uint16_t Pi = ReadBe16(Bytes, At + 4);
            const uint16_t Di = ReadBe16(Bytes, At + 6);
            const uint16_t Ai = ReadBe16(Bytes, At + 8);
            const uint16_t Bi = ReadBe16(Bytes, At + 10);
            const uint16_t Ci = ReadBe16(Bytes, At + 12);
            if (Pi >= PosCount || std::max({Di, Ai, Bi, Ci}) >= NormCount || !std::isfinite(Length)) return false;
            if (Length <= 0.0f) continue;

            const Point3 A = ReadPoint(Base + Positions + Pi * 12);
            const Point3 N = ReadPoint(Base + Normals + Di * 12);
            const Point3 Nc = ReadPoint(Base + Normals + Ci * 12);
            const Point3 Ab = CrossPoint(ReadPoint(Base + Normals + Bi * 12), N);
            const Point3 Ac = CrossPoint(ReadPoint(Base + Normals + Ai * 12), N);
            const float Db = DotPoint(Ab, Nc);
            const float Dc = DotPoint(Ac, Nc);
            if (!Valid(A) || !Valid(N) || !Valid(Nc) || !Valid(Ab) || !Valid(Ac)) return false;
            if (std::abs(Db) < 1e-8f || std::abs(Dc) < 1e-8f) continue;

            const Point3 V1 = AddPoint(A, ScalePoint(Ab, Length / Db));
            const Point3 V2 = AddPoint(A, ScalePoint(Ac, Length / Dc));
            if (!Valid(V1) || !Valid(V2)) return false;
            Out.push_back({A, V1, V2});
        }
    }
    return !Out.empty();
}

RainCover BuildRainCover(std::span<const RoofTriangle> Triangles, unsigned Size) {
    RainCover Cover{};
    if (Triangles.empty() || Size < 4 || Size > 2048) return Cover;

    auto Project = [](Point3 P) { return Point3{P.X + P.Y * (18.0f / 140.0f), P.Y, P.Z + P.Y * (5.0f / 140.0f)}; };
    float MinX = 1e6f, MinZ = 1e6f, MaxX = -1e6f, MaxZ = -1e6f;
    for (const auto& Tri : Triangles) {
        for (Point3 P : {Tri.A, Tri.B, Tri.C}) {
            if (!std::isfinite(P.X) || !std::isfinite(P.Y) || !std::isfinite(P.Z)) return Cover;
            P = Project(P);
            MinX = std::min(MinX, P.X);
            MinZ = std::min(MinZ, P.Z);
            MaxX = std::max(MaxX, P.X);
            MaxZ = std::max(MaxZ, P.Z);
        }
    }
    if (MaxX - MinX < 0.01f || MaxZ - MinZ < 0.01f) return Cover;

    Cover.Mapping = {MinX - 1.0f, MinZ - 1.0f, 1.0f / (MaxX - MinX + 2.0f), 1.0f / (MaxZ - MinZ + 2.0f)};
    Cover.Size = Size;
    Cover.Heights.assign(size_t(Size) * Size, -100000.0f);

    for (const auto& Tri : Triangles) {
        Point3 A = Project(Tri.A);
        Point3 B = Project(Tri.B);
        Point3 C = Project(Tri.C);
        for (Point3* P : {&A, &B, &C}) {
            P->X = (P->X - Cover.Mapping[0]) * Cover.Mapping[2] * Size;
            P->Z = (P->Z - Cover.Mapping[1]) * Cover.Mapping[3] * Size;
        }
        const float Det = (B.Z - C.Z) * (A.X - C.X) + (C.X - B.X) * (A.Z - C.Z);
        if (std::abs(Det) < 1e-7f) continue;

        const int X0 = std::clamp(int(std::floor(std::min({A.X, B.X, C.X}))), 0, int(Size) - 1);
        const int X1 = std::clamp(int(std::ceil(std::max({A.X, B.X, C.X}))), 0, int(Size) - 1);
        const int Z0 = std::clamp(int(std::floor(std::min({A.Z, B.Z, C.Z}))), 0, int(Size) - 1);
        const int Z1 = std::clamp(int(std::ceil(std::max({A.Z, B.Z, C.Z}))), 0, int(Size) - 1);
        for (int Z = Z0; Z <= Z1; ++Z) {
            for (int X = X0; X <= X1; ++X) {
                const float U = ((B.Z - C.Z) * (X + 0.5f - C.X) + (C.X - B.X) * (Z + 0.5f - C.Z)) / Det;
                const float V = ((C.Z - A.Z) * (X + 0.5f - C.X) + (A.X - C.X) * (Z + 0.5f - C.Z)) / Det;
                if (U < -0.00001f || V < -0.00001f || U + V > 1.00001f) continue;
                float& Height = Cover.Heights[size_t(Z) * Size + X];
                Height = std::max(Height, U * A.Y + V * B.Y + (1.0f - U - V) * C.Y);
            }
        }
    }
    return Cover;
}

RainCover LoadPlazaRainCover() {
    const std::string Configured = GetEnvString("SPLATPORT_CONTENT_DIR");
    const std::filesystem::path Path =
        std::filesystem::path(Configured.empty() ? "content" : Configured) / "Model" / "Fld_Plaza00.szs";
    std::ifstream File(Path, std::ios::binary | std::ios::ate);
    if (!File) return {};

    const auto Size = File.tellg();
    if (Size < 16 || Size > (128 << 20)) return {};
    std::vector<uint8_t> Packed(static_cast<size_t>(Size));
    File.seekg(0);
    if (!File.read(reinterpret_cast<char*>(Packed.data()), Size)) return {};

    std::vector<uint8_t> Archive;
    if (!UnpackYaz0(Packed, Archive)) return {};
    std::vector<RoofTriangle> Triangles;
    if (!ParseCollisionTriangles(FindSarcMember(Archive, "Fld_Plaza00.kcl"), Triangles)) return {};
    return BuildRainCover(Triangles);
}

} // namespace SplatPortEngine::Mods::Atmosphere

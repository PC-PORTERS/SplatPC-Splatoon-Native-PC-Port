#include "CpuState.hpp"
#include "MemoryLayout.hpp"
#include "Utils.hpp"
#include "Utils/Binary.hpp"
#include "Utils/CryptoHash.hpp"
#include "Utils/Math.hpp"
#include "Utils/ProgressReporter.hpp"

#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <thread>
#include <vector>

namespace SplatPortEngine::Tests {

TEST_CASE("Common string and hex helpers", "[common][utils]") {
    using namespace Utils;
    REQUIRE(Trim("  \t hello \r\n ") == "hello");
    REQUIRE(ToLower("SpLaToOn_288") == "splatoon_288");
    REQUIRE(ToUpper("SpLaToOn_288") == "SPLATOON_288");
    REQUIRE(ToPascalCase("entry_point-v1") == "EntryPointV1");
    REQUIRE(SanitizeIdentifier("123foo-bar!") == "_123foo_bar_");
    REQUIRE(StripComment("abc = 1 # comment") == "abc = 1 ");
    REQUIRE(StripComment("abc = 1 // comment") == "abc = 1 ");
    std::string Line = "hello\r\n\n";
    TrimTrailingNewlines(Line);
    REQUIRE(Line == "hello");
    REQUIRE(IsHex("0123abcdEF"));
    REQUIRE_FALSE(IsHex(""));
    REQUIRE_FALSE(IsHex("0x12"));
    REQUIRE(IsHex("deadbeef", 8u));
    REQUIRE_FALSE(IsHex("deadbeef", 4u));
    const uint8_t RawBytes[3] = {0x0Au, 0xBCu, 0xFFu};
    REQUIRE(ToHex(RawBytes) == "0abcff");
    REQUIRE(FormatHex32(0x02D37254u) == "0x02D37254");
    REQUIRE(FormatHex64(0x123456789ABCDEF0ull) == "0x123456789ABCDEF0");
    uint32_t Hex32 = 0u;
    uint64_t Hex64 = 0u;
    REQUIRE(ParseHex("0xCAFEBABEu", Hex32));
    REQUIRE(Hex32 == 0xCAFEBABEu);
    REQUIRE_FALSE(ParseHex("0x100000000", Hex32));
    REQUIRE(ParseHex("0x100000000", Hex64));
    REQUIRE(Hex64 == 0x100000000ull);
    REQUIRE(ParseHexU64("0xCAFEBABE") == 0xCAFEBABEull);
    REQUIRE(ParseHexU64("not_hex") == std::nullopt);
    const auto Parts = SplitWhitespace("one\t two   three");
    REQUIRE(Parts == std::vector<std::string>{"one", "two", "three"});

    char Small[5]{'x', 'x', 'x', 'x', 'x'};
    CopyToBuffer(Small, sizeof(Small), "hi");
    REQUIRE(std::string(Small) == "hi");
    CopyToBuffer(Small, sizeof(Small), "abcdef");
    REQUIRE(std::string(Small) == "abcd");
    CopyToBuffer(Small, sizeof(Small), "");
    REQUIRE(Small[0] == '\0');
    CopyToBuffer(Small, 0u, "ignored");
    CopyToBuffer(nullptr, 4u, "ignored");
}

TEST_CASE("Common hashing and byte swaps", "[common][hash]") {
    using namespace Utils;
    REQUIRE(Fnv1a64("gambit") == Fnv1a64("gambit"));
    REQUIRE(Fnv1a64("gambit") != Fnv1a64("Gambit"));

    const uint8_t Empty[1]{};
    REQUIRE(Sha256Hex(Empty, 0u) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    Sha256Hasher Streamer;
    Streamer.Update("ab", 2u);
    Streamer.Update("c", 1u);
    REQUIRE(Streamer.HexDigest() == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    REQUIRE(Sha256Hex(std::string_view("abc")) == Streamer.HexDigest());
    const auto Digest512 = Sha512Bytes("");
    REQUIRE(Digest512[0] == 0xCFu);
    REQUIRE(Digest512[1] == 0x83u);
    REQUIRE(Digest512[2] == 0xE1u);
    REQUIRE(Digest512[3] == 0x35u);
    REQUIRE(ByteSwap16(0x1234u) == 0x3412u);
    REQUIRE(ByteSwap32(0x12345678u) == 0x78563412u);
    REQUIRE(ByteSwap64(0x0123456789ABCDEFull) == 0xEFCDAB8967452301ull);

    uint8_t Buf[8]{};
    WriteBe32(Buf, 0xCAFEBABEu);
    REQUIRE(ReadBe32(Buf) == 0xCAFEBABEu);
    REQUIRE(ReadBe16(Buf) == 0xCAFEu);
    WriteLe16(Buf, 0x1234u);
    REQUIRE(ReadLe16(Buf) == 0x1234u);
    WriteLe32(Buf, 0xDEADBEEFu);
    REQUIRE(ReadLe32(Buf) == 0xDEADBEEFu);
    WriteBe64(Buf, 0x0123456789ABCDEFull);
    REQUIRE(ReadBe64(Buf) == 0x0123456789ABCDEFull);
    WriteLe64(Buf, 0x0123456789ABCDEFull);
    REQUIRE(Buf[0] == 0xEFu);
    REQUIRE(Buf[7] == 0x01u);
    WriteBeFloat(Buf, 1.5f);
    REQUIRE(ReadBeFloat(Buf) == 1.5f);
    WriteLeFloat(Buf, 2.5f);
    float ReadBack = 0.0f;
    std::memcpy(&ReadBack, Buf, sizeof(ReadBack));
    REQUIRE(ReadBack == 2.5f);
    REQUIRE(FromBe(uint32_t(0x78563412u)) == 0x12345678u);
    REQUIRE(ToBe(uint16_t(0x3412u)) == 0x1234u);
    REQUIRE(SignExtend(0x800u, 12) == -2048);
    REQUIRE(HashCombine64(0u, 1u) != 0u);
    REQUIRE(IsPowerOfTwo(16u));
    REQUIRE_FALSE(IsPowerOfTwo(12u));
    REQUIRE(NextPow2(17u) == 32u);
    REQUIRE(AlignUp(17u, 16u) == 32u);
    REQUIRE(AlignDown(31u, 16u) == 16u);
    REQUIRE(QuantizeUnorm(0.5f, 8u) > 0.49f);
    REQUIRE_FALSE(ExeDirectory().empty());
    REQUIRE(SteadyNowNs() > 0u);
    REQUIRE(Crc32("enable") == 0xF3A0C832u);
    const uint8_t CrcData[2] = {0x12u, 0x34u};
    REQUIRE(Crc16Ccitt(CrcData) == 0x1234u);
    const uint8_t Padded[4] = {0x12u, 0x34u, 0x00u, 0x00u};
    const uint16_t Crc = Crc16Ccitt(Padded);
    const uint8_t Signed[4] = {0x12u, 0x34u, static_cast<uint8_t>(Crc >> 8), static_cast<uint8_t>(Crc & 0xFFu)};
    REQUIRE(Crc16Ccitt(Signed) == 0u);

    // HashBytes must stay deterministic, single-bit sensitive, and order-sensitive across all AVX2 branches.
    for (size_t Size : {size_t(31), size_t(64), size_t(128), size_t(192), size_t(512), size_t(4096)}) {
        std::vector<uint8_t> DataA(Size, 0u);
        for (size_t I = 0u; I < Size; ++I) DataA[I] = static_cast<uint8_t>((I * 37u + 13u) & 0xFFu);
        const uint64_t H0 = HashBytes(DataA.data(), Size);
        REQUIRE(H0 == HashBytes(DataA.data(), Size));
        std::vector<uint8_t> DataB = DataA;
        DataB[Size / 2u] ^= 1u;
        REQUIRE(HashBytes(DataB.data(), Size) != H0);
    }
    std::vector<uint8_t> SwapA(512u, 0u);
    std::vector<uint8_t> SwapB(512u, 0u);
    SwapA[0] = 0x5Au;
    SwapB[128] = 0x5Au;
    REQUIRE(HashBytes(SwapA.data(), SwapA.size()) != HashBytes(SwapB.data(), SwapB.size()));
    std::vector<uint8_t> SwapShortA(128u, 0u);
    std::vector<uint8_t> SwapShortB(128u, 0u);
    SwapShortA[0] = 0x5Au;
    SwapShortB[64] = 0x5Au;
    REQUIRE(HashBytes(SwapShortA.data(), SwapShortA.size()) != HashBytes(SwapShortB.data(), SwapShortB.size()));
}

TEST_CASE("Common file write-if-changed and layout invariants", "[common][file][layout]") {
    namespace MemMap = Common::MemoryLayout;
    REQUIRE(MemMap::ArenaEnd > MemMap::ApplicationHeapBase + MemMap::ApplicationHeapSize);
    REQUIRE(sizeof(CPUState) > 0u);

    REQUIRE(Utils::IsValidIpv4("127.0.0.1"));
    REQUIRE(Utils::IsValidIpv4("192.168.0.255"));
    REQUIRE_FALSE(Utils::IsValidIpv4("256.0.0.1"));
    REQUIRE_FALSE(Utils::IsValidIpv4("1.2.3"));
    REQUIRE_FALSE(Utils::IsValidIpv4("1.2.3.4.5"));
    REQUIRE(Utils::IsValidUrl("https://splatoonline.duckdns.org/register"));
    REQUIRE(Utils::IsValidUrl("http://localhost:8080/test"));
    REQUIRE(Utils::IsValidUrl("http://127.0.0.1:9000"));
    REQUIRE_FALSE(Utils::IsValidUrl("http://example.com/register"));
    REQUIRE_FALSE(Utils::IsValidUrl("https://bad host/path"));

    const auto Tmp = std::filesystem::temp_directory_path() / "splatport_common_test.txt";
    std::error_code Ec;
    std::filesystem::remove(Tmp, Ec);

    REQUIRE(Utils::WriteFileIfChanged(Tmp.string(), "alpha"));
    REQUIRE(Utils::ReadTextFile(Tmp.string()) == "alpha");
    REQUIRE(Utils::WriteFileIfChanged(Tmp.string(), "alpha"));
    REQUIRE(Utils::WriteFileIfChanged(Tmp.string(), "beta"));
    REQUIRE(Utils::ReadTextFile(Tmp.string()) == "beta");
    std::filesystem::remove(Tmp, Ec);
}

TEST_CASE("Logger writes plain-text entries to log file", "[common][logger]") {
    const auto TmpLog = std::filesystem::temp_directory_path() / "splatport_latest_test.log";
    std::error_code Ec;
    std::filesystem::remove(TmpLog, Ec);

    const bool PrevColor = Utils::Logger::IsColorEnabled();
    const Utils::LogLevel PrevLevel = Utils::Logger::GetLevel();

    Utils::Logger::SetLevel(Utils::LogLevel::Info);
    Utils::Logger::SetColorEnabled(true);
    Utils::Logger::SetLogFile(TmpLog.string());
    REQUIRE(Utils::Logger::GetLogFile() == TmpLog.string());

    Utils::Logger::WriteLine(Utils::LogLevel::Info, "TEST", "hello log file");
    Utils::TraceLog(Utils::LogLevel::Warning, "TAG2", "value=%d", 42);

    // Disable file logging to flush/close the handle before reading.
    Utils::Logger::SetLogFile("");
    REQUIRE(Utils::Logger::GetLogFile().empty());

    const auto Content = Utils::ReadTextFile(TmpLog.string());
    REQUIRE(Content.has_value());
    REQUIRE(Content->find("[INFO] [TEST] hello log file\n") != std::string::npos);
    REQUIRE(Content->find("[WARN] [TAG2] value=42\n") != std::string::npos);
    REQUIRE(Content->find("\033[") == std::string::npos);

    Utils::Logger::SetColorEnabled(PrevColor);
    Utils::Logger::SetLevel(PrevLevel);
    std::filesystem::remove(TmpLog, Ec);
}

TEST_CASE("ProgressReporter logs periodic and final progress", "[common][progress]") {
    const auto TmpLog = std::filesystem::temp_directory_path() / "splatport_progress_test.log";
    std::error_code Ec;
    std::filesystem::remove(TmpLog, Ec);

    const bool PrevColor = Utils::Logger::IsColorEnabled();
    const Utils::LogLevel PrevLevel = Utils::Logger::GetLevel();

    Utils::Logger::SetLevel(Utils::LogLevel::Info);
    Utils::Logger::SetColorEnabled(false);
    Utils::Logger::SetLogFile(TmpLog.string());

    std::atomic<size_t> Done{0};
    {
        Utils::ProgressReporter Reporter("Codegen", "Recompiling", Done, 10, std::chrono::milliseconds(20), [&]() {
            return std::to_string(Done.load(std::memory_order_relaxed)) + "/10 items";
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(35));
        Done.store(5, std::memory_order_relaxed);
        std::this_thread::sleep_for(std::chrono::milliseconds(35));
        Done.store(10, std::memory_order_relaxed);
        Reporter.Stop();
    }

    Utils::Logger::SetLogFile("");
    const auto Content = Utils::ReadTextFile(TmpLog.string());
    REQUIRE(Content.has_value());
    REQUIRE(Content->find("[INFO] [Codegen] Recompiling: ") != std::string::npos);
    REQUIRE(Content->find("100.0% (10/10 items)") != std::string::npos);

    Utils::Logger::SetColorEnabled(PrevColor);
    Utils::Logger::SetLevel(PrevLevel);
    std::filesystem::remove(TmpLog, Ec);
}

} // namespace SplatPortEngine::Tests

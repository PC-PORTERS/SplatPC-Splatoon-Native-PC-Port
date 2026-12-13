#include "CpuState.hpp"
#include "MemoryLayout.hpp"
#include "Utils.hpp"
#include "Utils/Binary.hpp"
#include "Utils/CryptoHash.hpp"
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
    REQUIRE(FormatHex32(0x02D37254u) == "0x02D37254");
    REQUIRE(FormatHex64(0x123456789ABCDEF0ull) == "0x123456789ABCDEF0");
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
    REQUIRE(Crc32("enable") == 0xF3A0C832u);
    const uint8_t CrcData[2] = {0x12u, 0x34u};
    REQUIRE(Crc16Ccitt(CrcData) == 0x1234u);
    const uint8_t Padded[4] = {0x12u, 0x34u, 0x00u, 0x00u};
    const uint16_t Crc = Crc16Ccitt(Padded);
    const uint8_t Signed[4] = {0x12u, 0x34u, static_cast<uint8_t>(Crc >> 8), static_cast<uint8_t>(Crc & 0xFFu)};
    REQUIRE(Crc16Ccitt(Signed) == 0u);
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

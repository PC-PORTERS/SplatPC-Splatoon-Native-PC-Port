#include "Loader/ConsoleProfile.hpp"

#include <charconv>
#include <fstream>
#include <stdexcept>
#include <string>

namespace SplatPortEngine::Runtime::Loader {
namespace ProfileDetail {

constexpr uint32_t SupportedRegions = 0x77u;

static bool SupportedMask(uint32_t V) {
    return V && !(V & ~SupportedRegions);
}
static bool SingleRegion(uint32_t V) {
    return SupportedMask(V) && !(V & (V - 1u));
}

static std::string_view TrimView(std::string_view Text) {
    const auto B = Text.find_first_not_of(" \t\r\n");
    if (B == Text.npos) return {};
    const auto E = Text.find_last_not_of(" \t\r\n");
    return Text.substr(B, E - B + 1u);
}

static uint32_t ParseNumber(std::string_view Text, int Base) {
    uint32_t Value{};
    const auto R = std::from_chars(Text.data(), Text.data() + Text.size(), Value, Base);
    if (Text.empty() || R.ec != std::errc{} || R.ptr != Text.data() + Text.size())
        throw std::runtime_error("Invalid native region mask");
    return Value;
}

static std::string StripComments(std::string_view Input) {
    std::string Text(Input);
    for (size_t At; (At = Text.find("<!--")) != Text.npos;) {
        const auto End = Text.find("-->", At + 4);
        if (End == Text.npos || Text.find("<!--", At + 4) < End)
            throw std::runtime_error("Malformed title metadata comment");
        Text.erase(At, End + 3 - At);
    }
    if (Text.find("<![CDATA[") != Text.npos) throw std::runtime_error("CDATA is unsupported in title metadata");
    return Text;
}

} // namespace ProfileDetail

uint32_t ParseTitleRegions(std::string_view Metadata) {
    const std::string Cleaned = ProfileDetail::StripComments(Metadata);
    Metadata = Cleaned;
    size_t Begin = Metadata.find("<region");
    while (Begin != Metadata.npos) {
        const size_t After = Begin + 7;
        if (After < Metadata.size() && (Metadata[After] == '>' || Metadata[After] == ' ')) break;
        Begin = Metadata.find("<region", After);
    }
    if (Begin == Metadata.npos) throw std::runtime_error("Title metadata has no region scalar");
    const size_t Body = Metadata.find('>', Begin);
    const size_t End = Metadata.find("</region>", Body == Metadata.npos ? Begin : Body + 1);
    if (Body == Metadata.npos || End == Metadata.npos) throw std::runtime_error("Malformed region element");
    const uint32_t Value =
        ProfileDetail::ParseNumber(ProfileDetail::TrimView(Metadata.substr(Body + 1, End - Body - 1)), 16);
    if (!ProfileDetail::SupportedMask(Value)) throw std::runtime_error("Unsupported title region bits");
    return Value;
}

NativeRegions SelectNativeRegions(uint32_t TitleRegions, std::optional<uint32_t> ConsoleRegion) {
    if (!ProfileDetail::SupportedMask(TitleRegions)) throw std::runtime_error("Invalid title region mask");
    const uint32_t Selected = ConsoleRegion.value_or(TitleRegions);
    if (!ProfileDetail::SingleRegion(Selected)) throw std::runtime_error("Set console region to a single mask");
    return {Selected, TitleRegions};
}

uint32_t ParseConsoleRegion(std::string_view Text) {
    Text = ProfileDetail::TrimView(Text);
    int Base = 10;
    if (Text.starts_with("0x") || Text.starts_with("0X")) {
        Text.remove_prefix(2);
        Base = 16;
    }
    const uint32_t Value = ProfileDetail::ParseNumber(Text, Base);
    if (!ProfileDetail::SingleRegion(Value)) throw std::runtime_error("Invalid console region mask");
    return Value;
}

NativeRegions ReadNativeRegions(const std::filesystem::path& Path, std::optional<uint32_t> ConsoleRegion) {
    std::ifstream Stream(Path, std::ios::binary);
    if (!Stream) throw std::runtime_error("Cannot read title metadata");
    std::string Bytes;
    for (char B; Stream.get(B);) {
        if (Bytes.size() == 64u * 1024u) throw std::runtime_error("Title metadata exceeds 64 KiB limit");
        Bytes.push_back(B);
    }
    return SelectNativeRegions(ParseTitleRegions(Bytes), ConsoleRegion);
}

uint32_t ParseNativeUcScalar(std::string_view Text, uint32_t Maximum) {
    Text = ProfileDetail::TrimView(Text);
    int Base = 10;
    if (Text.starts_with("0x") || Text.starts_with("0X")) {
        Text.remove_prefix(2);
        Base = 16;
    }
    const uint32_t Value = ProfileDetail::ParseNumber(Text, Base);
    if (Value > Maximum) throw std::runtime_error("Native UC scalar out of range");
    return Value;
}

} // namespace SplatPortEngine::Runtime::Loader

#include "Online/Backends/SplatPcServer/Boss/Byaml.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>
#include <vector>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Boss {
namespace ByamlDetail {

using Json = nlohmann::ordered_json;
enum class NodeTag : uint8_t {
    String = 0xA0,
    Array = 0xC0,
    Dict = 0xC1,
    Table = 0xC2,
    Bool = 0xD0,
    Int = 0xD1,
    Float = 0xD2,
    Null = 0xFF
};

static void Put32(std::string& Out, size_t At, uint32_t Value) {
    Out[At] = char(Value >> 24);
    Out[At + 1] = char(Value >> 16);
    Out[At + 2] = char(Value >> 8);
    Out[At + 3] = char(Value);
}

static void AppendHeader(std::string& Out, NodeTag Kind, size_t Count) {
    Out += static_cast<char>(Kind);
    Out += char(Count >> 16);
    Out += char(Count >> 8);
    Out += char(Count);
}

static void Collect(const Json& Node, std::set<std::string>& Keys, std::set<std::string>& Strings) {
    if (Node.is_object()) {
        for (const auto& [K, V] : Node.items()) {
            Keys.insert(K);
            Collect(V, Keys, Strings);
        }
    } else if (Node.is_array()) {
        for (const auto& V : Node) Collect(V, Keys, Strings);
    } else if (Node.is_string()) {
        Strings.insert(Node.get<std::string>());
    }
}

static std::string BuildTable(const std::vector<std::string>& Items) {
    if (Items.empty()) return {};
    std::string Blob;
    AppendHeader(Blob, NodeTag::Table, Items.size());
    uint32_t Position = static_cast<uint32_t>(4 + 4 * (Items.size() + 1));
    auto Append32 = [&](uint32_t V) {
        Blob.append(4, '\0');
        Put32(Blob, Blob.size() - 4, V);
    };
    for (const auto& Item : Items) {
        Append32(Position);
        Position += static_cast<uint32_t>(Item.size() + 1);
    }
    Append32(Position);
    for (const auto& Item : Items) {
        Blob += Item;
        Blob += '\0';
    }
    Blob.append((4 - Blob.size() % 4) % 4, '\0');
    return Blob;
}

class Writer {
public:
    Writer(std::vector<std::string> Keys, std::vector<std::string> Strings) {
        for (size_t I = 0; I < Keys.size(); ++I) KeyIdx_[Keys[I]] = uint32_t(I);
        for (size_t I = 0; I < Strings.size(); ++I) StrIdx_[Strings[I]] = uint32_t(I);
    }
    std::string Out;

    uint32_t Write(const Json& Node) {
        const size_t Start = Out.size();
        if (Node.is_object()) {
            std::vector<std::pair<uint32_t, const Json*>> Items;
            for (const auto& [K, V] : Node.items()) Items.emplace_back(KeyIdx_.at(K), &V);
            std::sort(Items.begin(), Items.end(), [](const auto& A, const auto& B) { return A.first < B.first; });
            AppendHeader(Out, NodeTag::Dict, Items.size());
            Out.append(8 * Items.size(), '\0');
            for (size_t I = 0; I < Items.size(); ++I) {
                auto [Kind, Raw] = Scalar(*Items[I].second);
                if (Kind == NodeTag::Array || Kind == NodeTag::Dict) Raw = Write(*Items[I].second);
                Put32(Out, Start + 4 + 8 * I, (Items[I].first << 8) | static_cast<uint32_t>(Kind));
                Put32(Out, Start + 8 + 8 * I, Raw);
            }
        } else {
            const size_t Count = Node.size(), Padded = (Count + 3) & ~size_t(3);
            AppendHeader(Out, NodeTag::Array, Count);
            for (const auto& V : Node) Out += static_cast<char>(Scalar(V).first);
            Out.append(Padded - Count + 4 * Count, '\0');
            const size_t Base = Start + 4 + Padded;
            size_t I = 0;
            for (const auto& V : Node) {
                auto [Kind, Raw] = Scalar(V);
                if (Kind == NodeTag::Array || Kind == NodeTag::Dict) Raw = Write(V);
                Put32(Out, Base + 4 * I++, Raw);
            }
        }
        return static_cast<uint32_t>(Start);
    }

private:
    std::pair<NodeTag, uint32_t> Scalar(const Json& V) const {
        if (V.is_boolean()) return {NodeTag::Bool, V.get<bool>() ? 1u : 0u};
        if (V.is_number_unsigned()) {
            const auto Val = V.get<uint64_t>();
            if (Val > 0x7FFFFFFFull) throw std::invalid_argument("int out of range");
            return {NodeTag::Int, uint32_t(Val)};
        }
        if (V.is_number_integer()) {
            const auto Val = V.get<int64_t>();
            if (Val < INT32_MIN || Val > INT32_MAX) throw std::invalid_argument("int out of range");
            return {NodeTag::Int, uint32_t(int32_t(Val))};
        }
        if (V.is_number_float()) {
            const float F = float(V.get<double>());
            uint32_t Raw = 0;
            std::memcpy(&Raw, &F, 4);
            return {NodeTag::Float, Raw};
        }
        if (V.is_string()) return {NodeTag::String, StrIdx_.at(V.get<std::string>())};
        if (V.is_null()) return {NodeTag::Null, 0};
        if (V.is_array()) return {NodeTag::Array, 0};
        if (V.is_object()) return {NodeTag::Dict, 0};
        throw std::invalid_argument("value BYAML cannot store");
    }

    std::map<std::string, uint32_t> KeyIdx_;
    std::map<std::string, uint32_t> StrIdx_;
};

} // namespace ByamlDetail

std::string ByamlDump(const nlohmann::ordered_json& Root) {
    std::set<std::string> KeySet, StrSet;
    ByamlDetail::Collect(Root, KeySet, StrSet);
    const std::vector<std::string> Keys(KeySet.begin(), KeySet.end());
    const std::vector<std::string> Strings(StrSet.begin(), StrSet.end());
    ByamlDetail::Writer W(Keys, Strings);
    W.Out = std::string("BY") + std::string("\0\1", 2) + std::string(12, '\0');
    const std::string KeyBlob = ByamlDetail::BuildTable(Keys);
    const std::string StrBlob = ByamlDetail::BuildTable(Strings);
    if (!KeyBlob.empty()) {
        ByamlDetail::Put32(W.Out, 4, static_cast<uint32_t>(W.Out.size()));
        W.Out += KeyBlob;
    }
    if (!StrBlob.empty()) {
        ByamlDetail::Put32(W.Out, 8, static_cast<uint32_t>(W.Out.size()));
        W.Out += StrBlob;
    }
    if (!Root.is_null()) {
        if (!Root.is_object() && !Root.is_array()) throw std::invalid_argument("root must be dict or list");
        ByamlDetail::Put32(W.Out, 12, static_cast<uint32_t>(W.Out.size()));
        W.Write(Root);
    }
    return W.Out;
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Boss

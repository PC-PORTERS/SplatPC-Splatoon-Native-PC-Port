#include "Online/Backends/SplatPcServer/Net/PrudpCrypto.hpp"

#include "Utils.hpp"

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net {

std::array<uint8_t, 16> Md5Digest(std::span<const uint8_t> Data) {
    std::array<uint8_t, 16> Out{};
    Utils::Md5Digest(Data.data(), Data.size(), Out.data());
    return Out;
}

std::array<uint8_t, 16> HmacMd5(std::span<const uint8_t> Key, std::span<const uint8_t> Data) {
    std::array<uint8_t, 16> Out{};
    Utils::HmacMd5(Key.data(), Key.size(), Data.data(), Data.size(), Out.data());
    return Out;
}

Rc4Cipher::Rc4Cipher(std::span<const uint8_t> Key) : Inner(Key.data(), Key.size()) {}

void Rc4Cipher::Transform(std::span<uint8_t> Data) {
    Inner.Transform(Data.data(), Data.size());
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net

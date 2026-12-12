#pragma once

#include <array>
#include <cstdint>
#include <span>

#include "Utils.hpp"

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net {

std::array<uint8_t, 16> Md5Digest(std::span<const uint8_t> Data);
std::array<uint8_t, 16> HmacMd5(std::span<const uint8_t> Key, std::span<const uint8_t> Data);

class Rc4Cipher {
public:
    explicit Rc4Cipher(std::span<const uint8_t> Key);

    void Transform(std::span<uint8_t> Data);

private:
    Utils::Rc4Cipher Inner;
};

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net

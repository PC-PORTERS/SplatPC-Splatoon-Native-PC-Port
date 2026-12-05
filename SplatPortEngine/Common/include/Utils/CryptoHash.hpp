#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace SplatPortEngine::Utils {

namespace Detail {
struct Sha256Context;
}

class Sha256Hasher {
public:
    Sha256Hasher();
    ~Sha256Hasher();
    Sha256Hasher(const Sha256Hasher&) = delete;
    Sha256Hasher& operator=(const Sha256Hasher&) = delete;

    void Update(const void* Data, size_t Size);
    std::string HexDigest();

private:
    std::unique_ptr<Detail::Sha256Context> State_;
};

std::string Sha256Hex(std::string_view Data);
std::array<uint8_t, 64> Sha512Bytes(std::string_view Data);

} // namespace SplatPortEngine::Utils

#pragma once

// Network confinement, online allow-list, and guest socket descriptors for nsysnet.
//
// Lab mode (default, online_server empty or loopback): datagrams go to 127.0.0.0/8 only,
// sockets bind to 127.0.0.1 instead of every interface, and names resolve only through
// DNS overrides.
//
// Online mode (non-loopback server): binds are honoured, and the allow-list holds loopback,
// startup-announced addresses (NEX host, nncs1/nncs2), and bounded expiring peers.

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail {

constexpr uint32_t Ipv4(uint8_t A, uint8_t B, uint8_t C, uint8_t D) {
    return (uint32_t(A) << 24) | (uint32_t(B) << 16) | (uint32_t(C) << 8) | D;
}

inline constexpr uint32_t LoopbackAddr = Ipv4(127, 0, 0, 1);
inline constexpr size_t MaxAllowedPeers = 256;
inline constexpr double LearnedTtlSeconds = 300.0;

inline double SteadySeconds() {
    static const auto Start = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - Start).count();
}

class Policy {
public:
    using ClockFn = double (*)();

    explicit Policy(const char* Overrides = nullptr, bool Online = false, ClockFn Clock = SteadySeconds,
                    const std::vector<uint32_t>& Fixed = {});

    bool AllowDestination(uint32_t Addr) const;
    uint32_t BindAddress(uint32_t Requested) const;
    std::optional<uint32_t> Resolve(const std::string& Name) const;
    void SetOverride(const std::string& Name, uint32_t Addr);
    std::vector<uint32_t> Addresses() const;
    bool Allow(uint32_t Addr);
    bool AddPeer(uint32_t Addr) const;
    size_t Overrides() const;
    size_t Allowed() const;
    bool IsOnline() const { return OnlineMode; }

    static bool Acceptable(uint32_t Addr);
    static bool IsLoopback(uint32_t Addr) { return (Addr >> 24) == 127u; }
    static bool ParseIpv4(const std::string& Text, uint32_t& Out);

private:
    struct Entry {
        uint32_t Addr;
        double Expires;
    };

    size_t LiveLearned() const;
    bool Contains(uint32_t Addr) const;
    void Prune() const;
    static std::string Lower(std::string Text);

    bool OnlineMode{false};
    ClockFn ClockSource{SteadySeconds};
    mutable std::mutex Mutex;
    std::vector<std::pair<std::string, uint32_t>> NameEntries;
    mutable std::vector<Entry> FixedEntries;
    mutable std::vector<Entry> LearnedEntries;
};

// Wii U descriptors are small integers and fd_set is a 32-bit word, whereas Windows
// SOCKET values are large handles. Guest descriptors 0..31 map to host handles.
template <class Handle, Handle Invalid> class FdTable {
public:
    static constexpr int Capacity = 32;

    int Add(Handle H) {
        std::lock_guard Lock(Mutex);
        for (int Fd = 0; Fd < Capacity; ++Fd) {
            if (Slots[Fd] == Invalid) {
                Slots[Fd] = H;
                return Fd;
            }
        }
        return -1;
    }

    Handle Get(int Fd) const {
        std::lock_guard Lock(Mutex);
        return (Fd >= 0 && Fd < Capacity) ? Slots[Fd] : Invalid;
    }

    Handle Remove(int Fd) {
        std::lock_guard Lock(Mutex);
        if (Fd < 0 || Fd >= Capacity) return Invalid;
        const Handle H = Slots[Fd];
        Slots[Fd] = Invalid;
        return H;
    }

private:
    mutable std::mutex Mutex;
    std::array<Handle, Capacity> Slots = [] {
        std::array<Handle, Capacity> Arr;
        Arr.fill(Invalid);
        return Arr;
    }();
};

} // namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail

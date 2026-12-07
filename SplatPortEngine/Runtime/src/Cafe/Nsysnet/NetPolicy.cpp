#include "Cafe/Nsysnet/NetPolicy.hpp"

namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail {

Policy::Policy(const char* Overrides, bool Online, ClockFn Clock, const std::vector<uint32_t>& Fixed)
    : OnlineMode(Online), ClockSource(Clock ? Clock : SteadySeconds) {
    if (Overrides) {
        const std::string Text(Overrides);
        for (size_t Start = 0; Start <= Text.size();) {
            const size_t End = Text.find(',', Start);
            const std::string Item = Text.substr(Start, End == std::string::npos ? std::string::npos : End - Start);
            const size_t Eq = Item.find('=');
            uint32_t Addr = 0;
            if (Eq != std::string::npos && Eq > 0 && ParseIpv4(Item.substr(Eq + 1), Addr))
                NameEntries.push_back({Lower(Item.substr(0, Eq)), Addr});
            if (End == std::string::npos) break;
            Start = End + 1;
        }
    }

    for (uint32_t Address : Fixed) Allow(Address);
}

bool Policy::AllowDestination(uint32_t Addr) const {
    if (IsLoopback(Addr)) return true;
    return OnlineMode && Contains(Addr);
}

uint32_t Policy::BindAddress(uint32_t Requested) const {
    if (OnlineMode) return Requested;
    return AllowDestination(Requested) ? Requested : LoopbackAddr;
}

std::optional<uint32_t> Policy::Resolve(const std::string& Name) const {
    const std::string Key = Lower(Name);
    std::lock_guard Lock(Mutex);
    for (const auto& [EntryName, Addr] : NameEntries) {
        if (EntryName == Key) return Addr;
    }
    uint32_t Literal = 0;
    if (ParseIpv4(Name, Literal) && IsLoopback(Literal)) return Literal;
    return std::nullopt;
}

void Policy::SetOverride(const std::string& Name, uint32_t Addr) {
    const std::string Key = Lower(Name);
    std::lock_guard Lock(Mutex);
    for (auto& [EntryName, Value] : NameEntries) {
        if (EntryName == Key) {
            Value = Addr;
            return;
        }
    }
    NameEntries.push_back({Key, Addr});
}

std::vector<uint32_t> Policy::Addresses() const {
    std::lock_guard Lock(Mutex);
    std::vector<uint32_t> Out;
    for (const auto& [EntryName, Addr] : NameEntries) {
        (void)EntryName;
        Out.push_back(Addr);
    }
    return Out;
}

bool Policy::Allow(uint32_t Addr) {
    if (!Acceptable(Addr)) return false;
    std::lock_guard Lock(Mutex);
    for (const auto& Item : FixedEntries) {
        if (Item.Addr == Addr) return true;
    }
    if (FixedEntries.size() + LearnedEntries.size() >= MaxAllowedPeers) return false;
    FixedEntries.push_back({Addr, 0.0});
    return true;
}

bool Policy::AddPeer(uint32_t Addr) const {
    if (!Acceptable(Addr)) return false;
    std::lock_guard Lock(Mutex);
    const double Expires = ClockSource() + LearnedTtlSeconds;
    for (auto& Item : LearnedEntries) {
        if (Item.Addr == Addr) {
            Item.Expires = Expires;
            return true;
        }
    }
    if (FixedEntries.size() + LearnedEntries.size() >= MaxAllowedPeers) {
        Prune();
        if (FixedEntries.size() + LearnedEntries.size() >= MaxAllowedPeers) return false;
    }
    LearnedEntries.push_back({Addr, Expires});
    return true;
}

size_t Policy::Overrides() const {
    std::lock_guard Lock(Mutex);
    return NameEntries.size();
}

size_t Policy::Allowed() const {
    std::lock_guard Lock(Mutex);
    return FixedEntries.size() + LiveLearned();
}

bool Policy::Acceptable(uint32_t Addr) {
    // Reject 0/8, loopback (allowed separately), multicast 224/4, and reserved 240/4.
    const uint32_t First = Addr >> 24;
    return First != 0u && First != 127u && First < 224u;
}

bool Policy::ParseIpv4(const std::string& Text, uint32_t& Out) {
    uint32_t Parts[4]{};
    uint32_t Count = 0;
    uint32_t Value = 0;
    uint32_t Digits = 0;
    for (char C : Text) {
        if (C >= '0' && C <= '9') {
            Value = Value * 10u + static_cast<uint32_t>(C - '0');
            if (++Digits > 3u || Value > 255u) return false;
        } else if (C == '.' && Digits > 0 && Count < 3u) {
            Parts[Count++] = Value;
            Value = 0;
            Digits = 0;
        } else {
            return false;
        }
    }
    if (Count != 3u || Digits == 0) return false;
    Parts[3] = Value;
    Out = (Parts[0] << 24) | (Parts[1] << 16) | (Parts[2] << 8) | Parts[3];
    return true;
}

size_t Policy::LiveLearned() const {
    const double Now = ClockSource();
    size_t Count = 0;
    for (const auto& Item : LearnedEntries) {
        if (Item.Expires > Now) ++Count;
    }
    return Count;
}

bool Policy::Contains(uint32_t Addr) const {
    std::lock_guard Lock(Mutex);
    for (const auto& Item : FixedEntries) {
        if (Item.Addr == Addr) return true;
    }
    const double Now = ClockSource();
    for (const auto& Item : LearnedEntries) {
        if (Item.Addr == Addr && Item.Expires > Now) return true;
    }
    return false;
}

void Policy::Prune() const {
    const double Now = ClockSource();
    size_t Kept = 0;
    for (const auto& Item : LearnedEntries) {
        if (Item.Expires > Now) LearnedEntries[Kept++] = Item;
    }
    LearnedEntries.resize(Kept);
}

std::string Policy::Lower(std::string Text) {
    for (char& C : Text) {
        if (C >= 'A' && C <= 'Z') C = static_cast<char>(C - 'A' + 'a');
    }
    return Text;
}

} // namespace SplatPortEngine::Runtime::Cafe::NsysnetDetail

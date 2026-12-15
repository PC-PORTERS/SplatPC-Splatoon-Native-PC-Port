#pragma once

#include "Online/Backends/OnlineBackend.hpp"
#include "Online/Backends/SplatPcServer/Net/NetPlatform.hpp"
#include "Online/Backends/SplatPcServer/Net/NetPolicy.hpp"
#include "Online/Backends/SplatPcServer/Net/RouterClient.hpp"

#include <array>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <vector>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net {

// Guest descriptors are small integers (select() uses a 32-bit set), host handles are not: slots map one to the other.
// Peer datagrams targeting 10.x.y.z virtual endpoints are tunnelled via RouterClient (SPRT), never direct P2P.
class SocketLayer {
public:
    static constexpr int SlotCount = 32;
    static constexpr size_t MaxInboxPackets = 256u;

    explicit SocketLayer(NetPolicy::Options Options);
    ~SocketLayer();

    SocketLayer(const SocketLayer&) = delete;
    SocketLayer& operator=(const SocketLayer&) = delete;

    const NetPolicy& Policy() const { return Rules; }

    void SetRouter(RouterClient* Router);
    void DeliverFromRouter(const SocketEndpoint& Src, const uint8_t* Data, size_t Size);
    void CloseAll();

    int Socket(int Domain, int Type, int Protocol, uint32_t& OutGuestErr);
    int Close(uint32_t Fd, uint32_t& OutGuestErr);
    int Bind(uint32_t Fd, const SocketEndpoint& Local, uint32_t& OutGuestErr);
    int Connect(uint32_t Fd, const SocketEndpoint& Remote, uint32_t& OutGuestErr);
    int ShutdownSocket(uint32_t Fd, int How, uint32_t& OutGuestErr);
    int GetSockName(uint32_t Fd, SocketEndpoint& OutLocal, uint32_t& OutGuestErr);
    int SetSockOpt(uint32_t Fd, int GuestLevel, uint32_t GuestOpt, uint32_t Word0, uint32_t Word1, uint32_t ValLen,
                   uint32_t& OutGuestErr);
    int Select(int Nfds, uint32_t& ReadBits, uint32_t& WriteBits, uint32_t& ExceptBits, int64_t TimeoutUs,
               uint32_t& OutGuestErr);

    int Send(uint32_t Fd, const uint8_t* Data, size_t Length, uint32_t Flags, uint32_t& OutGuestErr);
    int Recv(uint32_t Fd, uint8_t* Data, size_t Capacity, uint32_t Flags, uint32_t& OutGuestErr);
    int SendTo(uint32_t Fd, const uint8_t* Data, size_t Length, uint32_t Flags, const SocketEndpoint& Dest,
               uint32_t& OutGuestErr);
    int RecvFrom(uint32_t Fd, uint8_t* Data, size_t Capacity, uint32_t Flags, SocketEndpoint* OutSrc,
                 uint32_t& OutGuestErr);

private:
    struct InboundDatagram {
        SocketEndpoint Src{};
        std::vector<uint8_t> Data;
    };

    struct Slot {
        HostSocket Handle{InvalidHostSocket};
        int Type{0};
        bool Nonblocking{false};
        bool IsBound{false};
        bool IsNexSocket{false};
        bool IsNncsSocket{false};
        bool UsedVirtualRouter{false};
        uint16_t BoundPort{0};
        uint64_t Generation{0};
        std::deque<InboundDatagram> Inbox;
    };

    Slot* FindLocked(uint32_t Fd);
    bool SnapshotGenerations(int Nfds, uint32_t All, uint64_t* Generations);
    int PollReady(int Nfds, uint32_t Read, uint32_t Write, uint32_t Except, uint32_t All, const uint64_t* Generations,
                  uint32_t& ReadOut, uint32_t& WriteOut, uint32_t& ExceptOut, int& OutHostRc);
    bool FillFdSets(int Nfds, uint32_t Read, uint32_t Write, uint32_t Except, uint32_t All, const uint64_t* Generations,
                    uint32_t& ReadOut, fd_set& ReadSet, fd_set& WriteSet, fd_set& ExceptSet, int& Rc, int& MaxHost);
    int CollectHostReady(int Nfds, uint32_t Read, uint32_t Write, uint32_t Except, uint32_t All, uint32_t& ReadOut,
                         uint32_t& WriteOut, uint32_t& ExceptOut, fd_set& ReadSet, fd_set& WriteSet, fd_set& ExceptSet);
    bool InboxChanged(int Nfds, uint32_t Read, uint32_t All, const uint64_t* Generations);
    bool MarkSlotFlags(uint32_t Fd, bool UsedVirtualRouter, bool IsNncsSocket);
    bool IsWarmupProbe(const uint8_t* Data, size_t Length, const SocketEndpoint& Dest, bool& OutIsNatWarmup);
    void MarkDirectSendFlags(Slot& Entry, const SocketEndpoint& Dest, const uint8_t* Data, size_t Length);
    Slot* SelectRouterTargetLocked(bool IsNexPacket);
    int Finish(int Rc, uint32_t& OutGuestErr) const;
    int Fail(uint32_t GuestErr, uint32_t& OutGuestErr) const;

    bool SendViaRouter(uint32_t ToPid, const uint8_t* Data, size_t Length);
    bool HandleVirtualNncsProbe(uint32_t Fd, const uint8_t* Data, size_t Length, const SocketEndpoint& Dest);

    template <class Call> int Transfer(uint32_t Fd, uint32_t Flags, uint32_t& OutGuestErr, Call&& Invoke);

    NetPolicy Rules;
    std::mutex RouterMutex;
    RouterClient* ActiveRouter{nullptr};

    std::mutex Mutex;
    std::condition_variable InboxCv;
    std::array<Slot, SlotCount> Slots{};
};

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Net

#include "Mods/Trampoline.hpp"
#include "Mods/TrampolineDetail.hpp"

#include <atomic>
#include <cstring>

namespace SplatPortEngine::Runtime::Mods {

#if defined(__x86_64__) || defined(_M_X64)

namespace Detail = TrampolineDetail;

static void* FinalizeThunk(std::vector<uint8_t>& Code) {
    uint8_t* Mem = Detail::AllocExecBytes(nullptr, Code.size());
    if (!Mem) return nullptr;
    std::memcpy(Mem, Code.data(), Code.size());
#if !defined(_WIN32)
    __builtin___clear_cache(reinterpret_cast<char*>(Mem), reinterpret_cast<char*>(Mem + Code.size()));
#endif
    return Mem;
}

void* CreateGuestBodyBridge(uint32_t GuestAddr, void* OrigTrampoline, void* Dispatcher) {
    if (!Dispatcher) return nullptr;
    std::lock_guard Lock(Detail::TrampolineMutex());
    std::vector<uint8_t> Code;
#if defined(_WIN32)
    Code.insert(Code.end(), {0x41, 0xB8});
#else
    Code.insert(Code.end(), {0xF3, 0x0F, 0x1E, 0xFA, 0xBA});
#endif
    const size_t OffA = Code.size();
    Code.resize(OffA + 4u);
    std::memcpy(Code.data() + OffA, &GuestAddr, 4);
#if defined(_WIN32)
    Code.insert(Code.end(), {0x49, 0xB9});
#else
    Code.insert(Code.end(), {0x48, 0xB9});
#endif
    const uint64_t OrigU64 = reinterpret_cast<uintptr_t>(OrigTrampoline);
    const size_t OffO = Code.size();
    Code.resize(OffO + 8u);
    std::memcpy(Code.data() + OffO, &OrigU64, 8);
    Detail::WriteAbsJump(Code, Dispatcher);
    return FinalizeThunk(Code);
}

void* CreateDispatchBridge(uint32_t GuestAddr, void* PrevHostFn, void* Dispatcher) {
    if (!Dispatcher) return nullptr;
    std::lock_guard Lock(Detail::TrampolineMutex());
    std::vector<uint8_t> Code;
#if defined(_WIN32)
    Code.push_back(0xBA);
#else
    Code.insert(Code.end(), {0xF3, 0x0F, 0x1E, 0xFA, 0xBE});
#endif
    const size_t OffA = Code.size();
    Code.resize(OffA + 4u);
    std::memcpy(Code.data() + OffA, &GuestAddr, 4);
#if defined(_WIN32)
    Code.insert(Code.end(), {0x49, 0xB8});
#else
    Code.insert(Code.end(), {0x48, 0xBA});
#endif
    const uint64_t PrevU64 = reinterpret_cast<uintptr_t>(PrevHostFn);
    const size_t OffP = Code.size();
    Code.resize(OffP + 8u);
    std::memcpy(Code.data() + OffP, &PrevU64, 8);
    Detail::WriteAbsJump(Code, Dispatcher);
    return FinalizeThunk(Code);
}

void* CreateGuestOrigStub(uintptr_t Cookie, void* OrigDispatcher) {
    if (!OrigDispatcher) return nullptr;
    std::lock_guard Lock(Detail::TrampolineMutex());
    std::vector<uint8_t> Code;
#if defined(_WIN32)
    Code.insert(Code.end(), {0x48, 0xBA});
#else
    Code.insert(Code.end(), {0xF3, 0x0F, 0x1E, 0xFA, 0x48, 0xBE});
#endif
    const uint64_t CookieU64 = uint64_t(Cookie);
    const size_t OffC = Code.size();
    Code.resize(OffC + 8u);
    std::memcpy(Code.data() + OffC, &CookieU64, 8);
    Detail::WriteAbsJump(Code, OrigDispatcher);
    return FinalizeThunk(Code);
}

#if defined(_WIN32)
inline constexpr size_t JumpStubTargetOffset = 8u;
#else
inline constexpr size_t JumpStubTargetOffset = 16u;
#endif

void* CreateJumpStub(void* InitialTarget) {
    std::lock_guard Lock(Detail::TrampolineMutex());
    std::vector<uint8_t> Code;
#if defined(_WIN32)
    Code.insert(Code.end(), {0x66, 0x90});
#else
    Code.insert(Code.end(), {0xF3, 0x0F, 0x1E, 0xFA, 0x66, 0x0F, 0x1F, 0x44, 0x00, 0x00});
#endif
    Detail::WriteAbsJump(Code, InitialTarget);
    return FinalizeThunk(Code);
}

bool PatchJumpStubTarget(void* Stub, void* NewTarget) {
    if (!Stub) return false;
    auto* Bytes = static_cast<uint8_t*>(Stub);
    if ((reinterpret_cast<uintptr_t>(Bytes) & 15u) != 0) return false;
    if (Bytes[JumpStubTargetOffset - 6u] != 0xFFu || Bytes[JumpStubTargetOffset - 5u] != 0x25u) return false;
    std::lock_guard Lock(Detail::TrampolineMutex());
    const uint64_t Addr = reinterpret_cast<uintptr_t>(NewTarget);
    reinterpret_cast<std::atomic<uint64_t>*>(Bytes + JumpStubTargetOffset)->store(Addr, std::memory_order_release);
    return true;
}

#else
void* CreateGuestBodyBridge(uint32_t, void*, void*) {
    return nullptr;
}
void* CreateDispatchBridge(uint32_t, void*, void*) {
    return nullptr;
}
void* CreateGuestOrigStub(uintptr_t, void*) {
    return nullptr;
}
void* CreateJumpStub(void*) {
    return nullptr;
}
bool PatchJumpStubTarget(void*, void*) {
    return false;
}
#endif

} // namespace SplatPortEngine::Runtime::Mods

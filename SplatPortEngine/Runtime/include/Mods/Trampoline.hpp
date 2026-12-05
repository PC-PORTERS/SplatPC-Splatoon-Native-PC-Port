#pragma once

#include <cstdint>

namespace SplatPortEngine::Runtime::Mods {

bool InstallNativeTrampoline(void* Target, void* Detour, void** OutTrampoline, uint64_t* OutId);
bool RemoveNativeTrampoline(uint64_t Id);

void* CreateGuestBodyBridge(uint32_t GuestAddr, void* OrigTrampoline, void* Dispatcher);
void* CreateDispatchBridge(uint32_t GuestAddr, void* PrevHostFn, void* Dispatcher);
void* CreateGuestOrigStub(uintptr_t Cookie, void* OrigDispatcher);

void* CreateJumpStub(void* InitialTarget);
bool PatchJumpStubTarget(void* Stub, void* NewTarget);

} // namespace SplatPortEngine::Runtime::Mods

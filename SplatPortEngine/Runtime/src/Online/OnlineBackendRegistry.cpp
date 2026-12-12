#include "Online/OnlineBackendRegistry.hpp"
#include "Online/Backends/Offline/OfflineBackend.hpp"
#include "GameRevision.hpp"

#if SPLATPORT_GAME_REVISION == 288
#include "Online/Backends/SplatPcServer/SplatPcServerBackend.hpp"
#endif

#include <algorithm>

namespace SplatPortEngine::Runtime::Online {

OnlineBackendRegistry& OnlineBackendRegistry::Instance() {
    static OnlineBackendRegistry Registry;
    return Registry;
}

void OnlineBackendRegistry::EnsureBuiltInsRegistered() {
    std::lock_guard Lock(RegistryMutex);
    if (BuiltInsRegistered) return;
    BuiltInsRegistered = true;

    RegisterLocked<Backends::Offline::OfflineBackend>();
#if SPLATPORT_GAME_REVISION == 288
    RegisterLocked<Backends::SplatPcServer::SplatPcServerBackend>();
#endif
}

bool OnlineBackendRegistry::RegisterLocked(const Backends::BackendDescriptor& Descriptor,
                                           OnlineBackendFactory Factory) {
    if (Descriptor.Id.empty() || !Factory) return false;
    for (const auto& Entry : Entries) {
        if (Entry.Descriptor.Id == Descriptor.Id) return false;
    }
    Entries.push_back({Descriptor, Factory});
    return true;
}

bool OnlineBackendRegistry::Register(const Backends::BackendDescriptor& Descriptor, OnlineBackendFactory Factory) {
    std::lock_guard Lock(RegistryMutex);
    return RegisterLocked(Descriptor, Factory);
}

bool OnlineBackendRegistry::Unregister(std::string_view Id) {
    std::lock_guard Lock(RegistryMutex);
    const auto It = std::remove_if(Entries.begin(), Entries.end(),
                                   [&](const RegisteredOnlineBackend& E) { return E.Descriptor.Id == Id; });
    if (It == Entries.end()) return false;
    Entries.erase(It, Entries.end());
    return true;
}

void OnlineBackendRegistry::ClearForTests() {
    std::lock_guard Lock(RegistryMutex);
    Entries.clear();
    BuiltInsRegistered = false;
}

std::vector<Backends::BackendDescriptor> OnlineBackendRegistry::List() const {
    std::lock_guard Lock(RegistryMutex);
    std::vector<Backends::BackendDescriptor> Out;
    Out.reserve(Entries.size());
    for (const auto& Entry : Entries) Out.push_back(Entry.Descriptor);
    return Out;
}

bool OnlineBackendRegistry::Contains(std::string_view Id) const {
    std::lock_guard Lock(RegistryMutex);
    for (const auto& Entry : Entries) {
        if (Entry.Descriptor.Id == Id) return true;
    }
    return false;
}

std::unique_ptr<Backends::OnlineBackend> OnlineBackendRegistry::Create(std::string_view Id) const {
    std::lock_guard Lock(RegistryMutex);
    for (const auto& Entry : Entries) {
        if (Entry.Descriptor.Id == Id) return Entry.Create();
    }
    return nullptr;
}

} // namespace SplatPortEngine::Runtime::Online

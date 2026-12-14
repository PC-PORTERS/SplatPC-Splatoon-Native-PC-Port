#pragma once

#include "Online/Backends/OnlineBackend.hpp"

#include <memory>
#include <mutex>
#include <string_view>
#include <type_traits>
#include <vector>

namespace SplatPortEngine::Runtime::Online {

using OnlineBackendFactory = std::unique_ptr<Backends::OnlineBackend> (*)();

struct RegisteredOnlineBackend {
    Backends::BackendDescriptor Descriptor;
    OnlineBackendFactory Create{nullptr};
};

// Controlled registry of available online/offline backends.
class OnlineBackendRegistry {
public:
    static OnlineBackendRegistry& Instance();

    void EnsureBuiltInsRegistered();
    bool Register(const Backends::BackendDescriptor& Descriptor, OnlineBackendFactory Factory);

    template <typename TBackend> bool Register() {
        static_assert(std::is_base_of_v<Backends::OnlineBackend, TBackend>);
        return Register(TBackend::Descriptor(),
                        []() -> std::unique_ptr<Backends::OnlineBackend> { return std::make_unique<TBackend>(); });
    }

    bool Unregister(std::string_view Id);
    void ClearForTests();

    std::vector<Backends::BackendDescriptor> List() const;
    bool Contains(std::string_view Id) const;
    std::unique_ptr<Backends::OnlineBackend> Create(std::string_view Id) const;

private:
    OnlineBackendRegistry() = default;

    bool RegisterLocked(const Backends::BackendDescriptor& Descriptor, OnlineBackendFactory Factory);

    template <typename TBackend> bool RegisterLocked() {
        static_assert(std::is_base_of_v<Backends::OnlineBackend, TBackend>);
        return RegisterLocked(TBackend::Descriptor(), []() -> std::unique_ptr<Backends::OnlineBackend> {
            return std::make_unique<TBackend>();
        });
    }

    mutable std::mutex RegistryMutex;
    std::vector<RegisteredOnlineBackend> Entries;
    bool BuiltInsRegistered{false};
};

} // namespace SplatPortEngine::Runtime::Online

#pragma once

#include "SplatModApi.hpp"
#include "Ui/SubSetting.hpp"

#include <atomic>
#include <concepts>
#include <functional>
#include <memory>
#include <mutex>
#include <string_view>
#include <utility>
#include <vector>

namespace SplatPortEngine::Renderer::Ui {

class SubSettingRegistry;

class SubSettingRegistrar {
public:
    ~SubSettingRegistrar() = default;

    SubSettingRegistrar(const SubSettingRegistrar&) = delete;
    SubSettingRegistrar& operator=(const SubSettingRegistrar&) = delete;
    SubSettingRegistrar(SubSettingRegistrar&&) = delete;
    SubSettingRegistrar& operator=(SubSettingRegistrar&&) = delete;

    template <typename T, typename... Args>
        requires std::derived_from<T, SubSetting>
    SplatModHookHandle Add(Args&&... CtorArgs) {
        return Add(std::make_unique<T>(std::forward<Args>(CtorArgs)...));
    }

    SplatModHookHandle Add(std::unique_ptr<SubSetting> Setting);

private:
    friend class SubSettingRegistry;
    explicit SubSettingRegistrar(SubSettingRegistry& Owner) : Registry(Owner) {}
    SubSettingRegistry& Registry;
};

class SubSettingRegistry {
public:
    enum class ToggleResult {
        NotFound,
        Switched,
        ShouldCloseMenu,
    };

    SubSettingRegistry() = default;
    ~SubSettingRegistry() = default;

    SubSettingRegistry(const SubSettingRegistry&) = delete;
    SubSettingRegistry& operator=(const SubSettingRegistry&) = delete;
    SubSettingRegistry(SubSettingRegistry&&) = delete;
    SubSettingRegistry& operator=(SubSettingRegistry&&) = delete;

    SplatModHookHandle Register(std::unique_ptr<SubSetting> Setting);

    template <typename T, typename... Args>
        requires std::derived_from<T, SubSetting>
    SplatModHookHandle Register(Args&&... CtorArgs) {
        return Register(std::make_unique<T>(std::forward<Args>(CtorArgs)...));
    }

    bool Unregister(SplatModHookHandle Handle);
    void Clear();
    size_t Size() const;

    void EnsureBuiltInsRegistered();

    bool SelectByTitle(std::string_view Title);
    ToggleResult ToggleByTitle(std::string_view Title);
    bool SelectByHandle(SplatModHookHandle Handle);
    bool SelectFirstVisible();
    SplatModHookHandle ActiveHandle() const;
    void NotifyMenuClosed();

    void WithLockedState(
        const std::function<void(const std::vector<std::unique_ptr<SubSetting>>&, SubSettingRegistry&)>& Fn);

    SubSetting* FindByHandleLocked(SplatModHookHandle Handle) const;
    SubSetting* FindVisibleByTitleLocked(std::string_view Title) const;
    SubSetting* ActiveLocked() const;
    bool ActivateLocked(SubSetting* Target);
    bool SelectFirstVisibleLocked();

private:
    friend class SubSettingRegistrar;
    SplatModHookHandle RegisterLocked(std::unique_ptr<SubSetting> Setting);
    void EnsureBuiltInsRegisteredLocked();

    mutable std::mutex Mutex;
    std::atomic<uint64_t> NextHandle{1u};
    std::vector<std::unique_ptr<SubSetting>> Items;
    SplatModHookHandle Active{0u};
    bool BuiltInsRegistered{false};
};

SubSettingRegistry& GetSubSettingRegistry();

} // namespace SplatPortEngine::Renderer::Ui

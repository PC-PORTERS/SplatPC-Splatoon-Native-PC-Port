#include "Ui/SubSettingRegistry.hpp"
#include "Runtime/Ui/SubSettings/SubSettingRegistrar.hpp"

#include <algorithm>

namespace SplatPortEngine::Renderer::Ui {

SplatModHookHandle SubSettingRegistrar::Add(std::unique_ptr<SubSetting> Setting) {
    return Registry.RegisterLocked(std::move(Setting));
}

SplatModHookHandle SubSettingRegistry::Register(std::unique_ptr<SubSetting> Setting) {
    std::lock_guard Lock(Mutex);
    return RegisterLocked(std::move(Setting));
}

SplatModHookHandle SubSettingRegistry::RegisterLocked(std::unique_ptr<SubSetting> Setting) {
    if (!Setting) return 0u;
    const SplatModHookHandle Handle = NextHandle.fetch_add(1u, std::memory_order_relaxed);
    Setting->RegistrationHandle = Handle;
    const int Order = Setting->SortOrder();
    auto Pos =
        std::upper_bound(Items.begin(), Items.end(), Order, [](int Value, const std::unique_ptr<SubSetting>& Existing) {
            return Value < Existing->SortOrder();
        });
    Items.insert(Pos, std::move(Setting));
    return Handle;
}

bool SubSettingRegistry::Unregister(SplatModHookHandle Handle) {
    if (Handle == 0u) return false;
    std::lock_guard Lock(Mutex);
    for (auto It = Items.begin(); It != Items.end(); ++It) {
        if ((*It)->Handle() == Handle) {
            if (Active == Handle) {
                (*It)->OnDeactivate();
                Active = 0u;
            }
            Items.erase(It);
            return true;
        }
    }
    return false;
}

void SubSettingRegistry::Clear() {
    std::lock_guard Lock(Mutex);
    if (SubSetting* Cur = ActiveLocked()) Cur->OnDeactivate();
    Items.clear();
    Active = 0u;
    BuiltInsRegistered = false;
}

size_t SubSettingRegistry::Size() const {
    std::lock_guard Lock(Mutex);
    return Items.size();
}

void SubSettingRegistry::EnsureBuiltInsRegistered() {
    std::lock_guard Lock(Mutex);
    EnsureBuiltInsRegisteredLocked();
}

void SubSettingRegistry::EnsureBuiltInsRegisteredLocked() {
    if (BuiltInsRegistered) return;
    BuiltInsRegistered = true;
    SubSettingRegistrar Registrar(*this);
    Detail::RegisterBuiltInSubSettings(Registrar);
}

SubSetting* SubSettingRegistry::FindByHandleLocked(SplatModHookHandle Handle) const {
    if (Handle == 0u) return nullptr;
    for (const auto& Item : Items) {
        if (Item && Item->Handle() == Handle) return Item.get();
    }
    return nullptr;
}

SubSetting* SubSettingRegistry::FindVisibleByTitleLocked(std::string_view Title) const {
    for (const auto& Item : Items) {
        if (Item && Item->IsVisible() && Item->Title() == Title) return Item.get();
    }
    return nullptr;
}

SubSetting* SubSettingRegistry::ActiveLocked() const {
    return FindByHandleLocked(Active);
}

bool SubSettingRegistry::ActivateLocked(SubSetting* Target) {
    SubSetting* Prev = ActiveLocked();
    if (Prev == Target) return false;
    if (Prev) Prev->OnDeactivate();
    Active = Target ? Target->Handle() : 0u;
    if (Target) Target->OnActivate();
    return true;
}

bool SubSettingRegistry::SelectFirstVisibleLocked() {
    for (const auto& Item : Items) {
        if (Item && Item->IsVisible()) {
            ActivateLocked(Item.get());
            return true;
        }
    }
    ActivateLocked(nullptr);
    return false;
}

bool SubSettingRegistry::SelectByTitle(std::string_view Title) {
    std::lock_guard Lock(Mutex);
    EnsureBuiltInsRegisteredLocked();
    SubSetting* Found = FindVisibleByTitleLocked(Title);
    if (!Found) return false;
    ActivateLocked(Found);
    return true;
}

SubSettingRegistry::ToggleResult SubSettingRegistry::ToggleByTitle(std::string_view Title) {
    std::lock_guard Lock(Mutex);
    EnsureBuiltInsRegisteredLocked();
    SubSetting* Found = FindVisibleByTitleLocked(Title);
    if (!Found) return ToggleResult::NotFound;
    if (ActiveLocked() == Found) return ToggleResult::ShouldCloseMenu;
    ActivateLocked(Found);
    return ToggleResult::Switched;
}

bool SubSettingRegistry::SelectByHandle(SplatModHookHandle Handle) {
    std::lock_guard Lock(Mutex);
    SubSetting* Found = FindByHandleLocked(Handle);
    if (!Found || !Found->IsVisible()) return false;
    ActivateLocked(Found);
    return true;
}

bool SubSettingRegistry::SelectFirstVisible() {
    std::lock_guard Lock(Mutex);
    EnsureBuiltInsRegisteredLocked();
    return SelectFirstVisibleLocked();
}

SplatModHookHandle SubSettingRegistry::ActiveHandle() const {
    std::lock_guard Lock(Mutex);
    return Active;
}

void SubSettingRegistry::NotifyMenuClosed() {
    std::lock_guard Lock(Mutex);
    if (SubSetting* Cur = ActiveLocked()) Cur->OnDeactivate();
    Active = 0u;
    for (const auto& Item : Items) {
        if (Item) Item->OnMenuClosed();
    }
}

void SubSettingRegistry::WithLockedState(
    const std::function<void(const std::vector<std::unique_ptr<SubSetting>>&, SubSettingRegistry&)>& Fn) {
    std::lock_guard Lock(Mutex);
    EnsureBuiltInsRegisteredLocked();
    Fn(Items, *this);
}

SubSettingRegistry& GetSubSettingRegistry() {
    static SubSettingRegistry Instance;
    return Instance;
}

} // namespace SplatPortEngine::Renderer::Ui

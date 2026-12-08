#include "Core/HostBridgeWiring.hpp"
#include "Core/SubSettings/AmiiboSubSetting.hpp"
#include "Core/SubSettings/ControlsSubSetting.hpp"
#include "Core/SubSettings/FriendsSubSetting.hpp"
#include "Core/SubSettings/KeybindsSubSetting.hpp"
#include "Core/SubSettings/OnlineAccountSubSetting.hpp"
#include "Runtime/Ui/SubSettings/CallbackSubSetting.hpp"
#include "Runtime/Ui/SubSettings/DisplaySubSetting.hpp"
#include "Runtime/Ui/SubSettings/ModsSubSetting.hpp"
#include "Ui/ImGuiOverlay.hpp"
#include "Ui/SubSetting.hpp"
#include "Ui/SubSettingRegistry.hpp"

#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

namespace SplatPortEngine::Tests {

namespace SubSettingTestsDetail {

struct ProbeCounters {
    int Activations{0};
    int Deactivations{0};
    int MenuCloses{0};
    int Draws{0};
};

class ProbeSubSetting final : public Renderer::Ui::SubSetting {
public:
    ProbeSubSetting(std::string Name, int Order, bool Visible, ProbeCounters* Counters)
        : Name(std::move(Name)), Order(Order), Visible(Visible), Counters(Counters) {}

    std::string_view Title() const override { return Name; }
    int SortOrder() const override { return Order; }
    bool IsVisible() const override { return Visible; }

    Renderer::Ui::SubSettingAction Draw(const Renderer::Ui::SubSettingContext&) override {
        if (Counters) ++Counters->Draws;
        return Renderer::Ui::SubSettingAction::Stay;
    }

    void OnActivate() override {
        if (Counters) ++Counters->Activations;
    }

    void OnDeactivate() override {
        if (Counters) ++Counters->Deactivations;
    }

    void OnMenuClosed() override {
        if (Counters) ++Counters->MenuCloses;
    }

private:
    std::string Name;
    int Order{500};
    bool Visible{true};
    ProbeCounters* Counters{nullptr};
};

int CustomTabDrawCb(const SplatModUi* Ui, void* User) {
    if (Ui && Ui->separator) Ui->separator(Ui->user);
    return User ? *static_cast<int*>(User) : SPLATMOD_MENU_STAY;
}

const char* CustomTabStatusCb(void*) {
    return "(custom)";
}

} // namespace SubSettingTestsDetail

TEST_CASE("SubSettingRegistry maintains SortOrder, handle uniqueness, and unregistration", "[ui][subsetting]") {
    using namespace Renderer::Ui;

    SubSettingRegistry Reg;
    SubSettingTestsDetail::ProbeCounters AlphaCounters;
    SubSettingTestsDetail::ProbeCounters BetaCounters;
    SubSettingTestsDetail::ProbeCounters GammaCounters;

    REQUIRE(Reg.Register(std::unique_ptr<SubSetting>{}) == 0u);

    const SplatModHookHandle HGamma =
        Reg.Register<SubSettingTestsDetail::ProbeSubSetting>("Gamma", 300, true, &GammaCounters);
    const SplatModHookHandle HAlpha =
        Reg.Register<SubSettingTestsDetail::ProbeSubSetting>("Alpha", 100, true, &AlphaCounters);
    const SplatModHookHandle HBeta1 =
        Reg.Register<SubSettingTestsDetail::ProbeSubSetting>("Beta1", 200, true, &BetaCounters);
    const SplatModHookHandle HBeta2 = Reg.Register<SubSettingTestsDetail::ProbeSubSetting>("Beta2", 200, true, nullptr);

    REQUIRE(HGamma != 0u);
    REQUIRE(HAlpha != 0u);
    REQUIRE(HBeta1 != 0u);
    REQUIRE(HBeta2 != 0u);
    REQUIRE(HAlpha != HBeta1);
    REQUIRE(HBeta1 != HBeta2);
    REQUIRE(Reg.Size() == 4u);

    std::vector<std::string> OrderedTitles;
    Reg.WithLockedState([&](const std::vector<std::unique_ptr<SubSetting>>& Items, SubSettingRegistry&) {
        for (const auto& Item : Items) OrderedTitles.emplace_back(Item->Title());
    });
    // EnsureBuiltInsRegistered adds Display (0) and Mods (1000) inside WithLockedState.
    REQUIRE(OrderedTitles == std::vector<std::string>{"Display", "Alpha", "Beta1", "Beta2", "Gamma", "Mods"});

    REQUIRE_FALSE(Reg.Unregister(0u));
    REQUIRE_FALSE(Reg.Unregister(999999u));

    REQUIRE(Reg.SelectByHandle(HAlpha));
    REQUIRE(Reg.ActiveHandle() == HAlpha);
    REQUIRE(AlphaCounters.Activations == 1);
    REQUIRE(AlphaCounters.Deactivations == 0);

    REQUIRE(Reg.Unregister(HAlpha));
    REQUIRE(AlphaCounters.Deactivations == 1);
    REQUIRE(Reg.ActiveHandle() == 0u);
    REQUIRE_FALSE(Reg.Unregister(HAlpha));
    REQUIRE_FALSE(Reg.SelectByHandle(HAlpha));
}

TEST_CASE("SubSettingRegistry handles visibility, toggling, and lifecycle callbacks", "[ui][subsetting]") {
    using namespace Renderer::Ui;

    REQUIRE(SubSettingActionFromModResult(SPLATMOD_MENU_STAY) == SubSettingAction::Stay);
    REQUIRE(SubSettingActionFromModResult(SPLATMOD_MENU_BACK) == SubSettingAction::Back);
    REQUIRE(SubSettingActionFromModResult(SPLATMOD_MENU_QUIT) == SubSettingAction::RequestQuit);
    REQUIRE(SubSettingActionFromModResult(SPLATMOD_MENU_CLOSE) == SubSettingAction::CloseMenu);
    REQUIRE(SubSettingActionFromModResult(99) == SubSettingAction::Stay);

    SubSettingRegistry Reg;
    SubSettingTestsDetail::ProbeCounters HiddenCounters;
    SubSettingTestsDetail::ProbeCounters FirstCounters;
    SubSettingTestsDetail::ProbeCounters SecondCounters;

    const SplatModHookHandle HHidden =
        Reg.Register<SubSettingTestsDetail::ProbeSubSetting>("Hidden", -10, false, &HiddenCounters);
    const SplatModHookHandle HFirst =
        Reg.Register<SubSettingTestsDetail::ProbeSubSetting>("First", -5, true, &FirstCounters);
    const SplatModHookHandle HSecond =
        Reg.Register<SubSettingTestsDetail::ProbeSubSetting>("Second", -1, true, &SecondCounters);

    REQUIRE_FALSE(Reg.SelectByHandle(HHidden));
    REQUIRE_FALSE(Reg.SelectByTitle("Hidden"));
    REQUIRE_FALSE(Reg.SelectByTitle("DoesNotExist"));
    REQUIRE(Reg.ActiveHandle() == 0u);

    REQUIRE(Reg.SelectFirstVisible());
    REQUIRE(Reg.ActiveHandle() == HFirst);
    REQUIRE(FirstCounters.Activations == 1);
    REQUIRE(FirstCounters.Deactivations == 0);

    REQUIRE(Reg.ToggleByTitle("Hidden") == SubSettingRegistry::ToggleResult::NotFound);
    REQUIRE(Reg.ToggleByTitle("First") == SubSettingRegistry::ToggleResult::ShouldCloseMenu);
    REQUIRE(Reg.ToggleByTitle("Second") == SubSettingRegistry::ToggleResult::Switched);
    REQUIRE(Reg.ActiveHandle() == HSecond);
    REQUIRE(FirstCounters.Deactivations == 1);
    REQUIRE(SecondCounters.Activations == 1);

    Reg.NotifyMenuClosed();
    REQUIRE(Reg.ActiveHandle() == 0u);
    REQUIRE(SecondCounters.Deactivations == 1);
    REQUIRE(HiddenCounters.MenuCloses == 1);
    REQUIRE(FirstCounters.MenuCloses == 1);
    REQUIRE(SecondCounters.MenuCloses == 1);

    REQUIRE(Reg.SelectByHandle(HFirst));
    REQUIRE(FirstCounters.Activations == 2);
    Reg.Clear();
    REQUIRE(FirstCounters.Deactivations == 2);
    REQUIRE(Reg.ActiveHandle() == 0u);
    REQUIRE(Reg.Size() == 0u);
}

TEST_CASE("Built-in and Runtime SubSettings register cleanly in expected order", "[ui][subsetting][runtime]") {
    using namespace Renderer::Ui;

    SubSettingRegistry Reg;
    Runtime::RegisterRuntimeSubSettings(Reg);
    Reg.EnsureBuiltInsRegistered();
    Reg.EnsureBuiltInsRegistered();

    std::vector<std::string> Titles;
    Reg.WithLockedState([&](const std::vector<std::unique_ptr<SubSetting>>& Items, SubSettingRegistry&) {
        for (const auto& Item : Items) Titles.emplace_back(Item->Title());
    });
    REQUIRE(Titles ==
            std::vector<std::string>{"Display", "Controls", "Keybinds", "Friends", "Online Account", "amiibo", "Mods"});

    Runtime::Detail::FriendsSubSetting Friends;
    const char* Badge = Friends.StatusBadge();
    REQUIRE(Badge != nullptr);
    REQUIRE((std::string_view(Badge) == "(online)" || std::string_view(Badge) == "(offline)"));

    Detail::ModsSubSetting Mods;
    REQUIRE(Mods.Title() == "Mods");
    REQUIRE(Mods.HeaderTitle() == "Mods");
    Mods.OnDeactivate();
    Mods.OnMenuClosed();
    REQUIRE(Mods.HeaderTitle() == "Mods");

    Runtime::Detail::KeybindsSubSetting Keybinds;
    REQUIRE(Keybinds.Title() == "Keybinds");
    Keybinds.OnDeactivate();
    Keybinds.OnMenuClosed();
    REQUIRE_FALSE(IsInputCaptureActive());

    Runtime::Detail::ControlsSubSetting Controls;
    Runtime::Detail::OnlineAccountSubSetting OnlineAccount;
    Runtime::Detail::AmiiboSubSetting Amiibo;
    REQUIRE(Controls.Draw(SubSettingContext{nullptr}) == SubSettingAction::Stay);
    REQUIRE(OnlineAccount.Draw(SubSettingContext{nullptr}) == SubSettingAction::Stay);
    REQUIRE(Amiibo.Draw(SubSettingContext{nullptr}) == SubSettingAction::Stay);
}

TEST_CASE("CallbackSubSetting and RegisterSettingsTab bridge through SubSettingRegistry", "[ui][subsetting]") {
    using namespace Renderer::Ui;

    int ReturnCode = SPLATMOD_MENU_QUIT;
    SplatModUi FakeUi{};
    FakeUi.separator = [](void*) {};

    Detail::CallbackSubSetting EmptyTitle("", &SubSettingTestsDetail::CustomTabDrawCb, nullptr, &ReturnCode);
    REQUIRE(EmptyTitle.Title() == "Settings");
    REQUIRE(EmptyTitle.StatusBadge() == nullptr);
    REQUIRE(EmptyTitle.SortOrder() == 500);
    REQUIRE(EmptyTitle.Draw(SubSettingContext{&FakeUi}) == SubSettingAction::RequestQuit);

    ReturnCode = SPLATMOD_MENU_BACK;
    Detail::CallbackSubSetting Named("Custom", &SubSettingTestsDetail::CustomTabDrawCb,
                                     &SubSettingTestsDetail::CustomTabStatusCb, &ReturnCode, 250);
    REQUIRE(Named.Title() == "Custom");
    REQUIRE(std::string_view(Named.StatusBadge()) == "(custom)");
    REQUIRE(Named.SortOrder() == 250);
    REQUIRE(Named.Draw(SubSettingContext{&FakeUi}) == SubSettingAction::Back);

    const SplatModHookHandle Handle = RegisterSettingsTab("TestCustomTab", &SubSettingTestsDetail::CustomTabDrawCb,
                                                          &SubSettingTestsDetail::CustomTabStatusCb, &ReturnCode);
    REQUIRE(Handle != 0u);

    auto& GlobalReg = GetSubSettingRegistry();
    REQUIRE(GlobalReg.SelectByTitle("TestCustomTab"));
    REQUIRE(GlobalReg.ActiveHandle() == Handle);
    REQUIRE(GlobalReg.ToggleByTitle("TestCustomTab") == SubSettingRegistry::ToggleResult::ShouldCloseMenu);

    REQUIRE(UnregisterSettingsTab(Handle));
    REQUIRE_FALSE(UnregisterSettingsTab(Handle));
    REQUIRE_FALSE(GlobalReg.SelectByTitle("TestCustomTab"));
    GlobalReg.NotifyMenuClosed();
}

} // namespace SplatPortEngine::Tests

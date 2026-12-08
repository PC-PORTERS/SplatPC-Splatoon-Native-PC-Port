#include "Runtime/Ui/SubSettings/CallbackSubSetting.hpp"
#include "Runtime/Ui/ImGuiDetail.hpp"

#include <utility>

namespace SplatPortEngine::Renderer::Ui::Detail {

CallbackSubSetting::CallbackSubSetting(std::string TitleValue, SplatModMenuPageCallback DrawCb,
                                       SplatModMenuStatusCallback StatusCb, void* UserPtr, int Order)
    : TitleValue(TitleValue.empty() ? "Settings" : std::move(TitleValue)), DrawCb(DrawCb), StatusCb(StatusCb),
      UserPtr(UserPtr), Order(Order) {}

std::string_view CallbackSubSetting::Title() const {
    return TitleValue;
}

const char* CallbackSubSetting::StatusBadge() const {
    return StatusCb ? StatusCb(UserPtr) : nullptr;
}

int CallbackSubSetting::SortOrder() const {
    return Order;
}

SubSettingAction CallbackSubSetting::Draw(const SubSettingContext& Context) {
    if (!DrawCb) return SubSettingAction::Stay;
    const SplatModUi* Ui = Context.ModUi ? Context.ModUi : &GetModUiAdapter();
    return SubSettingActionFromModResult(DrawCb(Ui, UserPtr));
}

} // namespace SplatPortEngine::Renderer::Ui::Detail

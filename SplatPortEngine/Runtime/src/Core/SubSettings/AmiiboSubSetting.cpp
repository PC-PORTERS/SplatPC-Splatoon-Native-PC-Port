#include "Core/SubSettings/AmiiboSubSetting.hpp"
#include "Cafe/NnNfp.hpp"
#include "Ui/ImGuiOverlay.hpp"

#include <algorithm>

namespace SplatPortEngine::Runtime::Detail {

namespace {

void ListAmiiboDir(AmiiboUiState& B) {
    std::error_code Ec;
    std::filesystem::create_directories("amiibo", Ec);
    B.Dir = std::filesystem::absolute(B.Dir, Ec);
    B.Folders.clear();
    B.Dumps.clear();
    for (std::filesystem::directory_iterator It(B.Dir, std::filesystem::directory_options::skip_permission_denied, Ec),
         End;
         !Ec && It != End; It.increment(Ec)) {
        if (It->is_directory(Ec))
            B.Folders.push_back(It->path());
        else if (It->path().extension() == ".bin" || It->path().extension() == ".BIN")
            B.Dumps.push_back(It->path());
    }
    std::sort(B.Folders.begin(), B.Folders.end());
    std::sort(B.Dumps.begin(), B.Dumps.end());
    B.Listed = true;
}

bool PlaceAmiibo(AmiiboUiState& B, const std::filesystem::path& File) {
    Cafe::NfpTag Tag;
    if (!Cafe::NfpLoadDump(File, Tag, B.Error)) return false;
    B.Error.clear();
    B.Dir = File.parent_path();
    B.Listed = false;
    if (Cafe::NfpTouch(Tag)) {
        Renderer::Ui::SetMenuOpen(false);
        return true;
    }
    return false;
}

} // namespace

std::string_view AmiiboSubSetting::Title() const {
    return "amiibo";
}

int AmiiboSubSetting::SortOrder() const {
    return 500;
}

Renderer::Ui::SubSettingAction AmiiboSubSetting::Draw(const Renderer::Ui::SubSettingContext& Context) {
    const SplatModUi* Ui = Context.ModUi;
    if (!Ui) return Renderer::Ui::SubSettingAction::Stay;

    if (!State.Listed) ListAmiiboDir(State);
    Ui->text_wrapped(Ui->user, "Choose an amiibo dump (.bin) to place on the GamePad NFC touchpoint.");
    Ui->text(Ui->user, State.Dir.string().c_str());
    Ui->input_text(Ui->user, "Dump path", "or paste .bin path", State.PathInput, sizeof(State.PathInput));
    Ui->same_line(Ui->user);
    if (Ui->button(Ui->user, "Open", 0.0f) && State.PathInput[0]) {
        std::string P = State.PathInput;
        std::erase(P, '"');
        if (PlaceAmiibo(State, P)) return Renderer::Ui::SubSettingAction::Back;
    }
    if (!State.Error.empty()) Ui->text_colored(Ui->user, 0.95f, 0.4f, 0.4f, 1.0f, State.Error.c_str());
    Ui->separator(Ui->user);

    if (State.Dir.has_parent_path() && State.Dir.parent_path() != State.Dir && Ui->button(Ui->user, "[..]", 0.0f)) {
        State.Dir = State.Dir.parent_path();
        ListAmiiboDir(State);
    }
    for (const auto& Dir : State.Folders) {
        const std::string Lbl = "[" + Dir.filename().string() + "]";
        if (Ui->button(Ui->user, Lbl.c_str(), 0.0f)) {
            State.Dir = Dir;
            ListAmiiboDir(State);
        }
    }
    for (const auto& Dump : State.Dumps) {
        if (Ui->button(Ui->user, Dump.filename().string().c_str(), 0.0f)) {
            if (PlaceAmiibo(State, Dump)) return Renderer::Ui::SubSettingAction::Back;
        }
    }
    if (State.Folders.empty() && State.Dumps.empty()) Ui->text(Ui->user, "No .bin files in this folder.");
    return Renderer::Ui::SubSettingAction::Stay;
}

} // namespace SplatPortEngine::Runtime::Detail

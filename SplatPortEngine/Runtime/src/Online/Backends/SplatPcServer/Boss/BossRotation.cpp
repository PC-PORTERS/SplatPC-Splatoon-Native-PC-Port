#include "Online/Backends/SplatPcServer/Boss/BossScheduleDetail.hpp"
#include "Online/Backends/SplatPcServer/Boss/PyRandom.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <set>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Boss {
namespace BossDetail {

const std::vector<std::pair<std::string, int>>& Maps() {
    static const std::vector<std::pair<std::string, int>> M = {
        {"Fld_Crank00", 0},     {"Fld_Warehouse00", 1}, {"Fld_SeaPlant00", 2}, {"Fld_UpDown00", 3},
        {"Fld_SkatePark00", 4}, {"Fld_Athletic00", 5},  {"Fld_Amida00", 6},    {"Fld_Maze00", 7},
        {"Fld_Tuzura00", 8},    {"Fld_Ruins00", 9},     {"Fld_Kaisou00", 10},  {"Fld_Jyoheki00", 11},
        {"Fld_Pivot00", 12},    {"Fld_Office00", 13},   {"Fld_Quarry00", 14},  {"Fld_Hiagari00", 15},
    };
    return M;
}

const std::vector<std::string>& Rules() {
    static const std::vector<std::string> R = {"cPnt", "cVar", "cVlf", "cVgl"};
    return R;
}

const std::vector<int>& WeaponSets() {
    static const std::vector<int> W = {1000, 1001, 1002, 1020, 1021, 1042, 1060, 1061, 1062, 1072, 1081, 1091,
                                       1110, 1111, 1130, 1131, 1132, 1150, 1151, 1160, 1161, 1170, 1171, 1172,
                                       2000, 2001, 2012, 2030, 2031, 2032, 2040, 2041, 3000, 3001, 3002, 3010,
                                       3011, 3020, 3021, 4002, 4012, 4022, 4031, 4040, 4041, 4050, 4051, 4052,
                                       5000, 5001, 5002, 5010, 5011, 5012, 5020, 5021};
    return W;
}

const std::vector<const char*>& Regions() {
    static const std::vector<const char*> R = {"None", "JP", "US", "EU", "CN", "KR", "TW"};
    return R;
}

const std::vector<const char*>& Langs() {
    static const std::vector<const char*> L = {"None", "ja", "en", "fr", "de", "it", "es",
                                               "ch",   "ko", "nl", "pt", "ru", "ta"};
    return L;
}

SchedulePlan MapId(const SchedulePlan& M) {
    if (M.is_boolean()) return M;
    if (M.is_number_integer() && M.get<int64_t>() >= 0 && M.get<int64_t>() <= 15) return M;
    if (M.is_string()) {
        std::string Name = M.get<std::string>();
        if (Name.size() > 4 && Name.compare(Name.size() - 4, 4, "_Vss") == 0) Name.resize(Name.size() - 4);
        for (const auto& [MapName, Id] : Maps()) {
            if (MapName == Name) return Id;
        }
    }
    Fail("unknown map " + M.dump());
}

std::string RuleName(const SchedulePlan& R) {
    if (R.is_string() && std::find(Rules().begin(), Rules().end(), R.get<std::string>()) != Rules().end())
        return R.get<std::string>();
    Fail("unknown rule " + R.dump());
}

std::string DateText(const SchedulePlan& Value) {
    if (!Value.is_string()) Fail("dates must be ISO text");
    return Value.get<std::string>();
}

SchedulePlan MergedPlan(const SchedulePlan& Defaults, const SchedulePlan& Input) {
    SchedulePlan Out = Defaults;
    for (const auto& [K, V] : Input.items()) Out[K] = V;
    return Out;
}

SchedulePlan ReadPlanFile(const std::filesystem::path& Path, const SchedulePlan& Defaults) {
    std::error_code Ec;
    if (!std::filesystem::exists(Path, Ec)) {
        std::filesystem::create_directories(Path.parent_path(), Ec);
        std::ofstream(Path, std::ios::binary) << Defaults.dump(2);
    }
    std::ifstream In(Path, std::ios::binary);
    const std::string Text((std::istreambuf_iterator<char>(In)), std::istreambuf_iterator<char>());
    SchedulePlan Plan = SchedulePlan::parse(Text);
    if (!Plan.is_object()) Fail(Path.filename().string() + ": JSON must hold an object");
    return Plan;
}

bool WriteFileAtomic(const std::filesystem::path& Path, std::filesystem::path Tmp, const std::string& Content) {
#if defined(_WIN32)
    Tmp += "." + std::to_string(_getpid());
#else
    Tmp += "." + std::to_string(int(getpid()));
#endif
    std::error_code Ec;
    std::filesystem::create_directories(Path.parent_path(), Ec);
    {
        std::ofstream Out(Tmp, std::ios::binary | std::ios::trunc);
        if (!Out || !Out.write(Content.data(), std::streamsize(Content.size())) || !Out.flush()) return false;
    }
    std::filesystem::rename(Tmp, Path, Ec);
    return !Ec;
}

} // namespace BossDetail

class RotationDecks {
public:
    explicit RotationDecks(std::vector<SchedulePlan> Pool) : Pool_(std::move(Pool)) {}
    const std::vector<SchedulePlan>& Get(int64_t Cycle) {
        const size_t PerCycle = Pool_.size() / 4;
        while (int64_t(Decks_.size()) <= Cycle) {
            const int64_t C = int64_t(Decks_.size());
            std::vector<SchedulePlan> Cards = Pool_;
            PyRandom("splatoon-rotation-" + std::to_string(C)).Shuffle(Cards);
            if (!Decks_.empty()) {
                const auto& Last = Decks_.back();
                std::set<std::string> Prev;
                for (size_t I = 4 * PerCycle - 4; I < 4 * PerCycle && I < Last.size(); ++I) Prev.insert(Last[I].dump());
                std::stable_partition(Cards.begin(), Cards.end(),
                                      [&](const SchedulePlan& M) { return !Prev.count(M.dump()); });
            }
            Decks_.push_back(std::move(Cards));
        }
        return Decks_[size_t(Cycle)];
    }

private:
    std::vector<SchedulePlan> Pool_;
    std::vector<std::vector<SchedulePlan>> Decks_;
};

SchedulePlan DefaultSchedulePlan() {
    SchedulePlan MapsArr = SchedulePlan::array();
    for (const auto& [Name, Id] : BossDetail::Maps()) MapsArr.push_back(Name);
    return {{"start", "now"},
            {"phase_hours", 4},
            {"days", 14},
            {"rotation", SchedulePlan::array()},
            {"map_pool", MapsArr},
            {"ranked_rules", {"cVar", "cVlf", "cVgl"}},
            {"weapon_unlock", "start"},
            {"maps_open", MapsArr},
            {"available_since", "2015-05-28T00:00:00Z"}};
}

static SchedulePlan RotationPhase(const SchedulePlan& Rotation, int64_t G) {
    SchedulePlan P =
        Rotation[size_t(((G % int64_t(Rotation.size())) + int64_t(Rotation.size())) % int64_t(Rotation.size()))];
    if (!P.is_object()) BossDetail::Fail("rotation entries must be objects");
    return P;
}

static SchedulePlan GeneratedPhase(RotationDecks& Decks, const std::vector<SchedulePlan>& Pool,
                                   const std::vector<std::string>& RankedRules, int64_t G) {
    const int64_t PerCycle = int64_t(Pool.size() / 4);
    const int64_t Cycle = BossDetail::FloorDiv(G, PerCycle), Slot = G - Cycle * PerCycle;
    const auto& Deck = Decks.Get(Cycle);
    const auto RuleIdx =
        size_t(((G % int64_t(RankedRules.size())) + int64_t(RankedRules.size())) % int64_t(RankedRules.size()));
    return {{"regular", {Deck[size_t(4 * Slot)], Deck[size_t(4 * Slot + 1)]}},
            {"ranked_rule", RankedRules[RuleIdx]},
            {"ranked", {Deck[size_t(4 * Slot + 2)], Deck[size_t(4 * Slot + 3)]}}};
}

static SchedulePlan BuildPhase(const SchedulePlan& P, int64_t Hours) {
    SchedulePlan Regular = SchedulePlan::array(), Ranked = SchedulePlan::array();
    for (const auto& M : P.value("regular", SchedulePlan::array()))
        Regular.push_back({{"MapID", BossDetail::MapId(M)}});
    for (const auto& M : P.value("ranked", SchedulePlan::array())) Ranked.push_back({{"MapID", BossDetail::MapId(M)}});
    if (Regular.empty() || Regular.size() > 3 || Ranked.size() > 3) BossDetail::Fail("phase map count invalid");
    return {{"Time", Hours},
            {"RegularRule", "cPnt"},
            {"RegularStages", Regular},
            {"GachiRule", BossDetail::RuleName(P.contains("ranked_rule") ? P["ranked_rule"] : SchedulePlan("cVar"))},
            {"GachiStages", Ranked}};
}

static SchedulePlan BuildUnlocks(const SchedulePlan& Plan, const std::string& Past) {
    SchedulePlan Unlocks = SchedulePlan::array();
    const auto& Unlock = Plan["weapon_unlock"];
    if (Unlock == "start") {
        for (int Set : BossDetail::WeaponSets()) Unlocks.push_back({{"WeaponSetID", Set}, {"Date", Past}});
    } else if (Unlock.is_object()) {
        for (const auto& [Set, Date] : Unlock.items())
            Unlocks.push_back({{"WeaponSetID", BossDetail::ToInt(SchedulePlan(Set), "weapon set id")},
                               {"Date", FormatIsoDate(ParseIsoDate(BossDetail::DateText(Date)))}});
    } else {
        BossDetail::Fail("weapon_unlock must be start or object");
    }
    return Unlocks;
}

SchedulePlan BuildSchedule(const SchedulePlan& Input, int64_t NowMicros) {
    const SchedulePlan Plan = BossDetail::MergedPlan(DefaultSchedulePlan(), Input);
    const int64_t Hours = BossDetail::ToInt(Plan["phase_hours"], "phase_hours");
    if (Hours < 1 || Hours > 24) BossDetail::Fail("phase_hours must be 1..24");
    const int64_t Phase = Hours * 3600 * BossDetail::SecondUs;
    int64_t Start = 0, First = 0;
    if (Plan["start"] == "now") {
        First = BossDetail::FloorDiv(NowMicros - BossDetail::EpochUs, Phase);
        Start = BossDetail::EpochUs + First * Phase;
    } else {
        Start = ParseIsoDate(BossDetail::DateText(Plan["start"]));
    }
    const int64_t Count = std::min<int64_t>(
        256, std::max<int64_t>(1, BossDetail::FloorDiv(BossDetail::ToInt(Plan["days"], "days") * 24, Hours)));
    std::vector<std::string> RankedRules;
    for (const auto& R : Plan["ranked_rules"]) RankedRules.push_back(BossDetail::RuleName(R));
    const auto& Rotation = Plan["rotation"];
    const bool Fixed = BossDetail::Truthy(Rotation);
    if (Fixed && !Rotation.is_array()) BossDetail::Fail("rotation must be a list");

    std::vector<SchedulePlan> Pool;
    if (!Fixed) {
        for (const auto& M : Plan["map_pool"]) Pool.push_back(BossDetail::MapId(M));
        if (Pool.size() < 4) BossDetail::Fail("map_pool needs at least 4 maps");
        if (RankedRules.empty()) BossDetail::Fail("ranked_rules is empty");
    }
    RotationDecks Decks(Pool);
    SchedulePlan Phases = SchedulePlan::array();
    for (int64_t I = 0; I < Count; ++I) {
        const int64_t G = First + I;
        const SchedulePlan P = Fixed ? RotationPhase(Rotation, G) : GeneratedPhase(Decks, Pool, RankedRules, G);
        Phases.push_back(BuildPhase(P, Hours));
    }
    const std::string Past = FormatIsoDate(
        std::min(ParseIsoDate(BossDetail::DateText(Plan["available_since"])), Start - 86400 * BossDetail::SecondUs));
    const SchedulePlan Unlocks = BuildUnlocks(Plan, Past);
    SchedulePlan Open = SchedulePlan::array(), FirstRules = SchedulePlan::array();
    for (const auto& M : Plan["maps_open"]) Open.push_back({{"MapID", BossDetail::MapId(M)}, {"Date", Past}});
    for (const char* R : {"cVar", "cVlf", "cVgl"}) FirstRules.push_back({{"GachiRule", R}, {"Date", Past}});
    return {{"Version", 3},           {"DateTime", FormatIsoDate(Start)}, {"Phases", Phases}, {"WeaponUnlock", Unlocks},
            {"MapFirstAppear", Open}, {"RuleFirstAppear", FirstRules}};
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Boss

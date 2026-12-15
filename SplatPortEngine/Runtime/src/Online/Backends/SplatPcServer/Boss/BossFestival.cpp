#include "Online/Backends/SplatPcServer/Boss/BossScheduleDetail.hpp"
#include "Online/Backends/SplatPcServer/Boss/Byaml.hpp"
#include "Utils.hpp"

#include <algorithm>
#include <cstdio>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Boss {

static SchedulePlan LocalizedTexts(const SchedulePlan& Texts) {
    SchedulePlan Fallback = Texts.contains("en") ? Texts["en"] : SchedulePlan();
    if (!BossDetail::Truthy(Fallback)) Fallback = Texts.begin().value();
    SchedulePlan Out = SchedulePlan::object();
    for (const char* Region : BossDetail::Regions()) {
        for (const char* Lang : BossDetail::Langs())
            Out[std::string(Region) + Lang] = Texts.contains(Lang) ? Texts[Lang] : Fallback;
    }
    return Out;
}

static std::string ParseColorStr(const SchedulePlan& Text) {
    if (!Text.is_string()) BossDetail::Fail("color must be 4 numeric values");
    const std::string All = Text.get<std::string>();
    std::vector<double> Parts;
    size_t Start = 0;
    while (true) {
        const size_t Comma = All.find(',', Start);
        std::string Part = All.substr(Start, Comma == std::string::npos ? std::string::npos : Comma - Start);
        Part.erase(0, Part.find_first_not_of(" \t\r\n"));
        if (!Part.empty()) Part.erase(Part.find_last_not_of(" \t\r\n") + 1);
        char* End = nullptr;
        const double V = std::strtod(Part.c_str(), &End);
        if (Part.empty() || !End || *End || Part.find_first_of("xX") != std::string::npos)
            BossDetail::Fail("invalid color component");
        Parts.push_back(V);
        if (Comma == std::string::npos) break;
        Start = Comma + 1;
    }
    if (Parts.size() != 4 || !std::all_of(Parts.begin(), Parts.end(), [](double P) { return P >= 0.0 && P <= 1.0; }))
        BossDetail::Fail("color must have 4 values 0-1");
    std::string Out;
    for (double P : Parts) {
        char Buf[32];
        std::snprintf(Buf, sizeof(Buf), "%g", P);
        if (!Out.empty()) Out += ',';
        Out += Buf;
    }
    return Out;
}

SchedulePlan DefaultFestivalPlan() {
    return {{"id", 1000},
            {"announce", "2099-01-01T00:00:00Z"},
            {"start", "2099-01-02T00:00:00Z"},
            {"end", "2099-01-03T00:00:00Z"},
            {"result", "2099-01-03T06:00:00Z"},
            {"rule", "cPnt"},
            {"stages", {"Fld_Crank00", "Fld_Warehouse00", "Fld_SeaPlant00"}},
            {"teams",
             {{{"name", {{"fr", "Chats"}, {"en", "Cats"}}},
               {"short", {{"fr", "Chats"}, {"en", "Cats"}}},
               {"color", "0.85,0.2,0.55,1"}},
              {{"name", {{"fr", "Chiens"}, {"en", "Dogs"}}},
               {"short", {{"fr", "Chiens"}, {"en", "Dogs"}}},
               {"color", "0.2,0.75,0.25,1"}}}},
            {"neutral_color", "0.5,0.5,0.5,1"},
            {"countries", SchedulePlan::array()}};
}

static std::vector<int64_t> FestivalDates(const SchedulePlan& Plan) {
    std::vector<int64_t> Dates;
    for (const char* Key : {"announce", "start", "end", "result"}) {
        if (!Plan[Key].is_string()) BossDetail::Fail("festival dates must be ISO strings");
        Dates.push_back(ParseIsoDate(Plan[Key].get<std::string>()));
    }
    for (size_t I = 0; I + 1 < Dates.size(); ++I) {
        if (!(Dates[I] < Dates[I + 1])) BossDetail::Fail("dates must satisfy announce < start < end < result");
    }
    return Dates;
}

static SchedulePlan BuildTeams(const SchedulePlan& Plan) {
    const auto& TeamsIn = Plan["teams"];
    if (!TeamsIn.is_array() || TeamsIn.size() != 2) BossDetail::Fail("exactly 2 teams required");
    SchedulePlan Teams = SchedulePlan::array();
    for (const auto& Team : TeamsIn) {
        if (!Team.is_object() || !Team.contains("name") || !Team.contains("color"))
            BossDetail::Fail("invalid team definition");
        Teams.push_back({{"Name", LocalizedTexts(Team["name"])},
                         {"ShortName", LocalizedTexts(Team.contains("short") ? Team["short"] : Team["name"])},
                         {"Color", ParseColorStr(Team["color"])}});
    }
    Teams.push_back({{"Color", ParseColorStr(Plan["neutral_color"])}});
    return Teams;
}

static SchedulePlan BuildNews() {
    SchedulePlan News = SchedulePlan::array();
    for (const char* Type : {"Announce", "Start", "ResultA", "ResultB"}) {
        SchedulePlan Item = {{"NewsType", Type}};
        for (const char* Region : BossDetail::Regions()) {
            for (const char* Lang : BossDetail::Langs()) Item[std::string(Region) + Lang] = SchedulePlan::array();
        }
        News.push_back(Item);
    }
    return News;
}

SchedulePlan BuildFestival(const SchedulePlan& Input) {
    const SchedulePlan Plan = BossDetail::MergedPlan(DefaultFestivalPlan(), Input);
    const std::vector<int64_t> Dates = FestivalDates(Plan);
    SchedulePlan Stages = SchedulePlan::array();
    for (const auto& M : Plan["stages"]) Stages.push_back({{"MapID", BossDetail::MapId(M)}});
    if (Stages.empty() || Stages.size() > 3) BossDetail::Fail("1-3 stages");
    const SchedulePlan Teams = BuildTeams(Plan);
    const SchedulePlan News = BuildNews();
    SchedulePlan Data = {{"Version", 0},
                         {"FestivalId", BossDetail::ToInt(Plan["id"], "id")},
                         {"Teams", Teams},
                         {"Rule", BossDetail::RuleName(Plan["rule"])},
                         {"Stages", Stages},
                         {"Time",
                          {{"Announce", FormatIsoDate(Dates[0])},
                           {"Start", FormatIsoDate(Dates[1])},
                           {"End", FormatIsoDate(Dates[2])},
                           {"Result", FormatIsoDate(Dates[3])}}},
                         {"News", News}};
    if (BossDetail::Truthy(Plan["countries"])) {
        SchedulePlan Countries = SchedulePlan::array();
        for (const auto& C : Plan["countries"]) Countries.push_back(C.is_string() ? C.get<std::string>() : C.dump());
        Data["Country"] = Countries;
    }
    return Data;
}

std::string EmptyBfres(const std::string& Name) {
    std::string Blob(0x6Cu, '\0');
    auto Put = [&](size_t At, uint32_t V) {
        for (int I = 0; I < 4; ++I) Blob[At + I] = char(V >> (24 - 8 * I));
    };
    Blob.replace(0, 4, "FRES");
    Put(4, 0x03050003u);
    Blob[8] = char(0xFE);
    Blob[9] = char(0xFF);
    Blob[10] = 0;
    Blob[11] = 0x10;
    std::string Strings(4, '\0');
    for (int I = 0; I < 4; ++I) Strings[I] = char(uint32_t(Name.size()) >> (24 - 8 * I));
    Strings += Name;
    Strings += '\0';
    Strings.append((4 - Strings.size() % 4) % 4, '\0');
    Put(0x10, 0x2000u);
    Put(0x14, 0x6Cu + 4u - 0x14u);
    Put(0x18, static_cast<uint32_t>(Strings.size()));
    Put(0x1C, 0x6Cu - 0x1Cu);
    Blob += Strings;
    Put(0x0C, static_cast<uint32_t>(Blob.size()));
    return Blob;
}

std::vector<std::string> WriteBossFiles(const std::filesystem::path& BossDir, int64_t NowMicros) {
    std::vector<std::string> Problems;
    try {
        const std::string Blob = ByamlDump(
            BuildSchedule(BossDetail::ReadPlanFile(BossDir / "planning.json", DefaultSchedulePlan()), NowMicros));
        if (!Utils::WriteFileAtomic(BossDir / "schdat2" / "VSSetting.byaml", BossDir / "schdat2" / "VSSetting.tmp",
                                    Blob))
            Problems.push_back("cannot write VSSetting.byaml");
    } catch (const std::exception& E) {
        Problems.push_back(std::string("planning.json: ") + E.what());
    }
    try {
        const auto Data = BuildFestival(BossDetail::ReadPlanFile(BossDir / "festival.json", DefaultFestivalPlan()));
        char IdBuf[24];
        std::snprintf(IdBuf, sizeof(IdBuf), "%04lld", static_cast<long long>(Data["FestivalId"].get<int64_t>()));
        const auto Dir = BossDir / "optdat2";
        for (const auto& [FileName, Content] : std::vector<std::pair<std::string, std::string>>{
                 {"Festival.byaml", ByamlDump(Data)},
                 {"HapTexture.bfres", EmptyBfres(std::string("HapTexture_") + IdBuf)},
                 {"PanelTexture.bfres", EmptyBfres(std::string("PanelTexture_") + IdBuf)}}) {
            if (!Utils::WriteFileAtomic(Dir / FileName, Dir / (FileName + ".tmp"), Content))
                Problems.push_back("cannot write " + FileName);
        }
    } catch (const std::exception& E) {
        Problems.push_back(std::string("festival.json: ") + E.what());
    }
    return Problems;
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer::Boss

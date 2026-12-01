#define NOMINMAX
#include <windows.h>
#include "ModContract.h"
#include "GameHint.h"
#include "TEWButtonWidget.h"
#include <climits>
#include <cmath>
#include <ctime>
#include "Features.h"
#include "TEWLabel.h"
#include "LevPacket.h"
#include <array>
#include <execution>
#include <unordered_map>
#include <unordered_set>
#include "TEWGuageWidget.h"
#include <chrono>
#include "CInfoPacket.h"
#include "SuPacket.h"
#include "TEWGraphicButtonWidget.h"
#include "TNTIconWidget.h"
#include "Records.h"
#include "GameData.h"
#include <cstring>
#include <cstdio>
#include <filesystem>
#include "WidgetKit.h"
#include "RaidHistory.h"
#include "ChatClient.h"
#include <fstream>
#include <algorithm>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <vector>

// EXP Session Tracker Mod
// Tracks EXP gained, loot collected (gold and items)
// Tracks damage done by party members, amount of consumables used.
namespace {
    struct PlayerInfo {
        std::wstring playerName;
        int damage{};
    };
    enum SessionState {
        STOPPED,
        RUNNING,
        PAUSED
    };
    const ModHost* CachedHost = nullptr;
    constexpr ModClassRequirement Requirements[] = {
        {TNTIconWidget::ClassName, TNTIconWidget::Version, TNTIconWidget::ExpectedSize},
        {TEWGraphicButtonWidget::ClassName, TEWGraphicButtonWidget::Version, TEWGraphicButtonWidget::ExpectedSize},
        {TEWGuageWidget::ClassName, TEWGuageWidget::Version, TEWGuageWidget::ExpectedSize},
        {TEWLabel::ClassName, TEWLabel::Version, TEWLabel::ExpectedSize},

    };
    wchar_t windowTitle[] = L"EXP Session Tracker";
    TEWCustomPanelWidget* sessionTracker;

    TEWGraphicButtonWidget* toggleSessionButton;
    TEWLabel* toggleSessionLabel;

    TEWGraphicButtonWidget* resetSessionButton;

    TEWLabel* timerText;
    TEWLabel* expText;
    TEWLabel* axpText;

    TEWLabel* healthPotText;
    TEWLabel* manaPotText;
    TEWLabel* petGAText;
    TEWLabel* partnerGAText;

    TLBSWidget* player1Container;
    TEWGuageWidget* player1Guage;
    TEWLabel* player1Name;
    TEWLabel* player1DMG;

    TLBSWidget* player2Container;
    TEWGuageWidget* player2Guage;
    TEWLabel* player2Name;
    TEWLabel* player2DMG;

    TLBSWidget* player3Container;
    TEWGuageWidget* player3Guage;
    TEWLabel* player3Name;
    TEWLabel* player3DMG;

    SessionState currentSessionState = STOPPED;
    std::unordered_map<int, PlayerInfo>partyDamages;
    int localPlayerID;
    std::wstring localPlayerName;

    int64_t startSeconds;
    int64_t savedSeconds;

    float currentEXP;
    float startEXP;
    float savedEXP;

    float currentAXP;
    long LevCharacter = 0;
    float startAXP;
    float savedAXP;

    bool tempInvisible = false;

    struct ExpRecord {
        long Character = 0;
        int64_t Start = 0;
        int64_t End = 0;
        int64_t ActiveMs = 0;
        double LevelFrom = 0;
        double LevelGained = 0;
        double HeroFrom = 0;
        double HeroGained = 0;
        int64_t Damage = 0;
        int Kills = 0;
        int PartyKills = -1;
        int FullKills = 0;
        int Deaths = 0;
        int64_t Gold = 0;
        std::vector<std::wstring> Maps;
        std::vector<int> Morphs;
        std::map<int, int64_t> Picked;
        std::map<int, int64_t> Used;
        std::map<long, std::pair<std::wstring, int64_t>> DamageBy;
        std::map<std::array<int, 3>, int> Spots;
        struct Sample {
            int64_t At = 0;
            double Level = 0;
            double Hero = 0;
        };
        std::vector<Sample> Samples;
        std::vector<int64_t> KillTimes;
        std::vector<int64_t> DeathTimes;
        std::string Log;
        int XpBoostHistory = 0;
        std::vector<std::array<int64_t, 3>> Buffs;
        std::vector<std::array<int64_t, 2>> BuffGains;
        std::map<int, int64_t> Dropped;
    };

    std::vector<ExpRecord> Sessions;
    ExpRecord Current;
    bool HasCurrent = false;
    int SelfMorph = -1;
    std::wstring CurrentMap;
    int64_t LastMapRead = 0;
    int Revision = 0;

    constexpr int GoldVnum = 1046;
    std::unordered_map<long, std::pair<int, int64_t>> Drops;
    std::unordered_map<int, std::pair<int, int64_t>> Bag;
    std::unordered_map<int, int64_t> LastUse;
    std::unordered_map<long, std::wstring> PartyNames;
    std::unordered_set<long> MyMates;
    std::unordered_map<long, std::pair<int, int>> MonsterAt;

    constexpr double FullXpShare = 0.10;
    struct MonsterHits {
        int64_t Hp = 0;
        int64_t MaxHp = 0;
        int64_t Mine = 0;
        bool Party = false;
    };
    std::unordered_map<long, MonsterHits> Hits;
    int CurrentMapId = -1;

    std::filesystem::path HistoryFile() { return Records::DataDir() / L"exp.jsonl"; }
    std::filesystem::path ActiveFile() { return Records::DataDir() / L"exp_active.json"; }

    std::string ToJson(const ExpRecord& R) {
        std::string J = "{\"character\":" + std::to_string(R.Character) + ",\"start\":" + std::to_string(R.Start) + ",\"end\":" + std::to_string(R.End)
            + ",\"activeMs\":" + std::to_string(R.ActiveMs) + ",\"levelFrom\":" + std::format("{:.6f}", R.LevelFrom)
            + ",\"levelGained\":" + std::format("{:.6f}", R.LevelGained) + ",\"heroFrom\":" + std::format("{:.6f}", R.HeroFrom)
            + ",\"heroGained\":" + std::format("{:.6f}", R.HeroGained) + ",\"damage\":" + std::to_string(R.Damage)
            + ",\"kills\":" + std::to_string(R.Kills) + ",\"partyKills\":" + std::to_string(R.PartyKills)
            + ",\"fullKills\":" + std::to_string(R.FullKills) + ",\"maps\":[";
        for (size_t i = 0; i < R.Maps.size(); i++) {
            if (i) J += ",";
            Records::Escape(J, Records::Utf8(R.Maps[i]));
        }
        J += "],\"morphs\":[";
        for (size_t i = 0; i < R.Morphs.size(); i++) J += (i ? "," : "") + std::to_string(R.Morphs[i]);
        J += "],\"deaths\":" + std::to_string(R.Deaths) + ",\"gold\":" + std::to_string(R.Gold);
        auto Counts = [&](const char* Key, const std::map<int, int64_t>& Values) {
            J += std::string(",\"") + Key + "\":[";
            bool First = true;
            for (const auto& [Vnum, Count] : Values) {
                J += (First ? "[" : ",[") + std::to_string(Vnum) + "," + std::to_string(Count) + "]";
                First = false;
            }
            J += "]";
        };
        Counts("picked", R.Picked);
        Counts("used", R.Used);
        Counts("dropped", R.Dropped);
        J += ",\"damageBy\":[";
        bool First = true;
        for (const auto& [Id, Entry] : R.DamageBy) {
            J += (First ? "[" : ",[") + std::to_string(Id) + ",";
            Records::Escape(J, Records::Utf8(Entry.first));
            J += "," + std::to_string(Entry.second) + "]";
            First = false;
        }
        J += "],\"spots\":[";
        First = true;
        for (const auto& [Spot, Count] : R.Spots) {
            J += (First ? "[" : ",[") + std::to_string(Spot[0]) + "," + std::to_string(Spot[1]) + "," + std::to_string(Spot[2])
                + "," + std::to_string(Count) + "]";
            First = false;
        }
        J += "],\"samples\":[";
        for (size_t i = 0; i < R.Samples.size(); i++) {
            J += (i ? ",[" : "[") + std::to_string(R.Samples[i].At) + "," + std::format("{:.6f}", R.Samples[i].Level) + ","
                + std::format("{:.6f}", R.Samples[i].Hero) + "]";
        }
        auto Times = [&](const char* Key, const std::vector<int64_t>& Values) {
            J += std::string("],\"") + Key + "\":[";
            for (size_t i = 0; i < Values.size(); i++) J += (i ? "," : "") + std::to_string(Values[i]);
        };
        Times("killTimes", R.KillTimes);
        Times("deathTimes", R.DeathTimes);
        J += "],\"buffs\":[";
        for (size_t i = 0; i < R.Buffs.size(); i++) {
            J += (i ? ",[" : "[") + std::to_string(R.Buffs[i][0]) + "," + std::to_string(R.Buffs[i][1]) + "," + std::to_string(R.Buffs[i][2]) + "]";
        }
        J += "],\"buffGains\":[";
        for (size_t i = 0; i < R.BuffGains.size(); i++) {
            J += (i ? ",[" : "[") + std::to_string(R.BuffGains[i][0]) + "," + std::to_string(R.BuffGains[i][1]) + "]";
        }
        J += "],\"log\":";
        Records::Escape(J, R.Log);
        if (R.XpBoostHistory) J += ",\"tracksXpBoosts\":" + std::to_string(R.XpBoostHistory);
        return J + "}";
    }

    bool FromJson(const std::string& Line, ExpRecord& R) {
        Records::Json J;
        if (!Records::ParseJson(Line, J) || J.Type != Records::Json::Object) return false;
        R = {};
        R.Start = J.Int("start");
        R.End = J.Int("end");
        R.ActiveMs = J.Int("activeMs");
        R.XpBoostHistory = static_cast<int>(J.Int("tracksXpBoosts"));
        R.LevelFrom = J.Real("levelFrom");
        R.LevelGained = J.Real("levelGained");
        R.HeroFrom = J.Real("heroFrom");
        R.HeroGained = J.Real("heroGained");
        R.Damage = J.Int("damage");
        R.Kills = static_cast<int>(J.Int("kills"));
        R.PartyKills = J["partyKills"] ? static_cast<int>(J.Int("partyKills")) : -1;
        R.FullKills = static_cast<int>(J.Int("fullKills"));
        if (const Records::Json* Maps = J["maps"]) {
            for (const Records::Json& Map : Maps->Items) {
                if (Map.Type == Records::Json::String) R.Maps.push_back(Records::FromUtf8(Map.S));
            }
        }
        if (const Records::Json* Morphs = J["morphs"]) {
            for (const Records::Json& Morph : Morphs->Items) R.Morphs.push_back(static_cast<int>(Morph.N));
        }
        R.Deaths = static_cast<int>(J.Int("deaths"));
        R.Character = static_cast<long>(J.Int("character"));
        R.Gold = J.Int("gold");
        if (const Records::Json* Picked = J["picked"]) {
            for (const Records::Json& P : Picked->Items) R.Picked[static_cast<int>(P.At(0))] = P.At(1);
        }
        if (const Records::Json* Dropped = J["dropped"]) {
            for (const Records::Json& D : Dropped->Items) R.Dropped[static_cast<int>(D.At(0))] = D.At(1);
        }
        if (const Records::Json* Used = J["used"]) {
            for (const Records::Json& U : Used->Items) R.Used[static_cast<int>(U.At(0))] = U.At(1);
        }
        if (const Records::Json* By = J["damageBy"]) {
            for (const Records::Json& D : By->Items) {
                if (D.Items.size() == 3) R.DamageBy[static_cast<long>(D.At(0))] = {Records::FromUtf8(D.Items[1].S), D.At(2)};
            }
        }
        if (const Records::Json* Spots = J["spots"]) {
            for (const Records::Json& S : Spots->Items) {
                R.Spots[{static_cast<int>(S.At(0)), static_cast<int>(S.At(1)), static_cast<int>(S.At(2))}] = static_cast<int>(S.At(3));
            }
        }
        if (const Records::Json* Samples = J["samples"]) {
            for (const Records::Json& S : Samples->Items) {
                if (S.Items.size() == 3) R.Samples.push_back({S.At(0), S.Items[1].N, S.Items[2].N});
            }
        }
        if (const Records::Json* Kills = J["killTimes"]) {
            for (const Records::Json& K : Kills->Items) R.KillTimes.push_back(static_cast<int64_t>(K.N));
        }
        if (const Records::Json* Buffs = J["buffs"]) {
            for (const Records::Json& B : Buffs->Items) {
                if (B.Items.size() == 3) R.Buffs.push_back({B.At(0), B.At(1), B.At(2)});
            }
        }
        if (const Records::Json* Gains = J["buffGains"]) {
            for (const Records::Json& G : Gains->Items) {
                if (G.Items.size() == 2) R.BuffGains.push_back({G.At(0), G.At(1)});
            }
        }
        if (const Records::Json* Log = J["log"]; Log && Log->Type == Records::Json::String) R.Log = Log->S;
        if (const Records::Json* Deaths = J["deathTimes"]) {
            for (const Records::Json& D : Deaths->Items) R.DeathTimes.push_back(static_cast<int64_t>(D.N));
        }
        return true;
    }

    void Note(std::vector<int>& Seen, const int Value) {
        if (Value > 0 && std::find(Seen.begin(), Seen.end(), Value) == Seen.end()) Seen.push_back(Value);
    }

    void NoteMap(std::vector<std::wstring>& Seen, const std::wstring& Map) {
        if (!Map.empty() && std::find(Seen.begin(), Seen.end(), Map) == Seen.end()) Seen.push_back(Map);
    }

    int64_t SteadySeconds() {
        return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    constexpr int64_t SampleMs = 15'000;

    int64_t ActiveNowMs() {
        int64_t Ms = savedSeconds * 1000;
        if (currentSessionState == RUNNING) {
            Ms += std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()
                - startSeconds * 1000;
        }
        return std::max<int64_t>(0, Ms);
    }

    void ExpireBuffs();

    void TakeSample() {
        if (currentSessionState != RUNNING || !HasCurrent) return;
        ExpireBuffs();
        const int64_t At = ActiveNowMs();
        if (!Current.Samples.empty() && At - Current.Samples.back().At < SampleMs) return;
        Current.Samples.push_back({At, savedEXP + currentEXP - startEXP, savedAXP + currentAXP - startAXP});
    }

    std::ofstream ExpLog;

    struct OpenBuff {
        int64_t From = 0;
        int64_t Until = 0;
    };
    std::map<int, OpenBuff> OpenBuffs;
    constexpr int ExperienceBoost = 360;
    constexpr int FamilyExpBoost = 4264;
    constexpr int64_t XpBoostDurationMs = 3'600'000;
    constexpr std::array XpBoostCards{ExperienceBoost, FamilyExpBoost};
    constexpr int16_t XpBoostIconSize = 17;
    std::map<int, int64_t> XpBoostUntil;

    bool IsXpBoost(const int Card) {
        return Card == ExperienceBoost || Card == FamilyExpBoost;
    }

    const wchar_t* XpBoostLabel(const int Card) {
        return Card == ExperienceBoost ? L"Experience Boost (regular XP)" : L"Family EXP Boost (champion XP)";
    }

    void CloseBuff(const int Card, const int64_t At) {
        const auto Found = OpenBuffs.find(Card);
        if (Found == OpenBuffs.end()) return;
        if (At > Found->second.From) Current.Buffs.push_back({Card, Found->second.From, At});
        OpenBuffs.erase(Found);
    }

    void RecordBuff(const int Card, const int64_t Until, const bool CountGain = true) {
        const int64_t At = ActiveNowMs();
        if (Until == 0) {
            CloseBuff(Card, At);
            return;
        }
        const auto Found = OpenBuffs.find(Card);
        if (Found == OpenBuffs.end()) {
            OpenBuffs[Card] = {At, Until};
            if (CountGain) Current.BuffGains.push_back({Card, At});
            return;
        }
        if (CountGain && Until > Found->second.Until + 2'000) Current.BuffGains.push_back({Card, At});
        Found->second.Until = Until;
    }

    void NoteBuff(const std::vector<std::string>& T) {
        if (T.size() < 4 || T[1] != "1" || !localPlayerID || Records::Num(T[2]) != localPlayerID) return;
        const auto Parts = Records::Split(T[3], '.');
        if (Parts.size() < 3) return;
        const int Card = static_cast<int>(Records::Num(Parts[1]));
        if (Card <= 0 || IsXpBoost(Card)) return;
        const int64_t Left = Records::Num(Parts[2]);
        RecordBuff(Card, Left > 0 ? Records::NowMs() + Left * 100 : 0);
    }

    void NoteXpBoost(const int Card, const int64_t Left, const bool Running) {
        if (!IsXpBoost(Card)) return;
        const int64_t Now = Records::NowMs();
        const int64_t Until = Left > 0 ? Now + Left * 100 : 0;
        if (const auto Open = OpenBuffs.find(Card); Open != OpenBuffs.end() && Open->second.Until <= Now) {
            CloseBuff(Card, ActiveNowMs() - (Now - Open->second.Until));
        }
        if (Until) XpBoostUntil[Card] = Until;
        else XpBoostUntil.erase(Card);
        if (Running) RecordBuff(Card, Until);
    }

    int64_t XpBoostEnd(const OpenBuff& Open, const int64_t At, const int64_t Now) {
        return At - std::max<int64_t>(0, Now - Open.Until);
    }

    void ExpireBuffs() {
        const int64_t Now = Records::NowMs();
        for (auto It = OpenBuffs.begin(); It != OpenBuffs.end();) {
            const auto Next = std::next(It);
            if (Now >= It->second.Until) {
                const int64_t At = ActiveNowMs();
                CloseBuff(It->first, IsXpBoost(It->first) ? XpBoostEnd(It->second, At, Now) : At);
            }
            It = Next;
        }
    }

    std::filesystem::path ExpLogDir() {
        const auto Dir = Records::DataDir() / L"exp";
        std::error_code Error;
        std::filesystem::create_directories(Dir, Error);
        return Dir;
    }

    int64_t LoggedActiveTime(const std::string& Text, const int64_t Wall, const int64_t SessionEnd) {
        if (Wall <= 0) return 0;
        int64_t Previous = 0;
        for (size_t Line = 0; Line < Text.size();) {
            long long PacketWall = 0, PacketActive = 0;
            if (sscanf_s(Text.c_str() + Line, "%lld %lld", &PacketWall, &PacketActive) == 2) {
                if (PacketWall >= Wall) return std::clamp<int64_t>(PacketActive - (PacketWall - Wall), Previous, SessionEnd);
                Previous = std::clamp<int64_t>(PacketActive, Previous, SessionEnd);
            }
            const size_t Next = Text.find('\n', Line);
            if (Next == std::string::npos) break;
            Line = Next + 1;
        }
        return SessionEnd;
    }

    void RecoverXpBoosts(ExpRecord& R) {
        if (R.XpBoostHistory >= 2 || R.Log.empty()) return;
        const std::string Text = RaidHistory::ReadPacketLog(ExpLogDir() / R.Log);
        if (Text.empty()) return;
        struct BoostEvent {
            int64_t Wall;
            int64_t At;
            int64_t Duration;
        };
        std::map<int, std::vector<BoostEvent>> Events;
        size_t Pos = 0;
        while ((Pos = Text.find("\t<\tvb ", Pos)) != std::string::npos) {
            const size_t PreviousLine = Text.rfind('\n', Pos);
            const size_t Line = PreviousLine == std::string::npos ? 0 : PreviousLine + 1;
            long long Wall = 0, At = 0, Left = 0;
            int Card = 0, Enabled = 0;
            if (sscanf_s(Text.c_str() + Line, "%lld %lld < vb %d %d %lld", &Wall, &At, &Card, &Enabled, &Left) == 5
                && IsXpBoost(Card) && (Enabled == 0 || Enabled == 1)) {
                Events[Card].push_back({Wall, At, Enabled == 1 ? std::max(0LL, Left) * 100 : 0});
            }
            Pos += 6;
        }
        for (const auto& [Card, Updates] : Events) {
            const bool HasLiveSpans = R.XpBoostHistory != 0 &&
                std::ranges::any_of(R.Buffs, [Card](const auto& B) { return B[0] == Card; });
            if (!HasLiveSpans) {
                std::erase_if(R.Buffs, [Card](const auto& B) { return B[0] == Card; });
                std::erase_if(R.BuffGains, [Card](const auto& G) { return G[0] == Card; });
            }
            const auto AddSpan = [&](const int64_t From, const int64_t To) {
                const int64_t End = std::min(To, R.ActiveMs);
                if (End > From) R.Buffs.push_back({Card, From, End});
            };
            const BoostEvent& First = Updates.front();
            const bool Reset = Updates.size() > 1 && Updates[1].Duration > 0 && Updates[1].Wall - First.Wall <= 100;
            if (First.Duration == 0 && !Reset) {
                const int64_t From = LoggedActiveTime(Text, First.Wall - XpBoostDurationMs, R.ActiveMs);
                const bool AlreadyTracked = std::ranges::any_of(R.Buffs, [Card, &First, From](const auto& B) {
                    return B[0] == Card && B[1] < First.At && B[2] > From;
                });
                if (!AlreadyTracked) AddSpan(From, First.At);
            }
            if (HasLiveSpans) continue;
            for (size_t i = 0; i < Updates.size(); i++) {
                const BoostEvent& Event = Updates[i];
                if (Event.Duration <= 0) continue;
                const int64_t Until = Event.Wall + Event.Duration;
                const int64_t End = i + 1 < Updates.size() && Updates[i + 1].Wall <= Until ? Updates[i + 1].At
                    : LoggedActiveTime(Text, Until, R.ActiveMs);
                AddSpan(Event.At, End);
            }
        }
        R.XpBoostHistory = 2;
    }

    void LogPacket(const char* Packet, const bool IsSend) {
        std::string Text(Packet);
        while (!Text.empty() && (Text.back() == '\n' || Text.back() == '\r' || Text.back() == ' ')) Text.pop_back();
        if (Text.empty() || !RaidHistory::LogWorthKeeping(Text)) return;
        if (!ExpLog.is_open()) {
            if (Current.Log.empty()) Current.Log = std::to_string(Current.Start) + ".log";
            ExpLog.open(ExpLogDir() / Current.Log, std::ios::binary | std::ios::app);
        }
        if (ExpLog) ExpLog << (Records::NowMs() - Current.Start) << '\t' << ActiveNowMs() << '\t' << (IsSend ? '>' : '<') << '\t' << Text << '\n';
    }

    void PackLeftoverLogs() {
        std::error_code Error;
        for (const auto& Entry : std::filesystem::directory_iterator(ExpLogDir(), Error)) {
            const auto File = Entry.path();
            if (File.extension() != L".log" || (HasCurrent && File.filename().string() == Current.Log)) continue;
            RaidHistory::PackLog(File);
        }
    }

    ExpRecord Snapshot() {
        ExpRecord R = Current;
        const int64_t BuffEnd = ActiveNowMs();
        const int64_t Now = Records::NowMs();
        for (const auto& [Card, Open] : OpenBuffs) {
            const int64_t End = IsXpBoost(Card) ? XpBoostEnd(Open, BuffEnd, Now) : BuffEnd;
            if (End > Open.From) R.Buffs.push_back({Card, Open.From, End});
        }
        int64_t Seconds = savedSeconds;
        double Level = savedEXP;
        double Hero = savedAXP;
        if (currentSessionState == RUNNING) {
            Seconds += SteadySeconds() - startSeconds;
            Level += currentEXP - startEXP;
            Hero += currentAXP - startAXP;
        }
        R.ActiveMs = Seconds * 1000;
        R.LevelGained = Level;
        R.HeroGained = Hero;
        R.End = Records::NowMs();
        return R;
    }

    __declspec(naked) void HideWindow() {
        __asm {
            mov byte ptr [eax + 0x18], 0
            ret
        }
    }

    void StyleGraphicButton(TEWGraphicButtonWidget* graphicButton) {
        delete[] graphicButton->imageData.atlasFrames;
        graphicButton->imageData = ImageData(
            9,
            1593835585,
            512,
            512,
            new AtlasFrame[] {
                AtlasFrame(419, 308, 5, 24),
                AtlasFrame(424, 308, 10, 24),
                AtlasFrame(409, 308, 10, 24),
                AtlasFrame(445, 308, 5, 24),
                AtlasFrame(450, 308, 10, 24),
                AtlasFrame(435, 308, 10, 24),
                AtlasFrame(471, 308, 5, 24),
                AtlasFrame(476, 308, 10, 24),
                AtlasFrame(461, 308, 10, 24)
            });
        graphicButton->nineSliceInfo = {
            72,
            25,
            82,
            25,
            10,
            0,
            10,
            0
        };
        graphicButton->sliceCount = 3;
    }
    void AddLabelToWindow(TEWCustomPanelWidget* window, const wchar_t* windowName) {
        const auto windowLabel = Widget::Create<TEWLabel>(CachedHost);
        windowLabel->SetText(windowName);
        windowLabel->rect = Rect(12, 11, 200, 30);
        windowLabel->textColor = Color(255, 255, 255, 255);
        windowLabel->shadowColor = Color(255, 0, 0, 0);
        windowLabel->textAlignment = 1;
        windowLabel->fontStyle = 3;
        windowLabel->shadowStyle = 255;
        window->childrenList->push_back(windowLabel);
        windowLabel->parent = window;
    }
    void AddCloseButtonToWindow(TEWCustomPanelWidget* window) {
        const auto closeButton = Widget::Create<TEWGraphicButtonWidget>(CachedHost);
        closeButton->parent = window;
        closeButton->rect.right = 20;
        closeButton->rect.bottom = 20;
        closeButton->MoveTo(window->rect.right - 27, 8);
        closeButton->imageData.frameCount = 3;
        closeButton->imageData.imageName = 1593835585;
        delete[] closeButton->imageData.atlasFrames;
        closeButton->imageData.atlasFrames = new AtlasFrame[3];
        closeButton->imageData.atlasFrames[0] = AtlasFrame(244, 2, 20, 20);
        closeButton->imageData.atlasFrames[1] = AtlasFrame(264, 2, 20, 20);
        closeButton->imageData.atlasFrames[2] = AtlasFrame(244, 22, 20, 20);
        closeButton->drawMode = 0;
        closeButton->callbackFunction = reinterpret_cast<uint32_t>(HideWindow);
        closeButton->callbackArgument = reinterpret_cast<uint32_t>(window);
        window->childrenList->push_back(closeButton);
    }
    void MakeWindow(
        TEWCustomPanelWidget* widget,
        const uint16_t windowWidth,
        const uint16_t windowHeight,
        const wchar_t* windowName,
        const bool hasCloseButton)
    {
        widget->rect.right = widget->rect.left + windowWidth;
        widget->rect.bottom = widget->rect.top + windowHeight;
        delete[] widget->imageData.atlasFrames;
        widget->imageData = ImageData(
            9,
            1593835577,
            512,
            512,
            new AtlasFrame[] {
                AtlasFrame(59, 182, 40, 49),
                AtlasFrame( 1, 124, 58, 58),
                AtlasFrame(59, 124, 40, 58),
                AtlasFrame(99, 124, 14, 58),
                AtlasFrame(99, 182, 14, 49),
                AtlasFrame(99, 231, 14, 14),
                AtlasFrame(59, 231, 40, 14),
                AtlasFrame( 1, 231, 58, 14),
                AtlasFrame( 1, 182, 58, 49),
            });
        const uint16_t widthMiddle = windowWidth - 58 - 14;
        const uint16_t heightMiddle = windowHeight - 58 - 14;
        const uint16_t posRight = 58 + widthMiddle;
        const uint16_t posBot = 58 + heightMiddle;
        widget->nineSliceInfo = {
            widthMiddle,
            heightMiddle,
            posRight,
            posBot,
            58,
            58,
            14,
            14
        };
        widget->sliceCount = 1;
        widget->drawMode = 5;
        widget->isMoveable = true;

        widget->childrenList->clear();
        AddLabelToWindow(widget, windowName);
        if (hasCloseButton) {
            AddCloseButtonToWindow(widget);
        }
    }

    std::wstring FormatDuration(const int64_t seconds) {
        const int64_t h = seconds / 3600;
        const int64_t m = (seconds % 3600) / 60;
        const int64_t s = seconds % 60;
        if (h > 0) return std::format(L"{}h{}m{}s", h, m, s);
        if (m > 0) return std::format(L"{}m{}s", m, s);
        return std::format(L"{}s", s);
    }
    std::wstring CompactDamageValue(int64_t totalDamage) {
        if (totalDamage < 1'000) {
            return std::to_wstring(totalDamage);
        }
        double damageInDouble = totalDamage;
        if (totalDamage < 10'000) {
            damageInDouble /= 1000.0;
            return std::format(L"{:.2f}K", damageInDouble);
        }
        if (totalDamage < 1'000'000) {
            totalDamage /= 1000;
            return std::to_wstring(totalDamage) + L"K";
        }
        if (totalDamage < 10'000'000) {
            damageInDouble /= 1000000.0;
            return std::format(L"{:.2f}M", damageInDouble);
        }
        if (totalDamage < 1'000'000'000) {
            totalDamage /= 1000000;
            return std::to_wstring(totalDamage) + L"M";
        }
        if (totalDamage < 10'000'000'000LL) {
            damageInDouble /= 1000000000.0;
            return std::format(L"{:.1f}B", damageInDouble);
        }
        if (totalDamage < 1'000'000'000'000LL) {
            const int64_t roundedDamage = totalDamage / 1000000000;
            return std::to_wstring(roundedDamage) + L"B";
        }
        if (totalDamage < 10'000'000'000'000LL) {
            damageInDouble /= 1000000000000.0;
            return std::format(L"{:.1f}T", damageInDouble);
        }
        if (totalDamage < 1'000'000'000'000'000LL) {
            const int64_t roundedDamage = totalDamage / 1000000000000;
            return std::to_wstring(roundedDamage) + L"T";
        }
        return L"TOO LARGE.";
    }
    void UpdateDamageDisplay() {
        std::vector<std::pair<int, PlayerInfo>> sortedDamages(partyDamages.begin(), partyDamages.end());
        if (sortedDamages.empty()) {
            return;
        }
        std::ranges::sort(sortedDamages, [](const auto& a, const auto& b) {
            return a.second.damage > b.second.damage;
        });

        const std::array<std::tuple<TLBSWidget*, TEWLabel*, TEWLabel*, TEWGuageWidget*>, 3> slots = {{
            {player1Container, player1Name, player1DMG, player1Guage},
            {player2Container, player2Name, player2DMG, player2Guage},
            {player3Container, player3Name, player3DMG, player3Guage},
        }};

        for (auto& [container, nameLabel, dmgLabel, gauge] : slots) {
            container->isVisible = false;
        }

        const int topDamage = sortedDamages[0].second.damage;

        for (int i = 0; i < (std::min)(static_cast<int>(sortedDamages.size()), 3); i++) {
            const auto& [id, info] = sortedDamages[i];
            auto& [container, nameLabel, dmgLabel, gauge] = slots[i];

            container->isVisible = true;

            gauge->fillPercent = static_cast<float>(info.damage) / static_cast<float>(topDamage);

            nameLabel->SetText(info.playerName.c_str());
            dmgLabel->SetText(CompactDamageValue(info.damage).c_str());
        }
    }
    void ToggleSessionImpl(const TEWGraphicButtonWidget* toggleButton);
    void SayDone(const ExpRecord& R);

    void __cdecl OnSayChanged(void*) {
        Light::SaveSayFlags();
    }

    void ResetSessionImpl(const TEWGraphicButtonWidget* resetButton) {
        if (HasCurrent) {
            ExpRecord Done = Snapshot();
            ExpLog.close();
            RecoverXpBoosts(Done);
            const bool Kept = Done.ActiveMs > 0 || Done.LevelGained != 0 || Done.HeroGained != 0;
            if (!Done.Log.empty()) {
                std::error_code Error;
                if (Kept) RaidHistory::PackLog(ExpLogDir() / Done.Log);
                else std::filesystem::remove(ExpLogDir() / Done.Log, Error);
            }
            if (Kept) {
                Records::AppendLine(HistoryFile(), ToJson(Done));
                Sessions.push_back(Done);
                SayDone(Done);
            }
            HasCurrent = false;
            std::error_code Error;
            std::filesystem::remove(ActiveFile(), Error);
            Revision++;
        }
        currentSessionState = STOPPED;
        toggleSessionLabel->SetText(L"Start");
        toggleSessionButton->color = Color(255, 0, 255, 51);
    }
    void ToggleSessionImpl(const TEWGraphicButtonWidget* toggleButton) {
        if (currentSessionState == STOPPED || currentSessionState == PAUSED) {
            if (LevCharacter != localPlayerID || currentEXP <= 0) {
                if (CachedHost) {
                    Chat::Post(CachedHost, "Trackers", "EXP session: your level isn't known yet. Change map once (or kill one monster), then start again.");
                }
                return;
            }
            if (!HasCurrent) {
                partyDamages.clear();
                partyDamages[localPlayerID] = {localPlayerName, 0};
                savedSeconds = 0;
                savedEXP = 0;
                savedAXP = 0;
                timerText->SetText(L"0s");
                expText->SetText(L"0.00%(0.00%/h)");
                axpText->SetText(L"0.00%(0.00%/h)");
                UpdateDamageDisplay();
                HasCurrent = true;
                Current = {};
                Current.XpBoostHistory = 1;
                OpenBuffs.clear();
                Current.Character = localPlayerID;
                Current.PartyKills = 0;
                Current.Start = Records::NowMs();
                Current.LevelFrom = currentEXP;
                Current.HeroFrom = currentAXP;
                NoteMap(Current.Maps, CurrentMap);
                Note(Current.Morphs, SelfMorph);
            }
            Revision++;
            currentSessionState = RUNNING;
            const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
            startSeconds = seconds;
            const int64_t Now = Records::NowMs();
            for (const auto& [Card, Until] : XpBoostUntil) {
                if (Until > Now) RecordBuff(Card, Until, false);
            }
            startEXP = currentEXP;
            startAXP = currentAXP;
            toggleSessionLabel->SetText(L"Pause");
            toggleSessionButton->color = Color(255, 255, 255, 255);
        } else if (currentSessionState == RUNNING) {
            currentSessionState = PAUSED;
            Revision++;
            const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
            savedSeconds += seconds - startSeconds;
            const int64_t At = ActiveNowMs();
            const int64_t Now = Records::NowMs();
            for (const int Card : {ExperienceBoost, FamilyExpBoost}) {
                const auto Found = OpenBuffs.find(Card);
                if (Found != OpenBuffs.end()) CloseBuff(Card, XpBoostEnd(Found->second, At, Now));
            }
            ExpLog.flush();
            timerText->SetText(FormatDuration(savedSeconds).c_str());
            savedEXP += currentEXP - startEXP;
            savedAXP += currentAXP - startAXP;
            toggleSessionLabel->SetText(L"Continue");
            toggleSessionButton->color = Color(255, 0, 255, 51);
        }
    }
    __declspec(naked) void ResetSession() {
        __asm {
            push eax
            call ResetSessionImpl
            add esp, 4
            ret
        }
    }
    __declspec(naked) void ToggleSession() {
        __asm {
            push eax
            call ToggleSessionImpl
            add esp, 4
            ret
        }
    }
    TEWGuageWidget* CreateGaugeMarked(const int16_t x1, const int16_t y1, const int16_t x2, const int16_t y2, const float fill) {
        auto* gauge = Widget::Create<TEWGuageWidget>(CachedHost);
        if (!gauge) {
            return nullptr;
        }
        delete[] gauge->imageData.atlasFrames;
        gauge->imageData.imageName = 1593835568;
        gauge->imageData.frameCount = 2;
        gauge->imageData.atlasFrames = new AtlasFrame[2]{
            {30, 4, 1, 1},
            {249, 43, 1, 1}
        };
        gauge->fillPercent = fill;
        gauge->rect = {x1, y1, x2, y2};

        const std::vector<Rect> markPositions = {
            {42,4,43,6},
            {85,2,87,6},
            {128,4,129,6}
        };
        for (const auto& markPosition : markPositions) {
            auto* mark = Widget::Create<TEWCustomPanelWidget>(CachedHost);
            if (!mark) {
                continue;
            }
            mark->rect = markPosition;
            mark->parent = gauge;
            gauge->childrenList->push_back(mark);
        }
        return gauge;
    }
    void CreateWidget(TLBSWidget* RootWidget) {
        sessionTracker =  Widget::Create<TEWCustomPanelWidget>(CachedHost);
        MakeWindow(sessionTracker, 270, 200, windowTitle, true);
        sessionTracker->isRestrictedToScreen = true;
        sessionTracker->isVisible = false;

        timerText = Widget::Create<TEWLabel>(CachedHost);
        timerText->textAlignment = 2;
        timerText->rect = {143, 12, 242, 32};
        timerText->SetText(L"0s");
        timerText->textColor = Color(255, 138, 138, 138);

        const auto expIcon = Widget::Create<TNTIconWidget>(CachedHost);
        expIcon->rect = {13,  42, 43, 72};
        expIcon->image->imageID = 1089;
        expText =  Widget::Create<TEWLabel>(CachedHost);
        expText->textAlignment = 1;
        expText->pxPerLine = 120;
        expText->xPosition = 0;
        expText->rect = {47, 50, 167, 100};
        expText->SetText(L"0.00%(0.00%/h)");

        const auto axpIcon = Widget::Create<TNTIconWidget>(CachedHost);
        axpIcon->rect = {13,  79, 43, 109};
        axpIcon->image->imageID = 4279;
        axpText = Widget::Create<TEWLabel>(CachedHost);
        axpText->textAlignment = 1;
        axpText->pxPerLine = 120;
        axpText->xPosition = 0;
        axpText->rect = {47, 87, 167, 137};
        axpText->SetText(L"0.00%(0.00%/h)");

        const auto healthPotIcon = Widget::Create<TNTIconWidget>(CachedHost);
        healthPotIcon->rect = {192,  110, 222, 140};
        healthPotIcon->image->imageID = 7098;
        healthPotText = Widget::Create<TEWLabel>(CachedHost);
        healthPotText->textAlignment = 3;
        healthPotText->pxPerLine = 30;
        healthPotText->xPosition = 0;
        healthPotText->rect = {195, 130, 225, 160};
        healthPotText->SetText(L"0");

        const auto manaPotIcon = Widget::Create<TNTIconWidget>(CachedHost);
        manaPotIcon->rect = {227,  110, 257, 140};
        manaPotIcon->image->imageID = 7099;
        manaPotText = Widget::Create<TEWLabel>(CachedHost);
        manaPotText->textAlignment = 3;
        manaPotText->pxPerLine = 30;
        manaPotText->xPosition = 0;
        manaPotText->rect = {230, 130, 260, 160};
        manaPotText->SetText(L"0");

        const auto petGAIcon = Widget::Create<TNTIconWidget>(CachedHost);
        petGAIcon->rect = {196,  155,  226, 185};
        petGAIcon->image->imageID = 4814;
        petGAText = Widget::Create<TEWLabel>(CachedHost);
        petGAText->textAlignment = 3;
        petGAText->pxPerLine = 30;
        petGAText->xPosition = 0;
        petGAText->rect = {195, 175, 225, 205};
        petGAText->SetText(L"0");

        const auto partnerGAIcon = Widget::Create<TNTIconWidget>(CachedHost);
        partnerGAIcon->rect = {231,  155, 261, 185};
        partnerGAIcon->image->imageID = 4813;
        partnerGAText = Widget::Create<TEWLabel>(CachedHost);
        partnerGAText->textAlignment = 3;
        partnerGAText->pxPerLine = 30;
        partnerGAText->xPosition = 0;
        partnerGAText->rect = {230, 175, 260, 205};
        partnerGAText->SetText(L"0");

        toggleSessionButton = Widget::Create<TEWGraphicButtonWidget>(CachedHost);
        toggleSessionButton->rect = {193, 40, 258, 90};
        toggleSessionButton->color = Color(255, 0, 255, 51);
        toggleSessionButton->imageData.imageName = 1593835620;
        delete[] toggleSessionButton->imageData.atlasFrames;
        toggleSessionButton->imageData.frameCount = 9;
        toggleSessionButton->imageData.atlasFrames = new AtlasFrame[9];
        toggleSessionButton->imageData.atlasFrames[0] = AtlasFrame{4,   420, 3, 24};
        toggleSessionButton->imageData.atlasFrames[1] = AtlasFrame{66,  420, 4, 24};
        toggleSessionButton->imageData.atlasFrames[2] = AtlasFrame{0,   420, 5, 24};
        toggleSessionButton->imageData.atlasFrames[3] = AtlasFrame{75,  420, 3, 24};
        toggleSessionButton->imageData.atlasFrames[4] = AtlasFrame{137, 420, 4, 24};
        toggleSessionButton->imageData.atlasFrames[5] = AtlasFrame{71,  420, 5, 24};
        toggleSessionButton->imageData.atlasFrames[6] = AtlasFrame{146, 420, 3, 24};
        toggleSessionButton->imageData.atlasFrames[7] = AtlasFrame{208, 420, 4, 24};
        toggleSessionButton->imageData.atlasFrames[8] = AtlasFrame{142, 420, 5, 24};
        toggleSessionButton->nineSliceInfo = NineSliceInfo(
        55,
        25,
        60,
        25,
        5,
        0,
        5,
        0);
        toggleSessionButton->sliceCount = 3;
        toggleSessionButton->drawMode = 4;
        toggleSessionButton->callbackFunction = reinterpret_cast<uint32_t>(ToggleSession);
        toggleSessionButton->callbackArgument = reinterpret_cast<uint32_t>(toggleSessionButton);

        toggleSessionLabel = Widget::Create<TEWLabel>(CachedHost);
        toggleSessionLabel->rect = {0, 7, 66, 57};
        toggleSessionLabel->textAlignment = 3;
        toggleSessionLabel->pxPerLine = 65;
        toggleSessionLabel->SetText(L"Start");
        toggleSessionLabel->parent = toggleSessionButton;
        toggleSessionButton->childrenList->push_back(toggleSessionLabel);

        resetSessionButton = Widget::Create<TEWGraphicButtonWidget>(CachedHost);
        resetSessionButton->rect = {193, 75, 258, 125};
        resetSessionButton->color = Color(255, 132, 12, 35);
        resetSessionButton->imageData.imageName = 1593835620;
        delete[] resetSessionButton->imageData.atlasFrames;
        resetSessionButton->imageData.frameCount = 9;
        resetSessionButton->imageData.atlasFrames = new AtlasFrame[9];
        resetSessionButton->imageData.atlasFrames[0] = AtlasFrame{4,   420, 3, 24};
        resetSessionButton->imageData.atlasFrames[1] = AtlasFrame{66,  420, 4, 24};
        resetSessionButton->imageData.atlasFrames[2] = AtlasFrame{0,   420, 5, 24};
        resetSessionButton->imageData.atlasFrames[3] = AtlasFrame{75,  420, 3, 24};
        resetSessionButton->imageData.atlasFrames[4] = AtlasFrame{137, 420, 4, 24};
        resetSessionButton->imageData.atlasFrames[5] = AtlasFrame{71,  420, 5, 24};
        resetSessionButton->imageData.atlasFrames[6] = AtlasFrame{146, 420, 3, 24};
        resetSessionButton->imageData.atlasFrames[7] = AtlasFrame{208, 420, 4, 24};
        resetSessionButton->imageData.atlasFrames[8] = AtlasFrame{142, 420, 5, 24};
        resetSessionButton->nineSliceInfo = NineSliceInfo(
        55,
        25,
        60,
        25,
        5,
        0,
        5,
        0);
        resetSessionButton->sliceCount = 3;
        resetSessionButton->drawMode = 4;
        resetSessionButton->callbackFunction = reinterpret_cast<uint32_t>(ResetSession);
        resetSessionButton->callbackArgument = reinterpret_cast<uint32_t>(resetSessionButton);

        const auto resetSessionLabel = Widget::Create<TEWLabel>(CachedHost);
        resetSessionLabel->rect = {0, 7, 66, 57};
        resetSessionLabel->textAlignment = 3;
        resetSessionLabel->pxPerLine = 65;
        resetSessionLabel->SetText(L"Stop");
        resetSessionLabel->parent = resetSessionButton;
        resetSessionButton->childrenList->push_back(resetSessionLabel);

        player1Container = Widget::Create<TLBSWidget>(CachedHost);
        player1Container->rect = sessionTracker->rect;
        player1Container->isInteractable = false;
        player1Guage = CreateGaugeMarked(13, 127, 185, 133, 1.0f);
        if (!player1Guage) {
            sessionTracker = nullptr;
            return;
        }
        player1Name = Widget::Create<TEWLabel>(CachedHost);
        player1Name->SetText(L"Player1");
        player1Name->textAlignment = 1;
        player1Name->rect = {13, 113, 63, 163};
        player1DMG = Widget::Create<TEWLabel>(CachedHost);
        player1DMG->SetText(L"0");
        player1DMG->textAlignment = 2;
        player1DMG->pxPerLine = 40;
        player1DMG->rect = {145, 113, 185, 163};
        player1Guage->parent = player1Container;
        player1DMG->parent = player1Container;
        player1Name->parent = player1Container;
        player1Container->childrenList->push_back(player1Guage);
        player1Container->childrenList->push_back(player1DMG);
        player1Container->childrenList->push_back(player1Name);

        player2Container = Widget::Create<TLBSWidget>(CachedHost);
        player2Container->rect = sessionTracker->rect;
        player2Container->isVisible = false;
        player2Container->isInteractable = false;
        player2Guage = CreateGaugeMarked(13, 154, 185, 160, 0.5f);
        if (!player2Guage) {
            sessionTracker = nullptr;
            return;
        }
        player2Name = Widget::Create<TEWLabel>(CachedHost);
        player2Name->SetText(L"Player2");
        player2Name->textAlignment = 1;
        player2Name->rect = {13, 140, 63, 190};
        player2DMG = Widget::Create<TEWLabel>(CachedHost);
        player2DMG->SetText(L"0");
        player2DMG->textAlignment = 2;
        player2DMG->pxPerLine = 40;
        player2DMG->rect = {145, 140, 185, 190};
        player2Guage->parent = player2Container;
        player2DMG->parent = player2Container;
        player2Name->parent = player2Container;
        player2Container->childrenList->push_back(player2Guage);
        player2Container->childrenList->push_back(player2DMG);
        player2Container->childrenList->push_back(player2Name);

        player3Container = Widget::Create<TLBSWidget>(CachedHost);
        player3Container->rect = sessionTracker->rect;
        player3Container->isVisible = false;
        player3Container->isInteractable = false;
        player3Guage = CreateGaugeMarked(13, 181, 185, 187, 0.3f);
        if (!player3Guage) {
            sessionTracker = nullptr;
            return;
        }
        player3Name = Widget::Create<TEWLabel>(CachedHost);
        player3Name->SetText(L"Player3");
        player3Name->textAlignment = 1;
        player3Name->rect = {13, 167, 63, 217};
        player3DMG = Widget::Create<TEWLabel>(CachedHost);
        player3DMG->SetText(L"0");
        player3DMG->textAlignment = 2;
        player3DMG->pxPerLine = 40;
        player3DMG->rect = {145, 167, 185, 217};
        player3Guage->parent = player3Container;
        player3DMG->parent = player3Container;
        player3Name->parent = player3Container;
        player3Container->childrenList->push_back(player3Guage);
        player3Container->childrenList->push_back(player3DMG);
        player3Container->childrenList->push_back(player3Name);

        timerText->parent = sessionTracker;
        expIcon->parent = sessionTracker;
        expText->parent = sessionTracker;
        axpIcon->parent = sessionTracker;
        axpText->parent = sessionTracker;
        healthPotIcon->parent = sessionTracker;
        healthPotText->parent = sessionTracker;
        manaPotIcon->parent = sessionTracker;
        manaPotText->parent = sessionTracker;
        petGAIcon->parent = sessionTracker;
        petGAText->parent = sessionTracker;
        partnerGAIcon->parent = sessionTracker;
        partnerGAText->parent = sessionTracker;
        toggleSessionButton->parent = sessionTracker;
        resetSessionButton->parent = sessionTracker;

        sessionTracker->childrenList->push_back(timerText);
        sessionTracker->childrenList->push_back(expIcon);
        sessionTracker->childrenList->push_back(expText);
        sessionTracker->childrenList->push_back(axpIcon);
        sessionTracker->childrenList->push_back(axpText);
        sessionTracker->childrenList->push_back(healthPotIcon);
        sessionTracker->childrenList->push_back(healthPotText);
        sessionTracker->childrenList->push_back(manaPotIcon);
        sessionTracker->childrenList->push_back(manaPotText);
        sessionTracker->childrenList->push_back(petGAIcon);
        sessionTracker->childrenList->push_back(petGAText);
        sessionTracker->childrenList->push_back(partnerGAIcon);
        sessionTracker->childrenList->push_back(partnerGAText);
        sessionTracker->childrenList->push_back(toggleSessionButton);
        sessionTracker->childrenList->push_back(resetSessionButton);
        sessionTracker->childrenList->push_back(player1Container);
        sessionTracker->childrenList->push_back(player2Container);
        sessionTracker->childrenList->push_back(player3Container);

        sessionTracker->parent = RootWidget;
        RootWidget->childrenList->push_back(sessionTracker);
    }
    void DestroyWidgetTree(TLBSWidget* Widget) {
        if (!Widget) {
            return;
        }
        if (Widget->childrenList) {
            if (Widget->childrenList->list) {
                for (uint32_t i = 0; i < Widget->childrenList->count; i++) {
                    DestroyWidgetTree(Widget->childrenList->list[i]);
                }
            }
            delete Widget->childrenList;
        }
        delete Widget;
    }
    void UpdateDisplay(TLBSWidget* RootWidget) {
        if (!sessionTracker) {
            CreateWidget(RootWidget);
            if (sessionTracker && currentSessionState == PAUSED) {
                toggleSessionLabel->SetText(L"Continue");
                timerText->SetText(FormatDuration(savedSeconds).c_str());
                expText->SetText(std::format(L"{:.2f}%", savedEXP * 100).c_str());
                axpText->SetText(std::format(L"{:.2f}%", savedAXP * 100).c_str());
            }
        }
        if (currentSessionState == RUNNING) {
            const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::steady_clock::now().time_since_epoch()
            ).count();
            const int64_t totalSeconds = savedSeconds + seconds - startSeconds;
            timerText->SetText(FormatDuration(totalSeconds).c_str());
            const float gainedEXP = currentEXP - startEXP + savedEXP;
            const float EXPPerHour = totalSeconds > 0 ? gainedEXP / totalSeconds * 3600 : 0.0f;
            expText->SetText(std::format(L"{:.2f}%({:.2f}%/h)", gainedEXP * 100, EXPPerHour * 100).c_str());
            const float gainedAXP = currentAXP - startAXP + savedAXP;
            const float AXPPerHour = totalSeconds > 0 ? gainedAXP / totalSeconds * 3600 : 0.0f;
            axpText->SetText(std::format(L"{:.2f}%({:.2f}%/h)", gainedAXP * 100, AXPPerHour * 100).c_str());
        }
    }
    std::map<std::pair<bool, int>, int64_t> XpNeeded;
    bool XpNeededLoaded = false;

    std::filesystem::path XpNeededFile() { return Records::DataDir() / L"xpneeded.txt"; }

    void LoadXpNeeded() {
        if (XpNeededLoaded) return;
        XpNeededLoaded = true;
        for (const std::string& Line : Records::ReadLines(XpNeededFile())) {
            const auto Parts = Records::Split(Line, ' ');
            if (Parts.size() == 3) XpNeeded[{Parts[0] == "H", static_cast<int>(Records::Num(Parts[1]))}] = Records::Num(Parts[2]);
        }
    }

    void NoteXpNeeded(const bool Hero, const int Level, const int64_t Needed) {
        if (Level <= 0 || Needed <= 0) return;
        LoadXpNeeded();
        int64_t& Known = XpNeeded[{Hero, Level}];
        if (Known == Needed) return;
        Known = Needed;
        Records::AppendLine(XpNeededFile(), std::string(Hero ? "H " : "L ") + std::to_string(Level) + " " + std::to_string(Needed));
    }

    std::optional<double> RealXp(const bool Hero, const double From, const double Gained) {
        if (Gained <= 0 || From < 1) return std::nullopt;
        LoadXpNeeded();
        double At = From, Total = 0;
        const double End = From + Gained;
        while (At < End - 1e-9) {
            const int Level = static_cast<int>(std::floor(At));
            const auto Found = XpNeeded.find({Hero, Level});
            if (Found == XpNeeded.end()) return std::nullopt;
            const double Next = std::min(End, static_cast<double>(Level + 1));
            Total += (Next - At) * static_cast<double>(Found->second);
            At = Next;
        }
        return Total;
    }

    bool OnLevPacket(const Packet::LevPacket& Packet) {
        LevCharacter = localPlayerID;
        NoteXpNeeded(false, Packet.battleLevel, Packet.battleLevelXPMax);
        NoteXpNeeded(true, Packet.heroLevel, Packet.heroLevelXPMax);
        currentEXP = Packet.battleLevel + static_cast<float>(Packet.battleLevelXP) / Packet.battleLevelXPMax;
        currentAXP = Packet.heroLevel + static_cast<float>(Packet.heroLevelXP) / Packet.heroLevelXPMax;
        return true;
    }
    bool OnSuPacket(const Packet::SuPacket& Packet) {
        if (currentSessionState != RUNNING) {
            return true;
        }
        if (Packet.targetEntityID == localPlayerID && Packet.targetEntityType == EntityType::Player && !Packet.targetAlive) {
            Current.Deaths++;
            Current.DeathTimes.push_back(ActiveNowMs());
        }
        const long User = Packet.userEntityID;
        const bool Mine = User == localPlayerID;
        const auto Member = PartyNames.find(User);
        if (!Mine && Member == PartyNames.end()) {
            return true;
        }
        const int64_t Damage = std::max(0, Packet.damage);
        const std::wstring& Name = Mine ? localPlayerName : Member->second;
        partyDamages[User].playerName = Name;
        partyDamages[User].damage += static_cast<int>(Damage);
        auto& By = Current.DamageBy[User];
        By.first = Name;
        By.second += Damage;
        if (Mine) Current.Damage += Damage;
        if (Packet.targetEntityType == EntityType::Monster && !Packet.targetAlive && Mine) Current.Kills++;
        UpdateDamageDisplay();
        return true;
    }
    bool OnCInfoPacket(const Packet::CInfoPacket& Packet) {
        if (localPlayerID != Packet.characterID) {
            XpBoostUntil.clear();
            for (const int Card : {ExperienceBoost, FamilyExpBoost}) CloseBuff(Card, ActiveNowMs());
        }
        if (!partyDamages.contains(Packet.characterID)) {
            partyDamages[Packet.characterID] = {std::wstring(Packet.name.begin(), Packet.name.end()), 0};
        }
        localPlayerID = Packet.characterID;
        SelfMorph = static_cast<int>(Packet.morphVNum);
        if (currentSessionState == RUNNING) Note(Current.Morphs, SelfMorph);
        localPlayerName = std::wstring(Packet.name.begin(), Packet.name.end());
        UpdateDamageDisplay();
        return true;
    }
}

namespace {

    using namespace Records;

    constexpr int16_t Top = 4;
    constexpr int16_t SideX = 12;
    constexpr int16_t SideWidth = 160;
    constexpr int16_t MainX = SideX + SideWidth + 14;
    constexpr int CardCount = 5;
    constexpr int16_t CardHeight = (ListBottom - (Top + 26)) / CardCount;
    constexpr int16_t RowHeight = 22;
    constexpr int StatsRows = (ListBottom - (Top + 26)) / RowHeight - 1;
    constexpr int16_t IconSize = 16;
    constexpr int16_t ListStep = 20;
    constexpr int DamageRows = 4;
    constexpr int ItemRows = 7;
    constexpr int MapCells = 24;
    constexpr int16_t CellSize = 8;
    constexpr int16_t MapSize = MapCells * CellSize;
    constexpr int64_t CompareMinMs = 5 * 60'000;

    const Color StripGood(255, 40, 205, 60);
    const Color StripBad(255, 225, 45, 40);
    const Color StripPlain(255, 120, 120, 120);
    const Color BarGold(255, 255, 200, 0);
    const Color BarBlue(255, 40, 150, 255);
    const Color RuleColor(255, 80, 80, 80);
    const Color LevelColor(255, 255, 180, 6);
    const Color HeroColor(255, 239, 206, 215);
    constexpr int16_t TagWidth = 36;
    constexpr int16_t RateWidth = 128;
    const Color MapBack(255, 30, 30, 30);

    TLBSWidget* PageWidget = nullptr;
    int16_t MainWidth = 0;
    int16_t FullWidth = 0;
    std::vector<TLBSWidget*> Side;
    TEWLabel* Heading = nullptr;
    enum SideLine { SessionTitle, SessionState, SessionLevel, SessionHero, SessionKills, SessionFull, SessionGold,
                    TodayTitle, TodayLine, WeekTitle, WeekLine, BestLine, SideLineCount };
    TEWLabel* SideLines[SideLineCount]{};
    WidgetKit::Tab StartButton, StopButton, ToggleButton, ListButton, StatsButton, BackButton;
    WidgetKit::Dropdown* MapPicker = nullptr;
    WidgetKit::Dropdown* MapFix = nullptr;
    std::vector<std::wstring> MapFixItems;
    int MapFixSession = -2;
    std::vector<std::wstring> MapValues{L""};
    std::wstring MapFilter;
    size_t PickerFrom = static_cast<size_t>(-1);

    struct Card {
        TLBSWidget* Box = nullptr;
        TEWControlWidget* Strip = nullptr;
        TEWGuageWidget* Bar = nullptr;
        TNTIconWidget* Icon = nullptr;
        std::array<TNTIconWidget*, XpBoostCards.size()> XpIcons{};
        TEWGraphicButtonWidget* Hit = nullptr;
        TEWLabel* Name = nullptr;
        TEWLabel* Time = nullptr;
        TEWLabel* When = nullptr;
        TEWLabel* LevelTag = nullptr;
        TEWLabel* LevelText = nullptr;
        TEWLabel* HeroTag = nullptr;
        TEWLabel* HeroText = nullptr;
        TEWLabel* KillsText = nullptr;
        TEWLabel* Line3 = nullptr;
        TEWLabel* Compare = nullptr;
    };
    Card Cards[CardCount];
    Card HeaderCard;

    Table StatsGrid;
    Table DamageTable;
    TEWGuageWidget* DamageBars[DamageRows]{};
    struct ItemList {
        Table Grid;
        TNTIconWidget* Icons[ItemRows]{};
        int Scroll = 0;
        int Total = 0;
    };
    ItemList Items;
    enum class ItemKind { Picked, Used };
    ItemKind ShownKind = ItemKind::Picked;
    WidgetKit::Tab PickedButton, UsedButton;
    TEWLabel* MapCaption = nullptr;
    TEWButtonWidget* NextMapButton = nullptr;
    TEWControlWidget* MapBackground = nullptr;
    TEWControlWidget* MapImage = nullptr;

    constexpr int16_t MinimapImageSize = 128;
    constexpr int HeatPixels = 128;

    std::map<int, int32_t> MinimapIds;

    int32_t MinimapImage(const int MapId) {
        if (const auto Found = MinimapIds.find(MapId); Found != MinimapIds.end()) return Found->second;
        int32_t Id = 0;
        const std::vector<uint8_t> Png = GameData::MinimapPng(MapId);
        uint16_t Width = 0, Height = 0;
        if (!Png.empty() && CachedHost && CachedHost->LoadUiImage) {
            Id = CachedHost->LoadUiImage(Png.data(), static_cast<uint32_t>(Png.size()), &Width, &Height);
        }
        MinimapIds[MapId] = Id;
        return Id;
    }

    std::map<int, std::pair<int, int>> MapSizes;
    bool MapSizesLoaded = false;

    std::filesystem::path MapSizeFile() { return Records::DataDir() / L"mapsizes.txt"; }

    void LoadMapSizes() {
        if (MapSizesLoaded) return;
        MapSizesLoaded = true;
        for (const std::string& Line : Records::ReadLines(MapSizeFile())) {
            const auto Parts = Records::Split(Line, ' ');
            if (Parts.size() == 3) MapSizes[static_cast<int>(Records::Num(Parts[0]))] = {static_cast<int>(Records::Num(Parts[1])), static_cast<int>(Records::Num(Parts[2]))};
        }
    }

    void NoteMapSize(const int MapId, const int Width, const int Height) {
        if (MapId < 0 || Width <= 0 || Height <= 0) return;
        LoadMapSizes();
        auto& Size = MapSizes[MapId];
        if (Size == std::pair{Width, Height}) return;
        Size = {Width, Height};
        Records::AppendLine(MapSizeFile(), std::to_string(MapId) + " " + std::to_string(Width) + " " + std::to_string(Height));
    }
    TEWControlWidget* HeatImage = nullptr;
    int32_t HeatId = 0;
    std::string HeatKey;
    int HeatOpacity = 55;
    WidgetKit::Slider* HeatSlider = nullptr;
    TEWLabel* HeatLabel = nullptr;
    enum WorthLine { WorthPicked, WorthUsed, WorthGold, WorthMissing, WorthLineCount };
    TEWLabel* WorthLines[WorthLineCount]{};

    int32_t HeatTexture() {
        if (HeatId || !CachedHost || !CachedHost->LoadUiImage) return HeatId;
        std::vector<uint8_t> Rgba(static_cast<size_t>(HeatPixels) * HeatPixels * 4, 0);
        Rgba[0] = 'E';
        Rgba[1] = 'X';
        Rgba[2] = 'P';
        const std::vector<uint8_t> Png = GameData::Png(HeatPixels, HeatPixels, Rgba);
        uint16_t Width = 0, Height = 0;
        HeatId = CachedHost->LoadUiImage(Png.data(), static_cast<uint32_t>(Png.size()), &Width, &Height);
        return HeatId;
    }

    Color HeatTint() {
        return Color(static_cast<uint8_t>(HeatOpacity * 255 / 100), 255, 255, 255);
    }

    void LoadHeatOpacity() {
        HeatOpacity = std::clamp(static_cast<int>(GetPrivateProfileIntA("ExpSession", "HeatOpacity", 55, Light::AccountIni().c_str())), 10, 100);
        if (HeatSlider) HeatSlider->SetValue(HeatOpacity);
        SetColor(HeatImage, HeatTint());
    }

    void __cdecl OnHeatOpacity(void*, const int Value) {
        HeatOpacity = Value;
        SetColor(HeatImage, HeatTint());
        WritePrivateProfileStringA("ExpSession", "HeatOpacity", std::to_string(Value).c_str(), Light::AccountIni().c_str());
    }

    bool DrawHeat(const std::vector<std::pair<std::pair<float, float>, int>>& Spots) {
        if (!HeatTexture() || !CachedHost->ReplaceGameTexture) return false;
        constexpr int Radius = 5;
        constexpr float Sigma = 2.4f;
        float Kernel[2 * Radius + 1][2 * Radius + 1];
        for (int Y = -Radius; Y <= Radius; Y++) {
            for (int X = -Radius; X <= Radius; X++) Kernel[Y + Radius][X + Radius] = std::exp(-static_cast<float>(X * X + Y * Y) / (2 * Sigma * Sigma));
        }
        std::vector<float> Density(static_cast<size_t>(HeatPixels) * HeatPixels, 0.0f);
        for (const auto& [At, Count] : Spots) {
            const int Cx = std::clamp(static_cast<int>(At.first * HeatPixels), 0, HeatPixels - 1);
            const int Cy = std::clamp(static_cast<int>(At.second * HeatPixels), 0, HeatPixels - 1);
            for (int Y = std::max(0, Cy - Radius); Y <= std::min(HeatPixels - 1, Cy + Radius); Y++) {
                for (int X = std::max(0, Cx - Radius); X <= std::min(HeatPixels - 1, Cx + Radius); X++) {
                    Density[static_cast<size_t>(Y) * HeatPixels + X] += Kernel[Y - Cy + Radius][X - Cx + Radius] * static_cast<float>(Count);
                }
            }
        }
        const float Peak = *std::max_element(Density.begin(), Density.end());
        if (Peak <= 0.0f) return false;
        constexpr float Stops[][4] = {{0.0f, 40, 170, 255}, {0.35f, 60, 230, 120}, {0.65f, 255, 225, 40}, {1.0f, 255, 50, 30}};
        std::vector<uint8_t> Rgba(Density.size() * 4, 0);
        for (size_t i = 0; i < Density.size(); i++) {
            const float T = std::sqrt(Density[i] / Peak);
            if (T < 0.06f) continue;
            int Stop = 1;
            while (Stop < 3 && T > Stops[Stop][0]) Stop++;
            const float F = std::clamp((T - Stops[Stop - 1][0]) / (Stops[Stop][0] - Stops[Stop - 1][0]), 0.0f, 1.0f);
            for (int C = 0; C < 3; C++) {
                Rgba[i * 4 + C] = static_cast<uint8_t>(Stops[Stop - 1][C + 1] + (Stops[Stop][C + 1] - Stops[Stop - 1][C + 1]) * F);
            }
            Rgba[i * 4 + 3] = static_cast<uint8_t>(std::min(1.0f, (T - 0.06f) * 2.2f) * 200.0f);
        }
        const std::vector<uint8_t> Png = GameData::Png(HeatPixels, HeatPixels, Rgba);
        return CachedHost->ReplaceGameTexture(2, HeatId, Png.data(), static_cast<uint32_t>(Png.size()));
    }

    using UnitValueFn = bool(__cdecl*)(int Vnum, int64_t* Value);

    struct Worth {
        int64_t Value = 0;
        int Unpriced = 0;
    };

    Worth WorthOf(const std::map<int, int64_t>& Items, const UnitValueFn Price) {
        Worth Out;
        for (const auto& [Vnum, Count] : Items) {
            int64_t Unit = 0;
            if (Price && Price(Vnum, &Unit)) Out.Value += Unit * Count;
            else Out.Unpriced++;
        }
        return Out;
    }

    UnitValueFn MarketPrice() {
        return CachedHost && CachedHost->GetModExport ? reinterpret_cast<UnitValueFn>(CachedHost->GetModExport("Market", "MarketUnitValue")) : nullptr;
    }

    void RefreshWorth(const ExpRecord& R, const UnitValueFn Price) {
        for (TEWLabel* Line : WorthLines) Show(Line, true);
        if (!Price) {
            SetText(WorthLines[WorthPicked], L"Item values need the Market mod.", Hint, MapSize);
            SetText(WorthLines[WorthUsed], L"Gold picked up: " + Compact(R.Gold), Gold, MapSize);
            SetText(WorthLines[WorthGold], L"", Hint, MapSize);
            SetText(WorthLines[WorthMissing], L"", Hint, MapSize);
            return;
        }
        const Worth Picked = WorthOf(R.Picked, Price);
        const Worth Spent = WorthOf(R.Used, Price);
        SetText(WorthLines[WorthPicked], L"Picked up value: " + Compact(Picked.Value + R.Gold), Gold, MapSize);
        SetText(WorthLines[WorthUsed], L"Used value: " + Compact(Spent.Value), Plain, MapSize);
        SetText(WorthLines[WorthGold], L"Gold " + Compact(R.Gold) + L" included", Hint, MapSize);
        const int Missing = Picked.Unpriced + Spent.Unpriced;
        SetText(WorthLines[WorthMissing], Missing ? std::to_wstring(Missing) + L" items without a price" : L"", Hint, MapSize);
    }

    int16_t MapLeft = 0;
    int16_t MapTop = 0;
    int MapIndex = 0;

    Pager Pages;
    Clicks Click;
    Clicks RightClick{VK_RBUTTON};
    int PageIndex = 0;
    std::vector<int> RowTargets;
    bool Dirty = true;
    int ShownRevision = -1;
    int64_t LastLiveRefresh = 0;
    bool HintShown = false;

    enum class ExpView { List, Stats, Details };
    ExpView View = ExpView::List;
    int Opened = -2;

    enum MenuItem { MenuOpen, MenuMap, MenuDelete, MenuCount };
    constexpr int16_t MenuWidth = 130;
    TLBSWidget* Menu = nullptr;
    TEWButtonWidget* MenuButtons[MenuCount]{};
    int MenuSession = -2;
    bool ConfirmDelete = false;

    std::wstring Levels(const double Gained) {
        return std::format(L"{:+.2f}%", Gained * 100);
    }

    double Rate(const double Gained, const int64_t Ms) {
        return Ms > 0 ? Gained * 3'600'000.0 / static_cast<double>(Ms) : 0.0;
    }

    std::wstring PerHour(const double Gained, const int64_t Ms) {
        return Ms > 0 ? std::format(L"{:.2f}%", Rate(Gained, Ms) * 100) : L"-";
    }

    void SayDone(const ExpRecord& R) {
        std::wstring Text = L"EXP session done: " + Records::Duration(R.ActiveMs);
        if (R.LevelGained != 0) Text += L", level " + Levels(R.LevelGained) + L" (" + PerHour(R.LevelGained, R.ActiveMs) + L"/h)";
        if (R.HeroGained != 0) Text += L", hero " + Levels(R.HeroGained) + L" (" + PerHour(R.HeroGained, R.ActiveMs) + L"/h)";
        if (R.Kills > 0) Text += L", " + std::to_wstring(R.Kills) + L" kills";
        if (R.Gold > 0) Text += L", " + Records::Compact(R.Gold) + L" gold";
        Light::Say(Light::Line::Exp, Text);
    }

    std::wstring Thousands(const int64_t Value) {
        std::wstring Digits = std::to_wstring(Value < 0 ? -Value : Value);
        for (int At = static_cast<int>(Digits.size()) - 3; At > 0; At -= 3) Digits.insert(static_cast<size_t>(At), L",");
        return (Value < 0 ? L"-" : L"") + Digits;
    }

    std::wstring MainMap(const ExpRecord& R) {
        return R.Maps.empty() ? L"" : R.Maps.front();
    }

    std::wstring MapList(const ExpRecord& R) {
        std::wstring Maps;
        for (const std::wstring& Map : R.Maps) Maps += (Maps.empty() ? L"" : L", ") + Map;
        return Maps.empty() ? L"Unknown map" : Maps;
    }

    int64_t ItemCount(const std::map<int, int64_t>& Items) {
        int64_t Count = 0;
        for (const auto& [Vnum, Amount] : Items) Count += Amount;
        return Count;
    }

    int16_t SpIcon(const ExpRecord& R) {
        for (auto It = R.Morphs.rbegin(); It != R.Morphs.rend(); ++It) {
            if (const GameData::SpCard* Sp = GameData::FindSp(*It)) return Sp->Icon;
        }
        return -1;
    }

    bool OwnSession(const ExpRecord& R) {
        return R.Character == localPlayerID;
    }

    bool OnMap(const ExpRecord& R) {
        return OwnSession(R) && (MapFilter.empty() || std::find(R.Maps.begin(), R.Maps.end(), MapFilter) != R.Maps.end());
    }

    const ExpRecord* SessionAt(const int Index, const ExpRecord& Live) {
        if (Index == -1) return HasCurrent && OwnSession(Live) ? &Live : nullptr;
        return Index >= 0 && Index < static_cast<int>(Sessions.size()) ? &Sessions[Index] : nullptr;
    }

    int64_t LocalStart(const bool Week) {
        const std::time_t Now = std::time(nullptr);
        std::tm Local{};
        localtime_s(&Local, &Now);
        Local.tm_hour = Local.tm_min = Local.tm_sec = 0;
        if (Week) Local.tm_mday -= (Local.tm_wday + 6) % 7;
        Local.tm_isdst = -1;
        return static_cast<int64_t>(std::mktime(&Local)) * 1000;
    }

    bool HeroSession(const ExpRecord& R) {
        return R.HeroGained > 0;
    }

    double GainedXp(const ExpRecord& R) {
        return HeroSession(R) ? R.HeroGained : R.LevelGained;
    }

    struct RateTrack {
        int Count = 0;
        int64_t Ms = 0;
        double Gained = 0;
        double Best = 0;
    };

    int KillCount(const ExpRecord& R) {
        return R.PartyKills >= 0 ? R.PartyKills : R.Kills;
    }

    std::wstring FullXpText(const int Full, const int Kills) {
        return std::format(L"{:.0f}% full XP", Kills > 0 ? Full * 100.0 / Kills : 0.0);
    }

    std::wstring KillsLine(const ExpRecord& R) {
        std::wstring Line = Thousands(KillCount(R)) + L" kills";
        if (R.PartyKills > 0) Line += L" · " + FullXpText(R.FullKills, R.PartyKills);
        return Line;
    }

    double KillsPerHour(const ExpRecord& R) {
        return R.ActiveMs > 0 ? KillCount(R) * 3'600'000.0 / static_cast<double>(R.ActiveMs) : 0.0;
    }

    struct MapStats {
        double BestKph = 0;
        int Count = 0;
        int64_t Ms = 0;
        int Kills = 0;
        int PartyKills = 0;
        int FullKills = 0;
        double LevelGained = 0;
        double HeroGained = 0;
        RateTrack Level;
        RateTrack Hero;
        bool UsesHero() const { return Hero.Count > 0; }
        const RateTrack& Main() const { return UsesHero() ? Hero : Level; }
    };

    std::map<std::wstring, MapStats> StatsByMap(const int Skip = -2) {
        std::map<std::wstring, MapStats> Stats;
        for (int i = 0; i < static_cast<int>(Sessions.size()); i++) {
            const ExpRecord& R = Sessions[i];
            if (i == Skip || !OwnSession(R) || R.ActiveMs < CompareMinMs || R.Maps.empty()) continue;
            MapStats& S = Stats[MainMap(R)];
            S.Count++;
            S.Ms += R.ActiveMs;
            S.Kills += KillCount(R);
            S.BestKph = std::max(S.BestKph, KillsPerHour(R));
            if (R.PartyKills > 0) {
                S.PartyKills += R.PartyKills;
                S.FullKills += R.FullKills;
            }
            S.LevelGained += R.LevelGained;
            S.HeroGained += R.HeroGained;
            RateTrack& T = HeroSession(R) ? S.Hero : S.Level;
            T.Count++;
            T.Ms += R.ActiveMs;
            T.Gained += GainedXp(R);
            T.Best = std::max(T.Best, Rate(GainedXp(R), R.ActiveMs));
        }
        return Stats;
    }

    void Attach(TLBSWidget* Parent, TLBSWidget* Child) {
        if (!Parent || !Child) return;
        Child->parent = Parent;
        Parent->childrenList->push_back(Child);
    }

    WidgetKit::Tab AddButton(const int16_t X, const int16_t Y, const int16_t Width, const wchar_t* Text,
                             const WidgetKit::ClickFn OnClick, const intptr_t Argument) {
        WidgetKit::Tab Button = WidgetKit::CreateTab(CachedHost, X, Y, Width, Text, OnClick, reinterpret_cast<void*>(Argument));
        Attach(PageWidget, Button.Button);
        return Button;
    }

    TEWGuageWidget* AddBar(TLBSWidget* Parent, const int16_t X, const int16_t Y, const int16_t Width, const int16_t Height,
                           const Color& Tint, const float Fill = 1.0f) {
        auto* Bar = Widget::Create<TEWGuageWidget>(CachedHost);
        if (!Bar) return nullptr;
        delete[] Bar->imageData.atlasFrames;
        Bar->imageData.imageName = 1593835568;
        Bar->imageData.frameCount = 2;
        Bar->imageData.atlasFrames = new AtlasFrame[2]{{30, 4, 1, 1}, {510, 1, 1, 1}};
        Bar->rect = {X, Y, static_cast<int16_t>(X + Width), static_cast<int16_t>(Y + Height)};
        Bar->fillPercent = Fill;
        Bar->gaugeColor = Tint;
        Bar->isInteractable = false;
        Attach(Parent, Bar);
        return Bar;
    }

    bool Same(const Color& A, const Color& B) {
        return std::memcmp(&A, &B, sizeof(Color)) == 0;
    }

    void SetFill(TEWGuageWidget* Bar, const float Fill, const Color& Tint) {
        if (!Bar) return;
        const float Clamped = std::clamp(Fill, 0.0f, 1.0f);
        if (Bar->fillPercent != Clamped) Bar->fillPercent = Clamped;
        if (!Same(Bar->gaugeColor, Tint)) Bar->gaugeColor = Tint;
    }

    Card BuildCard(const int16_t X, const int16_t Y, const int16_t Width, const bool Clickable) {
        Card C;
        C.Box = Widget::Create<TLBSWidget>(CachedHost);
        if (!C.Box) return C;
        C.Box->rect = {X, Y, static_cast<int16_t>(X + Width), static_cast<int16_t>(Y + CardHeight)};
        C.Box->isInteractable = false;
        Attach(PageWidget, C.Box);
        constexpr int16_t TextX = 50;
        const auto TextWidth = static_cast<int16_t>(Width - TextX - 6);
        C.Strip = AddRect(CachedHost, C.Box, 0, 2, 4, CardHeight - 8, StripPlain);
        AddRect(CachedHost, C.Box, 0, CardHeight - 3, Width, 1, RuleColor);
        C.Icon = WidgetKit::CreateItemIcon(CachedHost, 10, (CardHeight - 32) / 2, 32, -1);
        Attach(C.Box, C.Icon);
        C.Name = AddLabel(CachedHost, C.Box, TextX, 3, static_cast<int16_t>(TextWidth - 236));
        for (auto& Icon : C.XpIcons) {
            Icon = WidgetKit::CreateItemIcon(CachedHost, 0, 1, XpBoostIconSize, -1);
            if (Icon) Attach(C.Box, Icon);
        }
        C.Time = AddLabel(CachedHost, C.Box, static_cast<int16_t>(Width - 234), 3, 110, 2);
        C.When = AddLabel(CachedHost, C.Box, static_cast<int16_t>(Width - 116), 3, 110, 2);
        C.LevelTag = AddLabel(CachedHost, C.Box, TextX, 22, TagWidth);
        C.LevelText = AddLabel(CachedHost, C.Box, TextX + TagWidth, 22, RateWidth);
        C.HeroTag = AddLabel(CachedHost, C.Box, TextX + TagWidth + RateWidth, 22, TagWidth);
        C.HeroText = AddLabel(CachedHost, C.Box, TextX + 2 * TagWidth + RateWidth, 22, RateWidth);
        C.KillsText = AddLabel(CachedHost, C.Box, static_cast<int16_t>(TextX + 2 * (TagWidth + RateWidth)), 22,
                               static_cast<int16_t>(TextWidth - 2 * (TagWidth + RateWidth)), 2);
        C.Line3 = AddLabel(CachedHost, C.Box, TextX, 41, static_cast<int16_t>(TextWidth - 210));
        C.Compare = AddLabel(CachedHost, C.Box, static_cast<int16_t>(TextX + TextWidth - 206), 41, 206, 2);
        C.Bar = AddBar(C.Box, TextX, CardHeight - 13, TextWidth, 4, BarGold, 0.0f);
        if (Clickable) {
            C.Box->isInteractable = true;
            C.Hit = AddHitArea(CachedHost, C.Box, 0, 0, Width, CardHeight);
        }
        return C;
    }

    void FillCard(Card& C, const ExpRecord& R, const bool Live, const int Index) {
        const int16_t Width = static_cast<int16_t>(C.Box ? C.Box->rect.right - C.Box->rect.left : 0);
        const auto TextWidth = static_cast<int16_t>(Width - 56);
        const double Mine = KillsPerHour(R);
        const auto Stats = StatsByMap(Index);
        const auto Found = Stats.find(MainMap(R));
        const MapStats* Here = Found != Stats.end() ? &Found->second : nullptr;
        const double Average = Here && Here->Ms > 0 ? Here->Kills * 3'600'000.0 / static_cast<double>(Here->Ms) : 0.0;
        const bool Comparable = Here && Here->Count > 0 && Average > 0 && Mine > 0 && R.ActiveMs >= CompareMinMs;
        const double Diff = Comparable ? Mine / Average - 1.0 : 0.0;
        const bool Best = Comparable && Mine >= Here->BestKph;

        Color StripTint = StripPlain;
        if (Live) StripTint = Gold;
        else if (Comparable && Diff >= 0.1) StripTint = StripGood;
        else if (Comparable && Diff <= -0.1) StripTint = StripBad;
        SetColor(C.Strip, StripTint);

        int16_t NameWidth = TextWidth - 236;
        for (size_t i = XpBoostCards.size(); i-- > 0;) {
            const int Id = XpBoostCards[i];
            auto* Icon = C.XpIcons[i];
            if (!Icon) continue;
            const bool Present = std::ranges::any_of(R.Buffs, [Id](const auto& Span) { return Span[0] == Id; });
            const int16_t Image = Present ? GameData::CardIcon(Id) : -1;
            if (Image >= 0) {
                NameWidth -= XpBoostIconSize + 3;
                const int16_t X = static_cast<int16_t>(50 + NameWidth);
                if (Icon->rect.left != X) Icon->MoveTo(X, 1);
            }
            WidgetKit::SetItemIcon(Icon, Image);
        }
        SetText(C.Name, MapList(R), Plain, NameWidth);
        const std::wstring State = Live ? (currentSessionState == RUNNING ? L"Running " : L"Paused ") : L"";
        SetText(C.Time, State + Duration(R.ActiveMs), Live ? Gold : Plain, 110);
        SetText(C.When, Ago(R.Start), Hint, 110);
        SetText(C.LevelTag, L"Level", LevelColor, TagWidth);
        const auto GainText = [&](const bool Hero, const double From, const double Gained) {
            const auto Xp = RealXp(Hero, From, Gained);
            if (Xp && R.ActiveMs > 0) return Levels(Gained) + L" · " + Compact(static_cast<int64_t>(*Xp * 3'600'000.0 / static_cast<double>(R.ActiveMs))) + L" XP/h";
            return Levels(Gained) + L" (" + PerHour(Gained, R.ActiveMs) + L"/h)";
        };
        const std::wstring LevelGain = GainText(false, R.LevelFrom, R.LevelGained);
        const std::wstring HeroGain = GainText(true, R.HeroFrom, R.HeroGained);
        const std::wstring Kills = KillsLine(R);
        const auto Fit = [](const std::wstring& Text) { return static_cast<int16_t>(std::max<int>(RateWidth, WidgetKit::MeasureText(1, Text.c_str()) + 10)); };
        const auto Span = [](TEWLabel* Label, const int16_t X, const int16_t W) {
            if (Label && (Label->rect.left != X || Label->rect.right != X + W)) {
                Label->rect.left = X;
                Label->rect.right = static_cast<int16_t>(X + W);
            }
        };
        const int16_t LevelW = Fit(LevelGain), HeroW = Fit(HeroGain);
        const auto HeroX = static_cast<int16_t>(50 + TagWidth + LevelW);
        const auto KillsX = static_cast<int16_t>(HeroX + TagWidth + HeroW);
        const auto KillsW = static_cast<int16_t>(std::max(0, 50 + TextWidth - KillsX));
        Span(C.LevelText, 50 + TagWidth, LevelW);
        Span(C.HeroTag, HeroX, TagWidth);
        Span(C.HeroText, static_cast<int16_t>(HeroX + TagWidth), HeroW);
        Span(C.KillsText, KillsX, KillsW);
        SetText(C.LevelText, LevelGain, Plain, LevelW);
        SetText(C.HeroTag, L"Hero", HeroColor, TagWidth);
        SetText(C.HeroText, HeroGain, Plain, HeroW);
        SetText(C.KillsText, Kills, Plain, KillsW);
        SetText(C.Line3, L"Gold " + Compact(R.Gold) + L" · " + Thousands(ItemCount(R.Picked)) + L" picked up · "
                         + Thousands(ItemCount(R.Used)) + L" used · died " + std::to_wstring(R.Deaths) + L"x",
                Hint, TextWidth - 210);
        if (!Comparable) SetText(C.Compare, L"", Hint, 206);
        else if (Best) SetText(C.Compare, L"Best kills/h on this map", Gold, 206);
        else if (std::abs(Diff) < 0.1) SetText(C.Compare, L"Your usual kill pace here", Hint, 206);
        else SetText(C.Compare, std::format(L"{:+.0f}% kills/h vs your average", Diff * 100), Diff > 0 ? Good : Bad, 206);
        const double Peak = Here && Here->Count > 0 ? std::max(Here->BestKph, Mine) : Mine;
        SetFill(C.Bar, Peak > 0 ? static_cast<float>(Mine / Peak) : 0.0f, Best || (Live && Mine >= Peak) ? BarGold : BarBlue);
        WidgetKit::SetItemIcon(C.Icon, SpIcon(R));
    }

    void FillMapPicker() {
        PickerFrom = Sessions.size();
        if (!MapPicker) return;
        std::vector<std::wstring> Maps;
        for (const ExpRecord& R : Sessions) {
            if (!OwnSession(R)) continue;
            for (const std::wstring& Map : R.Maps) NoteMap(Maps, Map);
        }
        std::sort(Maps.begin(), Maps.end(), [](const std::wstring& A, const std::wstring& B) { return lstrcmpiW(A.c_str(), B.c_str()) < 0; });
        std::vector<std::wstring> Items{L"All maps"};
        MapValues = {L""};
        int Picked = 0;
        for (const std::wstring& Map : Maps) {
            if (Map == MapFilter) Picked = static_cast<int>(Items.size());
            Items.push_back(Map);
            MapValues.push_back(Map);
        }
        if (!Picked) MapFilter.clear();
        MapPicker->SetItems(std::move(Items));
        MapPicker->SetSelected(Picked);
    }

    void SaveAll() {
        std::string Text;
        for (const ExpRecord& R : Sessions) Text += ToJson(R) + "\n";
        WriteFile(HistoryFile(), Text);
    }

    void Remove(const int Index) {
        if (Index < 0 || Index >= static_cast<int>(Sessions.size())) return;
        Sessions.erase(Sessions.begin() + Index);
        SaveAll();
        if (Opened == Index) View = ExpView::List;
        else if (Opened > Index) Opened--;
        PickerFrom = static_cast<size_t>(-1);
        Revision++;
    }

    std::set<long> Claimed;

    void ClaimSessions() {
        if (!localPlayerID || LevCharacter != localPlayerID || currentEXP <= 0 || Claimed.contains(localPlayerID)) return;
        Claimed.insert(localPlayerID);
        auto Fits = [](const ExpRecord& R) {
            if (R.Character || R.LevelFrom <= 0) return false;
            const double Level = currentEXP - (R.LevelFrom + R.LevelGained);
            const double Hero = currentAXP - (R.HeroFrom + R.HeroGained);
            return Level >= -0.0001 && Level < 1 && (R.HeroFrom <= 0 || (Hero >= -0.0001 && Hero < 1));
        };
        bool Changed = false;
        for (ExpRecord& R : Sessions) {
            if (!Fits(R)) continue;
            R.Character = localPlayerID;
            Changed = true;
        }
        if (HasCurrent && Fits(Current)) Current.Character = localPlayerID;
        if (Changed) {
            SaveAll();
            PickerFrom = static_cast<size_t>(-1);
            Revision++;
        }
    }

    void HideGrid(Table& Grid) {
        Grid.SetColumns({});
        Grid.ClearRows();
        Grid.SetActive(false);
    }

    std::wstring ShownTitles[3];

    enum class DetailView { Overview, Timeline, Skills };
    DetailView Detail = DetailView::Overview;
    WidgetKit::Tab OverviewButton, TimelineButton;
    long SkillPlayer = 0;
    long DamagePlayers[DamageRows]{};
    TNTIconWidget* SkillIcons[12]{};
    Table SkillGrid;
    struct ExpSkillDamage { int64_t damage = 0; int hits = 0, misses = 0, crits = 0; };
    std::map<std::pair<long, int>, ExpSkillDamage> ExpSkills;
    std::map<long, RaidHistory::LoggedLoadout> ExpLoadouts;
    int64_t SkillsSession = -1;
    int64_t SkillsDuration = -1;

    constexpr int GraphTextureWidth = 1024;
    constexpr int GraphTextureHeight = 256;
    constexpr int16_t AxisWidth = 44;
    constexpr int16_t RateHeight = 134;
    constexpr int16_t BandGap = 6;
    constexpr int16_t BandHeight = 34;
    constexpr int16_t GraphHeight = RateHeight + BandGap + BandHeight;
    constexpr int64_t PullGapMs = 8'000;
    constexpr int TimeMarks = 5;
    constexpr int SummaryRows = 6;

    TEWControlWidget* GraphImage = nullptr;
    TEWGraphicButtonWidget* GraphHit = nullptr;
    int32_t GraphId = 0;
    std::string GraphKey;
    int16_t GraphLeft = 0;
    int16_t GraphTop = 0;
    int16_t GraphWidth = 0;
    TEWLabel* RateMarks[3]{};
    TEWLabel* BandName = nullptr;
    TEWLabel* TimeLabels[TimeMarks]{};
    TEWLabel* SummaryLeft[SummaryRows]{};
    TEWLabel* SummaryRight[SummaryRows]{};

    const Color LevelLine(255, 255, 200, 0);
    const Color HeroLine(255, 239, 206, 215);
    const Color DeathRed(255, 225, 45, 40);
    const Color PullBlue(255, 40, 150, 255);

    struct Pull {
        int64_t From = 0;
        int64_t To = 0;
        int Mobs = 0;
    };

    struct TimelineData {
        bool Has = false;
        int64_t Total = 1;
        int64_t WindowMs = 60'000;
        bool HeroMain = false;
        std::vector<float> LevelRate;
        std::vector<float> HeroRate;
        std::vector<Pull> Pulls;
        std::vector<int64_t> Deaths;
        std::vector<int64_t> Kills;
        std::vector<uint8_t> BuffAt;
        std::vector<std::array<int64_t, 3>> XpBoosts;
    };
    TimelineData Graph;

    int GraphColumn(const int64_t At) {
        return static_cast<int>(std::clamp<int64_t>(At, 0, Graph.Total) * (GraphWidth - 1) / Graph.Total);
    }

    constexpr int BlessingCard = 378;
    constexpr int FeverCard = 379;
    constexpr int FlowerVnum = 1086;
    const Color NoBuffColor(255, 60, 190, 255);

    Color CardTint(const int Card, const Color& Fallback) {
        const std::optional<uint32_t> Rgb = GameData::CardColor(Card);
        return Rgb ? Color(255, static_cast<uint8_t>(*Rgb >> 16), static_cast<uint8_t>(*Rgb >> 8), static_cast<uint8_t>(*Rgb)) : Fallback;
    }

    Color BuffColor(const uint8_t State) {
        if (State == 2) return CardTint(FeverCard, Color(255, 230, 90, 200));
        if (State == 1) return CardTint(BlessingCard, Color(255, 245, 160, 40));
        return NoBuffColor;
    }

    std::wstring CardLabel(const int Card, const wchar_t* Fallback) {
        const std::wstring Name = GameData::CardName(Card);
        return Name.empty() ? Fallback : Name;
    }

    int64_t BuffUptime(const ExpRecord& R, const int Card, int& Times) {
        std::vector<std::pair<int64_t, int64_t>> Spans;
        for (const auto& B : R.Buffs) {
            if (B[0] == Card) Spans.push_back({B[1], B[2]});
        }
        std::sort(Spans.begin(), Spans.end());
        Times = 0;
        bool Gains = false;
        for (const auto& G : R.BuffGains) {
            Gains = true;
            if (G[0] == Card) Times++;
        }
        int64_t Total = 0, Reach = -1;
        for (const auto& [From, To] : Spans) {
            if (!Gains && From > Reach + 2'000) Times++;
            const int64_t Start = std::max(From, Reach);
            if (To > Start) Total += To - Start;
            Reach = std::max(Reach, To);
        }
        return Total;
    }

    void HideTimeline();

    void ShowDetails(const bool Visible) {
        const bool OverviewShown = Visible && Detail == DetailView::Overview;
        const bool TimelineShown = Visible && Detail == DetailView::Timeline;
        Show(HeaderCard.Box, Visible);
        Show(BackButton.Button, Visible);
        Show(OverviewButton.Button, Visible);
        Show(TimelineButton.Button, Visible);
        RaidHistory::HideExpLoadout();
        for (auto* Icon : SkillIcons) Show(Icon, false);
        WidgetKit::SetTabActive(OverviewButton, Detail == DetailView::Overview);
        WidgetKit::SetTabActive(TimelineButton, Detail == DetailView::Timeline);
        Show(MapCaption, OverviewShown);
        Show(MapBackground, OverviewShown);
        Show(HeatLabel, OverviewShown);
        if (HeatSlider) Show(HeatSlider->Widget(), OverviewShown);
        if (!OverviewShown) {
            Show(MapImage, false);
            Show(NextMapButton, false);
            Show(HeatImage, false);
            for (TEWLabel* Label : WorthLines) Show(Label, false);
        }
        for (TEWGuageWidget* Bar : DamageBars) Show(Bar, false);
        for (TNTIconWidget* Icon : Items.Icons) WidgetKit::SetItemIcon(Icon, -1);
        Show(PickedButton.Button, OverviewShown);
        Show(UsedButton.Button, OverviewShown);
        HideGrid(DamageTable);
        HideGrid(SkillGrid);
        HideGrid(Items.Grid);
        for (std::wstring& Title : ShownTitles) Title.clear();
        Show(GraphHit, TimelineShown);
        if (!TimelineShown) HideTimeline();
    }

    void ShowControls() {
        const bool Details = View == ExpView::Details;
        for (TLBSWidget* Widget : Side) Show(Widget, !Details);
        if (MapPicker) Show(MapPicker->Widget(), !Details);
        Show(Heading, !Details);
        for (Card& C : Cards) Show(C.Box, View == ExpView::List);
        WidgetKit::SetTabActive(ListButton, View == ExpView::List);
        WidgetKit::SetTabActive(StatsButton, View == ExpView::Stats);
        if (View != ExpView::Stats) HideGrid(StatsGrid);
        ShowDetails(Details);
    }

    void Go(const ExpView To) {
        View = To;
        PageIndex = 0;
        ShowControls();
        Dirty = true;
    }

    void RefreshSide(const ExpRecord& Live) {
        const int16_t W = SideWidth;
        SetText(SideLines[SessionTitle], L"Current session", Gold, W);
        if (!HasCurrent) {
            SetText(SideLines[SessionState], L"Not running", Hint, W);
            for (int i = SessionLevel; i <= SessionGold; i++) SetText(SideLines[i], L"", Hint, W);
        } else {
            const bool Running = currentSessionState == RUNNING;
            SetText(SideLines[SessionState], (Running ? L"Running · " : L"Paused · ") + Duration(Live.ActiveMs), Running ? Good : Gold, W);
            SetText(SideLines[SessionLevel], L"Level " + Levels(Live.LevelGained) + L" (" + PerHour(Live.LevelGained, Live.ActiveMs) + L"/h)", Plain, W);
            SetText(SideLines[SessionHero], L"Hero " + Levels(Live.HeroGained) + L" (" + PerHour(Live.HeroGained, Live.ActiveMs) + L"/h)", Plain, W);
            SetText(SideLines[SessionKills], Thousands(KillCount(Live)) + L" kills", Plain, W);
            SetText(SideLines[SessionFull], FullXpText(Live.FullKills, Live.PartyKills), Plain, W);
            SetText(SideLines[SessionGold], L"Gold " + Compact(Live.Gold), Plain, W);
        }
        if (StartButton.Caption) {
            const wchar_t* Caption = currentSessionState == RUNNING ? L"Pause" : currentSessionState == PAUSED ? L"Continue" : L"Start";
            StartButton.Caption->SetText(Caption);
        }

        const int64_t Today = LocalStart(false), Week = LocalStart(true);
        int64_t TodayMs = 0, WeekMs = 0;
        double TodayLevels = 0, WeekLevels = 0;
        auto Add = [&](const ExpRecord& R) {
            if (R.Start >= Week) { WeekMs += R.ActiveMs; WeekLevels += R.LevelGained; }
            if (R.Start >= Today) { TodayMs += R.ActiveMs; TodayLevels += R.LevelGained; }
        };
        for (const ExpRecord& R : Sessions) {
            if (OwnSession(R)) Add(R);
        }
        if (HasCurrent && OwnSession(Live)) Add(Live);
        SetText(SideLines[TodayTitle], L"Today", Gold, W);
        SetText(SideLines[TodayLine], Duration(TodayMs) + L" · level " + Levels(TodayLevels), TodayMs ? Plain : Hint, W);
        SetText(SideLines[WeekTitle], L"This week", Gold, W);
        SetText(SideLines[WeekLine], Duration(WeekMs) + L" · level " + Levels(WeekLevels), WeekMs ? Plain : Hint, W);
        std::wstring BestMap;
        double BestRate = 0;
        bool BestHero = false;
        for (const auto& [Map, S] : StatsByMap()) {
            const double R = Rate(S.Main().Gained, S.Main().Ms);
            if (S.UsesHero() != BestHero ? S.UsesHero() : R > BestRate) {
                BestRate = R;
                BestMap = Map;
                BestHero = S.UsesHero();
            }
        }
        SetText(SideLines[BestLine], BestMap.empty() ? L"" : L"Best map: " + BestMap, Hint, W);
    }

    void RefreshList(const ExpRecord& Live) {
        std::vector<int> Order;
        if (HasCurrent && OnMap(Live)) Order.push_back(-1);
        for (int i = static_cast<int>(Sessions.size()) - 1; i >= 0; i--) {
            if (OnMap(Sessions[i])) Order.push_back(i);
        }
        int64_t Played = 0;
        int Count = 0;
        const bool Any = std::any_of(Sessions.begin(), Sessions.end(), OwnSession);
        for (const int Index : Order) {
            if (Index < 0) continue;
            Count++;
            Played += Sessions[Index].ActiveMs;
        }
        if (Order.empty()) {
            SetText(Heading, !Any ? L"No sessions yet. Press Start to begin one, Stop saves it here." : L"No session on this map.",
                    Hint, MainWidth);
        } else {
            SetText(Heading, std::to_wstring(Count) + (Count == 1 ? L" session, " : L" sessions, ") + Duration(Played)
                             + (MapFilter.empty() ? L"" : L" on " + MapFilter), Gold, MainWidth);
        }
        const int PageCount = std::max(1, (static_cast<int>(Order.size()) + CardCount - 1) / CardCount);
        PageIndex = std::clamp(PageIndex, 0, PageCount - 1);
        RowTargets.assign(CardCount, -2);
        for (int Slot = 0; Slot < CardCount; Slot++) {
            const int At = PageIndex * CardCount + Slot;
            const bool Used = At < static_cast<int>(Order.size());
            Show(Cards[Slot].Box, Used);
            if (!Used) continue;
            RowTargets[Slot] = Order[At];
            FillCard(Cards[Slot], *SessionAt(Order[At], Live), Order[At] < 0, Order[At]);
        }
        Pages.Update(PageIndex, PageCount, CardCount, static_cast<int>(Order.size()));
    }

    void RefreshStats() {
        StatsGrid.SetActive(true);
        StatsGrid.SetColumns({{L"Map", 136}, {L"Sessions", 56, 2}, {L"Time", 60, 2}, {L"Level/h", 60, 2}, {L"Hero/h", 60, 2},
                              {L"Best/h", 60, 2}, {L"Kills/h", 60, 2}, {L"Full XP", 0, 2}});
        auto Stats = StatsByMap();
        std::vector<std::pair<std::wstring, MapStats>> Rows(Stats.begin(), Stats.end());
        std::sort(Rows.begin(), Rows.end(), [](const auto& A, const auto& B) {
            if (A.second.UsesHero() != B.second.UsesHero()) return A.second.UsesHero();
            return Rate(A.second.Main().Gained, A.second.Main().Ms) > Rate(B.second.Main().Gained, B.second.Main().Ms);
        });
        Records::SortRows(Rows, StatsGrid, [&](const auto& E, const int Column) {
            const MapStats& S = E.second;
            switch (Column) {
                case 0: return Records::SortKey::Of(E.first);
                case 1: return Records::SortKey::Of(static_cast<double>(S.Count));
                case 2: return Records::SortKey::Of(static_cast<double>(S.Ms));
                case 3: return Records::SortKey::Of(Rate(S.LevelGained, S.Ms));
                case 4: return S.UsesHero() ? Records::SortKey::Of(Rate(S.Hero.Gained, S.Hero.Ms)) : Records::SortKey::Missing();
                case 5: return Records::SortKey::Of(S.Main().Best);
                case 6: return Records::SortKey::Of(S.Ms > 0 ? S.Kills * 3'600'000.0 / static_cast<double>(S.Ms) : 0.0);
                default: return S.PartyKills > 0 ? Records::SortKey::Of(S.FullKills * 1.0 / S.PartyKills) : Records::SortKey::Missing();
            }
        });
        SetText(Heading, Rows.empty() ? L"Sessions of 5 minutes or more show up here, by the map they started on."
                                      : StatsGrid.SortColumn() < 0 ? L"By map, best rate first: hero XP where you gained it, level otherwise. Click a title to sort."
                                                                   : L"By map: hero XP where you gained it, level otherwise.",
                Rows.empty() ? Hint : Gold, MainWidth);
        const int PageCount = std::max(1, (static_cast<int>(Rows.size()) + StatsRows - 1) / StatsRows);
        PageIndex = std::clamp(PageIndex, 0, PageCount - 1);
        StatsGrid.ClearRows();
        for (int Slot = 0; Slot < StatsRows; Slot++) {
            const int At = PageIndex * StatsRows + Slot;
            if (At >= static_cast<int>(Rows.size())) continue;
            const auto& [Map, S] = Rows[At];
            const Color& Tint = At == 0 && StatsGrid.SortColumn() < 0 ? Gold : Plain;
            StatsGrid.Set(Slot, 0, Map, Tint);
            StatsGrid.Set(Slot, 1, std::to_wstring(S.Count), Tint);
            StatsGrid.Set(Slot, 2, Duration(S.Ms), Tint);
            StatsGrid.Set(Slot, 3, PerHour(S.LevelGained, S.Ms), S.UsesHero() ? Hint : Tint);
            StatsGrid.Set(Slot, 4, S.UsesHero() ? PerHour(S.Hero.Gained, S.Hero.Ms) : L"-", S.UsesHero() ? Tint : Hint);
            StatsGrid.Set(Slot, 5, std::format(L"{:.2f}%", S.Main().Best * 100), S.UsesHero() ? HeroColor : LevelColor);
            StatsGrid.Set(Slot, 6, Thousands(static_cast<int64_t>(S.Ms > 0 ? S.Kills * 3'600'000.0 / static_cast<double>(S.Ms) : 0)), Tint);
            StatsGrid.Set(Slot, 7, S.PartyKills > 0 ? std::format(L"{:.0f}%", S.FullKills * 100.0 / S.PartyKills) : L"-",
                          S.PartyKills > 0 ? Tint : Hint);
        }
        Pages.Update(PageIndex, PageCount, StatsRows, static_cast<int>(Rows.size()));
    }

    int16_t ItemWidth = 0;

    void SetIcon(TNTIconWidget* Icon, const Table& Grid, const int Slot, const int16_t IconId) {
        if (!Icon) return;
        const int16_t X = Grid.ColumnX(0);
        const auto Y = static_cast<int16_t>(Grid.RowTop(Slot) + 2);
        if (Icon->rect.left != X || Icon->rect.top != Y) Icon->rect = {X, Y, static_cast<int16_t>(X + IconSize), static_cast<int16_t>(Y + IconSize)};
        WidgetKit::SetItemIcon(Icon, IconId);
    }

    void RefreshDamage(const ExpRecord& R) {
        std::vector<std::pair<long, std::pair<std::wstring, int64_t>>> Rows;
        int64_t Total = 0;
        for (const auto& [Id, Entry] : R.DamageBy) {
            if (Entry.first == L"Partner" || Entry.first == L"Pet") continue;
            Rows.push_back({Id, {Entry.first.empty() ? L"#" + std::to_wstring(Id) : Entry.first, Entry.second}});
            Total += Entry.second;
        }
        std::sort(Rows.begin(), Rows.end(), [](const auto& A, const auto& B) { return A.second.second > B.second.second; });
        if (ShownTitles[0].empty()) {
            ShownTitles[0] = L"Damage";
            DamageTable.SetActive(true);
            DamageTable.SetColumns({{L"Damage", 260}, {L"", 110, 2}, {L"Share", 0, 2}}, 2);
        }
        Records::SortRows(Rows, DamageTable, [](const auto& E, const int Column) {
            return Column == 0 ? Records::SortKey::Of(E.second.first) : Records::SortKey::Of(static_cast<double>(E.second.second));
        });
        DamageTable.ClearRows();
        for (int Slot = 0; Slot < DamageRows; Slot++) {
            const bool Used = Slot < static_cast<int>(Rows.size());
            DamagePlayers[Slot] = Used ? Rows[Slot].first : 0;
            Show(DamageBars[Slot], Used);
            if (!Used) continue;
            const bool Owner = Rows[Slot].first == R.Character;
            const Color& Tint = Owner ? Gold : Plain;
            DamageTable.Set(Slot, 0, Rows[Slot].second.first, Tint);
            DamageTable.Set(Slot, 1, Compact(Rows[Slot].second.second), Tint);
            DamageTable.Set(Slot, 2, Percent(Rows[Slot].second.second, Total), Owner ? Gold : Hint);
            SetFill(DamageBars[Slot], Total > 0 ? static_cast<float>(Rows[Slot].second.second) / static_cast<float>(Total) : 0.0f,
                    Owner ? BarGold : BarBlue);
        }
        if (Rows.empty()) DamageTable.Set(0, 0, L"No damage recorded.", Hint);
    }

    void FillItems(const std::vector<std::pair<int, int64_t>>& Source, const bool GoldFirst, const wchar_t* Empty, const UnitValueFn Price) {
        struct Row {
            int Vnum = 0;
            int64_t Count = 0;
            bool Priced = false;
            int64_t Value = 0;
        };
        std::vector<Row> Rows;
        for (const auto& [Vnum, Count] : Source) {
            Row Entry{Vnum, Count};
            int64_t Unit = 0;
            if (GoldFirst && Rows.empty()) Entry.Priced = true, Entry.Value = Count;
            else if (Price && Price(Vnum, &Unit)) Entry.Priced = true, Entry.Value = Unit * Count;
            Rows.push_back(Entry);
        }
        std::stable_sort(Rows.begin() + (GoldFirst && !Rows.empty() ? 1 : 0), Rows.end(), [](const Row& A, const Row& B) {
            if (A.Priced != B.Priced) return A.Priced;
            return A.Priced ? A.Value > B.Value : A.Count > B.Count;
        });
        const auto NameOf = [&](const Row& Entry, const bool IsGold) {
            std::wstring Name = IsGold ? L"Gold" : GameData::ItemName(Entry.Vnum);
            return Name.empty() ? L"Item #" + std::to_wstring(Entry.Vnum) : Name;
        };
        if (GoldFirst && !Rows.empty()) Rows.front().Vnum = -Rows.front().Vnum - 1;
        Records::SortRows(Rows, Items.Grid, [&](const Row& Entry, const int Column) {
            if (Column == 0) return Records::SortKey::Of(NameOf(Entry, Entry.Vnum < 0));
            if (Column == 1) return Records::SortKey::Of(static_cast<double>(Entry.Count));
            return Entry.Priced ? Records::SortKey::Of(static_cast<double>(Entry.Value)) : Records::SortKey::Missing();
        });
        Items.Total = static_cast<int>(Rows.size());
        Items.Scroll = std::clamp(Items.Scroll, 0, std::max(0, Items.Total - ItemRows));
        std::wstring Title = L"Item";
        if (Items.Total > ItemRows) {
            Title += L"  " + std::to_wstring(Items.Scroll + 1) + L"-" + std::to_wstring(std::min(Items.Total, Items.Scroll + ItemRows)) + L" of "
                   + std::to_wstring(Items.Total);
        }
        if (Title != ShownTitles[1]) {
            ShownTitles[1] = Title;
            Items.Grid.SetActive(true);
            Items.Grid.SetColumns({{Title.c_str(), static_cast<int16_t>(ItemWidth - 190), 1, IconSize + 4}, {L"Amount", 90, 2}, {L"Value", 0, 2}}, 2);
        }
        Items.Grid.ClearRows();
        for (int Slot = 0; Slot < ItemRows; Slot++) {
            const int At = Items.Scroll + Slot;
            const bool Used = At < Items.Total;
            const bool IsGold = Used && Rows[At].Vnum < 0;
            const int Vnum = Used ? (IsGold ? -Rows[At].Vnum - 1 : Rows[At].Vnum) : 0;
            SetIcon(Items.Icons[Slot], Items.Grid, Slot, Used ? GameData::ItemIcon(Vnum) : static_cast<int16_t>(-1));
            if (!Used) continue;
            const Row& Entry = Rows[At];
            const std::wstring ItemName = NameOf(Entry, IsGold);
            Items.Grid.Set(Slot, 0, ItemName, IsGold ? Gold : Plain);
            Items.Grid.Set(Slot, 1, IsGold ? Compact(Entry.Count) : Thousands(Entry.Count), IsGold ? Gold : Plain);
            Items.Grid.Set(Slot, 2, Entry.Priced ? Compact(Entry.Value) : L"-", Entry.Priced ? Gold : Hint);
        }
        if (!Items.Total) Items.Grid.Set(0, 0, Empty, Hint);
    }

    void RefreshKillMap(const ExpRecord& R) {
        std::map<int, int> PerMap;
        for (const auto& [Spot, Count] : R.Spots) PerMap[Spot[0]] += Count;
        std::vector<std::pair<int, int>> Maps(PerMap.begin(), PerMap.end());
        std::sort(Maps.begin(), Maps.end(), [](const auto& A, const auto& B) { return A.second > B.second; });
        Show(NextMapButton, Maps.size() > 1);
        if (Maps.empty()) {
            SetText(MapCaption, L"Kill map: no kill spots recorded", Hint, MapSize);
            Show(MapImage, false);
            Show(HeatImage, false);
            return;
        }
        const int MapCount = static_cast<int>(Maps.size());
        MapIndex = (MapIndex % MapCount + MapCount) % MapCount;
        const int MapId = Maps[MapIndex].first;
        LoadMapSizes();
        const auto Known = MapSizes.find(MapId);
        const bool HasSize = Known != MapSizes.end();

        float OffsetX = 0, OffsetY = 0, SpanX = 1, SpanY = 1;
        if (HasSize) {
            SpanX = static_cast<float>(std::max(1, Known->second.first));
            SpanY = static_cast<float>(std::max(1, Known->second.second));
        } else {
            int MinX = INT_MAX, MinY = INT_MAX, MaxX = INT_MIN, MaxY = INT_MIN;
            for (const auto& [Spot, Count] : R.Spots) {
                if (Spot[0] != MapId) continue;
                MinX = std::min(MinX, Spot[1]);
                MaxX = std::max(MaxX, Spot[1]);
                MinY = std::min(MinY, Spot[2]);
                MaxY = std::max(MaxY, Spot[2]);
            }
            SpanX = SpanY = static_cast<float>(std::max({MapCells, MaxX - MinX + 1, MaxY - MinY + 1})) * 1.2f;
            OffsetX = (static_cast<float>(MinX + MaxX + 1) - SpanX) / 2;
            OffsetY = (static_cast<float>(MinY + MaxY + 1) - SpanY) / 2;
        }
        if (MapImage) {
            const int32_t Picture = HasSize ? MinimapImage(MapId) : 0;
            Show(MapImage, Picture != 0);
            if (Picture && MapImage->imageData.imageName != Picture) MapImage->imageData.imageName = Picture;
        }
        std::vector<std::pair<std::pair<float, float>, int>> Spots;
        for (const auto& [Spot, Count] : R.Spots) {
            if (Spot[0] != MapId) continue;
            Spots.push_back({{(static_cast<float>(Spot[1]) + 0.5f - OffsetX) / SpanX, (static_cast<float>(Spot[2]) + 0.5f - OffsetY) / SpanY}, Count});
        }
        std::wstring Name = MapLabel(MapId);
        if (Name.empty()) Name = L"Map #" + std::to_wstring(MapId);
        SetText(MapCaption, Name + L", " + Thousands(Maps[MapIndex].second) + L" kills", Gold, MapSize - 86);
        const std::string Key = std::to_string(R.Start) + " " + std::to_string(MapId) + " " + std::to_string(Maps[MapIndex].second) + " "
                              + std::to_string(Spots.size());
        if (Key != HeatKey) {
            HeatKey = Key;
            Show(HeatImage, DrawHeat(Spots));
        } else {
            Show(HeatImage, true);
        }
    }

    int32_t GraphTexture() {
        if (GraphId || !CachedHost || !CachedHost->LoadUiImage) return GraphId;
        std::vector<uint8_t> Rgba(static_cast<size_t>(GraphTextureWidth) * GraphTextureHeight * 4, 0);
        Rgba[0] = 'T';
        Rgba[1] = 'L';
        Rgba[2] = 'N';
        const std::vector<uint8_t> Png = GameData::Png(GraphTextureWidth, GraphTextureHeight, Rgba);
        uint16_t Width = 0, Height = 0;
        GraphId = CachedHost->LoadUiImage(Png.data(), static_cast<uint32_t>(Png.size()), &Width, &Height);
        return GraphId;
    }

    double GainAt(const std::vector<ExpRecord::Sample>& Samples, const int64_t At, const bool Hero) {
        if (Samples.empty()) return 0;
        const auto Value = [Hero](const ExpRecord::Sample& S) { return Hero ? S.Hero : S.Level; };
        if (At <= Samples.front().At) return Value(Samples.front());
        const auto After = std::upper_bound(Samples.begin(), Samples.end(), At, [](const int64_t T, const ExpRecord::Sample& S) { return T < S.At; });
        if (After == Samples.end()) return Value(Samples.back());
        const auto Before = After - 1;
        const double Span = static_cast<double>(After->At - Before->At);
        const double F = Span > 0 ? static_cast<double>(At - Before->At) / Span : 0.0;
        return Value(*Before) + (Value(*After) - Value(*Before)) * F;
    }

    double RateBetween(const std::vector<ExpRecord::Sample>& Samples, const int64_t From, const int64_t To, const bool Hero) {
        return To > From ? (GainAt(Samples, To, Hero) - GainAt(Samples, From, Hero)) * 3'600'000.0 / static_cast<double>(To - From) * 100.0 : 0.0;
    }

    std::vector<Pull> PullsOf(std::vector<int64_t> Kills) {
        std::sort(Kills.begin(), Kills.end());
        std::vector<Pull> Pulls;
        for (const int64_t At : Kills) {
            if (Pulls.empty() || At - Pulls.back().To > PullGapMs) Pulls.push_back({At, At, 0});
            Pulls.back().To = At;
            Pulls.back().Mobs++;
        }
        return Pulls;
    }

    double NiceCeiling(const double Value) {
        if (Value <= 0) return 1.0;
        const double Power = std::pow(10.0, std::floor(std::log10(Value)));
        for (const double Step : {1.0, 2.0, 2.5, 5.0, 10.0}) {
            if (Step * Power >= Value) return Step * Power;
        }
        return 10.0 * Power;
    }

    std::wstring Rate2(const double PercentPerHour) {
        return std::format(L"{:.2f}%/h", PercentPerHour);
    }

    void HideTimeline() {
        Show(GraphImage, false);
        for (TEWLabel* Label : RateMarks) Show(Label, false);
        Show(BandName, false);
        for (TEWLabel* Label : TimeLabels) Show(Label, false);
        for (TEWLabel* Label : SummaryLeft) Show(Label, false);
        for (TEWLabel* Label : SummaryRight) Show(Label, false);
    }

    bool DrawGraph(const std::vector<ExpRecord::Sample>& Samples, const double Top, const int64_t BestFrom, const int64_t BestTo,
                   const int64_t DipFrom) {
        if (!GraphTexture() || !CachedHost->ReplaceGameTexture) return false;
        const int W = GraphWidth;
        const int H = GraphHeight;
        std::vector<uint8_t> Rgba(static_cast<size_t>(GraphTextureWidth) * GraphTextureHeight * 4, 0);
        const auto Blend = [&](const int X, const int Y, const Color& C, const int Alpha) {
            if (X < 0 || Y < 0 || X >= W || Y >= H || Alpha <= 0) return;
            uint8_t* P = &Rgba[(static_cast<size_t>(Y) * GraphTextureWidth + X) * 4];
            const float A = static_cast<float>(Alpha) / 255.0f;
            const float Under = static_cast<float>(P[3]) / 255.0f;
            const float Out = A + Under * (1 - A);
            if (Out <= 0) return;
            const uint8_t Src[3] = {C.red, C.green, C.blue};
            for (int i = 0; i < 3; i++) P[i] = static_cast<uint8_t>((Src[i] * A + P[i] * Under * (1 - A)) / Out);
            P[3] = static_cast<uint8_t>(Out * 255);
        };
        const auto TimeX = [&](const int64_t At) {
            return static_cast<int>(static_cast<double>(At) * (W - 1) / static_cast<double>(std::max<int64_t>(1, Graph.Total)));
        };
        const Color Back(255, 18, 18, 18), Grid(255, 70, 70, 70), Best(255, 40, 205, 60), Dip(255, 225, 45, 40);
        for (int Y = 0; Y < H; Y++) {
            for (int X = 0; X < W; X++) Blend(X, Y, Back, Y < RateHeight || Y >= RateHeight + BandGap ? 170 : 0);
        }
        for (int Mark = 1; Mark < 4; Mark++) {
            for (int X = 0; X < W; X += 2) Blend(X, RateHeight * Mark / 4, Grid, 160);
        }
        if (BestTo > BestFrom) {
            for (int X = TimeX(BestFrom); X <= TimeX(BestTo); X++) {
                for (int Y = 0; Y < RateHeight; Y++) Blend(X, Y, Best, 34);
            }
        }
        if (DipFrom >= 0) {
            for (int X = TimeX(DipFrom); X < W; X++) {
                for (int Y = 0; Y < RateHeight; Y++) Blend(X, Y, Dip, 30);
            }
        }
        const auto RateY = [&](const float Rate) {
            return std::clamp(static_cast<int>(RateHeight - 1 - Rate / Top * (RateHeight - 2)), 0, RateHeight - 1);
        };
        const auto Plot = [&](const std::vector<float>& Rates, const Color& Plain, const bool Main) {
            int LastY = -1;
            for (int X = 0; X < W; X++) {
                if (Rates[X] < 0) {
                    LastY = -1;
                    continue;
                }
                const Color C = Main ? BuffColor(Graph.BuffAt[X]) : Plain;
                const int Y = RateY(Rates[X]);
                if (Main) {
                    for (int Down = Y; Down < RateHeight; Down++) Blend(X, Down, C, 48);
                }
                const int From = LastY < 0 ? Y : std::min(LastY, Y);
                const int To = LastY < 0 ? Y : std::max(LastY, Y);
                for (int Along = From; Along <= To + 1; Along++) Blend(X, Along, C, 255);
                LastY = Y;
            }
        };
        const Color Other(255, 150, 150, 150);
        if (!Graph.HeroMain) {
            bool AnyHero = false;
            for (const float Rate : Graph.HeroRate) AnyHero = AnyHero || Rate > 0;
            if (AnyHero) Plot(Graph.HeroRate, Other, false);
            Plot(Graph.LevelRate, Other, true);
        } else {
            Plot(Graph.HeroRate, Other, true);
        }
        for (int X = 0; X < W; X++) {
            if (!Graph.BuffAt[X]) continue;
            const Color C = BuffColor(Graph.BuffAt[X]);
            for (int Y = RateHeight + 1; Y < RateHeight + BandGap - 1; Y++) Blend(X, Y, C, 255);
        }
        int Biggest = 1;
        for (const Pull& P : Graph.Pulls) Biggest = std::max(Biggest, P.Mobs);
        for (const Pull& P : Graph.Pulls) {
            const int X0 = TimeX(P.From);
            const int X1 = std::max(X0 + 1, TimeX(P.To));
            const int Tall = std::max(3, P.Mobs * (BandHeight - 2) / Biggest);
            for (int X = X0; X <= X1; X++) {
                for (int Y = H - Tall; Y < H; Y++) Blend(X, Y, PullBlue, 230);
            }
        }
        for (const int64_t At : Graph.Deaths) {
            const int X = TimeX(At);
            for (int Y = 0; Y < H; Y++) {
                Blend(X, Y, DeathRed, 220);
                Blend(X + 1, Y, DeathRed, 120);
            }
            for (int Y = 0; Y < 5; Y++) {
                for (int Dx = -2; Dx <= 3; Dx++) Blend(X + Dx, Y, DeathRed, 255);
            }
        }
        const Color RegularXpBlue(255, 68, 170, 221), ChampionXpOrange(255, 255, 180, 45);
        for (const int Boost : XpBoostCards) {
            const bool Champion = Boost == FamilyExpBoost;
            const Color& Tint = Champion ? ChampionXpOrange : RegularXpBlue;
            const int LineTop = Champion ? 2 : 1;
            const int LineBottom = Champion ? 4 : 5;
            for (const auto& [Card, From, To] : Graph.XpBoosts) {
                if (Card != Boost) continue;
                const int First = GraphColumn(From);
                for (int X = First, End = GraphColumn(To); X <= End; X++) {
                    if (Champion && (X - First) % 14 >= 5) continue;
                    for (int Y = LineTop; Y <= LineBottom; Y++) Blend(X, Y, Tint, 255);
                }
            }
        }
        const std::vector<uint8_t> Png = GameData::Png(GraphTextureWidth, GraphTextureHeight, Rgba);
        return CachedHost->ReplaceGameTexture(2, GraphId, Png.data(), static_cast<uint32_t>(Png.size()));
    }

    void RefreshTimeline(const ExpRecord& R) {
        HideGrid(DamageTable);
        std::vector<ExpRecord::Sample> Samples = R.Samples;
        if (Samples.empty() || Samples.back().At < R.ActiveMs) Samples.push_back({R.ActiveMs, R.LevelGained, R.HeroGained});
        if (R.Samples.empty() && R.KillTimes.empty()) {
            HideTimeline();
            Graph.Has = false;
            Show(SummaryLeft[0], true);
            SetText(SummaryLeft[0], L"No timeline: recorded before timelines were kept.", Hint, FullWidth / 2 - 8);
            Show(SummaryLeft[1], true);
            SetText(SummaryLeft[1], L"New sessions show EXP/h, pulls and deaths here.", Hint, FullWidth / 2 - 8);
            return;
        }
        Graph.Has = true;
        Graph.Total = std::max<int64_t>(R.ActiveMs, 60'000);
        Graph.WindowMs = std::min<int64_t>(360'000, std::max<int64_t>(60'000, Graph.Total / 2));
        Graph.HeroMain = R.LevelGained <= 0 && R.HeroGained > 0;
        Graph.Pulls = PullsOf(R.KillTimes);
        Graph.Deaths = R.DeathTimes;
        Graph.Kills = R.KillTimes;
        std::sort(Graph.Kills.begin(), Graph.Kills.end());
        const int W = GraphWidth;
        Graph.LevelRate.assign(W, -1.0f);
        Graph.HeroRate.assign(W, -1.0f);
        Graph.BuffAt.assign(W, 0);
        Graph.XpBoosts.clear();
        for (const auto& B : R.Buffs) {
            if (IsXpBoost(static_cast<int>(B[0]))) Graph.XpBoosts.push_back(B);
            const uint8_t State = B[0] == FeverCard ? 2 : B[0] == BlessingCard ? 1 : 0;
            if (!State) continue;
            const int From = static_cast<int>(std::clamp<int64_t>(B[1] * (W - 1) / Graph.Total, 0, W - 1));
            const int To = static_cast<int>(std::clamp<int64_t>(B[2] * (W - 1) / Graph.Total, 0, W - 1));
            for (int X = From; X <= To; X++) Graph.BuffAt[X] = std::max(Graph.BuffAt[X], State);
        }
        float Peak = 0;
        for (int X = 0; X < W; X++) {
            const int64_t At = Graph.Total * X / std::max(1, W - 1);
            const int64_t From = std::max<int64_t>(0, At - Graph.WindowMs);
            if (At - From < 60'000) continue;
            Graph.LevelRate[X] = static_cast<float>(std::max(0.0, RateBetween(Samples, From, At, false)));
            Graph.HeroRate[X] = static_cast<float>(std::max(0.0, RateBetween(Samples, From, At, true)));
            Peak = std::max({Peak, Graph.HeroMain ? 0.0f : Graph.LevelRate[X], Graph.HeroRate[X]});
        }
        const double Top = NiceCeiling(Peak * 1.1);
        const bool Hero = Graph.HeroMain;

        const int64_t Stretch = std::clamp<int64_t>(Graph.Total / 4, 120'000, 600'000);
        int64_t BestFrom = 0, BestTo = 0;
        double BestRate = 0;
        if (Graph.Total >= 2 * Stretch / 2 + 60'000) {
            const int64_t Step = std::max<int64_t>(5'000, Graph.Total / 400);
            for (int64_t End = Stretch; End <= Graph.Total; End += Step) {
                const double Rate = RateBetween(Samples, End - Stretch, End, Hero);
                if (Rate > BestRate) BestRate = Rate, BestFrom = End - Stretch, BestTo = End;
            }
        }
        int64_t DipFrom = -1;
        double DipRate = 0;
        if (BestRate > 0) {
            const int64_t Step = std::max<int64_t>(5'000, Graph.Total / 400);
            for (int64_t At = BestTo; At + 120'000 <= Graph.Total; At += Step) {
                const int64_t From = std::max<int64_t>(0, At - Graph.WindowMs);
                const double Now = RateBetween(Samples, From, At, Hero);
                const double After = RateBetween(Samples, At, Graph.Total, Hero);
                if (Now < 0.7 * BestRate && After < 0.7 * BestRate) {
                    DipFrom = At;
                    DipRate = After;
                    break;
                }
            }
        }

        std::string Key = std::to_string(R.Start) + " " + std::to_string(Samples.size()) + " " + std::to_string(R.KillTimes.size() / 10) + " "
                              + std::to_string(R.DeathTimes.size()) + " " + std::to_string(R.ActiveMs / SampleMs) + " " + std::to_string(R.Buffs.size()) + " " + std::to_string(R.BuffGains.size())
                              + " " + std::to_string(R.Dropped.contains(FlowerVnum) ? R.Dropped.at(FlowerVnum) : 0);
        for (const auto& [Card, From, To] : Graph.XpBoosts) {
            Key += std::format(" {}:{}-{}", Card, GraphColumn(From), GraphColumn(To));
        }
        if (Key != GraphKey) {
            GraphKey = Key;
            Show(GraphImage, DrawGraph(Samples, Top, BestFrom, BestTo, DipFrom));
        } else {
            Show(GraphImage, true);
        }

        const double Marks[3] = {Top, Top / 2, 0};
        for (int i = 0; i < 3; i++) {
            Show(RateMarks[i], true);
            SetText(RateMarks[i], std::format(L"{:g}%", Marks[i]), Hint, AxisWidth - 6);
        }
        Show(BandName, true);
        SetText(BandName, L"Pulls", Hint, AxisWidth - 6);
        for (int i = 0; i < TimeMarks; i++) {
            Show(TimeLabels[i], true);
            SetText(TimeLabels[i], Duration(Graph.Total * i / (TimeMarks - 1)), Hint, 60);
        }

        const wchar_t* What = Hero ? L"Hero" : L"Level";
        const double Gained = Hero ? R.HeroGained : R.LevelGained;
        std::wstring Left[SummaryRows], Right[SummaryRows];
        Color LeftTint[SummaryRows] = {Plain, Plain, Plain, Plain, Plain, Plain};
        Left[0] = std::wstring(What) + L" " + Levels(Gained) + L" in " + Duration(R.ActiveMs) + L", " + PerHour(Gained, R.ActiveMs) + L"/h on average";
        if (BestRate > 0) {
            Left[1] = L"Best stretch: " + Duration(BestFrom) + L" - " + Duration(BestTo) + L" at " + Rate2(BestRate);
            LeftTint[1] = StripGood;
        } else {
            Left[1] = L"Best stretch: the session is too short to tell.";
            LeftTint[1] = Hint;
        }
        if (DipFrom >= 0) {
            Left[2] = L"Dip from " + Duration(DipFrom) + L": " + Rate2(DipRate) + L" after, " + std::format(L"{:.0f}%", DipRate * 100 / BestRate)
                    + L" of your best";
            LeftTint[2] = DeathRed;
        } else if (BestRate > 0) {
            Left[2] = L"No dip: you stayed above 70% of your best pace.";
            LeftTint[2] = StripGood;
        }
        if (Graph.Deaths.empty()) {
            Left[3] = L"No deaths.";
        } else {
            Left[3] = L"Died " + std::to_wstring(Graph.Deaths.size()) + L"x at ";
            for (size_t i = 0; i < Graph.Deaths.size() && i < 6; i++) Left[3] += (i ? L", " : L"") + Duration(Graph.Deaths[i]);
            if (Graph.Deaths.size() > 6) Left[3] += L", ...";
            LeftTint[3] = DeathRed;
        }
        const auto BuffLine = [&](const int Card, const wchar_t* Fallback) {
            int Times = 0;
            const int64_t Up = BuffUptime(R, Card, Times);
            return CardLabel(Card, Fallback) + L" " + Duration(Up)
                 + std::format(L" ({:.0f}%), {}x", Up * 100.0 / static_cast<double>(std::max<int64_t>(1, R.ActiveMs)), Times);
        };
        Left[4] = BuffLine(BlessingCard, L"Blessing");
        LeftTint[4] = BuffColor(1);
        Left[5] = BuffLine(FeverCard, L"Fever");
        LeftTint[5] = BuffColor(2);

        const int PullCount = static_cast<int>(Graph.Pulls.size());
        if (PullCount) {
            const Pull* Biggest = &Graph.Pulls.front();
            int64_t Between = 0, Pulling = 0;
            for (int i = 0; i < PullCount; i++) {
                if (Graph.Pulls[i].Mobs > Biggest->Mobs) Biggest = &Graph.Pulls[i];
                Pulling += std::max<int64_t>(1'000, Graph.Pulls[i].To - Graph.Pulls[i].From);
                if (i) Between += Graph.Pulls[i].From - Graph.Pulls[i - 1].To;
            }
            const int Kills = static_cast<int>(Graph.Kills.size());
            Right[0] = std::to_wstring(PullCount) + L" pulls, " + std::format(L"{:.1f}", static_cast<double>(Kills) / PullCount) + L" mobs each";
            Right[1] = L"Biggest pull: " + std::to_wstring(Biggest->Mobs) + L" mobs at " + Duration(Biggest->From);
            Right[2] = PullCount > 1 ? L"Between pulls: " + Duration(Between / (PullCount - 1)) + L" on average" : L"Between pulls: -";
            Right[3] = std::format(L"{:.1f} pulls a minute, {:.0f} mobs a minute", PullCount * 60'000.0 / static_cast<double>(Graph.Total),
                                   Kills * 60'000.0 / static_cast<double>(Graph.Total));
            Right[4] = L"A pull = kills less than " + std::to_wstring(PullGapMs / 1000) + L"s apart.";
        } else {
            Right[0] = L"No kills recorded.";
        }
        {
            const auto Count = [](const std::map<int, int64_t>& Items) {
                const auto Found = Items.find(FlowerVnum);
                return Found != Items.end() ? Found->second : int64_t{0};
            };
            const double Hours = static_cast<double>(std::max<int64_t>(1, R.ActiveMs)) / 3'600'000.0;
            const int64_t Dropped = Count(R.Dropped), Picked = Count(R.Picked);
            std::wstring Name = GameData::ItemName(FlowerVnum);
            if (Name.empty()) Name = L"Sound Flower";
            Right[5] = Name + L"s: " + std::to_wstring(Dropped) + std::format(L" dropped ({:.0f}/h), ", Dropped / Hours)
                     + std::to_wstring(Picked) + std::format(L" picked up ({:.0f}/h)", Picked / Hours);
        }
        const int16_t Half = static_cast<int16_t>(FullWidth / 2 - 8);
        for (int i = 0; i < SummaryRows; i++) {
            Show(SummaryLeft[i], !Left[i].empty());
            SetText(SummaryLeft[i], Left[i], LeftTint[i], Half);
            Show(SummaryRight[i], !Right[i].empty());
            SetText(SummaryRight[i], Right[i], i == 4 ? Hint : i == 5 ? BuffColor(1) : Plain, Half);
        }
    }

    std::vector<std::wstring> TimelineHint(const int32_t MouseX) {
        if (!Graph.Has || !GraphHit || Graph.LevelRate.empty()) return {};
        int32_t Left = 0;
        for (const TLBSWidget* At = GraphHit; At; At = At->parent) Left += At->rect.left;
        const int X = std::clamp(static_cast<int>(MouseX - Left), 0, static_cast<int>(Graph.LevelRate.size()) - 1);
        const int64_t At = Graph.Total * X / std::max<int64_t>(1, static_cast<int64_t>(Graph.LevelRate.size()) - 1);
        const int64_t Slack = std::max<int64_t>(4'000, Graph.Total * 3 / std::max<int64_t>(1, static_cast<int64_t>(Graph.LevelRate.size())));
        std::vector<std::wstring> Lines{L"At " + Duration(At)};
        const std::wstring Window = std::format(L" ({} min average)", Graph.WindowMs / 60'000);
        if (!Graph.HeroMain && Graph.LevelRate[X] >= 0) Lines.push_back(L"Level " + Rate2(Graph.LevelRate[X]) + Window);
        if (Graph.HeroRate[X] > 0) Lines.push_back(L"Hero " + Rate2(Graph.HeroRate[X]) + Window);
        if (Graph.LevelRate[X] < 0) Lines.push_back(L"Too early for a rate.");
        if (Graph.BuffAt[X] == 2) Lines.push_back(CardLabel(FeverCard, L"Fever"));
        else if (Graph.BuffAt[X] == 1) Lines.push_back(CardLabel(BlessingCard, L"Blessing"));
        else Lines.push_back(L"No Sound Flower buff");
        for (const auto& [Card, From, To] : Graph.XpBoosts) {
            if (X < GraphColumn(From) || X > GraphColumn(To)) continue;
            const wchar_t* Label = XpBoostLabel(static_cast<int>(Card));
            if (std::find(Lines.begin(), Lines.end(), Label) == Lines.end()) Lines.emplace_back(Label);
        }
        const auto From = std::lower_bound(Graph.Kills.begin(), Graph.Kills.end(), At - 30'000);
        const auto To = std::upper_bound(Graph.Kills.begin(), Graph.Kills.end(), At + 30'000);
        Lines.push_back(std::to_wstring(To - From) + L" kills in this minute");
        for (const Pull& P : Graph.Pulls) {
            if (At + Slack < P.From || At - Slack > P.To) continue;
            Lines.push_back(L"Pull: " + std::to_wstring(P.Mobs) + L" mobs in " + Duration(std::max<int64_t>(1'000, P.To - P.From)) + L" (from "
                            + Duration(P.From) + L")");
            break;
        }
        for (const int64_t Death : Graph.Deaths) {
            if (std::llabs(Death - At) <= Slack) {
                Lines.push_back(L"Died at " + Duration(Death));
                break;
            }
        }
        return Lines;
    }

    void RefreshSkills(const ExpRecord& R) {
        if (SkillsSession != R.Start || (Opened < 0 && SkillsDuration != R.ActiveMs)) {
            SkillsSession = R.Start;
            SkillsDuration = R.ActiveMs;
            ExpSkills.clear();
            ExpLoadouts.clear();
            if (Opened < 0 && ExpLog) ExpLog.flush();
            if (!R.Log.empty()) for (const auto& H : RaidHistory::ReadHits(ExpLogDir() / R.Log, true, &ExpLoadouts, R.Character)) {
                if (H.player != R.Character && !R.DamageBy.contains(H.player)) continue;
                auto& S = ExpSkills[{H.player, SkillKey(H.skill, H.effect, H.procCard)}];
                ++S.hits;
                if (H.mode == 3 || H.mode == 6) ++S.crits;
                if (H.mode == 1 || H.mode == 4 || H.mode == 7) ++S.misses;
                else S.damage += std::max(0, H.damage);
            }
        }
        SkillGrid.SetActive(true);
        SkillGrid.SetColumns({{L"Skill", 155, 1, 20}, {L"Damage", 64, 2}, {L"Share", 44, 2},
            {L"Hits", 40, 2}, {L"Avg hit", 56, 2}, {L"Crit %", 44, 2}, {L"Miss", 0, 2}}, 1);
        std::vector<std::pair<int, ExpSkillDamage>> Rows;
        int64_t Total = 0;
        for (const auto& [Key, S] : ExpSkills) if (Key.first == SkillPlayer) {
            Rows.emplace_back(Key.second, S);
            Total += S.damage;
        }
        const auto Player = R.DamageBy.find(SkillPlayer);
        const auto Name = Player == R.DamageBy.end() || Player->second.first.empty()
            ? L"#" + std::to_wstring(SkillPlayer) : Player->second.first;
        SetText(HeaderCard.Line3, Name + L" \u00b7 " + Compact(Player == R.DamageBy.end() ? Total : Player->second.second)
            + L" damage", Gold, FullWidth - 56 - 210);
        const auto Gear = ExpLoadouts.find(SkillPlayer);
        RaidHistory::ShowExpLoadout(SkillPlayer, Name, Gear != ExpLoadouts.end() ? Gear->second : RaidHistory::LoggedLoadout{});
        std::stable_sort(Rows.begin(), Rows.end(), [](const auto& A, const auto& B) { return A.second.damage > B.second.damage; });
        Records::SortRows(Rows, SkillGrid, [](const auto& Row, int Column) {
            const auto& S = Row.second;
            switch (Column) {
                case 0: return SortKey::Of(SkillLabel(Row.first));
                case 1: case 2: return SortKey::Of(static_cast<double>(S.damage));
                case 3: return SortKey::Of(static_cast<double>(S.hits));
                case 4: return S.hits > S.misses ? SortKey::Of(static_cast<double>(S.damage) / (S.hits - S.misses)) : SortKey::Missing();
                case 5: return SortKey::Of(S.hits ? static_cast<double>(S.crits) / S.hits : 0);
                default: return SortKey::Of(static_cast<double>(S.misses));
            }
        });
        const int PerPage = SkillGrid.Rows(), Count = static_cast<int>(Rows.size());
        const int PageCount = std::max(1, (Count + PerPage - 1) / PerPage);
        PageIndex = std::clamp(PageIndex, 0, PageCount - 1);
        SkillGrid.ClearRows();
        for (auto* Icon : SkillIcons) Show(Icon, false);
        if (Rows.empty()) SkillGrid.Set(0, 0, L"No logged hits", Hint);
        for (int Slot = 0; Slot < PerPage && PageIndex * PerPage + Slot < Count; ++Slot) {
            const auto& [Skill, S] = Rows[PageIndex * PerPage + Slot];
            WidgetKit::SetItemIcon(SkillIcons[Slot], SkillIcon(Skill));
            Show(SkillIcons[Slot], SkillIcon(Skill) >= 0);
            SkillGrid.Set(Slot, 0, SkillLabel(Skill));
            SkillGrid.Set(Slot, 1, Compact(S.damage));
            SkillGrid.Set(Slot, 2, Percent(S.damage, Total));
            SkillGrid.Set(Slot, 3, std::to_wstring(S.hits));
            SkillGrid.Set(Slot, 4, S.hits > S.misses ? Compact(S.damage / (S.hits - S.misses)) : L"-");
            SkillGrid.Set(Slot, 5, Percent(S.crits, S.hits));
            SkillGrid.Set(Slot, 6, std::to_wstring(S.misses));
        }
        Pages.Update(PageIndex, PageCount, PerPage, Count);
    }

    void RefreshDetails(const ExpRecord& Live) {
        const ExpRecord* Found = SessionAt(Opened, Live);
        if (!Found) {
            Go(ExpView::List);
            return;
        }
        const ExpRecord& R = *Found;
        FillCard(HeaderCard, R, Opened < 0, Opened);
        std::wstring Sps;
        for (const int Morph : R.Morphs) Sps += (Sps.empty() ? L"" : L", ") + SpName(Morph);
        SetText(HeaderCard.Line3, L"SP: " + (Sps.empty() ? std::wstring(L"-") : Sps) + L" · gold " + Compact(R.Gold) + L" · died "
                                  + std::to_wstring(R.Deaths) + L"x", Hint, FullWidth - 56 - 210);
        SetText(HeaderCard.When, Opened < 0 ? Ago(R.Start) : WhenWithYear(R.Start), Hint, 110);

        if (Detail == DetailView::Skills) {
            RefreshSkills(R);
            return;
        }
        if (Detail == DetailView::Timeline) {
            RefreshTimeline(R);
            Pages.Update(0, 1);
            return;
        }
        RefreshDamage(R);
        const UnitValueFn Price = MarketPrice();
        const bool ShowPicked = ShownKind == ItemKind::Picked;
        WidgetKit::SetTabActive(PickedButton, ShowPicked);
        WidgetKit::SetTabActive(UsedButton, !ShowPicked);
        if (ShowPicked) {
            std::vector<std::pair<int, int64_t>> Picked;
            if (R.Gold) Picked.emplace_back(GoldVnum, R.Gold);
            Picked.insert(Picked.end(), R.Picked.begin(), R.Picked.end());
            FillItems(Picked, R.Gold > 0, L"Nothing picked up.", Price);
        } else {
            FillItems({R.Used.begin(), R.Used.end()}, false, L"Nothing used.", Price);
        }
        RefreshKillMap(R);
        RefreshWorth(R, Price);
        Pages.Update(0, 1);
    }

    void RefreshPage() {
        const ExpRecord Live = Snapshot();
        if (PickerFrom != Sessions.size()) FillMapPicker();
        if (View == ExpView::Details) {
            RefreshDetails(Live);
            return;
        }
        RefreshSide(Live);
        if (View == ExpView::Stats) RefreshStats();
        else RefreshList(Live);
    }

    void CloseMenu() {
        if (Menu) Menu->isVisible = false;
        MenuSession = -2;
        ConfirmDelete = false;
    }

    void OpenDetails(const int Index) {
        Opened = Index;
        MapIndex = 0;
        Items.Scroll = 0;
        ShownKind = ItemKind::Picked;
        Detail = DetailView::Overview;
        Go(ExpView::Details);
    }

    void __cdecl OnFixMap(void*, const int Index) {
        if (MapFix) Show(MapFix->Widget(), false);
        if (Index < 0 || Index >= static_cast<int>(MapFixItems.size())) return;
        const std::wstring& Map = MapFixItems[Index];
        if (MapFixSession == -1 && HasCurrent) {
            Current.Maps = {Map};
        } else if (MapFixSession >= 0 && MapFixSession < static_cast<int>(Sessions.size())) {
            Sessions[MapFixSession].Maps = {Map};
            SaveAll();
        } else {
            return;
        }
        MapFixSession = -2;
        PickerFrom = static_cast<size_t>(-1);
        Revision++;
        Dirty = true;
    }

    void OpenMapFix(const int Index, const int16_t X, const int16_t Y) {
        if (!MapFix || !PageWidget) return;
        std::vector<std::wstring> Maps;
        for (const ExpRecord& R : Sessions) {
            for (const std::wstring& Map : R.Maps) NoteMap(Maps, Map);
        }
        if (HasCurrent) {
            for (const std::wstring& Map : Current.Maps) NoteMap(Maps, Map);
        }
        NoteMap(Maps, CurrentMap);
        std::sort(Maps.begin(), Maps.end(), [](const std::wstring& A, const std::wstring& B) { return lstrcmpiW(A.c_str(), B.c_str()) < 0; });
        MapFixItems = Maps;
        MapFixSession = Index;
        MapFix->SetOpen(false);
        MapFix->SetItems(std::move(Maps));
        MapFix->SetSelected(-1);
        TLBSWidget* Root = MapFix->Widget();
        const int16_t PageWidth = static_cast<int16_t>(PageWidget->rect.right - PageWidget->rect.left);
        Root->rect.left = std::min<int16_t>(X, static_cast<int16_t>(PageWidth - 240));
        Root->rect.top = Y;
        Show(Root, true);
        MapFix->SetOpen(true);
    }

    void __cdecl OnMenu(void* Argument) {
        const int Item = static_cast<int>(reinterpret_cast<intptr_t>(Argument));
        const int Index = MenuSession;
        if (Item == MenuOpen) {
            CloseMenu();
            OpenDetails(Index);
        } else if (Item == MenuMap) {
            const int16_t X = Menu ? Menu->rect.left : 0;
            const int16_t Y = Menu ? Menu->rect.top : 0;
            CloseMenu();
            OpenMapFix(Index, X, Y);
        } else if (Item == MenuDelete) {
            if (!ConfirmDelete) {
                ConfirmDelete = true;
                if (MenuButtons[MenuDelete]) MenuButtons[MenuDelete]->SetCaption(L"Click again to delete");
                return;
            }
            CloseMenu();
            Remove(Index);
            Dirty = true;
        }
    }

    void OpenMenu(const int Index, const TickContext& Context) {
        if (!Menu || !PageWidget) return;
        int32_t X = 0, Y = 0;
        for (const TLBSWidget* At = PageWidget; At; At = At->parent) {
            X += At->rect.left;
            Y += At->rect.top;
        }
        const int Count = Index >= 0 ? MenuCount : MenuDelete;
        const auto Height = static_cast<int16_t>(Count * TEWButtonWidget::RowHeight);
        const auto MenuLeft = static_cast<int16_t>(std::min<int32_t>(Context.mouseX - X, PageWidget->rect.right - PageWidget->rect.left - MenuWidth));
        const auto MenuTop = static_cast<int16_t>(Context.mouseY - Y);
        Menu->rect = {MenuLeft, MenuTop, static_cast<int16_t>(MenuLeft + MenuWidth), static_cast<int16_t>(MenuTop + Height)};
        const wchar_t* Captions[MenuCount] = {L"Open details", L"Change map", L"Delete session"};
        for (int i = 0; i < MenuCount; i++) {
            if (!MenuButtons[i]) continue;
            MenuButtons[i]->SetCaption(Captions[i]);
            MenuButtons[i]->isVisible = i < Count;
        }
        MenuSession = Index;
        ConfirmDelete = false;
        Menu->isVisible = true;
        Menu->BubbleUp();
    }

    void BuildMenu(TLBSWidget* Page) {
        Menu = Widget::Create<TLBSWidget>(CachedHost);
        if (!Menu) return;
        Menu->isVisible = false;
        Attach(Page, Menu);
        for (int i = 0; i < MenuCount; i++) {
            TEWButtonWidget* Button = Widget::Create<TEWButtonWidget>(CachedHost);
            if (!Button) continue;
            Button->rect.left = 0;
            Button->rect.top = static_cast<int16_t>(i * TEWButtonWidget::RowHeight);
            Button->SetWidth(MenuWidth);
            WidgetKit::SetOnClick(Button, &OnMenu, reinterpret_cast<void*>(static_cast<intptr_t>(i)));
            Attach(Menu, Button);
            MenuButtons[i] = Button;
        }
    }

    int CardAt() {
        if (View != ExpView::List) return -1;
        for (int Slot = 0; Slot < CardCount; Slot++) {
            if (Cards[Slot].Box && Cards[Slot].Box->isVisible && Hovered(Cards[Slot].Hit)) return Slot;
        }
        return -1;
    }

    void __cdecl OnToggleWindow(void*) {
        if (!sessionTracker) return;
        const bool Shown = !(sessionTracker->isVisible || tempInvisible);
        tempInvisible = false;
        sessionTracker->isVisible = Shown;
        if (Shown) sessionTracker->BubbleUp();
    }

    void __cdecl OnStartPause(void*) {
        if (!sessionTracker) return;
        ToggleSessionImpl(toggleSessionButton);
        Revision++;
        Dirty = true;
    }

    void __cdecl OnStop(void*) {
        if (!sessionTracker) return;
        ResetSessionImpl(resetSessionButton);
        Dirty = true;
    }

    void __cdecl OnView(void* Argument) {
        Go(Argument ? ExpView::Stats : ExpView::List);
    }

    void __cdecl OnBack(void*) {
        if (Detail == DetailView::Skills) {
            Detail = DetailView::Overview;
            PageIndex = 0;
            ShowDetails(true);
            Dirty = true;
            return;
        }
        Go(ExpView::List);
    }

    void __cdecl OnDetailView(void* Argument) {
        const auto Wanted = static_cast<DetailView>(reinterpret_cast<intptr_t>(Argument));
        if (Wanted == Detail) return;
        Detail = Wanted;
        PageIndex = 0;
        ShowDetails(View == ExpView::Details);
        Dirty = true;
    }

    void __cdecl OnItemKind(void* Argument) {
        const ItemKind Wanted = Argument ? ItemKind::Used : ItemKind::Picked;
        if (Wanted == ShownKind) return;
        ShownKind = Wanted;
        Items.Scroll = 0;
        Dirty = true;
    }

    void __cdecl OnNextMap(void*) {
        MapIndex++;
        Dirty = true;
    }

    void __cdecl OnPickMap(void*, const int Index) {
        MapFilter = Index > 0 && Index < static_cast<int>(MapValues.size()) ? MapValues[Index] : L"";
        PageIndex = 0;
        Dirty = true;
    }
}

namespace ExpSession {
    bool Running() {
        return currentSessionState == RUNNING && HasCurrent;
    }

    void Startup(const ModHost* Host) {
        CachedHost = Host;
        Sessions.clear();
        for (const std::string& Line : ReadLines(HistoryFile())) {
            ExpRecord R;
            if (FromJson(Line, R)) {
                RecoverXpBoosts(R);
                Sessions.push_back(std::move(R));
            }
        }
        const auto Active = ReadLines(ActiveFile());
        if (!Active.empty() && FromJson(Active[0], Current)) {
            RecoverXpBoosts(Current);
            Current.XpBoostHistory = 1;
            HasCurrent = true;
            currentSessionState = PAUSED;
            savedSeconds = Current.ActiveMs / 1000;
            savedEXP = static_cast<float>(Current.LevelGained);
            savedAXP = static_cast<float>(Current.HeroGained);
        }
        localPlayerID = static_cast<int>(GameData::PlayerId());
        Packet::SubscribePacket(Host, &OnLevPacket);
        Packet::SubscribePacket(Host, &OnSuPacket);
        Packet::SubscribePacket(Host, &OnCInfoPacket);
        PackLeftoverLogs();
    }

    void Shutdown() {
        ExpLog.close();
        if (HasCurrent) {
            ExpRecord Saved = Snapshot();
            RecoverXpBoosts(Saved);
            WriteFile(ActiveFile(), ToJson(Saved));
        }
        ForgetPage();
        if (sessionTracker) {
            sessionTracker->parent->childrenList->remove(sessionTracker);
            DestroyWidgetTree(sessionTracker);
            sessionTracker = nullptr;
        }
        CachedHost = nullptr;
    }

    void OnMonsterHit(const std::vector<std::string>& T) {
        const auto Target = static_cast<long>(Num(T[4]));
        const int64_t MaxHp = Num(T[17]);
        if (MaxHp <= 0) return;
        const bool Alive = T[11] != "0";
        MonsterHits& M = Hits[Target];
        if (M.MaxHp != MaxHp) M = {MaxHp, MaxHp};
        const int64_t Damage = std::max<int64_t>(0, Num(T[13]));
        const int64_t Lost = Alive ? Damage : std::min(Damage, M.Hp);
        M.Hp = std::clamp<int64_t>(Num(T[16]), 0, MaxHp);
        const auto User = static_cast<long>(Num(T[2]));
        const bool Mine = T[1] == "1" ? User == localPlayerID : T[1] == "2" && MyMates.contains(User);
        if (Mine) M.Mine += Lost;
        if (Mine || (T[1] == "1" && PartyNames.contains(User))) M.Party = true;
        if (Alive) return;
        if (M.Party && currentSessionState == RUNNING && HasCurrent) {
            Current.PartyKills++;
            Current.KillTimes.push_back(ActiveNowMs());
            if (static_cast<double>(M.Mine) > FullXpShare * static_cast<double>(MaxHp)) Current.FullKills++;
            if (const auto At = MonsterAt.find(Target); At != MonsterAt.end() && CurrentMapId >= 0) {
                Current.Spots[{CurrentMapId, At->second.first, At->second.second}]++;
            }
            Revision++;
        }
        Hits.erase(Target);
        MonsterAt.erase(Target);
    }

    void OnRawPacket(const char* Packet, const bool IsSend) {
        if (!Packet) return;
        if (currentSessionState == RUNNING && HasCurrent) LogPacket(Packet, IsSend);
        const auto T = Split(Packet, ' ');
        if (T.empty()) return;
        const std::string& Header = T[0];
        const bool Running = currentSessionState == RUNNING && HasCurrent;
        const int64_t Now = NowMs();
        if (IsSend) {
            if (Header == "u_i" && T.size() >= 5) LastUse[static_cast<int>(Num(T[3]) * 1000 + Num(T[4]))] = Now;
            return;
        }
        if (Header == "vb" && T.size() >= 4 && (T[2] == "0" || T[2] == "1")) {
            NoteXpBoost(static_cast<int>(Num(T[1])), T[2] == "1" ? Num(T[3]) : 0, Running);
        } else if (Header == "bf" && Running) {
            NoteBuff(T);
        } else if (Header == "c_mode" && T.size() >= 4 && Num(T[2]) == localPlayerID) {
            SelfMorph = static_cast<int>(Num(T[3]));
            if (Running) {
                Note(Current.Morphs, SelfMorph);
                Revision++;
            }
        } else if (Header == "c_map" && T.size() >= 3) {
            CurrentMapId = static_cast<int>(Num(T[2]));
            Drops.clear();
            MonsterAt.clear();
            Hits.clear();
        } else if (Header == "su" && T.size() >= 18 && T[3] == "3") {
            OnMonsterHit(T);
        } else if (Header == "in" && T.size() >= 6 && T[1] == "3") {
            MonsterAt[static_cast<long>(Num(T[3]))] = {static_cast<int>(Num(T[4])), static_cast<int>(Num(T[5]))};
        } else if (Header == "mv" && T.size() >= 5 && T[1] == "3") {
            MonsterAt[static_cast<long>(Num(T[2]))] = {static_cast<int>(Num(T[3])), static_cast<int>(Num(T[4]))};
        } else if (Header == "out" && T.size() >= 3 && T[1] == "3") {
            MonsterAt.erase(static_cast<long>(Num(T[2])));
            Hits.erase(static_cast<long>(Num(T[2])));
        } else if (Header == "in" && T.size() >= 7 && T[1] == "9") {
            Drops[static_cast<long>(Num(T[3]))] = {static_cast<int>(Num(T[2])), Num(T[6])};
        } else if (Header == "drop" && T.size() >= 6) {
            Drops[static_cast<long>(Num(T[2]))] = {static_cast<int>(Num(T[1])), Num(T[5])};
            if (Running && T.size() >= 8) {
                const long Owner = static_cast<long>(Num(T[7]));
                if (Owner == localPlayerID || Owner <= 0) {
                    Current.Dropped[static_cast<int>(Num(T[1]))]++;
                    Revision++;
                }
            }
        } else if (Header == "throw" && T.size() >= 8) {
            Drops[static_cast<long>(Num(T[2]))] = {static_cast<int>(Num(T[1])), Num(T[7])};
        } else if (Header == "get" && T.size() >= 4 && (T[1] == "1" || T[1] == "2")) {
            const auto Found = Drops.find(static_cast<long>(Num(T[3])));
            if (Found == Drops.end()) return;
            const long Picker = static_cast<long>(Num(T[2]));
            const bool Mine = T[1] == "1" ? Picker == localPlayerID : MyMates.contains(Picker);
            if (Running && Mine) {
                if (Found->second.first == GoldVnum) Current.Gold += Found->second.second;
                else Current.Picked[Found->second.first] += Found->second.second;
                Revision++;
            }
            Drops.erase(Found);
        } else if ((Header == "ivn" || Header == "inv") && T.size() >= 3 && T[1] != "0") {
            const int Type = static_cast<int>(Num(T[1]));
            for (size_t i = 2; i < T.size(); i++) {
                const auto Parts = Split(T[i], '.');
                if (Parts.size() < 3) continue;
                const int Key = Type * 1000 + static_cast<int>(Num(Parts[0]));
                const int Vnum = static_cast<int>(Num(Parts[1]));
                const int64_t Amount = Num(Parts[2]);
                const auto Old = Bag.find(Key);
                if (Header == "ivn" && Running && Old != Bag.end()) {
                    const auto Use = LastUse.find(Key);
                    const bool JustUsed = Use != LastUse.end() && Now - Use->second < 3000;
                    if (Vnum == Old->second.first && Amount < Old->second.second) {
                        Current.Used[Vnum] += Old->second.second - Amount;
                        Revision++;
                    } else if (Vnum != Old->second.first && JustUsed) {
                        Current.Used[Old->second.first] += Old->second.second;
                        Revision++;
                    }
                } else if (Header == "ivn" && Running && Vnum > 0) {
                    const auto Use = LastUse.find(Key);
                    if (Use != LastUse.end() && Now - Use->second < 3000) {
                        Current.Used[Vnum]++;
                        Revision++;
                    }
                }
                if (Vnum > 0 && Amount > 0) Bag[Key] = {Vnum, Amount};
                else Bag.erase(Key);
            }
        } else if (Header == "pinit" && T.size() >= 2) {
            PartyNames.clear();
            MyMates.clear();
            for (size_t i = 2; i < T.size(); i++) {
                const auto Fields = Split(T[i], '|');
                if (Fields.size() < 5) continue;
                const long Id = static_cast<long>(Num(Fields[1]));
                if (Id == localPlayerID) continue;
                if (Fields[0] == "2") MyMates.insert(Id);
                else if (Fields[0] == "1") PartyNames[Id] = Wide(Fields[4]);
            }
            for (auto It = partyDamages.begin(); It != partyDamages.end();) {
                if (It->first != localPlayerID && !PartyNames.contains(It->first)) It = partyDamages.erase(It);
                else ++It;
            }
            for (const auto& [Id, Name] : PartyNames) {
                auto& Bar = partyDamages[static_cast<int>(Id)];
                Bar.playerName = Name;
            }
            UpdateDamageDisplay();
        }
    }

    WidgetKit::WindowRaiser WindowRaiser;

    void Tick(TLBSWidget* RootWidget, const TickContext tickContext) {
        WindowRaiser.Tick(sessionTracker, tickContext);
        if (tickContext.isPlayerLoaded) NoteMapSize(tickContext.mapId, tickContext.mapWidth, tickContext.mapHeight);
        if (const long Id = GameData::PlayerId()) localPlayerID = static_cast<int>(Id);
        if (const int64_t Now = NowMs(); tickContext.isPlayerLoaded && Now - LastMapRead > 500) {
            LastMapRead = Now;
            const std::wstring Map = MinimapMapName(RootWidget);
            if (!Map.empty() && Map != CurrentMap) {
                CurrentMap = Map;
                if (currentSessionState == RUNNING) {
                    NoteMap(Current.Maps, CurrentMap);
                    Revision++;
                }
            }
        }
        TakeSample();
        UpdateDisplay(RootWidget);
        if (!sessionTracker) return;
        if (!tickContext.isPlayerLoaded) {
            if (sessionTracker->isVisible) {
                sessionTracker->isVisible = false;
                tempInvisible = true;
            }
        } else if (tempInvisible) {
            tempInvisible = false;
            sessionTracker->isVisible = true;
        }
    }

    int16_t BuildPage(TLBSWidget* Page, const int16_t Width) {
        PageWidget = Page;
        MainWidth = static_cast<int16_t>(Width - MainX - 12);
        FullWidth = static_cast<int16_t>(Width - 2 * SideX);
        Side.clear();

        Heading = AddLabel(CachedHost, Page, MainX, Top + 4, MainWidth);
        const int16_t CardsBottom = Top + 26 + CardCount * CardHeight;
        for (int Slot = 0; Slot < CardCount; Slot++) {
            Cards[Slot] = BuildCard(MainX, static_cast<int16_t>(Top + 26 + Slot * CardHeight), MainWidth, true);
        }
        StatsGrid.Build(CachedHost, Page, MainX, Top + 26, MainWidth, StatsRows, RowHeight, 8);

        BackButton = AddButton(static_cast<int16_t>(SideX + FullWidth - 80), Top, 80, L"Back", &OnBack, 0);
        HeaderCard = BuildCard(SideX, Top + 30, FullWidth, false);
        OverviewButton = AddButton(SideX, Top, 90, L"Overview", &OnDetailView, 0);
        TimelineButton = AddButton(SideX + 96, Top, 90, L"Timeline", &OnDetailView, 1);
        const int16_t ContentY = Top + 30 + CardHeight + 6;
        SkillGrid.Build(CachedHost, Page, SideX, ContentY, FullWidth - RaidHistory::PlayerLoadoutWidth, 12, ListStep, 7);
        for (int i = 0; i < std::size(SkillIcons); ++i) {
            SkillIcons[i] = WidgetKit::CreateItemIcon(CachedHost, SideX + 2, SkillGrid.RowTop(i) + 1, 16, -1);
            Attach(Page, SkillIcons[i]);
        }
        RaidHistory::BuildExpLoadout(Page, SideX + FullWidth, ContentY, SkillGrid.Bottom());
        const auto MapX = static_cast<int16_t>(SideX + FullWidth - MapSize);
        const auto LeftWidth = static_cast<int16_t>(FullWidth - MapSize - 20);
        DamageTable.Build(CachedHost, Page, SideX, ContentY, LeftWidth, DamageRows, ListStep, 3);
        for (int i = 0; i < DamageRows; i++) {
            DamageBars[i] = AddBar(Page, SideX, static_cast<int16_t>(DamageTable.RowTop(i) + ListStep - 3), LeftWidth, 2, BarBlue, 0.0f);
        }
        const auto ListsY = static_cast<int16_t>(DamageTable.Bottom() + 8);
        ItemWidth = LeftWidth;
        PickedButton = AddButton(SideX, ListsY, 90, L"Picked up", &OnItemKind, 0);
        UsedButton = AddButton(SideX + 96, ListsY, 90, L"Used", &OnItemKind, 1);
        Items.Grid.Build(CachedHost, Page, SideX, static_cast<int16_t>(ListsY + 28), ItemWidth, ItemRows, ListStep, 3);
        for (TNTIconWidget*& Icon : Items.Icons) {
            Icon = WidgetKit::CreateItemIcon(CachedHost, 0, 0, IconSize, -1);
            Attach(Page, Icon);
        }
        MapCaption = AddLabel(CachedHost, Page, MapX, ContentY, static_cast<int16_t>(MapSize - 86));
        NextMapButton = Widget::Create<TEWButtonWidget>(CachedHost);
        if (NextMapButton) {
            NextMapButton->rect.left = static_cast<int16_t>(MapX + MapSize - 80);
            NextMapButton->rect.top = ContentY;
            NextMapButton->SetWidth(80);
            NextMapButton->SetCaption(L"Next map");
            WidgetKit::SetOnClick(NextMapButton, &OnNextMap, nullptr);
            Attach(Page, NextMapButton);
        }
        MapLeft = MapX;
        MapTop = static_cast<int16_t>(ContentY + 20);
        MapBackground = AddRect(CachedHost, Page, MapX, MapTop, MapSize, MapSize, MapBack);
        MapImage = AddRect(CachedHost, Page, MapX, MapTop, MapSize, MapSize, Color(255, 255, 255, 255));
        if (MapImage) {
            delete[] MapImage->imageData.atlasFrames;
            MapImage->imageData.imageName = 0;
            MapImage->imageData.imageWidth = MinimapImageSize;
            MapImage->imageData.imageHeight = MinimapImageSize;
            MapImage->imageData.frameCount = 1;
            MapImage->imageData.atlasFrames = new AtlasFrame[1]{{0, 0, MinimapImageSize, MinimapImageSize}};
            Show(MapImage, false);
        }
        HeatImage = AddRect(CachedHost, Page, MapX, MapTop, MapSize, MapSize, HeatTint());
        if (HeatImage) {
            delete[] HeatImage->imageData.atlasFrames;
            HeatImage->imageData.imageName = HeatTexture();
            HeatImage->imageData.imageWidth = HeatPixels;
            HeatImage->imageData.imageHeight = HeatPixels;
            HeatImage->imageData.frameCount = 1;
            HeatImage->imageData.atlasFrames = new AtlasFrame[1]{{0, 0, HeatPixels, HeatPixels}};
            Show(HeatImage, false);
        }
        HeatKey.clear();
        const auto SliderY = static_cast<int16_t>(MapTop + MapSize + 8);
        HeatLabel = AddLabel(CachedHost, Page, MapX, SliderY, 64);
        SetText(HeatLabel, L"Heat map", Hint, 64);
        WidgetKit::Slider::Desc HeatDesc;
        HeatDesc.X = static_cast<int16_t>(MapX + 64);
        HeatDesc.Y = SliderY;
        HeatDesc.Width = MapSize - 64 - 6 - 34;
        HeatDesc.Min = 10;
        HeatDesc.Max = 100;
        HeatDesc.Step = 5;
        HeatDesc.Value = &HeatOpacity;
        HeatDesc.ValueWidth = 34;
        HeatDesc.Suffix = L"%";
        HeatDesc.OnChange = &OnHeatOpacity;
        HeatSlider = WidgetKit::Slider::Create(CachedHost, HeatDesc);
        if (HeatSlider) Attach(Page, HeatSlider->Widget());
        for (int Line = 0; Line < WorthLineCount; Line++) {
            WorthLines[Line] = AddLabel(CachedHost, Page, MapX, static_cast<int16_t>(SliderY + 26 + Line * 16), MapSize);
        }
        LoadHeatOpacity();

        GraphLeft = static_cast<int16_t>(SideX + AxisWidth);
        GraphTop = ContentY;
        GraphWidth = static_cast<int16_t>(std::min<int>(FullWidth - AxisWidth, GraphTextureWidth));
        GraphImage = AddRect(CachedHost, Page, GraphLeft, GraphTop, GraphWidth, GraphHeight, Color(255, 255, 255, 255));
        if (GraphImage) {
            delete[] GraphImage->imageData.atlasFrames;
            GraphImage->imageData.imageName = GraphTexture();
            GraphImage->imageData.imageWidth = GraphTextureWidth;
            GraphImage->imageData.imageHeight = GraphTextureHeight;
            GraphImage->imageData.frameCount = 1;
            GraphImage->imageData.atlasFrames = new AtlasFrame[1]{{0, 0, GraphWidth, GraphHeight}};
        }
        GraphHit = AddHitArea(CachedHost, Page, GraphLeft, GraphTop, GraphWidth, GraphHeight);
        GraphKey.clear();
        const int16_t MarkY[3] = {static_cast<int16_t>(GraphTop - 1), static_cast<int16_t>(GraphTop + RateHeight / 2 - 8),
                                  static_cast<int16_t>(GraphTop + RateHeight - 16)};
        for (int i = 0; i < 3; i++) RateMarks[i] = AddLabel(CachedHost, Page, SideX, MarkY[i], AxisWidth - 6, 2);
        BandName = AddLabel(CachedHost, Page, SideX, static_cast<int16_t>(GraphTop + RateHeight + BandGap + BandHeight / 2 - 8), AxisWidth - 6, 2);
        const auto TimeY = static_cast<int16_t>(GraphTop + GraphHeight + 2);
        for (int i = 0; i < TimeMarks; i++) {
            const int X = GraphLeft + (GraphWidth - 1) * i / (TimeMarks - 1);
            const bool Last = i == TimeMarks - 1;
            TimeLabels[i] = AddLabel(CachedHost, Page, static_cast<int16_t>(Last ? X - 60 : (i ? X - 20 : X)), TimeY, 60, Last ? 2 : 1);
        }
        const auto SummaryY = static_cast<int16_t>(TimeY + 22);
        for (int i = 0; i < SummaryRows; i++) {
            SummaryLeft[i] = AddLabel(CachedHost, Page, SideX, static_cast<int16_t>(SummaryY + i * 16), static_cast<int16_t>(FullWidth / 2 - 8));
            SummaryRight[i] = AddLabel(CachedHost, Page, static_cast<int16_t>(SideX + FullWidth / 2 + 8), static_cast<int16_t>(SummaryY + i * 16),
                                       static_cast<int16_t>(FullWidth / 2 - 8));
        }
        HideTimeline();
        Show(GraphHit, false);
        const auto Bottom = static_cast<int16_t>(std::max<int>({ListBottom, CardsBottom, StatsGrid.Bottom(), SkillGrid.Bottom(), ContentY + 267, Items.Grid.Bottom(), SliderY + 26 + 3 * 16}));
        Pages.Build(CachedHost, Page, static_cast<int16_t>(MainX + MainWidth / 2), static_cast<int16_t>(Bottom + 6));

        Side.push_back(AddRect(CachedHost, Page, static_cast<int16_t>(SideX + SideWidth + 6), Top, 1,
                               static_cast<int16_t>(std::max<int>(SideRuleHeight, Bottom + 20) - Top), RuleColor));
        int16_t Y = Top;
        auto AddSideLine = [&](const SideLine Line) {
            SideLines[Line] = AddLabel(CachedHost, Page, SideX, Y, SideWidth);
            Side.push_back(SideLines[Line]);
            Y += 16;
        };
        for (int Line = SessionTitle; Line <= SessionGold; Line++) AddSideLine(static_cast<SideLine>(Line));
        Y += 4;
        StartButton = AddButton(SideX, Y, 77, L"Start", &OnStartPause, 0);
        StopButton = AddButton(SideX + 83, Y, 77, L"Stop", &OnStop, 0);
        Y += 30;
        ToggleButton = AddButton(SideX, Y, SideWidth, L"Show / hide window", &OnToggleWindow, 0);
        Y += 32;
        Side.insert(Side.end(), {StartButton.Button, StopButton.Button, ToggleButton.Button});
        Side.push_back(AddRect(CachedHost, Page, SideX, Y, SideWidth, 1, RuleColor));
        Y += 8;
        for (int Line = TodayTitle; Line <= BestLine; Line++) {
            if (Line == WeekTitle || Line == BestLine) Y += 4;
            AddSideLine(static_cast<SideLine>(Line));
        }
        Y += 8;
        TEWLabel* MapName = AddLabel(CachedHost, Page, SideX, Y, SideWidth);
        SetText(MapName, L"Map", Hint, SideWidth);
        Side.push_back(MapName);
        const int16_t PickerY = static_cast<int16_t>(Y + 16);
        Y += 44;
        ListButton = AddButton(SideX, Y, 77, L"Sessions", &OnView, 0);
        StatsButton = AddButton(SideX + 83, Y, 77, L"By map", &OnView, 1);
        Side.insert(Side.end(), {ListButton.Button, StatsButton.Button});
        if (TLBSWidget* SayBox = WidgetKit::CreateLabeledCheckbox(CachedHost, SideX, std::max<int16_t>(SideLastY, static_cast<int16_t>(Y + 30)), L"Post sessions to chat",
                                                                  SideWidth - 19, Light::SayFlag(Light::Line::Exp), &OnSayChanged, nullptr)) {
            Attach(Page, SayBox);
            Side.push_back(SayBox);
        }

        WidgetKit::Dropdown::Desc Desc;
        Desc.X = SideX;
        Desc.Y = PickerY;
        Desc.Width = SideWidth - 17;
        Desc.Placeholder = L"All maps";
        Desc.OnPick = &OnPickMap;
        MapPicker = WidgetKit::Dropdown::Create(CachedHost, Desc);
        if (MapPicker) Attach(Page, MapPicker->Widget());

        WidgetKit::Dropdown::Desc FixDesc;
        FixDesc.Width = 210;
        FixDesc.Placeholder = L"Pick this session's map";
        FixDesc.OnPick = &OnFixMap;
        MapFix = WidgetKit::Dropdown::Create(CachedHost, FixDesc);
        if (MapFix) {
            Attach(Page, MapFix->Widget());
            Show(MapFix->Widget(), false);
        }

        BuildMenu(Page);
        View = ExpView::List;
        PickerFrom = static_cast<size_t>(-1);
        ShowControls();
        Dirty = true;
        return static_cast<int16_t>(std::max<int>({PageHeight, Bottom + 30, Y + 30 + 16 + 10}));
    }

    void ForgetPage() {
        PageWidget = nullptr;
        Heading = nullptr;
        for (auto& Line : SideLines) Line = nullptr;
        for (auto& C : Cards) C = {};
        HeaderCard = {};
        for (auto& Bar : DamageBars) Bar = nullptr;
        for (auto& Icon : Items.Icons) Icon = nullptr;
        Items.Grid.Forget();
        PickedButton = UsedButton = {};
        OverviewButton = TimelineButton = {};
        RaidHistory::ForgetExpLoadout();
        for (auto*& Icon : SkillIcons) Icon = nullptr;
        SkillGrid.Forget();
        GraphImage = nullptr;
        GraphHit = nullptr;
        GraphKey.clear();
        Graph = {};
        for (auto& Label : RateMarks) Label = nullptr;
        BandName = nullptr;
        for (auto& Label : TimeLabels) Label = nullptr;
        for (auto& Label : SummaryLeft) Label = nullptr;
        for (auto& Label : SummaryRight) Label = nullptr;
        HeatImage = nullptr;
        HeatKey.clear();
        delete HeatSlider;
        HeatSlider = nullptr;
        HeatLabel = nullptr;
        for (auto& Line : WorthLines) Line = nullptr;
        MapBackground = nullptr;
        MapImage = nullptr;
        MapCaption = nullptr;
        NextMapButton = nullptr;
        Menu = nullptr;
        for (auto& Button : MenuButtons) Button = nullptr;
        MenuSession = -2;
        DamageTable.Forget();
        StatsGrid.Forget();
        Pages.Forget();
        StartButton = StopButton = ToggleButton = ListButton = StatsButton = BackButton = {};
        MapPicker = nullptr;
        MapFix = nullptr;
        MapFixSession = -2;
        Side.clear();
        if (HintShown) GameHint::Hide();
        HintShown = false;
    }

    void ResetView() {
        CloseMenu();
        if (View == ExpView::Details) Go(ExpView::List);
    }

    long ShownCharacter = 0;

    void TickPage(TLBSWidget* Root, const TickContext& Context) {
        if (!PageWidget) return;
        ClaimSessions();
        if (localPlayerID != ShownCharacter) {
            ShownCharacter = localPlayerID;
            LoadHeatOpacity();
            PickerFrom = static_cast<size_t>(-1);
            if (View == ExpView::Details) Go(ExpView::List);
            Dirty = true;
        }
        if (MapPicker) MapPicker->Tick(Context);
        if (MapFix) MapFix->Tick(Context);
        const bool FixOpen = MapFix && MapFix->IsOpen();
        if (MapFix && !FixOpen) Show(MapFix->Widget(), false);
        if (FixOpen && (View != ExpView::List || (GetAsyncKeyState(VK_ESCAPE) & 0x8000))) MapFix->SetOpen(false);
        if (HeatSlider) HeatSlider->Tick(Context);
        const bool PickerOpen = (MapPicker && MapPicker->IsOpen()) || FixOpen;
        const int Hover = PickerOpen ? -1 : CardAt();
        if (Context.mouseWheel != 0 && !PickerOpen) {
            const int Step = Context.mouseWheel > 0 ? -1 : 1;
            if (View == ExpView::Details) {
                if (Items.Grid.Contains(Context)) {
                    Items.Scroll += Step * 3;
                    Dirty = true;
                }
            } else if (View == ExpView::List ? Hover >= 0 : StatsGrid.Contains(Context)) {
                PageIndex += Step;
                Dirty = true;
            }
        }

        std::vector<std::wstring> HintLines;
        uint32_t HintTitle = 0xFFFFFFFF;
        const int DamageRow = !PickerOpen && View == ExpView::Details && Detail == DetailView::Overview
            ? DamageTable.RowAt(Context) : -1;
        const long DamagePlayer = DamageRow >= 0 && DamageRow < DamageRows ? DamagePlayers[DamageRow] : 0;
        if (DamagePlayer) HintLines = {L"Click to see details"};
        if (!PickerOpen && View == ExpView::Details && Detail == DetailView::Skills) {
            const auto Gear = ExpLoadouts.find(SkillPlayer);
            if (Gear != ExpLoadouts.end()) HintLines = RaidHistory::ExpLoadoutHint(Gear->second, HintTitle);
        }
        const Card* HoverCard = Hover >= 0 ? &Cards[Hover] : View == ExpView::Details ? &HeaderCard : nullptr;
        if (!PickerOpen && HoverCard) {
            for (size_t i = 0; i < XpBoostCards.size(); i++) {
                const auto* Icon = HoverCard->XpIcons[i];
                if (Icon && Icon->isVisible && Over(Icon, XpBoostIconSize, XpBoostIconSize, Context)) {
                    HintLines = {XpBoostLabel(XpBoostCards[i])};
                    break;
                }
            }
        }
        if (HintLines.empty() && Hover >= 0 && Cards[Hover].When && Over(Cards[Hover].When, 110, 16, Context)) {
            const ExpRecord Snap = Snapshot();
            if (const ExpRecord* R = SessionAt(RowTargets[Hover], Snap)) HintLines = {WhenWithYear(R->Start)};
        } else if (HintLines.empty() && View == ExpView::Details && Detail == DetailView::Timeline && Hovered(GraphHit)) {
            HintLines = TimelineHint(Context.mouseX);
        }
        if (!HintLines.empty() && GameHint::Create(CachedHost, Root)) {
            GameHint::Show(HintLines, Context.mouseX, Context.mouseY, HintTitle);
            HintShown = true;
        } else if (HintShown) {
            GameHint::Hide();
            HintShown = false;
        }

        const bool MenuShown = Menu && Menu->isVisible;
        bool OverMenu = false;
        for (const TEWButtonWidget* Button : MenuButtons) {
            if (MenuShown && Button && Button->isVisible && Button->hovered) OverMenu = true;
        }
        if (MenuShown && (View != ExpView::List || (GetAsyncKeyState(VK_ESCAPE) & 0x8000))) CloseMenu();
        if (RightClick.Pressed() && !PickerOpen) {
            if (Hover >= 0 && RowTargets[Hover] != -2) OpenMenu(RowTargets[Hover], Context);
            else CloseMenu();
        }
        const bool Pressed = Click.Pressed();
        if (FixOpen && Pressed && !MapFix->Contains(Context.mouseX, Context.mouseY)) MapFix->SetOpen(false);
        if (MenuShown) {
            if (Pressed && !OverMenu) CloseMenu();
        } else if (Pressed && !PickerOpen) {
            if (const int Step = Pages.Clicked(Context)) {
                PageIndex += Step;
                Dirty = true;
            } else if (StatsGrid.HeaderClicked() || SkillGrid.HeaderClicked()) {
                PageIndex = 0;
                Dirty = true;
            } else if (DamageTable.HeaderClicked() || Items.Grid.HeaderClicked()) {
                Items.Scroll = 0;
                Dirty = true;
            } else if (DamagePlayer) {
                SkillPlayer = DamagePlayer;
                Detail = DetailView::Skills;
                PageIndex = 0;
                ShowDetails(true);
                Dirty = true;
            } else if (Hover >= 0 && RowTargets[Hover] != -2) {
                OpenDetails(RowTargets[Hover]);
            }
        }

        const int64_t Now = NowMs();
        const bool Live = currentSessionState == RUNNING && Now - LastLiveRefresh > 1000;
        if (!Dirty && Revision == ShownRevision && !Live) return;
        if (Live) LastLiveRefresh = Now;
        Dirty = false;
        ShownRevision = Revision;
        RefreshPage();
    }
}

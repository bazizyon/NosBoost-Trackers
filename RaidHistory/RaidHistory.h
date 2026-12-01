#pragma once
#include "ModContract.h"
#include <filesystem>
#include <string>
#include <vector>
#include <cstdint>
#include <map>

namespace RaidHistory {
    struct LoggedHit {
        int64_t at;
        long player, target;
        int skill, effect, damage, mode;
        int enhanced;
        int targetVnum = 0;
        int procCard = 0;
        bool bossBar = false;
        bool playerEffectsKnown = false, targetEffectsKnown = false;
        std::vector<int> playerEffects, targetEffects;
    };
    struct LoggedGear {
        int Vnum = -1, Rare = 0, Upgrade = -1;
    };
    struct LoggedLoadout {
        std::string spawn;
        std::map<int, LoggedGear> equipment;
        int playerClass = -1, level = 0, heroLevel = 0;
        int morph = -1;
    };
    inline constexpr int16_t PlayerLoadoutWidth = 306;
    std::vector<LoggedHit> ReadHits(const std::filesystem::path& File, bool Exp,
                                   std::map<long, LoggedLoadout>* Loadouts = nullptr, long Self = 0);
    void BuildExpLoadout(TLBSWidget* Page, int Right, int Top, int Bottom);
    void ShowExpLoadout(long Player, const std::wstring& Name, const LoggedLoadout& Gear);
    void HideExpLoadout();
    void ForgetExpLoadout();
    std::vector<std::wstring> ExpLoadoutHint(const LoggedLoadout& Gear, uint32_t& TitleColor);
    void Startup(const ModHost* Host);
    void Shutdown();
    void OnRawPacket(const char* Packet, bool IsSend);

    int16_t BuildPage(TLBSWidget* Page, int16_t Width);
    void ForgetPage();
    void TickPage(TLBSWidget* Root, const TickContext& Context);
    void ResetView();
    void TickRewardBar(TLBSWidget* Root, bool Enabled);
    void HideRewardBar(bool Destroy);

    bool LogWorthKeeping(const std::string& Text);
    void PackLog(const std::filesystem::path& File);
    std::string ReadPacketLog(const std::filesystem::path& File);
}

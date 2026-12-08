#define NOMINMAX
#include "TNTHintWidget.h"
#include "TNTCharacterInventoryInfoWidget.h"
#include "TNTItemList.h"
#include "TNTCItemDataList.h"
#include "TNTCSkillDataList.h"
#include "TNTMapIDDataList.h"
#include "TSceneManager.h"
#include "TMapObjBase.h"
#include <windows.h>

#include "ModContract.h"
#include "ModPinsClient.h"
#include "ChatClient.h"
#include "Features.h"
#include "RaidHistory.h"
#include "TLBSWidget.h"
#include "TEWLabel.h"
#include "TEWEditWidget.h"
#include "TEWGuageWidget.h"
#include "TEWCustomPanelWidget.h"
#include "TEWGraphicButtonWidget.h"
#include "TNTIconWidget.h"

#include <filesystem>
#include <iterator>

namespace {
    constexpr ModClassRequirement Requirements[] = {
        {TLBSWidget::ClassName, TLBSWidget::Version, TLBSWidget::ExpectedSize},
        {TEWCustomPanelWidget::ClassName, TEWCustomPanelWidget::Version, TEWCustomPanelWidget::ExpectedSize},
        {TEWGraphicButtonWidget::ClassName, TEWGraphicButtonWidget::Version, TEWGraphicButtonWidget::ExpectedSize},
        {TEWGuageWidget::ClassName, TEWGuageWidget::Version, TEWGuageWidget::ExpectedSize},
        {TEWControlWidget::ClassName, TEWControlWidget::Version, TEWControlWidget::ExpectedSize},
        {TEWLabel::ClassName, TEWLabel::Version, TEWLabel::ExpectedSize},
        {TNTIconWidget::ClassName, TNTIconWidget::Version, TNTIconWidget::ExpectedSize},
        {TEWEditWidget::ClassName, TEWEditWidget::Version, TEWEditWidget::ExpectedSize},
        {TNTHintWidget::ClassName, TNTHintWidget::Version, TNTHintWidget::ExpectedSize},
        {TNTCharacterInventoryInfoWidget::ClassName, TNTCharacterInventoryInfoWidget::Version, TNTCharacterInventoryInfoWidget::ExpectedSize},
        {TNTItemList::ClassName, TNTItemList::Version, TNTItemList::ExpectedSize},
        {TNTCItemDataList::ClassName, TNTCItemDataList::Version, TNTCItemDataList::ExpectedSize},
        {TNTCSkillDataList::ClassName, TNTCSkillDataList::Version, TNTCSkillDataList::ExpectedSize},
        {TNTMapIDDataList::ClassName, TNTMapIDDataList::Version, TNTMapIDDataList::ExpectedSize},
        {TSceneManager::ClassName, TSceneManager::Version, TSceneManager::ExpectedSize},
        {TMapObjBase::ClassName, TMapObjBase::Version, TMapObjBase::ExpectedSize},
    };

    const ModHost* ActiveHost = nullptr;

    void MoveOldFiles() {
        wchar_t Exe[MAX_PATH]{};
        GetModuleFileNameW(nullptr, Exe, MAX_PATH);
        const auto Mods = std::filesystem::path(Exe).parent_path() / L"mods";
        std::error_code Error;
        std::filesystem::create_directories(Mods / L"Trackers", Error);
        if (std::filesystem::exists(Mods / L"DpsMeter.ini", Error) && !std::filesystem::exists(Mods / L"Trackers" / L"DpsMeter.ini", Error)) {
            std::filesystem::rename(Mods / L"DpsMeter.ini", Mods / L"Trackers" / L"DpsMeter.ini", Error);
        }
    }

    void OnRawPacket(const char* Packet, const bool IsSend) {
        RaidHistory::OnRawPacket(Packet, IsSend);
        ExpSession::OnRawPacket(Packet, IsSend);
        Sales::OnRawPacket(Packet, IsSend);
        Speakers::OnRawPacket(Packet, IsSend);
        Misc::OnRawPacket(Packet, IsSend);
    }

    constexpr ULONGLONG BlinkMs = 500;
    uint32_t BlinkRgb = 0;
    const char* BlinkText = nullptr;
    ULONGLONG BlinkAt = 0;

    void TickLight() {
        const ULONGLONG Since = GetTickCount64() - BlinkAt;
        if (BlinkAt && Since < BlinkMs) {
            Pins::SetLight(BlinkRgb, static_cast<uint8_t>(255 * (BlinkMs - Since) / BlinkMs), BlinkText);
        } else if (ExpSession::Running()) {
            Pins::SetLight(Pins::Green, 180, "EXP session running");
        } else {
            Pins::SetLight(0, 0);
        }
    }
}

namespace Light {
    void Recorded(const uint32_t Rgb, const char* Text) {
        BlinkRgb = Rgb;
        BlinkText = Text;
        BlinkAt = GetTickCount64();
    }

    namespace {
        constexpr const char* SayKeys[] = {"Raids", "ExpSessions", "Sales"};
        bool SayOn[] = {true, true, false};
        std::string SayLoadedFor = "\x01";

        std::string SayPath() {
            char Exe[MAX_PATH];
            GetModuleFileNameA(nullptr, Exe, MAX_PATH);
            std::string Mods(Exe);
            Mods = Mods.substr(0, Mods.find_last_of("\\/") + 1) + "mods\\Trackers\\";
            const char* Account = ActiveHost && ActiveHost->AccountName ? ActiveHost->AccountName() : "";
            if (!*Account) return Mods + "Chat.ini";
            CreateDirectoryA(Mods.c_str(), nullptr);
            CreateDirectoryA((Mods + "accounts").c_str(), nullptr);
            CreateDirectoryA((Mods + "accounts\\" + Account).c_str(), nullptr);
            return Mods + "accounts\\" + Account + "\\Chat.ini";
        }

        void LoadSayFlags() {
            const std::string Account = ActiveHost && ActiveHost->AccountName ? ActiveHost->AccountName() : "";
            if (Account == SayLoadedFor) return;
            SayLoadedFor = Account;
            const std::string Path = SayPath();
            for (size_t i = 0; i < std::size(SayKeys); i++) {
                SayOn[i] = GetPrivateProfileIntA("Chat", SayKeys[i], SayOn[i] ? 1 : 0, Path.c_str()) != 0;
            }
        }
    }

    bool* SayFlag(const Line Kind) {
        LoadSayFlags();
        return &SayOn[static_cast<int>(Kind)];
    }

    std::string AccountIni() {
        return SayPath();
    }

    void SaveSayFlags() {
        const std::string Path = SayPath();
        for (size_t i = 0; i < std::size(SayKeys); i++) WritePrivateProfileStringA("Chat", SayKeys[i], SayOn[i] ? "1" : "0", Path.c_str());
    }

    void Say(const Line Kind, const std::wstring& Text) {
        if (!*SayFlag(Kind)) return;
        const int Size = WideCharToMultiByte(CP_UTF8, 0, Text.c_str(), -1, nullptr, 0, nullptr, nullptr);
        if (Size <= 1 || !ActiveHost) return;
        std::string Utf8(Size - 1, '\0');
        WideCharToMultiByte(CP_UTF8, 0, Text.c_str(), -1, Utf8.data(), Size, nullptr, nullptr);
        Chat::Post(ActiveHost, "Trackers", Utf8.c_str());
    }
}

extern "C" {
    __declspec(dllexport) const ModClassRequirement* ModGetRequirements(size_t* OutCount) {
        *OutCount = std::size(Requirements);
        return Requirements;
    }

    __declspec(dllexport) void ModStart(
        ImGuiContext* Context, const ImGuiMemAllocFunc AllocFunc, const ImGuiMemFreeFunc FreeFunc,
        void* AllocUserData, const ModHost* Host, const uint32_t HostSize
    ) {
        ImGui::SetCurrentContext(Context);
        ImGui::SetAllocatorFunctions(AllocFunc, FreeFunc, AllocUserData);
        Pins::SetIcon(Host, "Trackers", 1315);
        MoveOldFiles();
        DpsMeter::Startup(Host);
        ExpSession::Startup(Host);
        RaidHistory::Startup(Host);
        Sales::Startup(Host);
        Speakers::Startup(Host);
        Misc::Startup(Host);
        Host->SetRawPacketObserver(&OnRawPacket);
        ActiveHost = Host;
    }

    __declspec(dllexport) void ModShutdown() {
        if (ActiveHost) ActiveHost->SetRawPacketObserver(nullptr);
        ActiveHost = nullptr;
        Misc::Shutdown();
        Speakers::Shutdown();
        Sales::Shutdown();
        RaidHistory::Shutdown();
        ExpSession::Shutdown();
        DpsMeter::Shutdown();
    }

    __declspec(dllexport) void ModEarlyTick(const TLBSWidget* RootWidget, const TickContext tickContext) {
        DpsMeter::EarlyTick(const_cast<TLBSWidget*>(RootWidget), tickContext);
    }

    __declspec(dllexport) void ModTick(const TLBSWidget* RootWidget, const TickContext tickContext) {
        Pins::Tick();
        ExpSession::Tick(const_cast<TLBSWidget*>(RootWidget), tickContext);
        Sales::Tick(const_cast<TLBSWidget*>(RootWidget));
        Misc::Tick(const_cast<TLBSWidget*>(RootWidget), tickContext);
        TickLight();
    }

    __declspec(dllexport) void ModToggleMainWindow() {
        DpsMeter::ToggleWindow();
    }
}

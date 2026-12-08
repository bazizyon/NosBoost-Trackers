#pragma once
#include "ModContract.h"
#include "ModPinsClient.h"
#include <string>

namespace DpsMeter {
    void Startup(const ModHost* Host);
    void Shutdown();
    void EarlyTick(TLBSWidget* Root, TickContext tickContext);
    void ToggleWindow();
}

namespace Light {
    void Recorded(uint32_t Rgb, const char* Text);

    enum class Line { Raid, Exp, Sale };
    void Say(Line Kind, const std::wstring& Text);
    bool* SayFlag(Line Kind);
    void SaveSayFlags();
    std::string AccountIni();
}

namespace ExpSession {
    bool Running();
    void Startup(const ModHost* Host);
    void Shutdown();
    void Tick(TLBSWidget* Root, TickContext tickContext);
    void OnRawPacket(const char* Packet, bool IsSend);

    int16_t BuildPage(TLBSWidget* Page, int16_t Width);
    void ForgetPage();
    void TickPage(TLBSWidget* Root, const TickContext& Context);
    void ResetView();
}

namespace Sales {
    void Startup(const ModHost* Host);
    void Shutdown();
    void Tick(TLBSWidget* Root);
    void OnRawPacket(const char* Packet, bool IsSend);

    int16_t BuildPage(TLBSWidget* Page, int16_t Width);
    void ForgetPage();
    void TickPage(TLBSWidget* Root, const TickContext& Context);
    void ResetView();
}

namespace Misc {
    void Startup(const ModHost* Host);
    void Shutdown();
    void OnRawPacket(const char* Packet, bool IsSend);
    void Tick(TLBSWidget* Root, const TickContext& Context);

    int16_t BuildPage(TLBSWidget* Page, int16_t Width);
    void ForgetPage();
    void TickPage(TLBSWidget* Root, const TickContext& Context);
    void ResetView();
}

namespace Speakers {
    void Startup(const ModHost* Host);
    void Shutdown();
    void OnRawPacket(const char* Packet, bool IsSend);

    int16_t BuildPage(TLBSWidget* Page, int16_t Width);
    void ForgetPage();
    void TickPage(TLBSWidget* Root, const TickContext& Context);
    void ResetView();
}

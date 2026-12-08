#define NOMINMAX
#include <windows.h>

#include "Features.h"
#include "Records.h"
#include "GameData.h"
#include "GameHint.h"
#include "HudGrip.h"
#include "WidgetKit.h"
#include "TLBSWidget.h"
#include "TEWLabel.h"
#include "TEWCustomPanelWidget.h"
#include "TEWGraphicButtonWidget.h"
#include "TNTIconWidget.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace Misc {
    namespace {
        using namespace Records;

        constexpr int PowderMessage = 419, SpecialMessage = 418;
        constexpr int64_t SessionIdleMs = 30 * 60 * 1000;
        constexpr int64_t SameRefineMs = 500;

        struct Session {
            int Refines = 0;
            int Failed = 0;
            int64_t Powder = 0;
            std::map<int, int> Specials;
            int64_t Last = 0;
        };

        struct Boxes {
            int Box = 0;
            int Opened = 0;
            std::map<int, std::pair<int64_t, int>> Items;
            int64_t Last = 0;
        };
        constexpr int64_t BoxAnswerMs = 3000;

        struct Drop { int64_t At; int Box; int Vnum; int64_t Amount; };
        std::vector<Drop> BoxHistory;
        bool HistoryLoaded = false;
        int HistoryRevision = 0;

        void LoadHistory() {
            if (HistoryLoaded) return;
            HistoryLoaded = true;
            for (const std::string& Line : Records::ReadLines(Records::DataDir() / L"boxes.jsonl")) {
                Records::Json J;
                if (!Records::ParseJson(Line, J)) continue;
                BoxHistory.push_back({J.Int("at"), static_cast<int>(J.Int("box")), static_cast<int>(J.Int("vnum")), J.Int("amount", 1)});
            }
            HistoryRevision++;
        }

        const ModHost* Host = nullptr;
        Session Refining;
        Boxes Opening;
        int PendingBox = 0;
        int64_t PendingAt = 0;
        int Revision = 0;

        struct Settings {
            bool Refiner = true;
            bool Box = true;
            bool Locked = false;
            int X = -1, Y = -1;
        } Config;
        std::string LoadedFor = "\x01";

        void LoadSessions(const std::string& Path);

        void LoadConfig() {
            const std::string Account = Host && Host->AccountName ? Host->AccountName() : "";
            if (Account == LoadedFor) return;
            LoadedFor = Account;
            const std::string Path = Light::AccountIni();
            Config.Refiner = GetPrivateProfileIntA("Misc", "CrystalRefiner", 1, Path.c_str()) != 0;
            Config.Box = GetPrivateProfileIntA("Misc", "BoxTracker", 1, Path.c_str()) != 0;
            Config.Locked = GetPrivateProfileIntA("Misc", "RefinerLocked", 0, Path.c_str()) != 0;
            Config.X = static_cast<int>(GetPrivateProfileIntA("Misc", "RefinerX", -1, Path.c_str()));
            Config.Y = static_cast<int>(GetPrivateProfileIntA("Misc", "RefinerY", -1, Path.c_str()));
            LoadSessions(Path);
        }

        void SaveConfig() {
            const std::string Path = Light::AccountIni();
            WritePrivateProfileStringA("Misc", "CrystalRefiner", Config.Refiner ? "1" : "0", Path.c_str());
            WritePrivateProfileStringA("Misc", "BoxTracker", Config.Box ? "1" : "0", Path.c_str());
            WritePrivateProfileStringA("Misc", "RefinerLocked", Config.Locked ? "1" : "0", Path.c_str());
            WritePrivateProfileStringA("Misc", "RefinerX", std::to_string(Config.X).c_str(), Path.c_str());
            WritePrivateProfileStringA("Misc", "RefinerY", std::to_string(Config.Y).c_str(), Path.c_str());
        }

        void SaveSessions() {
            const std::string Path = Light::AccountIni();
            std::string Specials;
            for (const auto& [Vnum, Count] : Refining.Specials) Specials += std::to_string(Vnum) + ":" + std::to_string(Count) + ",";
            const std::string R = std::to_string(Refining.Refines) + " " + std::to_string(Refining.Failed) + " " + std::to_string(Refining.Powder) + " "
                + std::to_string(Refining.Last) + " " + Specials;
            WritePrivateProfileStringA("Misc", "RefinerSession", R.c_str(), Path.c_str());
            std::string Items;
            for (const auto& [Vnum, Got] : Opening.Items)
                Items += std::to_string(Vnum) + ":" + std::to_string(Got.first) + ":" + std::to_string(Got.second) + ",";
            const std::string B = std::to_string(Opening.Box) + " " + std::to_string(Opening.Opened) + " " + std::to_string(Opening.Last) + " " + Items;
            WritePrivateProfileStringA("Misc", "BoxSession", B.c_str(), Path.c_str());
        }

        void LoadSessions(const std::string& Path) {
            char Text[4096]{};
            GetPrivateProfileStringA("Misc", "RefinerSession", "", Text, sizeof(Text), Path.c_str());
            auto P = Split(Text, ' ');
            Refining = {};
            if (P.size() >= 4) {
                Refining.Refines = static_cast<int>(Num(P[0]));
                Refining.Failed = static_cast<int>(Num(P[1]));
                Refining.Powder = Num(P[2]);
                Refining.Last = Num(P[3]);
                if (P.size() > 4) {
                    for (const auto& Pair : Split(P[4], ',')) {
                        const auto V = Split(Pair, ':');
                        if (V.size() == 2) Refining.Specials[static_cast<int>(Num(V[0]))] = static_cast<int>(Num(V[1]));
                    }
                }
            }
            GetPrivateProfileStringA("Misc", "BoxSession", "", Text, sizeof(Text), Path.c_str());
            P = Split(Text, ' ');
            Opening = {};
            if (P.size() >= 3) {
                Opening.Box = static_cast<int>(Num(P[0]));
                Opening.Opened = static_cast<int>(Num(P[1]));
                Opening.Last = Num(P[2]);
                if (P.size() > 3) {
                    for (const auto& Triple : Split(P[3], ',')) {
                        const auto V = Split(Triple, ':');
                        if (V.size() == 3) Opening.Items[static_cast<int>(Num(V[0]))] = {Num(V[1]), static_cast<int>(Num(V[2]))};
                    }
                }
            }
            Revision++;
        }

        void Attach(TLBSWidget* Parent, TLBSWidget* Child) {
            if (!Parent || !Child) return;
            Child->parent = Parent;
            Parent->childrenList->push_back(Child);
        }

        void Detach(TLBSWidget* Widget) {
            if (!Widget) return;
            Widget->isVisible = false;
            if (TLBSWidget* Parent = Widget->parent; Parent && Parent->childrenList && Parent->childrenList->index_of(Widget) >= 0)
                Parent->childrenList->remove(Widget);
        }

        void Place(TLBSWidget* Widget, const int16_t X, const int16_t Y, const int16_t Width, const int16_t Height) {
            if (!Widget) return;
            Widget->rect = {X, Y, static_cast<int16_t>(X + Width), static_cast<int16_t>(Y + Height)};
        }


        void StartRefine(const int64_t Now) {
            if (Refining.Last && Now - Refining.Last > SessionIdleMs) Refining = {};
            Refining.Refines++;
            Refining.Last = Now;
        }

        void OnSayi(const std::vector<std::string>& P) {
            if (P.size() < 5 || Num(P[1]) != 1) return;
            const int Message = static_cast<int>(Num(P[4]));
            if (Message != PowderMessage && Message != SpecialMessage) return;
            const long Me = GameData::PlayerId();
            if (!Me || Num(P[2]) != Me) return;
            const int64_t Now = NowMs();
            if (Message == PowderMessage && P.size() > 6 && P[5] == "4") {
                StartRefine(Now);
                Refining.Powder += Num(P[6]);
            } else if (Message == SpecialMessage && P.size() > 6 && P[5] == "1") {
                if (!Refining.Last || Now - Refining.Last > SameRefineMs) StartRefine(Now);
                Refining.Specials[static_cast<int>(Num(P[6]))]++;
                Refining.Last = Now;
            } else {
                return;
            }
            Revision++;
            SaveSessions();
        }

        void OnBoxSent(const std::string& Packet) {
            const auto P = Split(Packet, '^');
            if (P.size() < 5 || P[1] != "301") return;
            PendingBox = static_cast<int>(Num(P[4]));
            PendingAt = NowMs();
        }

        void OnRdi(const std::vector<std::string>& P) {
            const int64_t Now = NowMs();
            if (P.size() < 3 || !PendingBox || Now - PendingAt > BoxAnswerMs) return;
            if (Opening.Box != PendingBox || (Opening.Last && Now - Opening.Last > SessionIdleMs)) Opening = {PendingBox};
            Opening.Opened++;
            auto& Item = Opening.Items[static_cast<int>(Num(P[1]))];
            Item.first += std::max<int64_t>(1, Num(P[2]));
            Item.second++;
            Opening.Last = Now;
            if (HistoryLoaded) {
                BoxHistory.push_back({Now, PendingBox, static_cast<int>(Num(P[1])), std::max<int64_t>(1, Num(P[2]))});
                HistoryRevision++;
            }
            AppendLine(DataDir() / L"boxes.jsonl", "{\"at\":" + std::to_string(Now) + ",\"box\":" + std::to_string(PendingBox)
                       + ",\"vnum\":" + P[1] + ",\"amount\":" + std::to_string(std::max<int64_t>(1, Num(P[2]))) + "}");
            PendingBox = 0;
            Revision++;
            SaveSessions();
        }


        constexpr int16_t MinHudWidth = 200, Pad = 8, LineStep = 16, TopRow = 11, FirstLine = 32;
        constexpr int16_t CloseWidth = 20, GripWidth = HudGrip::Size, ToggleTextWidth = 30, ToggleWidth = 15 + 4 + ToggleTextWidth;
        constexpr int MaxLines = 20;

        int16_t HudWidth = MinHudWidth;
        int16_t CloseFromRight = 0;
        TLBSWidget* AttachedRoot = nullptr;

        using UnitValueFn = bool(*)(int Vnum, int64_t* Value);
        using RevisionFn = uint32_t(*)();
        UnitValueFn MarketPrice() {
            return Host && Host->GetModExport ? reinterpret_cast<UnitValueFn>(Host->GetModExport("Market", "MarketUnitValue")) : nullptr;
        }
        uint32_t MarketRevision() {
            const auto Fn = Host && Host->GetModExport ? reinterpret_cast<RevisionFn>(Host->GetModExport("Market", "MarketValueRevision")) : nullptr;
            return Fn ? Fn() : 0;
        }
        TEWCustomPanelWidget* Hud = nullptr;
        TEWLabel* Lines[MaxLines]{};
        TLBSWidget* LockToggle = nullptr;
        TLBSWidget* CloseX = nullptr;
        TEWControlWidget* Back = nullptr;
        TEWGraphicButtonWidget* Grip = nullptr;
        bool Hidden = false;
        bool Shown = false;
        bool PlayerIn = false;
        int ShownRevision = -1;
        bool Dragging = false, WasDown = false;
        int GrabX = 0, GrabY = 0;
        int16_t PlacedX = -1, PlacedY = -1;

        int ScreenWidth() { return AttachedRoot ? AttachedRoot->rect.right - AttachedRoot->rect.left : 1920; }
        int ScreenHeight() { return AttachedRoot ? AttachedRoot->rect.bottom - AttachedRoot->rect.top : 1080; }

        bool RefinerActive() { return Config.Refiner && Refining.Refines > 0 && NowMs() - Refining.Last <= SessionIdleMs; }
        bool BoxActive() { return Config.Box && Opening.Opened > 0 && NowMs() - Opening.Last <= SessionIdleMs; }
        bool Active() { return RefinerActive() || BoxActive(); }

        int HiddenAt = 0;
        int16_t ChromeX = -1, ChromeY = -1;
        bool ChromeLocked = false;

        void __cdecl OnGrip(void*) {}
        void __cdecl OnLock(void*) { SaveConfig(); }

        TEWGraphicButtonWidget* ImageButton(const int32_t Image, const int16_t Width, const int16_t Height,
                                            std::initializer_list<AtlasFrame> Frames, const WidgetKit::ClickFn OnClick) {
            auto* Button = Widget::Create<TEWGraphicButtonWidget>(Host);
            if (!Button) return nullptr;
            Button->rect = {0, 0, Width, Height};
            delete[] Button->imageData.atlasFrames;
            Button->imageData.imageName = Image;
            Button->imageData.frameCount = static_cast<int32_t>(Frames.size());
            Button->imageData.atlasFrames = new AtlasFrame[Frames.size()];
            std::copy(Frames.begin(), Frames.end(), Button->imageData.atlasFrames);
            Button->drawMode = 0;
            reinterpret_cast<TEWCustomPanelWidget*>(Button)->sliceCount = static_cast<uint16_t>(Frames.size());
            WidgetKit::SetOnClick(Button, OnClick, nullptr);
            Button->dontBringFront = true;
            Attach(AttachedRoot, Button);
            return Button;
        }

        void PlaceHud() {
            const int W = Hud->rect.right - Hud->rect.left, H = Hud->rect.bottom - Hud->rect.top;
            const int X = std::clamp(Config.X >= 0 ? Config.X : (ScreenWidth() - W) / 2, 0, std::max(0, ScreenWidth() - W));
            const int Y = std::clamp(Config.Y >= 0 ? Config.Y : ScreenHeight() / 3, 0, std::max(0, ScreenHeight() - H));
            Place(Hud, static_cast<int16_t>(X), static_cast<int16_t>(Y), static_cast<int16_t>(W), static_cast<int16_t>(H));
            PlacedX = Hud->rect.left;
            PlacedY = Hud->rect.top;
        }

        void PlaceAboveWorld(TLBSWidget* Root) {
            const TLBSWidget* Navi = RootChildOfClass(Root, "TNaviWidget");
            TLBSWidgetList* Children = Root->childrenList;
            if (!Navi || !Children) return;
            int32_t Wanted = Children->index_of(const_cast<TLBSWidget*>(Navi)) + 1;
            const int16_t W = Root->rect.right - Root->rect.left, H = Root->rect.bottom - Root->rect.top;
            while (Wanted < static_cast<int32_t>(Children->count)) {
                const TLBSWidget* Next = Children->list[Wanted];
                if (!Next || Next->isInteractable || !Next->dontBringFront || Next->rect.left > 0 || Next->rect.top > 0
                    || Next->rect.right < W || Next->rect.bottom < H) break;
                Wanted++;
            }
            for (TLBSWidget* Widget : {static_cast<TLBSWidget*>(Hud), LockToggle, static_cast<TLBSWidget*>(Grip)}) {
                if (!Widget) continue;
                const int32_t Index = Children->index_of(Widget);
                if (Index < 0) continue;
                if (Index < Wanted) Wanted--;
                if (Index != Wanted) Children->move_to_index(Widget, static_cast<uint32_t>(Wanted));
                Wanted++;
            }
        }

        void DestroyHud() {
            Detach(LockToggle);
            Detach(Grip);
            Detach(Hud);
            Hud = nullptr;
            LockToggle = nullptr;
            Grip = nullptr;
            CloseX = nullptr;
            for (auto& Line : Lines) Line = nullptr;
            AttachedRoot = nullptr;
        }

        void CreateHud(TLBSWidget* Root) {
            AttachedRoot = Root;
            const WidgetKit::WindowDesc Desc{WidgetKit::WindowStyle::Plain, 0, 0, static_cast<uint16_t>(HudWidth), 100, L"Crystal Refiner", true};
            Hud = WidgetKit::CreateGameWindow(Host, Desc);
            if (!Hud) return;
            Hud->isRestrictedToScreen = true;
            if (Hud->childrenList->count > 0) Show(Hud->childrenList->list[0], false);
            CloseX = Hud->childrenList->count > 1 ? Hud->childrenList->list[1] : nullptr;
            HudWidth = MinHudWidth;
            CloseFromRight = CloseX ? static_cast<int16_t>(HudWidth - CloseX->rect.left) : 0;
            Back = AddRect(Host, Hud, 0, 0, HudWidth, 100, Color(170, 12, 12, 16));
            if (Back) {
                Back->isInteractable = false;
                Hud->childrenList->move_to_index(Back, 0);
            }
            Hud->color.alpha = 0;
            Hud->isMoveable = false;
            Hud->dontBringFront = true;
            for (int i = 0; i < MaxLines; i++) Lines[i] = AddLabel(Host, Hud, Pad, static_cast<int16_t>(FirstLine + i * LineStep), HudWidth - 2 * Pad);
            Hud->isVisible = false;
            PlaceHud();
            Attach(Root, Hud);

            LockToggle = WidgetKit::CreateLabeledCheckbox(Host, 0, 0, L"Lock", ToggleTextWidth, &Config.Locked, &OnLock);
            Attach(Root, LockToggle);
            if (LockToggle) LockToggle->dontBringFront = true;
            if (const auto Image = HudGrip::Image(Host)) {
                const AtlasFrame F{0, 0, GripWidth, GripWidth};
                Grip = ImageButton(Image.Id, GripWidth, GripWidth, {F, F, F}, &OnGrip);
                if (Grip) { Grip->imageData.imageWidth = Image.Width; Grip->imageData.imageHeight = Image.Height; }
            }
            PlaceAboveWorld(Root);
            ShownRevision = -1;
        }

        std::wstring OneDecimal(const double Value) {
            wchar_t Text[32];
            std::swprintf(Text, std::size(Text), L"%.1f", Value);
            return Text;
        }

        void Fill() {
            std::vector<std::pair<std::wstring, Color>> Text;
            if (RefinerActive()) {
            const int N = Refining.Refines;
            Text.push_back({L"Crystal Refiner", Gold});
            Text.push_back({L"Refines: " + std::to_wstring(N), Plain});
            Text.push_back({L"Cella Powder: " + std::to_wstring(Refining.Powder) + L" (" + OneDecimal(N ? double(Refining.Powder) / N : 0) + L" per refine)", Plain});
            int Crystals = 0;
            for (const auto& [Vnum, Count] : Refining.Specials) Crystals += Count;
            Text.push_back({L"Crystals: " + std::to_wstring(Crystals) + L" (~" + OneDecimal(N ? Crystals * 999.0 / N : 0) + L" per 999)", Plain});
            for (const auto& [Vnum, Count] : Refining.Specials) {
                if (Text.size() >= MaxLines) break;
                Text.push_back({L"  " + GameData::ItemName(Vnum) + L": " + std::to_wstring(Count) + L" (~" + OneDecimal(N ? Count * 999.0 / N : 0) + L" per 999)", Hint});
            }
            }
            if (BoxActive()) {
                const int N = Opening.Opened;
                Text.push_back({GameData::ItemName(Opening.Box) + L": " + std::to_wstring(N) + L" opened", Gold});
                if (const UnitValueFn Price = MarketPrice(); !Price) {
                    Text.push_back({L"Value per box needs the Market mod.", Hint});
                } else {
                    int64_t Value = 0;
                    int Unpriced = 0;
                    for (const auto& [Vnum, Got] : Opening.Items) {
                        int64_t Unit = 0;
                        if (Price(Vnum, &Unit)) Value += Unit * Got.first;
                        else Unpriced++;
                    }
                    Text.push_back({L"Value per box: " + Compact(Value / N) + (Unpriced ? L" (" + std::to_wstring(Unpriced) + L" items without a price)" : L""), Plain});
                }
                std::vector<std::pair<int, std::pair<int64_t, int>>> Sorted(Opening.Items.begin(), Opening.Items.end());
                std::sort(Sorted.begin(), Sorted.end(), [](const auto& A, const auto& B) { return A.second.second > B.second.second; });
                for (const auto& [Vnum, Got] : Sorted) {
                    if (Text.size() >= MaxLines) break;
                    Text.push_back({L"  " + GameData::ItemName(Vnum) + L": " + std::to_wstring(Got.first) + L" (" + Percent(Got.second, N)
                                    + L" of boxes, " + OneDecimal(double(Got.first) / N) + L" per box)", Plain});
                }
            }
            int Widest = MinHudWidth - 2 * Pad;
            for (const auto& Line : Text) Widest = std::max(Widest, WidgetKit::MeasureText(1, Line.first.c_str()) + 4);
            HudWidth = static_cast<int16_t>(Widest + 2 * Pad);
            for (int i = 0; i < MaxLines; i++) {
                const bool Used = i < static_cast<int>(Text.size());
                Show(Lines[i], Used);
                if (!Used) continue;
                Place(Lines[i], Pad, static_cast<int16_t>(FirstLine + i * LineStep), static_cast<int16_t>(Widest), 30);
                Lines[i]->pxPerLine = static_cast<int16_t>(Widest);
                SetText(Lines[i], Text[i].first, Text[i].second, Widest);
            }
            if (CloseX) {
                const int16_t Left = static_cast<int16_t>(HudWidth - CloseFromRight);
                if (CloseX->rect.left != Left) Place(CloseX, Left, CloseX->rect.top, CloseX->rect.right - CloseX->rect.left, CloseX->rect.bottom - CloseX->rect.top);
            }
            const int16_t Height = static_cast<int16_t>(FirstLine + Text.size() * LineStep + 6);
            if (Back && (Back->rect.bottom != Height || Back->rect.right != HudWidth)) Place(Back, 0, 0, HudWidth, Height);
            if (Hud->rect.bottom - Hud->rect.top != Height || Hud->rect.right - Hud->rect.left != HudWidth) {
                Place(Hud, Hud->rect.left, Hud->rect.top, HudWidth, Height);
                PlaceHud();
            }
        }

        void SyncChrome() {
            const bool Visible = Hud && Hud->isVisible;
            const bool Chrome = Visible && !Config.Locked;
            auto Put = [](TLBSWidget* W, const bool Want, const int16_t OffsetX, const int16_t Y0, const int16_t Width, const int16_t Height) {
                if (!W || !Hud) return;
                Show(W, Want);
                const int16_t X = static_cast<int16_t>(Hud->rect.left + OffsetX), Y = static_cast<int16_t>(Hud->rect.top + Y0);
                if (Want && (W->rect.left != X || W->rect.top != Y)) Place(W, X, Y, Width, Height);
            };
            const int16_t CloseLeft = static_cast<int16_t>(HudWidth - Pad - CloseWidth);
            Put(LockToggle, Visible, static_cast<int16_t>(CloseLeft - 8 - ToggleWidth), TopRow, ToggleWidth, 15);
            Show(CloseX, Chrome);
            Put(Grip, Chrome, Pad, TopRow - 1, GripWidth, GripWidth);
            if (Hud && Hud->isInteractable != Chrome) Hud->isInteractable = Chrome;
        }

        void TickDrag(const TickContext& Context) {
            const bool Down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
            if (Down && !WasDown && !Config.Locked && Grip && Grip->isVisible && Grip->hovered) {
                Dragging = true;
                GrabX = Context.mouseX - Hud->rect.left;
                GrabY = Context.mouseY - Hud->rect.top;
            }
            if (Dragging) {
                const int W = Hud->rect.right - Hud->rect.left, H = Hud->rect.bottom - Hud->rect.top;
                const int X = std::clamp(Context.mouseX - GrabX, 0, std::max(0, ScreenWidth() - W));
                const int Y = std::clamp(Context.mouseY - GrabY, 0, std::max(0, ScreenHeight() - H));
                if (X != Hud->rect.left || Y != Hud->rect.top)
                    Place(Hud, static_cast<int16_t>(X), static_cast<int16_t>(Y), static_cast<int16_t>(W), static_cast<int16_t>(H));
                if (!Down) {
                    Dragging = false;
                    Config.X = Hud->rect.left;
                    Config.Y = Hud->rect.top;
                    PlacedX = Hud->rect.left;
                    PlacedY = Hud->rect.top;
                    SaveConfig();
                }
            }
            WasDown = Down;
        }


        TLBSWidget* PageWidget = nullptr;
        TEWGraphicButtonWidget* RefinerBox = nullptr;
        TEWGraphicButtonWidget* RefinerHelp = nullptr;
        TEWGraphicButtonWidget* BoxBox = nullptr;
        TEWGraphicButtonWidget* BoxHelp = nullptr;

        constexpr int16_t StatsX = 12, StatsTop = 64, IconSize = 16;
        constexpr int MaxRows = 24;
        TEWLabel* StatsHeading = nullptr;
        TEWLabel* StatsLine = nullptr;
        TEWLabel* StatsValue = nullptr;
        WidgetKit::Dropdown* BoxPicker = nullptr;
        Records::Table Grid;
        Records::Pager Pages;
        TNTIconWidget* RowIcons[MaxRows]{};
        Records::Clicks Click;
        std::vector<int> PickerBoxes;
        int PickedBox = 0;
        int PageIndex = 0;
        int TableRows = 10;
        int ShownHistory = -1;
        uint32_t ShownValues = 0;
        bool StatsDirty = true;
        int16_t PageWidth = 0;

        void __cdecl OnBoxPick(void*, const int Index) {
            if (Index >= 0 && Index < static_cast<int>(PickerBoxes.size())) PickedBox = PickerBoxes[Index];
            PageIndex = 0;
            StatsDirty = true;
        }

        std::wstring Group(int64_t Value) {
            std::wstring Digits = std::to_wstring(Value), Out;
            for (size_t i = 0; i < Digits.size(); i++) {
                if (i && (Digits.size() - i) % 3 == 0) Out += L'.';
                Out += Digits[i];
            }
            return Out;
        }

        void RefreshStats() {
            std::map<int, std::vector<const Drop*>> ByBox;
            for (const Drop& D : BoxHistory) ByBox[D.Box].push_back(&D);
            std::vector<std::pair<std::wstring, int>> Names;
            for (const auto& [Box, Drops] : ByBox) Names.push_back({GameData::ItemName(Box), Box});
            std::sort(Names.begin(), Names.end(), [](const auto& A, const auto& B) { return _wcsicmp(A.first.c_str(), B.first.c_str()) < 0; });
            std::vector<std::wstring> Items;
            std::vector<int16_t> Icons;
            PickerBoxes.clear();
            int Selected = -1;
            for (const auto& [Name, Box] : Names) {
                if (Box == PickedBox) Selected = static_cast<int>(PickerBoxes.size());
                PickerBoxes.push_back(Box);
                Items.push_back(Name);
                Icons.push_back(GameData::ItemIcon(Box));
            }
            if (Selected < 0 && !PickerBoxes.empty()) {
                Selected = 0;
                PickedBox = PickerBoxes[0];
            }
            if (BoxPicker) {
                BoxPicker->SetItems(Items, Icons);
                BoxPicker->SetSelected(Selected);
            }

            struct Tally { int64_t Total = 0; int Opens = 0; int64_t Most = 0; };
            std::map<int, Tally> Tallies;
            std::map<int64_t, bool> Opens;
            int64_t First = 0, Last = 0;
            if (const auto Found = ByBox.find(PickedBox); Found != ByBox.end()) {
                std::map<std::pair<int64_t, int>, int64_t> PerOpen;
                for (const Drop* D : Found->second) {
                    Opens[D->At] = true;
                    PerOpen[{D->At, D->Vnum}] += D->Amount;
                    First = First ? std::min(First, D->At) : D->At;
                    Last = std::max(Last, D->At);
                }
                for (const auto& [Key, Amount] : PerOpen) {
                    Tally& T = Tallies[Key.second];
                    T.Total += Amount;
                    T.Opens++;
                    T.Most = std::max(T.Most, Amount);
                }
            }
            const int OpenCount = static_cast<int>(Opens.size());
            const int16_t Width = static_cast<int16_t>(PageWidth - 2 * StatsX);
            if (PickerBoxes.empty()) {
                SetText(StatsLine, L"No boxes opened yet. With the box tracker on, they show up here.", Plain, Width - 290);
                SetText(StatsValue, L"", Gold, Width - 290);
            }

            std::vector<std::pair<int, Tally>> Rows(Tallies.begin(), Tallies.end());
            std::stable_sort(Rows.begin(), Rows.end(), [](const auto& A, const auto& B) { return A.second.Opens > B.second.Opens; });
            const UnitValueFn Price = MarketPrice();
            auto UnitOf = [&](const int Vnum, int64_t& Unit) { Unit = 0; return Price && Price(Vnum, &Unit); };
            int64_t BoxValue = 0;
            int Unpriced = 0;
            for (const auto& [Vnum, T] : Tallies) {
                int64_t Unit;
                if (UnitOf(Vnum, Unit)) BoxValue += Unit * T.Total;
                else Unpriced++;
            }
            if (!PickerBoxes.empty()) {
                std::wstring Worth = !Price ? L"Values need the Market mod."
                    : L"Average value per box: " + Group(OpenCount ? BoxValue / OpenCount : 0) + L" gold"
                      + (Unpriced ? L" (" + std::to_wstring(Unpriced) + L" items without a price)" : L"") + L".";
                SetText(StatsLine, Group(OpenCount) + L" opened, first " + When(First) + L", last " + When(Last) + L".", Plain, Width - 290);
                SetText(StatsValue, Worth, Gold, Width - 290);
            }
            Grid.SetColumns({{L"Item", 200, 1, IconSize + 4}, {L"Dropped in", 70, 2}, {L"Chance", 56, 2}, {L"Total", 64, 2},
                             {L"Per box", 56, 2}, {L"Most at once", 80, 2}, {L"Value per box", 0, 2}}, 1);
            Records::SortRows(Rows, Grid, [&](const auto& E, const int Column) {
                const Tally& T = E.second;
                switch (Column) {
                    case 0: return Records::SortKey::Of(GameData::ItemName(E.first));
                    case 1: case 2: return Records::SortKey::Of(T.Opens);
                    case 3: case 4: return Records::SortKey::Of(static_cast<double>(T.Total));
                    case 5: return Records::SortKey::Of(static_cast<double>(T.Most));
                    default: {
                        int64_t Unit;
                        return UnitOf(E.first, Unit) ? Records::SortKey::Of(static_cast<double>(Unit * T.Total)) : Records::SortKey::Missing();
                    }
                }
            });
            const int Count = static_cast<int>(Rows.size());
            const int PageCount = std::max(1, (Count + TableRows - 1) / TableRows);
            PageIndex = std::clamp(PageIndex, 0, PageCount - 1);
            Grid.ClearRows();
            for (int Slot = 0; Slot < TableRows; Slot++) {
                const int At = PageIndex * TableRows + Slot;
                TNTIconWidget* Icon = RowIcons[Slot];
                if (At >= Count) {
                    Show(Icon, false);
                    continue;
                }
                const auto& [Vnum, T] = Rows[At];
                wchar_t PerBox[32];
                std::swprintf(PerBox, std::size(PerBox), L"%.2f", OpenCount ? static_cast<double>(T.Total) / OpenCount : 0.0);
                Grid.Set(Slot, 0, GameData::ItemName(Vnum));
                Grid.Set(Slot, 1, Group(T.Opens));
                Grid.Set(Slot, 2, Percent(T.Opens, OpenCount));
                Grid.Set(Slot, 3, Group(T.Total));
                Grid.Set(Slot, 4, PerBox);
                Grid.Set(Slot, 5, Group(T.Most));
                int64_t Unit;
                Grid.Set(Slot, 6, UnitOf(Vnum, Unit) && OpenCount ? Group(Unit * T.Total / OpenCount) : L"-");
                if (Icon) {
                    const int16_t X = Grid.ColumnX(0);
                    const auto Y = static_cast<int16_t>(Grid.RowTop(Slot) + 1);
                    Icon->rect = {X, Y, static_cast<int16_t>(X + IconSize), static_cast<int16_t>(Y + IconSize)};
                    WidgetKit::SetItemIcon(Icon, GameData::ItemIcon(Vnum));
                    Show(Icon, true);
                }
            }
            Pages.Update(PageIndex, PageCount, TableRows, Count);
        }

        void __cdecl OnRefinerChanged(void*) {
            SaveConfig();
            ShownRevision = -1;
        }
    }

    void Startup(const ModHost* NewHost) {
        Host = NewHost;
        LoadConfig();
    }

    void Shutdown() {
        DestroyHud();
        ForgetPage();
        Host = nullptr;
    }

    void OnRawPacket(const char* Packet, const bool IsSend) {
        if (!Packet) return;
        LoadConfig();
        if (IsSend) {
            if (Config.Box && std::strncmp(Packet, "#guri^301^", 10) == 0) OnBoxSent(Packet);
        } else if (Config.Box && PendingBox && std::strncmp(Packet, "rdi ", 4) == 0) {
            OnRdi(Split(Packet, ' '));
        } else if (Config.Refiner && std::strncmp(Packet, "sayi ", 5) == 0) {
            OnSayi(Split(Packet, ' '));
        }
    }

    void Tick(TLBSWidget* Root, const TickContext& Context) {
        if (!Host || !Root) return;
        if (!Context.isPlayerLoaded) {
            if (PlayerIn) {
                PlayerIn = false;
                Show(Hud, false);
                SyncChrome();
            }
            return;
        }
        PlayerIn = true;
        if (Root != AttachedRoot) {
            Hud = nullptr;
            LockToggle = nullptr;
            Grip = nullptr;
            CloseX = nullptr;
            CreateHud(Root);
        }
        if (!Hud) return;

        const bool Wanted = Active() && !(Hidden && HiddenAt == Revision);
        if (Shown && Wanted && !Hud->isVisible) {
            Hidden = true;
            HiddenAt = Revision;
            Shown = false;
            SyncChrome();
            return;
        }
        Shown = Wanted;
        if (Hud->isVisible != Wanted) {
            Show(Hud, Wanted);
            SyncChrome();
        }
        if (!Wanted) return;
        static uint32_t HudValues = 0;
        if (const uint32_t Values = MarketRevision(); Values != HudValues) {
            HudValues = Values;
            ShownRevision = -1;
        }
        if (ShownRevision != Revision) {
            ShownRevision = Revision;
            Fill();
            SyncChrome();
        }
        TickDrag(Context);
        if (Hud->rect.left != ChromeX || Hud->rect.top != ChromeY || ChromeLocked != Config.Locked) {
            ChromeX = Hud->rect.left;
            ChromeY = Hud->rect.top;
            ChromeLocked = Config.Locked;
            SyncChrome();
        }
    }

    int16_t BuildPage(TLBSWidget* Page, const int16_t Width) {
        PageWidget = Page;
        constexpr wchar_t Text[] = L"Crystal Refiner tracker";
        const auto TextWidth = static_cast<int16_t>(std::max(10, WidgetKit::MeasureText(1, Text) + 4));
        constexpr int16_t X = 12, Y = 4;
        TLBSWidget* Box = WidgetKit::CreateLabeledCheckbox(Host, X, Y, Text, TextWidth, &Config.Refiner, &OnRefinerChanged);
        Attach(Page, Box);
        RefinerBox = Box && Box->childrenList && Box->childrenList->count ? static_cast<TEWGraphicButtonWidget*>(Box->childrenList->list[0]) : nullptr;
        const int16_t HelpX = static_cast<int16_t>(X + 15 + 4 + TextWidth + 2);
        if (TEWLabel* Help = AddLabel(Host, Page, HelpX, Y, 20)) SetText(Help, L"(?)", Color(255, 150, 200, 255), 20);
        RefinerHelp = AddHitArea(Host, Page, HelpX, Y, 20, 15);

        constexpr wchar_t BoxText[] = L"Box opening tracker";
        const auto BoxWidth = static_cast<int16_t>(std::max(10, WidgetKit::MeasureText(1, BoxText) + 4));
        constexpr int16_t BoxY = Y + 24;
        TLBSWidget* Box2 = WidgetKit::CreateLabeledCheckbox(Host, X, BoxY, BoxText, BoxWidth, &Config.Box, &OnRefinerChanged);
        Attach(Page, Box2);
        BoxBox = Box2 && Box2->childrenList && Box2->childrenList->count ? static_cast<TEWGraphicButtonWidget*>(Box2->childrenList->list[0]) : nullptr;
        const int16_t BoxHelpX = static_cast<int16_t>(X + 15 + 4 + BoxWidth + 2);
        if (TEWLabel* Help = AddLabel(Host, Page, BoxHelpX, BoxY, 20)) SetText(Help, L"(?)", Color(255, 150, 200, 255), 20);
        BoxHelp = AddHitArea(Host, Page, BoxHelpX, BoxY, 20, 15);
        PageWidth = Width;
        AddRect(Host, Page, StatsX, static_cast<int16_t>(StatsTop - 8), static_cast<int16_t>(Width - 2 * StatsX), 1, Color(255, 80, 80, 80));
        StatsHeading = AddLabel(Host, Page, StatsX, StatsTop, 200);
        SetText(StatsHeading, L"Box statistics", Gold, 200);
        StatsValue = AddLabel(Host, Page, static_cast<int16_t>(StatsX + 290), StatsTop, static_cast<int16_t>(Width - 2 * StatsX - 290));
        StatsLine = AddLabel(Host, Page, static_cast<int16_t>(StatsX + 290), static_cast<int16_t>(StatsTop + 20), static_cast<int16_t>(Width - 2 * StatsX - 290));
        const int16_t GridTop = StatsTop + 46;
        Grid.Build(Host, Page, StatsX, GridTop, static_cast<int16_t>(Width - 2 * StatsX), MaxRows, 17, 7);
        TableRows = std::clamp((ListBottom - GridTop) / 17 - 1, 1, MaxRows);
        Grid.SetShownRows(TableRows);
        Grid.BuildHeaderHits(Host, Page);
        Grid.SetHeaderClicks(true);
        for (auto& Icon : RowIcons) {
            Icon = WidgetKit::CreateItemIcon(Host, 0, 0, IconSize, -1);
            Attach(Page, Icon);
            Show(Icon, false);
        }
        Pages.Build(Host, Page, static_cast<int16_t>(Width / 2), static_cast<int16_t>(ListBottom + 6));
        WidgetKit::Dropdown::Desc Desc;
        Desc.X = StatsX;
        Desc.Y = static_cast<int16_t>(StatsTop + 18);
        Desc.Width = 270;
        Desc.Placeholder = L"No boxes yet";
        Desc.Filterable = true;
        Desc.ShowIcons = true;
        Desc.OnPick = &OnBoxPick;
        BoxPicker = WidgetKit::Dropdown::Create(Host, Desc);
        if (BoxPicker) Attach(Page, BoxPicker->Widget());
        ShownHistory = -1;
        StatsDirty = true;
        return PageHeight;
    }

    void ForgetPage() {
        PageWidget = nullptr;
        RefinerBox = nullptr;
        RefinerHelp = nullptr;
        BoxBox = nullptr;
        BoxHelp = nullptr;
        StatsHeading = StatsLine = StatsValue = nullptr;
        BoxPicker = nullptr;
        Grid.Forget();
        Pages.Forget();
        for (auto& Icon : RowIcons) Icon = nullptr;
    }

    void ResetView() {
        if (RefinerBox) WidgetKit::SetChecked(RefinerBox, Config.Refiner);
        if (BoxBox) WidgetKit::SetChecked(BoxBox, Config.Box);
        PageIndex = 0;
        StatsDirty = true;
    }

    void TickPage(TLBSWidget* Root, const TickContext& Context) {
        if (!PageWidget) return;
        static bool WasHovered = false;
        const bool OverBox = Records::Hovered(BoxHelp);
        const bool Hovered = Records::Hovered(RefinerHelp) || OverBox;
        if (OverBox) {
            static const std::vector<std::wstring> Help = {
                L"Box opening tracker",
                L"While you open boxes, a small window shows what came out:",
                L"each item, how much in total, in how many of the boxes,",
                L"and the average per box.",
                L"Opening another kind of box, or 30 minutes without",
                L"opening, starts it over.",
            };
            if (GameHint::Create(Host, Root)) GameHint::Show(Help, Context.mouseX, Context.mouseY, 0xFFFFD65C);
        } else if (Hovered) {
            static const std::vector<std::wstring> Help = {
                L"Crystal Refiner tracker",
                L"While you refine Gillion Stones, a small window shows",
                L"the Cella Powder and crystals you got, the averages,",
                L"and how many crystals 999 refines would give.",
                L"It starts over after 30 minutes without refining.",
            };
            if (GameHint::Create(Host, Root)) GameHint::Show(Help, Context.mouseX, Context.mouseY, 0xFFFFD65C);
        } else if (WasHovered) {
            GameHint::Hide();
        }
        WasHovered = Hovered;

        if (BoxPicker) BoxPicker->Tick(Context);
        const bool Blocked = BoxPicker && BoxPicker->IsOpen();
        if (Context.mouseWheel != 0 && !Blocked && Grid.Contains(Context)) {
            PageIndex += Context.mouseWheel > 0 ? -1 : 1;
            StatsDirty = true;
        }
        if (Click.Pressed() && !Blocked) {
            if (const int Step = Pages.Clicked(Context)) {
                PageIndex += Step;
                StatsDirty = true;
            } else if (Grid.HeaderClicked()) {
                PageIndex = 0;
                StatsDirty = true;
            }
        }
        LoadHistory();
        if (const uint32_t Values = MarketRevision(); Values != ShownValues) {
            ShownValues = Values;
            StatsDirty = true;
        }
        if (!StatsDirty && ShownHistory == HistoryRevision) return;
        StatsDirty = false;
        ShownHistory = HistoryRevision;
        RefreshStats();
        if (Grid.Relaid()) StatsDirty = true;
    }
}

#define NOMINMAX
#include "TNTCharacterInventoryInfoWidget.h"
#include "NosItemEntry.h"
#include <cstddef>
#include <windows.h>

#include "Records.h"
#include "WidgetKit.h"
#include "MapCatalog.h"
#include "SkillCatalog.h"
#include "GameData.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <climits>
#include <ctime>
#include <cwctype>
#include <fstream>
#include "GameClass.h"

namespace Records {
    int64_t NowMs() {
        using namespace std::chrono;
        return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
    }

    std::filesystem::path DataDir() {
        wchar_t Exe[MAX_PATH]{};
        GetModuleFileNameW(nullptr, Exe, MAX_PATH);
        const auto Dir = std::filesystem::path(Exe).parent_path() / L"mods" / L"Trackers";
        std::error_code Error;
        std::filesystem::create_directories(Dir, Error);
        return Dir;
    }

    std::vector<std::string> Split(const std::string& Text, const char By) {
        std::vector<std::string> Parts;
        size_t From = 0;
        while (true) {
            const size_t At = Text.find(By, From);
            Parts.push_back(Text.substr(From, At == std::string::npos ? std::string::npos : At - From));
            if (At == std::string::npos) break;
            From = At + 1;
        }
        return Parts;
    }

    int64_t Num(const std::string& Text) {
        char* End = nullptr;
        const long long Value = std::strtoll(Text.c_str(), &End, 10);
        return End == Text.c_str() ? 0 : Value;
    }

    void Escape(std::string& Out, const std::string& Text) {
        Out += '"';
        for (const unsigned char C : Text) {
            if (C == '"' || C == '\\') {
                Out += '\\';
                Out += static_cast<char>(C);
            } else if (C < 0x20) {
                char Buffer[8];
                std::snprintf(Buffer, sizeof(Buffer), "\\u%04x", C);
                Out += Buffer;
            } else {
                Out += static_cast<char>(C);
            }
        }
        Out += '"';
    }

    const Json* Json::operator[](const char* Key) const {
        for (const auto& [Name, Value] : Fields) {
            if (Name == Key) return &Value;
        }
        return nullptr;
    }

    int64_t Json::Int(const char* Key, const int64_t Default) const {
        const Json* V = (*this)[Key];
        return V && V->Type == Number ? static_cast<int64_t>(V->N) : Default;
    }

    double Json::Real(const char* Key, const double Default) const {
        const Json* V = (*this)[Key];
        return V && V->Type == Number ? V->N : Default;
    }

    std::string Json::Str(const char* Key) const {
        const Json* V = (*this)[Key];
        return V && V->Type == String ? V->S : std::string{};
    }

    int64_t Json::At(const size_t Index) const {
        return Index < Items.size() && Items[Index].Type == Number ? static_cast<int64_t>(Items[Index].N) : 0;
    }

    namespace {
        struct Reader {
            const char* P;
            const char* End;

            void Space() {
                while (P < End && (*P == ' ' || *P == '\t' || *P == '\r' || *P == '\n')) P++;
            }

            bool Parse(Json& Out) {
                Space();
                if (P >= End) return false;
                if (*P == '{') {
                    Out.Type = Json::Object;
                    P++;
                    Space();
                    if (P < End && *P == '}') { P++; return true; }
                    while (P < End) {
                        Json Key;
                        Space();
                        if (!Parse(Key) || Key.Type != Json::String) return false;
                        Space();
                        if (P >= End || *P != ':') return false;
                        P++;
                        Json Value;
                        if (!Parse(Value)) return false;
                        Out.Fields.emplace_back(std::move(Key.S), std::move(Value));
                        Space();
                        if (P < End && *P == ',') { P++; continue; }
                        if (P < End && *P == '}') { P++; return true; }
                        return false;
                    }
                    return false;
                }
                if (*P == '[') {
                    Out.Type = Json::Array;
                    P++;
                    Space();
                    if (P < End && *P == ']') { P++; return true; }
                    while (P < End) {
                        Json Value;
                        if (!Parse(Value)) return false;
                        Out.Items.push_back(std::move(Value));
                        Space();
                        if (P < End && *P == ',') { P++; continue; }
                        if (P < End && *P == ']') { P++; return true; }
                        return false;
                    }
                    return false;
                }
                if (*P == '"') {
                    Out.Type = Json::String;
                    P++;
                    while (P < End && *P != '"') {
                        if (*P == '\\' && P + 1 < End) {
                            P++;
                            if (*P == 'u' && P + 4 < End) {
                                Out.S += static_cast<char>(std::strtol(std::string(P + 1, 4).c_str(), nullptr, 16));
                                P += 5;
                                continue;
                            }
                        }
                        Out.S += *P++;
                    }
                    if (P >= End) return false;
                    P++;
                    return true;
                }
                if (End - P >= 4 && std::strncmp(P, "null", 4) == 0) {
                    P += 4;
                    return true;
                }
                char* Stop = nullptr;
                Out.N = std::strtod(P, &Stop);
                if (Stop == P) return false;
                Out.Type = Json::Number;
                P = Stop;
                return true;
            }
        };
    }

    bool ParseJson(const std::string& Text, Json& Out) {
        Reader In{Text.data(), Text.data() + Text.size()};
        return In.Parse(Out);
    }

    std::vector<std::string> ReadLines(const std::filesystem::path& File) {
        std::vector<std::string> Lines;
        std::ifstream In(File, std::ios::binary);
        std::string Line;
        while (std::getline(In, Line)) {
            if (!Line.empty()) Lines.push_back(std::move(Line));
        }
        return Lines;
    }

    void AppendLine(const std::filesystem::path& File, const std::string& Line) {
        std::ofstream Out(File, std::ios::binary | std::ios::app);
        Out << Line << "\n";
    }

    void WriteFile(const std::filesystem::path& File, const std::string& Text) {
        std::ofstream Out(File, std::ios::binary | std::ios::trunc);
        Out << Text;
    }

    std::wstring Wide(const std::string& Text) {
        if (Text.empty()) return {};
        const int Size = MultiByteToWideChar(CP_ACP, 0, Text.c_str(), static_cast<int>(Text.size()), nullptr, 0);
        std::wstring Result(Size, L'\0');
        MultiByteToWideChar(CP_ACP, 0, Text.c_str(), static_cast<int>(Text.size()), Result.data(), Size);
        return Result;
    }

    std::string Utf8(const std::wstring& Text) {
        if (Text.empty()) return {};
        const int Size = WideCharToMultiByte(CP_UTF8, 0, Text.c_str(), static_cast<int>(Text.size()), nullptr, 0, nullptr, nullptr);
        std::string Result(Size, '\0');
        WideCharToMultiByte(CP_UTF8, 0, Text.c_str(), static_cast<int>(Text.size()), Result.data(), Size, nullptr, nullptr);
        return Result;
    }

    std::wstring FromUtf8(const std::string& Text) {
        if (Text.empty()) return {};
        const int Size = MultiByteToWideChar(CP_UTF8, 0, Text.c_str(), static_cast<int>(Text.size()), nullptr, 0);
        std::wstring Result(Size, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, Text.c_str(), static_cast<int>(Text.size()), Result.data(), Size);
        return Result;
    }

    std::wstring Compact(const int64_t Value) {
        wchar_t Buffer[32];
        if (Value >= 1'000'000'000) std::swprintf(Buffer, 32, L"%.2fB", Value / 1e9);
        else if (Value >= 1'000'000) std::swprintf(Buffer, 32, L"%.2fM", Value / 1e6);
        else if (Value >= 10'000) std::swprintf(Buffer, 32, L"%.1fK", Value / 1e3);
        else std::swprintf(Buffer, 32, L"%lld", static_cast<long long>(Value));
        return Buffer;
    }

    std::wstring Duration(const int64_t Ms) {
        const int64_t Seconds = std::max<int64_t>(0, Ms / 1000);
        wchar_t Buffer[32];
        if (Seconds >= 3600) std::swprintf(Buffer, 32, L"%lld:%02lld:%02lld", Seconds / 3600, Seconds / 60 % 60, Seconds % 60);
        else std::swprintf(Buffer, 32, L"%lld:%02lld", Seconds / 60, Seconds % 60);
        return Buffer;
    }

    std::wstring When(const int64_t Ms) {
        const std::time_t Seconds = static_cast<std::time_t>(Ms / 1000);
        std::tm Local{};
        localtime_s(&Local, &Seconds);
        wchar_t Buffer[32];
        std::wcsftime(Buffer, 32, L"%d.%m %H:%M", &Local);
        return Buffer;
    }

    std::wstring WhenWithYear(const int64_t Ms) {
        const std::time_t Seconds = static_cast<std::time_t>(Ms / 1000);
        std::tm Local{};
        localtime_s(&Local, &Seconds);
        wchar_t Buffer[32];
        std::wcsftime(Buffer, 32, L"%d.%m.%Y %H:%M", &Local);
        return Buffer;
    }

    std::wstring Ago(const int64_t Ms) {
        const auto Day = [](const int64_t At) {
            const std::time_t Seconds = static_cast<std::time_t>(At / 1000);
            std::tm Local{};
            localtime_s(&Local, &Seconds);
            Local.tm_hour = 12;
            Local.tm_min = Local.tm_sec = 0;
            return static_cast<int64_t>(std::mktime(&Local) / 86400);
        };
        const int64_t Days = Day(NowMs()) - Day(Ms);
        if (Days <= 0) return L"Today " + WhenWithYear(Ms).substr(11);
        if (Days == 1) return L"Yesterday";
        if (Days < 7) return std::to_wstring(Days) + L" days ago";
        if (Days < 14) return L"A week ago";
        return WhenWithYear(Ms).substr(0, 10);
    }

    void CopyToClipboard(const std::wstring& Text) {
        if (!OpenClipboard(nullptr)) return;
        EmptyClipboard();
        const size_t Bytes = (Text.size() + 1) * sizeof(wchar_t);
        if (HGLOBAL Memory = GlobalAlloc(GMEM_MOVEABLE, Bytes)) {
            if (void* Data = GlobalLock(Memory)) {
                std::memcpy(Data, Text.c_str(), Bytes);
                GlobalUnlock(Memory);
                if (!SetClipboardData(CF_UNICODETEXT, Memory)) GlobalFree(Memory);
            } else {
                GlobalFree(Memory);
            }
        }
        CloseClipboard();
    }

    std::wstring Percent(const int64_t Part, const int64_t Whole) {
        if (Whole <= 0) return L"-";
        return std::to_wstring(Part * 100 / Whole) + L"%";
    }

    std::wstring Fit(const std::wstring& Text, const int Width) {
        if (WidgetKit::MeasureText(1, Text.c_str()) <= Width) return Text;
        std::wstring Cut = Text;
        while (!Cut.empty() && WidgetKit::MeasureText(1, (Cut + L"..").c_str()) > Width) Cut.pop_back();
        return Cut + L"..";
    }

    std::wstring SpName(const int Morph) {
        if (Morph <= 0) return L"-";
        if (GameData::IsSp(Morph)) {
            if (std::wstring Name = GameData::SpName(Morph); !Name.empty()) return Name;
        }
        if (const GameData::SpCard* Card = GameData::FindSp(Morph)) return Card->Name;
        return GameData::IsSp(Morph) ? L"SP #" + std::to_wstring(Morph) : L"Mount";
    }

    namespace {
        bool Loaded(bool& Done, std::chrono::steady_clock::time_point& LastAttempt, bool (*Load)()) {
            const auto Now = std::chrono::steady_clock::now();
            if (!Done && (LastAttempt == std::chrono::steady_clock::time_point{} || Now - LastAttempt > std::chrono::seconds(5))) {
                LastAttempt = Now;
                Done = Load();
            }
            return Done;
        }
    }

    int SkillKey(const int SkillVnum, const long Effect, const int Card) {
        if (SkillVnum < 0 && Card > 0) return -1000000 - Card;
        return SkillVnum >= 0 || Effect <= 0 ? SkillVnum : static_cast<int>(-Effect);
    }

    static int ExtraHitCard(int Key) { return Key < -1000000 ? -Key - 1000000 : 0; }

    std::wstring SkillLabel(const int SkillVnum) {
        if (const int Card = ExtraHitCard(SkillVnum)) {
            auto Name = GameData::CardName(Card);
            if (!Name.empty()) return Name;
        }
        if (SkillVnum == -1) return L"Extra damage";
        if (SkillVnum < -1) return L"Extra damage (effect " + std::to_wstring(-SkillVnum) + L")";
        static bool Done = false;
        static std::chrono::steady_clock::time_point LastAttempt;
        Loaded(Done, LastAttempt, &SkillCatalog::Load);
        const SkillCatalog::Skill* Skill = SkillCatalog::Find(SkillVnum);
        if (Skill && !Skill->Name.empty()) return Skill->Name;
        return L"Skill " + std::to_wstring(SkillVnum);
    }

    int16_t SkillIcon(const int SkillVnum) {
        if (const int Card = ExtraHitCard(SkillVnum)) return GameData::CardIcon(Card);
        SkillLabel(SkillVnum);
        const SkillCatalog::Skill* Skill = SkillCatalog::Find(SkillVnum);
        return Skill ? Skill->Icon : static_cast<int16_t>(-1);
    }

    std::wstring MapLabel(const int MapId) {
        static bool Done = false;
        static std::chrono::steady_clock::time_point LastAttempt;
        Loaded(Done, LastAttempt, &MapCatalog::Load);
        std::wstring Name = MapCatalog::Name(MapId);
        return Name.empty() ? L"Map " + std::to_wstring(MapId) : Name;
    }

    namespace {
        constexpr ptrdiff_t VmtClassName = GameClass::VmtClassName;

        bool Copy(void* Out, const uintptr_t Address, const size_t Size) {
            __try {
                std::memcpy(Out, reinterpret_cast<const void*>(Address), Size);
                return true;
            } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
                return false;
            }
        }

        bool IsClass(const void* Object, const char* Name) {
            uintptr_t Vmt = 0, NamePtr = 0;
            uint8_t Length = 0;
            if (!Copy(&Vmt, reinterpret_cast<uintptr_t>(Object), 4)) return false;
            if (!Copy(&NamePtr, Vmt + VmtClassName, 4) || !Copy(&Length, NamePtr, 1)) return false;
            char Text[256];
            return Length == std::strlen(Name) && Copy(Text, NamePtr + 1, Length) && std::memcmp(Text, Name, Length) == 0;
        }

        void FindMapLabel(const TLBSWidget* Widget, const int32_t Y, const int Depth, std::wstring& Best, int32_t& BestY) {
            if (!Widget || !Widget->isVisible || Depth > 6) return;
            const int32_t Top = Y + Widget->rect.top;
            if (IsClass(Widget, TEWLabel::ClassName)) {
                const wchar_t* Text = static_cast<const TEWLabel*>(Widget)->labelText;
                if (Text && Top < BestY && std::any_of(Text, Text + wcslen(Text), [](const wchar_t C) { return iswalpha(C) != 0; })) {
                    Best = Text;
                    BestY = Top;
                }
            }
            const TLBSWidgetList* List = Widget->childrenList;
            if (!List || !List->list) return;
            for (uint32_t i = 0; i < List->count; i++) FindMapLabel(List->list[i], Top, Depth + 1, Best, BestY);
        }
    }

    TLBSWidget* RootChildOfClass(const TLBSWidget* Root, const char* Name) {
        const TLBSWidgetList* List = Root ? Root->childrenList : nullptr;
        if (!List || !List->list) return nullptr;
        for (uint32_t i = 0; i < List->count; i++) {
            if (List->list[i] && IsClass(List->list[i], Name)) return List->list[i];
        }
        return nullptr;
    }

    std::wstring MinimapMapName(const TLBSWidget* Root) {
        const TLBSWidgetList* List = Root ? Root->childrenList : nullptr;
        if (!List || !List->list) return {};
        for (uint32_t i = 0; i < List->count; i++) {
            const TLBSWidget* Child = List->list[i];
            if (!Child || !IsClass(Child, "TNTMiniMapWidget")) continue;
            std::wstring Name;
            int32_t Y = INT32_MAX;
            FindMapLabel(Child, 0, 0, Name, Y);
            return Name;
        }
        return {};
    }

    TLBSWidget* ChildOfClass(const TLBSWidget* Parent, const char* ClassName, const int Nth) {
        const TLBSWidgetList* Children = Parent ? Parent->childrenList : nullptr;
        if (!Children || !Children->list) return nullptr;
        int Seen = 0;
        for (uint32_t i = 0; i < Children->count; i++) {
            TLBSWidget* Child = Children->list[i];
            if (Child && IsClass(Child, ClassName) && ++Seen == Nth) return Child;
        }
        return nullptr;
    }

    int InventoryVnum(const TLBSWidget* Root, const int Type, const int Slot) {
        const TLBSWidgetList* Children = Root ? Root->childrenList : nullptr;
        if (!Children || !Children->list || Type < 0 || Type > 2) return 0;
        for (uint32_t i = 0; i < Children->count; i++) {
            const TLBSWidget* Child = Children->list[i];
            if (!Child || !IsClass(Child, "TNTCharacterInventoryInfoWidget")) continue;
            uintptr_t List = 0, Entries = 0;
            uint32_t Count = 0;
            constexpr uintptr_t FirstList = offsetof(TNTCharacterInventoryInfoWidget, lists);
            if (!Copy(&List, reinterpret_cast<uintptr_t>(Child) + FirstList + Type * 4, 4) || !List
                || !Copy(&Entries, List + offsetof(TNTItemList, list), 4) || !Copy(&Count, List + offsetof(TNTItemList, count), 4)
                || Count > 512) return 0;
            for (uint32_t k = 0; k < Count; k++) {
                uintptr_t Record = 0, Item = 0, Definition = 0;
                uint8_t ItemType = 0;
                uint16_t ItemSlot = 0;
                uint32_t Vnum = 0;
                if (!Copy(&Record, Entries + k * 4, 4) || !Record || !Copy(&Item, Record + offsetof(NosSlotRecord, entry), 4) || !Item) continue;
                if (!Copy(&ItemType, Item + offsetof(NosItemEntry, inventoryType), 1) || !Copy(&ItemSlot, Item + offsetof(NosItemEntry, slot), 2)) continue;
                if (ItemType != Type || ItemSlot != Slot) continue;
                if (Copy(&Definition, Item + offsetof(NosItemEntry, definition), 4) && Definition
                    && Copy(&Vnum, Definition + offsetof(NosItemDefinition, vnum), 4)) return static_cast<int>(Vnum);
            }
            return 0;
        }
        return 0;
    }

    TEWGraphicButtonWidget* AddHitArea(const ModHost* Host, TLBSWidget* Parent, const int16_t X, const int16_t Y,
                                       const int16_t Width, const int16_t Height) {
        auto* Area = Widget::Create<TEWGraphicButtonWidget>(Host);
        if (!Area || !Parent) return Area;
        delete[] Area->imageData.atlasFrames;
        Area->imageData.imageName = 1593835585;
        Area->imageData.frameCount = 3;
        Area->imageData.atlasFrames = new AtlasFrame[3]{{0, 0, 1, 1}, {0, 0, 1, 1}, {0, 0, 1, 1}};
        Area->drawMode = 0;
        Area->color = Color(0, 255, 255, 255);
        Area->rect = {X, Y, static_cast<int16_t>(X + Width), static_cast<int16_t>(Y + Height)};
        Area->parent = Parent;
        Parent->childrenList->push_back(Area);
        return Area;
    }

    TEWControlWidget* AddRect(const ModHost* Host, TLBSWidget* Parent, const int16_t X, const int16_t Y, const int16_t Width,
                              const int16_t Height, const Color& Tint) {
        auto* Rect = Widget::Create<TEWControlWidget>(Host);
        if (!Rect) return nullptr;
        delete[] Rect->imageData.atlasFrames;
        Rect->imageData.imageName = 1593835568;
        Rect->imageData.imageWidth = 512;
        Rect->imageData.imageHeight = 512;
        Rect->imageData.frameCount = 1;
        Rect->imageData.atlasFrames = new AtlasFrame[1]{{510, 1, 1, 1}};
        Rect->color = Tint;
        Rect->isInteractable = false;
        Rect->rect = {X, Y, static_cast<int16_t>(X + Width), static_cast<int16_t>(Y + Height)};
        if (Parent) {
            Rect->parent = Parent;
            Parent->childrenList->push_back(Rect);
        }
        return Rect;
    }

    void SetColor(TEWControlWidget* Rect, const Color& Tint) {
        if (Rect && std::memcmp(&Rect->color, &Tint, sizeof(Color)) != 0) Rect->color = Tint;
    }

    bool Hovered(const TEWGraphicButtonWidget* Area) {
        if (!Area || !Area->hovered) return false;
        for (const TLBSWidget* At = Area; At; At = At->parent) {
            if (!At->isVisible) return false;
        }
        return true;
    }

    TEWLabel* AddLabel(const ModHost* Host, TLBSWidget* Parent, const int16_t X, const int16_t Y, const int16_t Width,
                       const uint8_t Align) {
        TEWLabel* Label = Widget::Create<TEWLabel>(Host);
        if (!Label) return nullptr;
        Label->rect = {X, Y, static_cast<int16_t>(X + Width), static_cast<int16_t>(Y + 30)};
        Label->textAlignment = Align;
        Label->pxPerLine = Width;
        Label->SetText(L"");
        Label->parent = Parent;
        Parent->childrenList->push_back(Label);
        return Label;
    }

    void SetText(TEWLabel* Label, const std::wstring& Text, const Color& Tint, const int Width) {
        if (!Label) return;
        Label->SetText(Fit(Text, Width).c_str());
        Label->textColor = Tint;
    }

    void Show(TLBSWidget* Widget, const bool Visible) {
        if (Widget && Widget->isVisible != Visible) Widget->isVisible = Visible;
    }

    bool OnTop(const TLBSWidget* Widget, const int32_t X, const int32_t Y) {
        if (!Widget) return false;
        for (const TLBSWidget* At = Widget; At->parent; At = At->parent) {
            if (!At->isVisible) return false;
            const TLBSWidget* Parent = At->parent;
            const TLBSWidgetList* Siblings = Parent->childrenList;
            if (!Siblings) continue;
            int32_t Left = 0, Top = 0;
            for (const TLBSWidget* P = Parent; P; P = P->parent) {
                Left += P->rect.left;
                Top += P->rect.top;
            }
            const int32_t Index = Siblings->index_of(const_cast<TLBSWidget*>(At));
            if (Index < 0) continue;
            for (uint32_t i = static_cast<uint32_t>(Index) + 1; i < Siblings->count; i++) {
                const TLBSWidget* Other = Siblings->list[i];
                if (!Other || !Other->isVisible || !Other->isInteractable) continue;
                if (X >= Left + Other->rect.left && X < Left + Other->rect.right && Y >= Top + Other->rect.top && Y < Top + Other->rect.bottom) {
                    return false;
                }
            }
        }
        return true;
    }

    bool OnTop(const TLBSWidget* Widget, const TickContext& Context) {
        return OnTop(Widget, Context.mouseX, Context.mouseY);
    }

    bool OverWindow(const TLBSWidget* Inside, const TickContext& Context) {
        const TLBSWidget* Window = Inside;
        while (Window && Window->parent && Window->parent->parent) Window = Window->parent;
        if (!Window) return false;
        return Over(Window, static_cast<int16_t>(Window->rect.right - Window->rect.left),
                    static_cast<int16_t>(Window->rect.bottom - Window->rect.top), Context);
    }

    bool Over(const TLBSWidget* Widget, const int16_t Width, const int16_t Height, const TickContext& Context) {
        if (!Widget) return false;
        int32_t X = 0, Y = 0;
        for (const TLBSWidget* At = Widget; At; At = At->parent) {
            X += At->rect.left;
            Y += At->rect.top;
        }
        return Context.mouseX >= X && Context.mouseX < X + Width && Context.mouseY >= Y && Context.mouseY < Y + Height;
    }

    TEWControlWidget* AddSprite(const ModHost* Host, TLBSWidget* Parent, const int16_t X, const int16_t Y, const int16_t Width,
                                const int16_t Height, const uint32_t Atlas, const int16_t FrameX, const int16_t FrameY) {
        TEWControlWidget* Sprite = AddRect(Host, Parent, X, Y, Width, Height, Plain);
        if (!Sprite) return nullptr;
        Sprite->imageData.imageName = Atlas;
        Sprite->imageData.atlasFrames[0] = {FrameX, FrameY, Width, Height};
        return Sprite;
    }

    const wchar_t* RarityWord(const int Rare) {
        static const wchar_t* Words[] = {L"Damaged", L"Low-level", L"", L"Useful:", L"Good:", L"High quality:", L"Excellent:", L"Ancient:",
                                         L"Mysterious:", L"Legendary:", L"Phenomenal:"};
        return Rare >= -2 && Rare <= 8 ? Words[Rare + 2] : L"";
    }

    Color RarityColor(const int Rare) {
        static const Color Colors[] = {Color(255, 255, 144, 133), Color(255, 255, 168, 204), Plain, Color(255, 192, 189, 252),
                                       Color(255, 114, 255, 133), Color(255, 145, 205, 255), Color(255, 14, 249, 2),
                                       Color(255, 248, 226, 179), Color(255, 254, 221, 2), Color(255, 178, 243, 4), Color(255, 255, 94, 0)};
        return Rare >= -2 && Rare <= 8 ? Colors[Rare + 2] : Plain;
    }

    void Table::Build(const ModHost* Host, TLBSWidget* Parent, const int16_t X, const int16_t Y, const int16_t TableWidth,
                      const int RowCount, const int16_t RowStep, const int ColumnCount) {
        Left = X;
        Top = Y;
        Width = TableWidth;
        Step = RowStep;
        HeaderStep = RowStep;
        for (auto& Label : Header) Label = AddLabel(Host, Parent, X, Y, 10);
        const int Columns = std::clamp(ColumnCount, 1, MaxColumns);
        Cells.assign(RowCount, std::vector<TEWLabel*>(Columns, nullptr));
        Texts.assign(RowCount, std::vector<std::pair<std::wstring, Color>>(Columns, {L"", Plain}));
        for (int Row = 0; Row < RowCount; Row++) {
            const auto RowY = static_cast<int16_t>(RowTop(Row) + 2 + (Step - 17) / 2);
            for (auto& Label : Cells[Row]) Label = AddLabel(Host, Parent, X, RowY, 10);
        }
        Shown = RowCount;
        Hits.assign(RowCount, nullptr);
        for (int Row = 0; Row < RowCount; Row++) Hits[Row] = AddHitArea(Host, Parent, X, RowTop(Row), TableWidth, Step);
        BuildHeaderHits(Host, Parent);
        HeaderClicks = true;
    }

    namespace {
        int16_t TextNeed(const std::wstring& Text, const int Indent) {
            return static_cast<int16_t>(Text.empty() ? 0 : WidgetKit::MeasureText(1, Text.c_str()) + Indent + 4);
        }

        void SetRect(TLBSWidget* Widget, const int16_t X, const int16_t Y, const int16_t W, const int16_t H) {
            if (!Widget) return;
            if (Widget->rect.left == X && Widget->rect.top == Y && Widget->rect.right == X + W && Widget->rect.bottom == Y + H) return;
            Widget->rect = {X, Y, static_cast<int16_t>(X + W), static_cast<int16_t>(Y + H)};
        }
    }

    void Table::SetColumns(const std::vector<Column>& Columns, const int DefaultSort) {
        ColumnCount = std::min(static_cast<int>(Columns.size()), MaxColumns);
        Key.clear();
        for (int C = 0; C < ColumnCount; C++) Key += (C ? std::wstring(Columns[C].Name) : L"") + L"|" + std::to_wstring(Columns[C].Width) + L"|";
        Memo& M = Memos[Key];
        for (int C = 0; C < MaxColumns; C++) {
            const bool Used = C < ColumnCount;
            Requested[C] = Used ? Columns[C].Width : 0;
            Aligns[C] = Used ? Columns[C].Align : 1;
            Indents[C] = Used ? Columns[C].Indent : 0;
            Sorts[C] = Used ? Columns[C].Sort : SortFirst::Never;
            HeaderNames[C] = Used ? Columns[C].Name : L"";
            if (Used) M.Needed[C] = std::max(M.Needed[C], TextNeed(HeaderNames[C], 0));
        }
        if (!M.Picked) M.SortColumn = DefaultSort < ColumnCount ? DefaultSort : -1;
        if (M.SortColumn >= ColumnCount) M.SortColumn = -1;
        for (auto& Row : Texts) {
            for (auto& Cell : Row) Cell = {L"", Plain};
        }
        Layout();
        ClearRows();
    }

    void Table::Layout() {
        const Memo& M = Memory();
        int16_t W[MaxColumns]{};
        if (ColumnCount > 0) {
            int Share[MaxColumns]{};
            int X = Left, ShareSum = 0, NeedSum = 0;
            for (int C = 0; C < ColumnCount; C++) {
                Share[C] = Requested[C] ? Requested[C] : std::max(10, Left + Width - X);
                X += Share[C] + 4;
                ShareSum += Share[C];
                W[C] = static_cast<int16_t>(std::max<int>(M.Needed[C], 16));
                NeedSum += W[C];
            }
            const int Room = Width - 4 * (ColumnCount - 1);
            if (NeedSum <= Room) {
                const int Extra = Room - NeedSum;
                int Given = 0;
                for (int C = 0; C < ColumnCount; C++) {
                    const int Add = ShareSum > 0 ? Extra * Share[C] / ShareSum : 0;
                    W[C] = static_cast<int16_t>(W[C] + Add);
                    Given += Add;
                }
                W[ColumnCount - 1] = static_cast<int16_t>(W[ColumnCount - 1] + Extra - Given);
            } else {
                int Flex = 0;
                for (int C = 0; C < ColumnCount; C++) {
                    if (Aligns[C] == 1) {
                        Flex = C;
                        break;
                    }
                }
                W[Flex] = static_cast<int16_t>(std::max(40, W[Flex] - (NeedSum - Room)));
            }
        }
        bool Changed = false;
        int16_t X = Left;
        for (int C = 0; C < MaxColumns; C++) {
            const bool Used = C < ColumnCount;
            const int16_t ColumnW = Used ? W[C] : 0;
            if (Widths[C] != ColumnW || Lefts[C] != X) Changed = true;
            Widths[C] = ColumnW;
            Lefts[C] = X;
            const int16_t Indent = Used ? std::min<int16_t>(Indents[C], static_cast<int16_t>(std::max<int16_t>(ColumnW - 1, 0))) : 0;
            auto Move = [&](TEWLabel* Label, const int16_t Shift) {
                if (!Label) return;
                const auto CellW = std::max<int16_t>(static_cast<int16_t>(ColumnW - Shift), 1);
                SetRect(Label, static_cast<int16_t>(X + Shift), Label->rect.top, CellW, 30);
                if (Label->pxPerLine != CellW) Label->pxPerLine = CellW;
                if (Label->textAlignment != Aligns[C]) Label->textAlignment = Aligns[C];
                Show(Label, Used);
            };
            Move(Header[C], 0);
            for (int Row = 0; Row < static_cast<int>(Cells.size()); Row++) {
                if (C >= static_cast<int>(Cells[Row].size())) continue;
                Move(Cells[Row][C], Indent);
                const auto& [Text, Tint] = Texts[Row][C];
                if (Used && !Text.empty()) SetText(Cells[Row][C], Text, Tint, std::max(1, ColumnW - Indent));
            }
            if (TEWGraphicButtonWidget* Hit = HeaderHits[C]) {
                SetRect(Hit, X, Top, std::max<int16_t>(ColumnW, 1), HeaderStep);
                Show(Hit, Used && HeaderClicks && Active && Sorts[C] != SortFirst::Never);
            }
            if (Used) X = static_cast<int16_t>(X + ColumnW + 4);
        }
        for (int Row = 0; Row < static_cast<int>(Hits.size()); Row++) SetRect(Hits[Row], Left, RowTop(Row), Width, Step);
        Tint();
        if (Changed) Moved = true;
    }

    void Table::Tint() {
        const int Sorted = Memory().SortColumn;
        for (int C = 0; C < ColumnCount; C++) SetText(Header[C], HeaderNames[C], C == Sorted ? Gold : Hint, std::max<int16_t>(Widths[C], 1));
    }

    void Table::Set(const int Row, const int Column, const std::wstring& Text, const Color& Tint) {
        if (Row < 0 || Row >= Rows() || Column < 0 || Column >= MaxColumns || !Widths[Column]) return;
        if (Column >= static_cast<int>(Cells[Row].size())) return;
        Texts[Row][Column] = {Text, Tint};
        const int16_t Need = TextNeed(Text, Indents[Column]);
        if (Need > Memory().Needed[Column]) {
            Memos[Key].Needed[Column] = Need;
            if (Need > Widths[Column]) {
                Layout();
                return;
            }
        }
        const int16_t Indent = std::min<int16_t>(Indents[Column], static_cast<int16_t>(Widths[Column] - 1));
        SetText(Cells[Row][Column], Text, Tint, std::max(1, Widths[Column] - Indent));
    }

    void Table::ClearRows() {
        for (int Row = 0; Row < static_cast<int>(Cells.size()); Row++) {
            for (int C = 0; C < static_cast<int>(Cells[Row].size()); C++) {
                if (Cells[Row][C]) Cells[Row][C]->SetText(L"");
                Texts[Row][C] = {L"", Plain};
            }
        }
    }

    int Table::RowAt(const TickContext&) const {
        if (!Active) return -1;
        for (int Row = 0; Row < static_cast<int>(Hits.size()); Row++) {
            if (Hovered(Hits[Row])) return Row;
        }
        return -1;
    }

    bool Table::OverCell(const int Row, const int Column, const TickContext& Context) const {
        if (Row < 0 || Row >= Rows() || Column < 0 || Column >= MaxColumns || !Widths[Column]) return false;
        if (Column >= static_cast<int>(Cells[Row].size())) return false;
        return RowAt(Context) == Row && Over(Cells[Row][Column], Widths[Column], Step, Context);
    }

    bool Table::Contains(const TickContext& Context) const {
        return RowAt(Context) >= 0;
    }

    void Table::SetActive(const bool Value) {
        if (Active == Value) return;
        Active = Value;
        for (int Row = 0; Row < static_cast<int>(Hits.size()); Row++) {
            if (Hits[Row]) Hits[Row]->isVisible = Value && Row < Shown;
        }
        for (int C = 0; C < MaxColumns; C++) Show(HeaderHits[C], Value && HeaderClicks && C < ColumnCount && Sorts[C] != SortFirst::Never);
    }

    void Table::SetRows(const int16_t Y, const int16_t RowStep) {
        if (Y == Top && RowStep == Step) return;
        Top = Y;
        Step = RowStep;
        auto MoveTo = [](TLBSWidget* Widget, const int16_t NewTop, const int16_t Height) {
            if (!Widget) return;
            Widget->rect.top = NewTop;
            Widget->rect.bottom = static_cast<int16_t>(NewTop + Height);
        };
        for (TEWLabel* Label : Header) {
            if (Label) MoveTo(Label, Top, static_cast<int16_t>(Label->rect.bottom - Label->rect.top));
        }
        for (TEWGraphicButtonWidget* Hit : HeaderHits) MoveTo(Hit, Top, HeaderStep);
        for (int Row = 0; Row < static_cast<int>(Cells.size()); Row++) {
            const auto LabelY = static_cast<int16_t>(RowTop(Row) + 2 + (Step - 17) / 2);
            for (TEWLabel* Label : Cells[Row]) {
                if (Label) MoveTo(Label, LabelY, static_cast<int16_t>(Label->rect.bottom - Label->rect.top));
            }
            if (Row < static_cast<int>(Hits.size())) MoveTo(Hits[Row], RowTop(Row), Step);
        }
    }

    void Table::SetShownRows(const int Count) {
        if (Count == Shown) return;
        Shown = Count;
        for (int Row = 0; Row < static_cast<int>(Hits.size()); Row++) Show(Hits[Row], Active && Row < Shown);
    }

    void Table::BuildHeaderHits(const ModHost* Host, TLBSWidget* Parent) {
        if (HitsBuilt) return;
        HitsBuilt = true;
        for (auto& Hit : HeaderHits) {
            Hit = AddHitArea(Host, Parent, Left, Top, 1, Step);
            Show(Hit, false);
        }
    }

    void Table::SetHeaderClicks(const bool On) {
        if (HeaderClicks == On) return;
        HeaderClicks = On;
        for (int C = 0; C < MaxColumns; C++) Show(HeaderHits[C], On && Active && C < ColumnCount && Sorts[C] != SortFirst::Never);
    }

    int Table::HeaderAt() const {
        if (!Active || !HeaderClicks) return -1;
        for (int C = 0; C < ColumnCount; C++) {
            if (Widths[C] && Hovered(HeaderHits[C])) return C;
        }
        return -1;
    }

    bool Table::HeaderClicked() {
        const int C = HeaderAt();
        if (C < 0 || Sorts[C] == SortFirst::Never) return false;
        Memo& M = Memos[Key];
        M.Picked = true;
        if (M.SortColumn == C) {
            M.Flipped = !M.Flipped;
        } else {
            M.SortColumn = C;
            M.Flipped = false;
        }
        Tint();
        return true;
    }

    void Table::SetHeaderTint(const int Column, const Color& Tint) {
        if (Column < 0 || Column >= MaxColumns || !Widths[Column]) return;
        SetText(Header[Column], HeaderNames[Column], Tint, Widths[Column]);
    }

    void Table::Forget() {
        for (auto& Label : Header) Label = nullptr;
        for (auto& Hit : HeaderHits) Hit = nullptr;
        HitsBuilt = false;
        HeaderClicks = false;
        Cells.clear();
        Texts.clear();
        Hits.clear();
        Active = true;
        ColumnCount = 0;
    }

    void Pager::Build(const ModHost* Host, TLBSWidget* Parent, const int16_t CenterX, const int16_t Y) {
        Prev = AddLabel(Host, Parent, static_cast<int16_t>(CenterX - 50), Y, 20);
        Text = AddLabel(Host, Parent, static_cast<int16_t>(CenterX - 30), Y, 60, 3);
        Next = AddLabel(Host, Parent, static_cast<int16_t>(CenterX + 34), Y, 20);
        Range = AddLabel(Host, Parent, static_cast<int16_t>(CenterX + 58), Y, 160);
        PrevHit = AddHitArea(Host, Parent, static_cast<int16_t>(CenterX - 50), Y, 20, 16);
        NextHit = AddHitArea(Host, Parent, static_cast<int16_t>(CenterX + 34), Y, 20, 16);
    }

    void Pager::Center(const int16_t CenterX) {
        const int16_t Offsets[] = {-50, -30, 34, 58};
        TEWLabel* Parts[] = {Prev, Text, Next, Range};
        for (int i = 0; i < 4; i++) {
            if (!Parts[i]) continue;
            const int16_t W = static_cast<int16_t>(Parts[i]->rect.right - Parts[i]->rect.left);
            Parts[i]->rect.left = static_cast<int16_t>(CenterX + Offsets[i]);
            Parts[i]->rect.right = static_cast<int16_t>(Parts[i]->rect.left + W);
        }
        if (PrevHit) PrevHit->MoveTo(static_cast<int16_t>(CenterX + Offsets[0]), PrevHit->rect.top);
        if (NextHit) NextHit->MoveTo(static_cast<int16_t>(CenterX + Offsets[2]), NextHit->rect.top);
    }

    void Pager::Update(const int Page, const int Pages) {
        SetText(Range, L"", Hint, 160);
        SetText(Text, Pages > 1 ? std::to_wstring(Page + 1) + L" / " + std::to_wstring(Pages) : L"", Hint, 60);
        SetText(Prev, Page > 0 ? L"<" : L"", Plain, 20);
        SetText(Next, Page + 1 < Pages ? L">" : L"", Plain, 20);
        if (PrevHit && PrevHit->isVisible != (Page > 0)) PrevHit->isVisible = Page > 0;
        if (NextHit && NextHit->isVisible != (Page + 1 < Pages)) NextHit->isVisible = Page + 1 < Pages;
    }

    void Pager::Update(const int Page, const int Pages, const int PerPage, const int Total) {
        SetText(Text, Pages > 1 ? std::to_wstring(Page + 1) + L" / " + std::to_wstring(Pages) : L"", Hint, 60);
        SetText(Prev, Page > 0 ? L"<" : L"", Plain, 20);
        SetText(Next, Page + 1 < Pages ? L">" : L"", Plain, 20);
        if (PrevHit && PrevHit->isVisible != (Page > 0)) PrevHit->isVisible = Page > 0;
        if (NextHit && NextHit->isVisible != (Page + 1 < Pages)) NextHit->isVisible = Page + 1 < Pages;
        std::wstring Shown;
        if (Pages > 1 && PerPage > 0 && Total > 0) {
            const int First = Page * PerPage + 1;
            const int Last = std::min(Total, First + PerPage - 1);
            Shown = std::to_wstring(First) + L" - " + std::to_wstring(Last) + L" of " + std::to_wstring(Total);
        }
        SetText(Range, Shown, Hint, 160);
    }

    int Pager::Clicked(const TickContext&) const {
        if (Hovered(PrevHit)) return -1;
        if (Hovered(NextHit)) return 1;
        return 0;
    }

    void Pager::Forget() {
        Prev = Text = Next = Range = nullptr;
        PrevHit = NextHit = nullptr;
    }

    bool Clicks::Pressed() {
        const bool Down = (GetAsyncKeyState(Key) & 0x8000) != 0;
        const bool Pressed = Down && !WasDown;
        WasDown = Down;
        return Pressed;
    }
}

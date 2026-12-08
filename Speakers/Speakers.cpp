#define NOMINMAX
#include <windows.h>

#include "Features.h"
#include "Records.h"
#include "GameData.h"
#include "GameHint.h"
#include "WidgetKit.h"
#include "TLBSWidget.h"
#include "TEWLabel.h"
#include "TNTIconWidget.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace Speakers {
    namespace {
        using namespace Records;

        enum Category { Equipment = 0, Specialist = 1, PartnerSp = 2, OtherItem = 3 };

        struct Post {
            int64_t At = 0;
            long Seller = 0;
            std::string Name;
            int Vnum = 0;
            std::string Message;
            std::string Info;
            int Key = 0;
            int Kind = 3;
            int Rare = 0;
            int Upgrade = -1;
            int Perfection = -1;
            int Deal = 0;
            bool OnBazaar = false;
        };

        struct Listing {
            long Seller = 0;
            int Vnum = 0;
            std::vector<int> Posts;
        };

        enum Deal { Selling = 0, Buying = 1, Trading = 2, SellingNd = 3, BuyingNd = 4, DealCount };

        std::vector<std::string> Words(const std::string& Message) {
            std::vector<std::string> Result;
            std::string Word;
            for (const char C : Message + " ") {
                if (std::isalnum(static_cast<unsigned char>(C))) {
                    Word += static_cast<char>(std::tolower(static_cast<unsigned char>(C)));
                } else if (!Word.empty()) {
                    Result.push_back(std::move(Word));
                    Word.clear();
                }
            }
            return Result;
        }

        void ReadMessage(const std::string& Message, int& DealOut, bool& Bazaar) {
            const auto W = Words(Message);
            auto Is = [](const std::string& X, std::initializer_list<const char*> Set) {
                for (const char* S : Set) {
                    if (X == S) return true;
                }
                return false;
            };
            const auto BuyWords = {"wtb", "buy", "buying", "lf", "compro", "kaufe", "cumpar"};
            const auto SellWords = {"wts", "sell", "selling", "vendo", "verkaufe", "vand"};
            const auto TradeWords = {"wtt", "trade", "swap", "change"};
            Bazaar = false;
            int Nd = -1, Sell = -1, Buy = -1, Trade = -1;
            for (int i = 0; i < static_cast<int>(W.size()); i++) {
                const std::string& X = W[i];
                if (Is(X, {"nb", "bazar", "bazaar", "nosbazaar", "listed"})) Bazaar = true;
                if (Nd < 0 && (Is(X, {"nd", "nosdollar", "nosdollars"}) || (X == "no" && i + 1 < static_cast<int>(W.size()) && W[i + 1].rfind("dollar", 0) == 0))) Nd = i;
                if (Sell < 0 && Is(X, SellWords)) Sell = i;
                if (Buy < 0 && Is(X, BuyWords)) Buy = i;
                if (Trade < 0 && Is(X, TradeWords)) Trade = i;
            }
            if (Nd >= 0) {
                int Way = -1;
                for (int i = Nd - 1; i >= 0 && Way < 0; i--) {
                    if (Is(W[i], BuyWords)) Way = BuyingNd;
                    else if (Is(W[i], SellWords)) Way = SellingNd;
                }
                DealOut = Way >= 0 ? Way : SellingNd;
            } else if (Sell >= 0) {
                DealOut = Selling;
            } else if (Buy >= 0) {
                DealOut = Buying;
            } else if (Trade >= 0) {
                DealOut = Trading;
            } else {
                DealOut = Selling;
            }
        }

        std::vector<std::string> SplitInfo(const std::string& Info) { return Split(Info, ' '); }

        const ModHost* Host = nullptr;
        std::vector<Post> History;
        std::vector<Listing> Listings;
        std::map<std::pair<long, int>, int> ListingOf;
        int Revision = 0;

        std::filesystem::path HistoryFile() { return DataDir() / L"speakers.jsonl"; }

        std::string ToJson(const Post& P) {
            std::string J = "{\"at\":" + std::to_string(P.At) + ",\"id\":" + std::to_string(P.Seller) + ",\"name\":";
            Escape(J, P.Name);
            J += ",\"vnum\":" + std::to_string(P.Vnum) + ",\"msg\":";
            Escape(J, P.Message);
            J += ",\"info\":";
            Escape(J, P.Info);
            return J + "}";
        }

        void Analyze(Post& P) {
            P.Key = P.Vnum;
            const auto Parts = SplitInfo(P.Info);
            const std::string Head = Parts.empty() ? "" : Parts[0];
            P.Kind = Head == "e_info" ? 0 : Head == "slinfo" ? 1 : Head == "pslinfo" ? 2 : 3;
            if (Head == "e_info" && Parts.size() > 14 && Parts[1] == "7" && Parts[3] == "1" && Parts.size() >= 26) {
                P.Kind = 1;
                P.Key = static_cast<int>(Num(Parts[4]));
                P.Upgrade = static_cast<int>(Num(Parts[8]));
                P.Perfection = static_cast<int>(Num(Parts[14]));
            } else if (Head == "slinfo" && Parts.size() > 36) {
                P.Upgrade = static_cast<int>(Num(Parts[28]));
                P.Perfection = static_cast<int>(Num(Parts[36]));
            } else if (Head == "e_info" && Parts.size() > 4) {
                const int Type = static_cast<int>(Num(Parts[1]));
                if (Type == 0 || Type == 1 || Type == 2 || Type == 5) {
                    P.Rare = static_cast<int>(Num(Parts[3]));
                    P.Upgrade = static_cast<int>(Num(Parts[4]));
                }
            }
            ReadMessage(P.Message, P.Deal, P.OnBazaar);
        }

        void Group(const int Index) {
            Analyze(History[Index]);
            const Post& P = History[Index];
            const auto Key = std::make_pair(P.Seller, P.Key);
            auto Found = ListingOf.find(Key);
            if (Found == ListingOf.end()) {
                Found = ListingOf.emplace(Key, static_cast<int>(Listings.size())).first;
                Listings.push_back({P.Seller, P.Key, {}});
            }
            Listings[Found->second].Posts.push_back(Index);
        }

        void Load() {
            History.clear();
            Listings.clear();
            ListingOf.clear();
            for (const std::string& Line : ReadLines(HistoryFile())) {
                Json J;
                if (!ParseJson(Line, J)) continue;
                Post P;
                P.At = J.Int("at");
                P.Seller = static_cast<long>(J.Int("id"));
                P.Name = J.Str("name");
                P.Vnum = static_cast<int>(J.Int("vnum"));
                P.Message = J.Str("msg");
                P.Info = J.Str("info");
                if (!P.Vnum) continue;
                History.push_back(std::move(P));
                Group(static_cast<int>(History.size()) - 1);
            }
            Revision++;
        }

        bool IsInfoHeader(const std::string& Word) {
            return Word == "e_info" || Word == "slinfo" || Word == "pslinfo" || Word == "IconInfo";
        }

        void OnPacket(const std::string& Text) {
            if (Text.rfind("sayitemt ", 0) != 0) return;
            const auto T = Split(Text, ' ');
            if (T.size() < 8 || T[3] != "17") return;
            size_t InfoAt = 7;
            while (InfoAt < T.size() && !IsInfoHeader(T[InfoAt])) InfoAt++;
            Post P;
            P.At = NowMs();
            P.Seller = static_cast<long>(Num(T[2]));
            P.Vnum = static_cast<int>(Num(T[5]));
            P.Name = T[6];
            for (size_t i = 7; i < InfoAt; i++) P.Message += (P.Message.empty() ? "" : " ") + T[i];
            for (size_t i = InfoAt; i < T.size(); i++) P.Info += (P.Info.empty() ? "" : " ") + T[i];
            if (!P.Vnum) return;
            AppendLine(HistoryFile(), ToJson(P));
            History.push_back(std::move(P));
            Group(static_cast<int>(History.size()) - 1);
            Revision++;
        }


        int CategoryOf(const Post& P) { return P.Kind; }

        std::wstring ItemName(const int Vnum) {
            std::wstring Name = Vnum > 0 ? GameData::ItemName(Vnum) : L"";
            return Name.empty() ? L"Item #" + std::to_wstring(Vnum) : Name;
        }

        int16_t ItemIcon(const int Vnum) {
            return Vnum > 0 ? GameData::ItemIcon(Vnum) : static_cast<int16_t>(-1);
        }

        std::wstring Title(const Post& P, Color& Tint) {
            const std::wstring Plus = P.Upgrade > 0 ? L" +" + std::to_wstring(P.Upgrade) : L"";
            if (P.Kind == Specialist) {
                Tint = Gold;
                return ItemName(P.Key) + Plus + (P.Perfection > 0 ? L" (" + std::to_wstring(P.Perfection) + L" perfection)" : L"");
            }
            if (P.Upgrade < 0) {
                Tint = Gold;
                return ItemName(P.Key);
            }
            Tint = RarityColor(P.Rare);
            const std::wstring Word = RarityWord(P.Rare);
            return (Word.empty() ? L"" : Word + L" ") + ItemName(P.Key) + Plus;
        }

        std::wstring DealName(const int Value) {
            switch (Value) {
                case Buying: return L"Buying";
                case Trading: return L"Trading";
                case SellingNd: return L"Selling NosDollar";
                case BuyingNd: return L"Buying NosDollar";
                default: return L"Selling";
            }
        }

        std::wstring DealText(const Post& P) {
            std::wstring Text = DealName(P.Deal);
            if (P.OnBazaar) Text += L" on NosBazaar";
            return Text;
        }

        std::wstring MessageText(const Post& P) {
            std::wstring Text = Wide(P.Message);
            std::replace(Text.begin(), Text.end(), L'|', L' ');
            const std::wstring Item = L"[" + ItemName(P.Key) + L"]";
            for (size_t At = Text.find(L"{%s}"); At != std::wstring::npos; At = Text.find(L"{%s}", At + Item.size())) {
                Text.replace(At, 4, Item);
            }
            while (!Text.empty() && Text.front() == L' ') Text.erase(0, 1);
            while (!Text.empty() && Text.back() == L' ') Text.pop_back();
            return Text.empty() ? Item : Text;
        }

        std::wstring CategoryName(const int Value) {
            switch (Value) {
                case Equipment: return L"Equipment";
                case Specialist: return L"Specialists";
                case PartnerSp: return L"Partner specialists";
                default: return L"Other items";
            }
        }

        std::wstring Span(const int64_t Ms) {
            const int64_t Minutes = std::max<int64_t>(0, Ms / 60'000);
            if (Minutes < 1) return std::to_wstring(std::max<int64_t>(0, Ms / 1000)) + L" s";
            if (Minutes < 60) return std::to_wstring(Minutes) + L" min";
            if (Minutes < 1440) return std::to_wstring(Minutes / 60) + L"h " + std::to_wstring(Minutes % 60) + L"m";
            return std::to_wstring(Minutes / 1440) + L"d " + std::to_wstring(Minutes % 1440 / 60) + L"h";
        }

        const Post& Newest(const Listing& L) { return History[L.Posts.back()]; }


        constexpr int CardCount = 6;
        constexpr int16_t Top = 4;
        constexpr int16_t SideX = 12;
        constexpr int16_t SideWidth = 160;
        constexpr int16_t MainX = SideX + SideWidth + 14;
        constexpr int16_t CardHeight = (ListBottom - (Top + 26)) / CardCount;
        constexpr int16_t CardTextX = 50;
        constexpr int16_t WhenWidth = 110;
        constexpr int16_t CountWidth = 80;
        constexpr int SummaryLines = 2;

        struct Card {
            TLBSWidget* Box = nullptr;
            TNTIconWidget* Icon = nullptr;
            TEWGraphicButtonWidget* Hit = nullptr;
            TEWLabel* Name = nullptr;
            TEWLabel* Count = nullptr;
            TEWLabel* When = nullptr;
            TEWLabel* Message = nullptr;
            TEWLabel* Seller = nullptr;
        };

        constexpr int FilterCount = 4;
        enum FilterKind { CategoryFilter, DealFilter, ItemFilter, SellerFilter };

        enum ExtraKind { ClassExtra, GearUpgradeExtra, RareExtra, SpUpgradeExtra, PerfectionExtra, ExtraCount };
        struct ExtraFilter {
            const wchar_t* Name;
            std::vector<const wchar_t*> Choices;
            bool ForEquipment;
            bool ForSpecialist;
        };
        const ExtraFilter Extras[ExtraCount] = {
            {L"Class", {L"Any class", L"Adventurer", L"Swordsman", L"Archer", L"Mage", L"Martial artist"}, true, false},
            {L"Upgrade, at least", {L"5", L"7", L"8", L"10"}, true, false},
            {L"Rarity, at least", {L"5", L"6", L"7", L"8"}, true, false},
            {L"Upgrade, at least", {L"10", L"15", L"18", L"20"}, false, true},
            {L"Perfection, at least", {L"50", L"80", L"90", L"100"}, false, true},
        };
        int ExtraValues[ExtraCount]{0, -1, -1, -1, -1};
        std::wstring ExtraTexts[ExtraCount];
        WidgetKit::Dropdown* ExtraPickers[ExtraCount]{};
        TEWLabel* ExtraNames[ExtraCount]{};
        WidgetKit::Tab ClearExtrasButtons[2];

        TLBSWidget* PageWidget = nullptr;
        int16_t MainWidth = 0;
        TEWLabel* Heading = nullptr;
        TEWLabel* Summary[SummaryLines]{};
        Card Cards[CardCount];
        Pager Pages;
        Clicks Click;
        WidgetKit::Dropdown* Pickers[FilterCount]{};
        std::vector<int> PickerValues[FilterCount];
        int Filters[FilterCount] = {-1, -1, -1, -1};
        int FilledRevision = -1;
        int PageIndex = 0;
        std::vector<int> CardTargets;
        bool Dirty = true;
        int ShownRevision = -1;
        int CopiedTarget = -1;

        constexpr int16_t PostRowHeight = 17;
        constexpr int PostRows = (ListBottom - (Top + 26)) / PostRowHeight;
        struct PostRow {
            TEWLabel* When = nullptr;
            TEWLabel* Message = nullptr;
            TEWGraphicButtonWidget* Hit = nullptr;
        };
        PostRow PostRowsShown[PostRows];
        WidgetKit::Tab BackButton;
        TEWLabel* PostHeading = nullptr;
        int OpenListing = -1;
        int PostPage = 0;
        std::vector<int> RowPosts;

        bool ExtraFits(const int Which) {
            const int Type = Filters[CategoryFilter];
            return (Type == Equipment && Extras[Which].ForEquipment) || (Type == Specialist && Extras[Which].ForSpecialist);
        }

        bool ExtrasMatch(const Post& P) {
            if (ExtraFits(ClassExtra) && ExtraValues[ClassExtra] > 0) {
                const int Classes = GameData::ItemClasses(P.Vnum);
                if (Classes && !(Classes & (1 << (ExtraValues[ClassExtra] - 1)))) return false;
            }
            for (const int Which : {GearUpgradeExtra, SpUpgradeExtra}) {
                if (ExtraFits(Which) && ExtraValues[Which] >= 0 && P.Upgrade < ExtraValues[Which]) return false;
            }
            if (ExtraFits(RareExtra) && ExtraValues[RareExtra] >= 0 && (P.Upgrade < 0 || P.Rare < ExtraValues[RareExtra])) return false;
            if (ExtraFits(PerfectionExtra) && ExtraValues[PerfectionExtra] >= 0 && P.Perfection < ExtraValues[PerfectionExtra]) return false;
            return true;
        }

        bool Matches(const Listing& L, const int Upto = FilterCount) {
            const Post& P = Newest(L);
            if (Filters[CategoryFilter] >= 0 && CategoryOf(P) != Filters[CategoryFilter]) return false;
            if (Upto > DealFilter && Filters[DealFilter] >= 0 && P.Deal != Filters[DealFilter]) return false;
            if (Upto > DealFilter && !ExtrasMatch(P)) return false;
            if (Upto > ItemFilter && Filters[ItemFilter] >= 0 && L.Vnum != Filters[ItemFilter]) return false;
            if (Upto > SellerFilter && Filters[SellerFilter] >= 0 && L.Seller != Filters[SellerFilter]) return false;
            return true;
        }

        std::vector<int> Filtered() {
            std::vector<int> Order;
            for (int i = 0; i < static_cast<int>(Listings.size()); i++) {
                if (Matches(Listings[i])) Order.push_back(i);
            }
            std::stable_sort(Order.begin(), Order.end(), [](const int A, const int B) { return Newest(Listings[A]).At > Newest(Listings[B]).At; });
            return Order;
        }

        std::map<int, std::wstring> SellerNames;

        std::wstring SellerById(const int Id) {
            const auto Found = SellerNames.find(Id);
            return Found == SellerNames.end() ? L"#" + std::to_wstring(Id) : Found->second;
        }

        void FillPicker(const int Which, const wchar_t* All, const std::vector<int>& Found, std::wstring (*Name)(int),
                        std::vector<int16_t> Icons = {}) {
            WidgetKit::Dropdown* Picker = Pickers[Which];
            if (!Picker) return;
            std::vector<std::wstring> Items{All};
            PickerValues[Which] = {-1};
            int Selected = 0;
            for (const int Value : Found) {
                if (Value == Filters[Which]) Selected = static_cast<int>(Items.size());
                Items.push_back(Name(Value));
                PickerValues[Which].push_back(Value);
            }
            if (!Selected) Filters[Which] = -1;
            if (!Icons.empty()) Icons.insert(Icons.begin(), static_cast<int16_t>(-1));
            Picker->SetItems(std::move(Items), std::move(Icons));
            Picker->SetSelected(Selected);
        }

        void FillPickers() {
            FilledRevision = Revision;
            SellerNames.clear();
            for (const Post& P : History) SellerNames[static_cast<int>(P.Seller)] = Wide(P.Name);

            std::set<int> Kinds;
            for (const Listing& L : Listings) Kinds.insert(CategoryOf(Newest(L)));
            FillPicker(CategoryFilter, L"Everything", {Kinds.begin(), Kinds.end()}, &CategoryName);

            std::set<int> Deals;
            for (const Listing& L : Listings) {
                if (Matches(L, DealFilter)) Deals.insert(Newest(L).Deal);
            }
            FillPicker(DealFilter, L"Any deal", {Deals.begin(), Deals.end()}, &DealName);

            std::set<int> ItemSet;
            for (const Listing& L : Listings) {
                if (Matches(L, ItemFilter)) ItemSet.insert(L.Vnum);
            }
            std::vector<int> Items(ItemSet.begin(), ItemSet.end());
            std::sort(Items.begin(), Items.end(), [](const int A, const int B) { return lstrcmpiW(ItemName(A).c_str(), ItemName(B).c_str()) < 0; });
            std::vector<int16_t> Icons;
            for (const int Key : Items) Icons.push_back(ItemIcon(Key));
            FillPicker(ItemFilter, L"All items", Items, &ItemName, std::move(Icons));

            std::map<int, int> Sellers;
            for (const Listing& L : Listings) {
                if (Matches(L, SellerFilter)) Sellers[static_cast<int>(L.Seller)]++;
            }
            std::vector<int> Players;
            for (const auto& [Id, Count] : Sellers) Players.push_back(Id);
            std::sort(Players.begin(), Players.end(), [](const int A, const int B) { return lstrcmpiW(SellerById(A).c_str(), SellerById(B).c_str()) < 0; });
            FillPicker(SellerFilter, L"Anyone", Players, &SellerById);
        }

        bool AnyPickerOpen() {
            for (WidgetKit::Dropdown* Picker : Pickers) {
                if (Picker && Picker->IsOpen()) return true;
            }
            for (WidgetKit::Dropdown* Picker : ExtraPickers) {
                if (Picker && Picker->IsOpen()) return true;
            }
            return false;
        }

        void FillCard(Card& C, const Listing& L) {
            const Post& P = Newest(L);
            const auto TextWidth = static_cast<int16_t>(MainWidth - CardTextX - 6);
            Color Tint = Gold;
            const std::wstring Name = Title(P, Tint);
            SetText(C.Name, Name, Tint, TextWidth - WhenWidth - CountWidth - 8);
            const int Times = static_cast<int>(L.Posts.size());
            SetText(C.Count, Times > 1 ? L"Posted " + std::to_wstring(Times) + L"x" : L"", Times >= 5 ? Bad : Times > 1 ? Picked : Hint, CountWidth);
            SetText(C.When, Ago(P.At), Hint, WhenWidth);
            SetText(C.Message, MessageText(P), Plain, TextWidth);
            std::wstring Line3 = L"By " + Wide(P.Name) + L", " + DealText(P);
            if (Times > 1) {
                const int64_t First = History[L.Posts.front()].At;
                Line3 += L", first " + Ago(First) + L", every ~" + Span((P.At - First) / (Times - 1));
            }
            SetText(C.Seller, Line3, Hint, TextWidth);
            WidgetKit::SetItemIcon(C.Icon, ItemIcon(L.Vnum));
        }

        int ExtraRow(const int Which) {
            int Row = 0;
            for (int i = 0; i < Which; i++) {
                if (Extras[i].ForEquipment == Extras[Which].ForEquipment && Extras[i].ForSpecialist == Extras[Which].ForSpecialist) Row++;
            }
            return Row;
        }

        int16_t RowY(const int Row) { return static_cast<int16_t>(Top + (FilterCount + Row) * 40); }

        int ExtraRowsFor(const bool Specialists) {
            int Rows = 0;
            for (const ExtraFilter& E : Extras) Rows += Specialists ? E.ForSpecialist : E.ForEquipment;
            return Rows;
        }

        void ShowExtras() {
            bool Any = false;
            for (int i = 0; i < ExtraCount; i++) {
                const bool On = ExtraFits(i);
                Any |= On;
                Show(ExtraNames[i], On);
                if (ExtraPickers[i]) Show(ExtraPickers[i]->Widget(), On);
            }
            Show(ClearExtrasButtons[0].Button, Any && Filters[CategoryFilter] == Equipment);
            Show(ClearExtrasButtons[1].Button, Any && Filters[CategoryFilter] == Specialist);
        }

        int ShownExtrasFor = -2;

        void ShowPostsView(const bool On) {
            if (On) {
                for (Card& C : Cards) Show(C.Box, false);
            } else {
                for (PostRow& R : PostRowsShown) {
                    Show(R.When, false);
                    Show(R.Message, false);
                    Show(R.Hit, false);
                }
            }
            Show(Heading, !On);
            Show(BackButton.Button, On);
            Show(PostHeading, On);
        }

        void RefreshPosts() {
            const Listing& L = Listings[OpenListing];
            const int Total = static_cast<int>(L.Posts.size());
            const int PageCount = std::max(1, (Total + PostRows - 1) / PostRows);
            PostPage = std::clamp(PostPage, 0, PageCount - 1);
            Color Tint = Gold;
            const std::wstring Name = Title(Newest(L), Tint);
            SetText(PostHeading, Name + L" by " + Wide(Newest(L).Name) + L", " + std::to_wstring(Total) + (Total == 1 ? L" post" : L" posts"), Tint,
                    static_cast<int16_t>(MainWidth - 76));
            RowPosts.assign(PostRows, -1);
            const auto MessageWidth = static_cast<int16_t>(MainWidth - WhenWidth - 8);
            for (int Row = 0; Row < PostRows; Row++) {
                const int At = PostPage * PostRows + Row;
                const bool Used = At < Total;
                PostRow& R = PostRowsShown[Row];
                Show(R.When, Used);
                Show(R.Message, Used);
                Show(R.Hit, Used);
                if (!Used) continue;
                const int Index = L.Posts[Total - 1 - At];
                RowPosts[Row] = Index;
                const Post& P = History[Index];
                const bool Changed = At + 1 >= Total || History[L.Posts[Total - 2 - At]].Message != P.Message;
                SetText(R.When, Ago(P.At), Hint, WhenWidth);
                SetText(R.Message, MessageText(P), Changed ? Plain : Hint, MessageWidth);
            }
            Pages.Update(PostPage, PageCount, PostRows, Total);
        }

        void Refresh() {
            if (!PageWidget) return;
            if (FilledRevision != Revision) FillPickers();
            if (ShownExtrasFor != Filters[CategoryFilter]) {
                ShownExtrasFor = Filters[CategoryFilter];
                ShowExtras();
            }
            ShowPostsView(OpenListing >= 0);
            if (OpenListing >= 0) {
                RefreshPosts();
                return;
            }
            const auto Order = Filtered();
            const int Total = static_cast<int>(Order.size());
            const int PageCount = std::max(1, (Total + CardCount - 1) / CardCount);
            PageIndex = std::clamp(PageIndex, 0, PageCount - 1);
            SetText(Heading, !Total ? (Listings.empty() ? L"Nothing yet. Speaker messages that link an item are saved as they come." : L"Nothing matches these filters.")
                                    : L"Newest first. Click the item to see it, anywhere else for all its posts.",
                    Hint, MainWidth);
            CardTargets.assign(CardCount, -1);
            for (int Slot = 0; Slot < CardCount; Slot++) {
                const int At = PageIndex * CardCount + Slot;
                const bool Used = At < Total;
                Show(Cards[Slot].Box, Used);
                if (!Used) continue;
                CardTargets[Slot] = Order[At];
                FillCard(Cards[Slot], Listings[Order[At]]);
            }
            Pages.Update(PageIndex, PageCount, CardCount, Total);

            int Posts = 0;
            for (const int Index : Order) Posts += static_cast<int>(Listings[Index].Posts.size());
            SetText(Summary[0], std::to_wstring(Total) + (Total == 1 ? L" listing" : L" listings"), Gold, SideWidth);
            SetText(Summary[1], std::to_wstring(Posts) + (Posts == 1 ? L" speaker post" : L" speaker posts"), Hint, SideWidth);
        }

        int ParseNumber(const std::wstring& Text) {
            int Value = 0;
            bool Digits = false;
            for (const wchar_t C : Text) {
                if (C >= L'0' && C <= L'9') {
                    Value = Value * 10 + (C - L'0');
                    Digits = true;
                    if (Value > 1'000'000) break;
                }
            }
            return Digits ? Value : -1;
        }

        void ExtrasChanged() {
            OpenListing = -1;
            FilledRevision = -1;
            PageIndex = 0;
            Dirty = true;
        }

        void ReadExtraTexts() {
            for (int i = 0; i < ExtraCount; i++) {
                if (i == ClassExtra || !ExtraPickers[i] || !ExtraFits(i)) continue;
                std::wstring Text = ExtraPickers[i]->Text();
                if (Text == ExtraTexts[i]) continue;
                const int Value = ParseNumber(Text);
                ExtraTexts[i] = std::move(Text);
                if (Value == ExtraValues[i]) continue;
                ExtraValues[i] = Value;
                ExtrasChanged();
            }
        }

        void __cdecl OnExtraPick(void* Argument, const int Index) {
            const int Which = static_cast<int>(reinterpret_cast<intptr_t>(Argument));
            if (Which == ClassExtra) {
                ExtraValues[ClassExtra] = std::max(0, Index);
                ExtrasChanged();
            }
        }

        void __cdecl OnClearExtras(void*) {
            for (int i = 0; i < ExtraCount; i++) {
                ExtraValues[i] = i == ClassExtra ? 0 : -1;
                ExtraTexts[i].clear();
                if (!ExtraPickers[i]) continue;
                if (i == ClassExtra) ExtraPickers[i]->SetSelected(0);
                else ExtraPickers[i]->SetText(L"");
            }
            ExtrasChanged();
        }

        void __cdecl OnPick(void* Argument, const int Index) {
            const int Which = static_cast<int>(reinterpret_cast<intptr_t>(Argument));
            const auto& Values = PickerValues[Which];
            Filters[Which] = Index >= 0 && Index < static_cast<int>(Values.size()) ? Values[Index] : -1;
            OpenListing = -1;
            FilledRevision = -1;
            PageIndex = 0;
            Dirty = true;
        }

        void Attach(TLBSWidget* Parent, TLBSWidget* Child) {
            if (!Parent || !Child) return;
            Child->parent = Parent;
            Parent->childrenList->push_back(Child);
        }

        Card BuildCard(const int16_t Y) {
            Card C;
            C.Box = Widget::Create<TLBSWidget>(Host);
            if (!C.Box) return C;
            C.Box->rect = {MainX, Y, static_cast<int16_t>(MainX + MainWidth), static_cast<int16_t>(Y + CardHeight)};
            Attach(PageWidget, C.Box);
            const auto TextWidth = static_cast<int16_t>(MainWidth - CardTextX - 6);
            AddRect(Host, C.Box, 0, CardHeight - 3, MainWidth, 1, Color(255, 80, 80, 80));
            C.Icon = WidgetKit::CreateItemIcon(Host, 10, static_cast<int16_t>((CardHeight - 3 - 32) / 2), 32, -1);
            Attach(C.Box, C.Icon);
            C.Name = AddLabel(Host, C.Box, CardTextX, 3, static_cast<int16_t>(TextWidth - WhenWidth - CountWidth - 8));
            C.Count = AddLabel(Host, C.Box, static_cast<int16_t>(MainWidth - 6 - WhenWidth - 4 - CountWidth), 3, CountWidth, 2);
            C.When = AddLabel(Host, C.Box, static_cast<int16_t>(MainWidth - 6 - WhenWidth), 3, WhenWidth, 2);
            C.Message = AddLabel(Host, C.Box, CardTextX, 22, TextWidth);
            C.Seller = AddLabel(Host, C.Box, CardTextX, 41, TextWidth);
            C.Hit = AddHitArea(Host, C.Box, 0, 0, MainWidth, CardHeight);
            return C;
        }

        int CardAt() {
            for (int Slot = 0; Slot < CardCount; Slot++) {
                if (Hovered(Cards[Slot].Hit)) return Slot;
            }
            return -1;
        }

        bool CanShowItems() {
            if (!Host) return false;
            MEMORY_BASIC_INFORMATION Fn{}, Table{};
            const void* Call = reinterpret_cast<const void*>(Host->InjectReceiveRawPacket);
            constexpr DWORD Executable = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
            return Call && VirtualQuery(Call, &Fn, sizeof(Fn)) && VirtualQuery(Host, &Table, sizeof(Table))
                && Fn.AllocationBase == Table.AllocationBase && (Fn.Protect & Executable);
        }

        std::string HolderAsCard(const Post& P) {
            const auto H = SplitInfo(P.Info);
            if (H.size() < 23) return {};
            std::vector<std::string> T;
            for (auto It = History.rbegin(); It != History.rend() && T.empty(); ++It) {
                if (It->Vnum == P.Key && It->Info.rfind("slinfo ", 0) == 0) T = SplitInfo(It->Info);
            }
            if (T.size() < 47) return {};
            auto Take = [&](const size_t To, const size_t From) { T[To] = From < H.size() ? H[From] : "0"; };
            Take(4, 5);
            Take(19, 6);
            Take(20, 7);
            Take(23, 13);
            for (int i = 0; i < 4; i++) Take(24 + i, 9 + i);
            Take(28, 8);
            for (size_t i = 29; i <= 35; i++) T[i] = "0";
            Take(36, 14);
            for (int i = 0; i < 4; i++) Take(37 + i, 19 + i);
            for (int i = 0; i < 4; i++) Take(41 + i, 23 + i);
            for (size_t i = 45; i < T.size(); i++) T[i] = "0";
            std::string Packet;
            for (const std::string& Part : T) Packet += (Packet.empty() ? "" : " ") + Part;
            return Packet;
        }

        void ShowPost(const Post& P) {
            if (P.Info.empty() || P.Info.rfind("IconInfo", 0) == 0 || !CanShowItems()) return;
            if (P.Kind == Specialist && P.Info.rfind("e_info 7 ", 0) == 0) {
                if (const std::string Card = HolderAsCard(P); !Card.empty()) {
                    Host->InjectReceiveRawPacket(Card.c_str());
                    return;
                }
            }
            Host->InjectReceiveRawPacket(P.Info.c_str());
        }

        std::vector<std::wstring> PostTimes(const Listing& L) {
            constexpr size_t MaxLines = 20;
            const size_t Times = L.Posts.size();
            std::vector<std::wstring> Lines{L"Posted " + std::to_wstring(Times) + (Times == 1 ? L" time" : L" times")};
            for (size_t i = 0; i < Times && i < MaxLines; i++) {
                const Post& P = History[L.Posts[Times - 1 - i]];
                std::wstring Line = WhenWithYear(P.At);
                if (i + 1 < Times) Line += L"  (+" + Span(P.At - History[L.Posts[Times - 2 - i]].At) + L")";
                Lines.push_back(Line);
            }
            if (Times > MaxLines) Lines.push_back(L"and " + std::to_wstring(Times - MaxLines) + L" more");
            return Lines;
        }
    }

    void Startup(const ModHost* ModHost) {
        Host = ModHost;
        Load();
    }

    void Shutdown() {
        ForgetPage();
        Host = nullptr;
    }

    void OnRawPacket(const char* Packet, const bool IsSend) {
        if (!Packet || IsSend || std::strncmp(Packet, "sayitemt ", 9) != 0) return;
        std::string Text(Packet);
        while (!Text.empty() && (Text.back() == '\n' || Text.back() == '\r' || Text.back() == ' ')) Text.pop_back();
        OnPacket(Text);
    }

    namespace {
        void __cdecl OnBack(void*) {
            OpenListing = -1;
            Dirty = true;
        }
    }

    int16_t BuildPage(TLBSWidget* Page, const int16_t Width) {
        PageWidget = Page;
        MainWidth = static_cast<int16_t>(Width - MainX - 12);
        Heading = AddLabel(Host, Page, MainX, Top + 4, MainWidth);
        for (int Slot = 0; Slot < CardCount; Slot++) Cards[Slot] = BuildCard(static_cast<int16_t>(Top + 26 + Slot * CardHeight));
        Pages.Build(Host, Page, static_cast<int16_t>(MainX + MainWidth / 2), static_cast<int16_t>(ListBottom + 6));
        BackButton = WidgetKit::CreateTab(Host, MainX, Top, 70, L"Back", &OnBack, nullptr);
        Attach(Page, BackButton.Button);
        PostHeading = AddLabel(Host, Page, static_cast<int16_t>(MainX + 76), Top + 4, static_cast<int16_t>(MainWidth - 76));
        for (int Row = 0; Row < PostRows; Row++) {
            PostRow& R = PostRowsShown[Row];
            const auto Y = static_cast<int16_t>(Top + 26 + Row * PostRowHeight);
            R.When = AddLabel(Host, Page, MainX, Y, WhenWidth);
            R.Message = AddLabel(Host, Page, static_cast<int16_t>(MainX + WhenWidth + 8), Y, static_cast<int16_t>(MainWidth - WhenWidth - 8));
            R.Hit = AddHitArea(Host, Page, MainX, Y, MainWidth, PostRowHeight);
        }
        OpenListing = -1;

        AddRect(Host, Page, static_cast<int16_t>(SideX + SideWidth + 6), Top, 1, static_cast<int16_t>(SideRuleHeight - Top), Color(255, 80, 80, 80));
        const wchar_t* FilterNames[FilterCount] = {L"Type", L"Deal (guessed)", L"Item", L"Seller"};
        int16_t Y = Top;
        int16_t PickerY[FilterCount];
        for (int i = 0; i < FilterCount; i++) {
            TEWLabel* Name = AddLabel(Host, Page, SideX, Y, SideWidth);
            SetText(Name, FilterNames[i], Hint, SideWidth);
            PickerY[i] = static_cast<int16_t>(Y + 16);
            Y += 40;
        }
        Y = static_cast<int16_t>(SideLastY - (SummaryLines - 1) * 16);
        for (TEWLabel*& Line : Summary) {
            Line = AddLabel(Host, Page, SideX, Y, SideWidth);
            Y += 16;
        }
        for (int i = 0; i < ExtraCount; i++) {
            ExtraNames[i] = AddLabel(Host, Page, SideX, RowY(ExtraRow(i)), SideWidth);
            SetText(ExtraNames[i], Extras[i].Name, Hint, SideWidth);
        }
        for (int i = 0; i < 2; i++) {
            ClearExtrasButtons[i] = WidgetKit::CreateTab(Host, SideX, static_cast<int16_t>(RowY(ExtraRowsFor(i == 1)) + 4), SideWidth - 17,
                                                         L"Clear extra filters", &OnClearExtras, nullptr);
            Attach(Page, ClearExtrasButtons[i].Button);
        }
        for (int i = ExtraCount - 1; i >= 0; i--) {
            WidgetKit::Dropdown::Desc Desc;
            Desc.X = SideX;
            Desc.Y = static_cast<int16_t>(RowY(ExtraRow(i)) + 16);
            Desc.Width = SideWidth;
            Desc.Placeholder = i == ClassExtra ? Extras[i].Choices[0] : L"";
            Desc.Filterable = false;
            Desc.Editable = i != ClassExtra;
            Desc.OnPick = &OnExtraPick;
            Desc.Argument = reinterpret_cast<void*>(static_cast<intptr_t>(i));
            ExtraPickers[i] = WidgetKit::Dropdown::Create(Host, Desc);
            if (!ExtraPickers[i]) continue;
            Attach(Page, ExtraPickers[i]->Widget());
            ExtraPickers[i]->SetItems({Extras[i].Choices.begin(), Extras[i].Choices.end()});
            if (i == ClassExtra) ExtraPickers[i]->SetSelected(ExtraValues[i]);
            else ExtraPickers[i]->SetText(ExtraTexts[i]);
        }
        ShownExtrasFor = -2;
        const wchar_t* Placeholders[FilterCount] = {L"Everything", L"Any deal", L"All items", L"Anyone"};
        for (int i = FilterCount - 1; i >= 0; i--) {
            WidgetKit::Dropdown::Desc Desc;
            Desc.X = SideX;
            Desc.Y = PickerY[i];
            Desc.Width = SideWidth;
            Desc.Placeholder = Placeholders[i];
            Desc.Filterable = i == ItemFilter || i == SellerFilter;
            Desc.ShowIcons = i == ItemFilter;
            Desc.OnPick = &OnPick;
            Desc.Argument = reinterpret_cast<void*>(static_cast<intptr_t>(i));
            Pickers[i] = WidgetKit::Dropdown::Create(Host, Desc);
            if (Pickers[i]) Attach(Page, Pickers[i]->Widget());
        }
        FilledRevision = -1;
        Dirty = true;
        return PageHeight;
    }

    void ForgetPage() {
        PageWidget = nullptr;
        Heading = nullptr;
        for (auto& Line : Summary) Line = nullptr;
        for (auto& C : Cards) C = {};
        Pages.Forget();
        for (auto& Picker : Pickers) Picker = nullptr;
        for (auto& Picker : ExtraPickers) Picker = nullptr;
        for (auto& Name : ExtraNames) Name = nullptr;
        for (auto& Button : ClearExtrasButtons) Button = {};
        ShownExtrasFor = -2;
        CardTargets.clear();
        for (PostRow& R : PostRowsShown) R = {};
        BackButton = {};
        PostHeading = nullptr;
        RowPosts.clear();
        OpenListing = -1;
    }

    void ResetView() {
        Dirty = true;
    }

    void TickPage(TLBSWidget* Root, const TickContext& Context) {
        if (!PageWidget) return;
        for (WidgetKit::Dropdown* Picker : Pickers) {
            if (Picker) Picker->Tick(Context);
        }
        for (int i = 0; i < ExtraCount; i++) {
            if (ExtraPickers[i] && (ExtraFits(i) || ExtraPickers[i]->IsOpen())) ExtraPickers[i]->Tick(Context);
        }
        ReadExtraTexts();
        const bool Blocked = AnyPickerOpen();
        if (OpenListing >= 0) {
            int Row = -1;
            for (int i = 0; i < PostRows && !Blocked; i++) {
                if (Hovered(PostRowsShown[i].Hit) && i < static_cast<int>(RowPosts.size()) && RowPosts[i] >= 0) Row = i;
            }
            if (Context.mouseWheel != 0 && Row >= 0) {
                PostPage += Context.mouseWheel > 0 ? -1 : 1;
                Dirty = true;
            }
            if (Row >= 0 && Over(PostRowsShown[Row].When, WhenWidth, 16, Context)) {
                if (GameHint::Create(Host, Root)) GameHint::Show({WhenWithYear(History[RowPosts[Row]].At)}, Context.mouseX, Context.mouseY);
            } else {
                GameHint::Hide();
            }
            if (Click.Pressed() && !Blocked) {
                if (const int Step = Pages.Clicked(Context)) {
                    PostPage += Step;
                    Dirty = true;
                } else if (Row >= 0) {
                    ShowPost(History[RowPosts[Row]]);
                }
            }
            if (!Dirty && Revision == ShownRevision) return;
            Dirty = false;
            ShownRevision = Revision;
            Refresh();
            return;
        }
        const int Slot = Blocked ? -1 : CardAt();
        if (Context.mouseWheel != 0 && Slot >= 0) {
            PageIndex += Context.mouseWheel > 0 ? -1 : 1;
            Dirty = true;
        }

        std::vector<std::wstring> HintLines;
        const int Target = Slot >= 0 && Slot < static_cast<int>(CardTargets.size()) ? CardTargets[Slot] : -1;
        const std::wstring SellerName = Target >= 0 ? Wide(Newest(Listings[Target]).Name) : L"";
        const bool OverName = Target >= 0 && Over(Cards[Slot].Seller, static_cast<int16_t>(WidgetKit::MeasureText(1, (L"By " + SellerName).c_str()) + 2), 16, Context);
        if (!OverName || Target != CopiedTarget) CopiedTarget = -1;
        if (OverName) {
            HintLines = {Target == CopiedTarget ? L"Copied!" : L"Alt+click to copy name"};
        } else if (Target >= 0 && (Over(Cards[Slot].When, WhenWidth, 16, Context) || Over(Cards[Slot].Count, CountWidth, 16, Context))) {
            HintLines = PostTimes(Listings[Target]);
        }
        if (HintLines.empty()) GameHint::Hide();
        else if (GameHint::Create(Host, Root)) GameHint::Show(HintLines, Context.mouseX, Context.mouseY, 0xFFFFD65C);

        if (Click.Pressed() && !Blocked) {
            if (const int Step = Pages.Clicked(Context)) {
                PageIndex += Step;
                Dirty = true;
            } else if (OverName && (GetAsyncKeyState(VK_MENU) & 0x8000)) {
                CopyToClipboard(SellerName);
                CopiedTarget = Target;
            } else if (Target >= 0) {
                const Post& P = Newest(Listings[Target]);
                Color Tint = Gold;
                const auto NameWidth = static_cast<int16_t>(WidgetKit::MeasureText(1, Title(P, Tint).c_str()) + 2);
                if (Over(Cards[Slot].Icon, 32, 32, Context) || Over(Cards[Slot].Name, NameWidth, 16, Context)) {
                    ShowPost(P);
                } else {
                    OpenListing = Target;
                    PostPage = 0;
                    Dirty = true;
                }
            }
        }
        if (!Dirty && Revision == ShownRevision) return;
        Dirty = false;
        ShownRevision = Revision;
        Refresh();
    }
}

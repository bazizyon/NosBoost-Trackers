#define NOMINMAX
#include <windows.h>

#include "Features.h"
#include "Records.h"
#include "GameData.h"
#include "GameHint.h"
#include "WidgetKit.h"
#include "TLBSWidget.h"
#include "TEWLabel.h"
#include "TEWGuageWidget.h"
#include "TNTIconWidget.h"
#include "TEWButtonWidget.h"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace Sales {
    namespace {
        using namespace Records;

        enum DealKind { Trade = 0, Bazaar = 1, Purchase = 2 };
        enum Outcome { SoldOut = 0, PartlySold = 1, NotSold = 2 };

        struct Stack {
            int Vnum = 0;
            int64_t Amount = 0;
            int Rare = 0;
            int Upgrade = 0;
            bool Gear = false;
            std::string Info;
            int Slot = -1;
        };

        struct Deal {
            int Kind = Trade;
            int64_t At = 0;
            long Self = 0;
            std::string SelfName;
            long Partner = 0;
            std::string PartnerName;
            int64_t GoldOut = 0;
            int64_t GoldIn = 0;
            int64_t BankOut = 0;
            int64_t BankIn = 0;
            std::vector<Stack> Gave;
            std::vector<Stack> Got;
            int64_t ListingId = 0;
            int Vnum = 0;
            int Listed = 0;
            int Sold = 0;
            bool Package = false;
            int64_t Price = 0;
            int64_t Tax = -1;
            int64_t ListedAt = 0;
            int64_t LastSaleAt = 0;
            int64_t Received = 0;
            int Rare = 0;
            int Upgrade = 0;
            bool Gear = false;
            std::string Info;
        };

        struct Listing {
            int64_t Id = 0;
            long Self = 0;
            int Vnum = 0;
            int Amount = 0;
            int Sold = 0;
            bool Package = false;
            int64_t Price = 0;
            int64_t Tax = -1;
            int64_t ListedAt = 0;
            int64_t LastSaleAt = 0;
            int Rare = 0;
            int Upgrade = 0;
            std::string Info;
        };

        struct Offer {
            int Rare = 0;
            int Upgrade = 0;
            std::string Info;
        };

        enum Asked { AskedNothing, AskedOwnSlot, AskedPartnerSlot };

        struct Registration {
            int64_t At = 0;
            int Vnum = 0;
            int Amount = 0;
            int64_t Price = 0;
            int64_t Tax = 0;
        };

        struct TradeState {
            bool Open = false;
            long Partner = 0;
            int64_t GoldOut = 0;
            int64_t GoldIn = 0;
            int64_t BankOut = 0;
            int64_t BankIn = 0;
            std::vector<Stack> Gave;
            std::vector<Stack> Got;
            std::string PartnerName;
        };

        constexpr int GoldVnum = 1046;
        constexpr int64_t RegistrationMs = 60 * 1000;

        const ModHost* Host = nullptr;
        TLBSWidget* LastRoot = nullptr;
        std::vector<Deal> History;
        std::map<int64_t, Listing> Listings;
        std::vector<Registration> Registered;
        Registration Sent;
        int64_t Collecting = 0;
        int64_t Buying = 0;
        std::map<int64_t, Offer> Offers;
        int AskedFor = AskedNothing;
        int AskedSlot = 0;
        std::map<int, std::string> OwnInfos;
        std::map<int, std::string> PartnerInfos;
        TradeState Exchange;
        std::map<std::pair<int, int>, int> Inventory;
        std::map<long, std::string> Names;
        long SelfId = 0;
        std::string SelfName;
        int Revision = 0;

        std::filesystem::path HistoryFile() { return DataDir() / L"sales.jsonl"; }
        std::filesystem::path ListingsFile() { return DataDir() / L"sales_listings.jsonl"; }

        void AddStacks(std::string& J, const char* Key, const std::vector<Stack>& Stacks) {
            J += ",\"";
            J += Key;
            J += "\":[";
            for (size_t i = 0; i < Stacks.size(); i++) {
                const Stack& S = Stacks[i];
                J += (i ? ",[" : "[") + std::to_string(S.Vnum) + "," + std::to_string(S.Amount) + "," + std::to_string(S.Rare) + ","
                   + std::to_string(S.Upgrade) + "," + (S.Gear ? "1" : "0") + ",";
                Escape(J, S.Info);
                J += "]";
            }
            J += "]";
        }

        std::vector<Stack> ReadStacks(const Json* List) {
            std::vector<Stack> Out;
            if (!List) return Out;
            for (const Json& S : List->Items) {
                Stack Item{static_cast<int>(S.At(0)), S.At(1), static_cast<int>(S.At(2)), static_cast<int>(S.At(3))};
                Item.Gear = S.Items.size() > 4 && S.At(4) != 0;
                if (S.Items.size() > 5) Item.Info = S.Items[5].S;
                Out.push_back(std::move(Item));
            }
            return Out;
        }

        std::string ToJson(const Deal& D) {
            std::string J = "{\"kind\":" + std::to_string(D.Kind) + ",\"at\":" + std::to_string(D.At) + ",\"self\":" + std::to_string(D.Self)
                + ",\"selfName\":";
            Escape(J, D.SelfName);
            if (D.Kind == Trade) {
                J += ",\"partner\":" + std::to_string(D.Partner) + ",\"partnerName\":";
                Escape(J, D.PartnerName);
                J += ",\"goldOut\":" + std::to_string(D.GoldOut) + ",\"goldIn\":" + std::to_string(D.GoldIn)
                   + ",\"bankOut\":" + std::to_string(D.BankOut) + ",\"bankIn\":" + std::to_string(D.BankIn);
                AddStacks(J, "gave", D.Gave);
                AddStacks(J, "got", D.Got);
            } else {
                if (D.Kind == Purchase) {
                    J += ",\"partnerName\":";
                    Escape(J, D.PartnerName);
                }
                J += ",\"listing\":" + std::to_string(D.ListingId) + ",\"vnum\":" + std::to_string(D.Vnum) + ",\"listed\":" + std::to_string(D.Listed)
                   + ",\"sold\":" + std::to_string(D.Sold) + ",\"package\":" + (D.Package ? "1" : "0") + ",\"price\":" + std::to_string(D.Price)
                   + ",\"tax\":" + std::to_string(D.Tax) + ",\"listedAt\":" + std::to_string(D.ListedAt)
                   + ",\"lastSaleAt\":" + std::to_string(D.LastSaleAt) + ",\"received\":" + std::to_string(D.Received)
                   + ",\"rare\":" + std::to_string(D.Rare) + ",\"upgrade\":" + std::to_string(D.Upgrade) + ",\"gear\":" + (D.Gear ? "1" : "0")
                   + ",\"info\":";
                Escape(J, D.Info);
            }
            return J + "}";
        }

        bool FromJson(const std::string& Line, Deal& D) {
            Json J;
            if (!ParseJson(Line, J) || J.Type != Json::Object) return false;
            D = {};
            D.Kind = static_cast<int>(J.Int("kind"));
            D.At = J.Int("at");
            D.Self = static_cast<long>(J.Int("self"));
            D.SelfName = J.Str("selfName");
            D.Partner = static_cast<long>(J.Int("partner"));
            D.PartnerName = J.Str("partnerName");
            D.GoldOut = J.Int("goldOut");
            D.GoldIn = J.Int("goldIn");
            D.BankOut = J.Int("bankOut");
            D.BankIn = J.Int("bankIn");
            D.Gave = ReadStacks(J["gave"]);
            D.Got = ReadStacks(J["got"]);
            D.ListingId = J.Int("listing");
            D.Vnum = static_cast<int>(J.Int("vnum"));
            D.Listed = static_cast<int>(J.Int("listed"));
            D.Sold = static_cast<int>(J.Int("sold"));
            D.Package = J.Int("package") != 0;
            D.Price = J.Int("price");
            D.Tax = J.Int("tax", -1);
            D.ListedAt = J.Int("listedAt");
            D.LastSaleAt = J.Int("lastSaleAt");
            D.Received = J.Int("received");
            D.Rare = static_cast<int>(J.Int("rare"));
            D.Upgrade = static_cast<int>(J.Int("upgrade"));
            D.Gear = J.Int("gear") != 0;
            D.Info = J.Str("info");
            return true;
        }

        std::string ListingJson(const Listing& L) {
            std::string J = "{\"id\":" + std::to_string(L.Id) + ",\"self\":" + std::to_string(L.Self) + ",\"vnum\":" + std::to_string(L.Vnum)
                 + ",\"amount\":" + std::to_string(L.Amount) + ",\"sold\":" + std::to_string(L.Sold) + ",\"package\":" + (L.Package ? "1" : "0")
                 + ",\"price\":" + std::to_string(L.Price) + ",\"tax\":" + std::to_string(L.Tax) + ",\"listedAt\":" + std::to_string(L.ListedAt)
                 + ",\"lastSaleAt\":" + std::to_string(L.LastSaleAt) + ",\"rare\":" + std::to_string(L.Rare)
                 + ",\"upgrade\":" + std::to_string(L.Upgrade) + ",\"info\":";
            Escape(J, L.Info);
            return J + "}";
        }

        void SaveListings() {
            std::string Text;
            for (const auto& [Id, L] : Listings) Text += ListingJson(L) + "\n";
            WriteFile(ListingsFile(), Text);
        }

        void Load() {
            History.clear();
            for (const std::string& Line : ReadLines(HistoryFile())) {
                Deal D;
                if (FromJson(Line, D)) History.push_back(std::move(D));
            }
            Listings.clear();
            for (const std::string& Line : ReadLines(ListingsFile())) {
                Json J;
                if (!ParseJson(Line, J) || J.Type != Json::Object) continue;
                Listing L;
                L.Id = J.Int("id");
                L.Self = static_cast<long>(J.Int("self"));
                L.Vnum = static_cast<int>(J.Int("vnum"));
                L.Amount = static_cast<int>(J.Int("amount"));
                L.Sold = static_cast<int>(J.Int("sold"));
                L.Package = J.Int("package") != 0;
                L.Price = J.Int("price");
                L.Tax = J.Int("tax", -1);
                L.ListedAt = J.Int("listedAt");
                L.LastSaleAt = J.Int("lastSaleAt");
                L.Rare = static_cast<int>(J.Int("rare"));
                L.Upgrade = static_cast<int>(J.Int("upgrade"));
                L.Info = J.Str("info");
                if (L.Id) Listings[L.Id] = L;
            }
            Revision++;
        }

        std::string NameOfSelf() {
            if (!SelfName.empty()) return SelfName;
            if (const auto Found = Names.find(SelfId); Found != Names.end()) return Found->second;
            for (auto It = History.rbegin(); It != History.rend(); ++It) {
                if (It->Self == SelfId && !It->SelfName.empty()) return It->SelfName;
            }
            return {};
        }

        void SaySale(const Deal& D);

        void Record(Deal D) {
            D.At = NowMs();
            D.Self = SelfId;
            D.SelfName = NameOfSelf();
            AppendLine(HistoryFile(), ToJson(D));
            History.push_back(std::move(D));
            Revision++;
            Light::Recorded(Pins::Blue, "Sale recorded");
            SaySale(History.back());
        }

        std::vector<std::string> Tokens(const std::string& Text) {
            std::vector<std::string> Out;
            for (std::string& Part : Split(Text, ' ')) {
                if (!Part.empty()) Out.push_back(std::move(Part));
            }
            return Out;
        }

        int SlotVnum(const int Type, const int Slot) {
            if (const auto Found = Inventory.find({Type, Slot}); Found != Inventory.end()) return Found->second;
            return InventoryVnum(LastRoot, Type, Slot);
        }

        void NoteInventory(const int Type, const std::string& Entry) {
            const auto Parts = Split(Entry, '.');
            if (Parts.size() < 2) return;
            const int Slot = static_cast<int>(Num(Parts[0]));
            const int Vnum = std::abs(static_cast<int>(Num(Parts[1])));
            if (Vnum > 0) Inventory[{Type, Slot}] = Vnum;
            else Inventory.erase({Type, Slot});
        }

        void NoteSelf() {
            if (const long Id = GameData::PlayerId(); Id && Id != SelfId) {
                SelfId = Id;
                Inventory.clear();
                Revision++;
            }
        }

        std::string BazaarInfo(const std::string& Field, const int Vnum) {
            const auto Parts = Split(Field, '^');
            if (Parts.size() < 4 || Num(Parts[1]) != Vnum) return {};
            std::string Info = Field;
            std::replace(Info.begin(), Info.end(), '^', ' ');
            return Info;
        }

        int InfoVnum(const std::string& Info) {
            const auto Parts = Split(Info, ' ');
            return Parts.size() > 1 ? static_cast<int>(Num(Parts[1])) : 0;
        }

        void RarityFromInfo(Stack& S) {
            const auto Parts = Split(S.Info, ' ');
            const int Type = Parts.empty() ? -1 : static_cast<int>(Num(Parts[0]));
            if (Parts.size() < 4 || (Type != 0 && Type != 1 && Type != 2 && Type != 5)) return;
            S.Rare = static_cast<int>(Num(Parts[2]));
            S.Upgrade = static_cast<int>(Num(Parts[3]));
        }

        void OnSearch(const std::vector<std::string>& T) {
            if (Offers.size() > 5000) Offers.clear();
            for (size_t i = 1; i < T.size(); i++) {
                const auto F = Split(T[i], '|');
                if (F.size() < 15) continue;
                const std::string Info = BazaarInfo(F[14], static_cast<int>(Num(F[3])));
                Offers[Num(F[0])] = {static_cast<int>(Num(F[10])), static_cast<int>(Num(F[11])), Info};
            }
        }

        void OnListings(const std::vector<std::string>& T) {
            NoteSelf();
            const int64_t Now = NowMs();
            std::erase_if(Registered, [&](const Registration& R) { return Now - R.At > RegistrationMs; });
            bool Changed = false;
            for (size_t i = 1; i < T.size(); i++) {
                const auto F = Split(T[i], '|');
                if (F.size() < 9) continue;
                const int64_t Id = Num(F[0]);
                const long Owner = static_cast<long>(Num(F[1]));
                if (!Id || (SelfId && Owner != SelfId)) continue;
                const int Sold = static_cast<int>(Num(F[3]));
                auto Found = Listings.find(Id);
                const int Rare = F.size() > 12 ? static_cast<int>(Num(F[11])) : 0;
                const int Upgrade = F.size() > 12 ? static_cast<int>(Num(F[12])) : 0;
                const std::string Info = F.size() > 15 ? BazaarInfo(F[15], static_cast<int>(Num(F[2]))) : std::string();
                if (Found != Listings.end() && Found->second.Info.empty() && !Info.empty()) {
                    Found->second.Rare = Rare;
                    Found->second.Upgrade = Upgrade;
                    Found->second.Info = Info;
                    Changed = true;
                }
                if (Found == Listings.end()) {
                    Listing L;
                    L.Id = Id;
                    L.Self = Owner;
                    L.Vnum = static_cast<int>(Num(F[2]));
                    L.Amount = static_cast<int>(Num(F[4]));
                    L.Package = Num(F[5]) != 0;
                    L.Price = Num(F[6]);
                    L.Sold = Sold;
                    L.Rare = Rare;
                    L.Upgrade = Upgrade;
                    L.Info = Info;
                    auto Same = [&](const Registration& R) { return R.Price == L.Price && R.Amount == L.Amount; };
                    auto R = std::find_if(Registered.begin(), Registered.end(), [&](const Registration& R) { return Same(R) && R.Vnum == L.Vnum; });
                    if (R == Registered.end()) R = std::find_if(Registered.begin(), Registered.end(), Same);
                    if (R != Registered.end()) {
                        L.Tax = R->Tax;
                        L.ListedAt = R->At;
                        Registered.erase(R);
                    }
                    Listings[Id] = L;
                    Changed = true;
                } else {
                    if (Sold != Found->second.Sold) {
                        if (Sold > Found->second.Sold) Found->second.LastSaleAt = Now;
                        Found->second.Sold = Sold;
                        Changed = true;
                    }
                    const int64_t Price = Num(F[6]);
                    if (Price != Found->second.Price) {
                        Found->second.Price = Price;
                        Changed = true;
                    }
                }
            }
            if (Changed) {
                SaveListings();
                Revision++;
            }
        }

        void OnCollected(const std::vector<std::string>& T) {
            if (T.size() < 8 || T[1] != "1") return;
            NoteSelf();
            Deal D;
            D.Kind = Bazaar;
            D.Price = Num(T[2]);
            D.Sold = static_cast<int>(Num(T[3]));
            D.Listed = static_cast<int>(Num(T[4]));
            D.Received = Num(T[6]);
            D.Vnum = static_cast<int>(Num(T[7]));
            if (const auto Found = Listings.find(Collecting); Found != Listings.end() && Found->second.Vnum == D.Vnum) {
                const Listing& L = Found->second;
                D.ListingId = L.Id;
                D.Package = L.Package;
                D.Tax = L.Tax;
                D.ListedAt = L.ListedAt;
                D.LastSaleAt = L.LastSaleAt;
                D.Rare = L.Rare;
                D.Upgrade = L.Upgrade;
                D.Info = L.Info;
                D.Gear = !L.Info.empty();
                Listings.erase(Found);
                SaveListings();
            } else {
                D.ListingId = Collecting;
            }
            Collecting = 0;
            Record(std::move(D));
        }

        std::string TradeWindowPartner() {
            TLBSWidget* Theirs = ChildOfClass(ChildOfClass(LastRoot, "TNTItemExchangeWidget"), "TEWCustomPanelWidget", 1);
            const auto* Title = static_cast<const TEWLabel*>(ChildOfClass(Theirs, "TEWLabel", 1));
            if (!Title || !Title->labelText) return {};
            std::wstring Text = Title->labelText;
            while (!Text.empty() && Text.back() == L' ') Text.pop_back();
            const std::wstring Name = Text.substr(Text.find_last_of(L' ') + 1);
            if (Name.empty()) return {};
            const int Size = WideCharToMultiByte(CP_ACP, 0, Name.c_str(), static_cast<int>(Name.size()), nullptr, 0, nullptr, nullptr);
            std::string Out(Size, '\0');
            WideCharToMultiByte(CP_ACP, 0, Name.c_str(), static_cast<int>(Name.size()), Out.data(), Size, nullptr, nullptr);
            return Out;
        }

        std::vector<Stack> OfferedItems(const std::vector<std::string>& T, const size_t From) {
            std::vector<Stack> Out;
            for (size_t i = From; i < T.size(); i++) {
                const auto P = Split(T[i], '.');
                if (P.size() < 4) continue;
                Stack S;
                S.Vnum = static_cast<int>(Num(P[2]));
                S.Slot = static_cast<int>(Num(P[0]));
                if (Num(P[1]) == 0) {
                    S.Gear = true;
                    S.Amount = 1;
                    S.Rare = static_cast<int>(Num(P[3]));
                    if (P.size() > 4) S.Upgrade = static_cast<int>(Num(P[4]));
                } else {
                    S.Amount = Num(P[3]);
                }
                if (S.Vnum > 0) Out.push_back(S);
            }
            return Out;
        }

        void OnTradePacket(const std::vector<std::string>& T, const bool IsSend) {
            if (T[0] == "exc_list" && IsSend) {
                if (!Exchange.Open || T.size() < 3) return;
                Exchange.GoldOut = Num(T[1]);
                Exchange.BankOut = Num(T[2]);
                Exchange.Gave.clear();
                for (size_t i = 3; i + 2 < T.size(); i += 3) {
                    const int Type = static_cast<int>(Num(T[i]));
                    Stack S;
                    S.Slot = static_cast<int>(Num(T[i + 1]));
                    S.Vnum = SlotVnum(Type, S.Slot);
                    S.Gear = Type == 0;
                    S.Amount = Type == 0 ? 1 : Num(T[i + 2]);
                    Exchange.Gave.push_back(S);
                }
            } else if (T[0] == "exc_list" && T.size() >= 5 && T[1] == "1") {
                const long Partner = static_cast<long>(Num(T[2]));
                if (T[3] == "-1") {
                    Exchange = {};
                    Exchange.Open = true;
                    Exchange.Partner = Partner;
                    PartnerInfos.clear();
                    return;
                }
                if (!Exchange.Open || Partner != Exchange.Partner) return;
                Exchange.GoldIn = Num(T[3]);
                Exchange.BankIn = Num(T[4]);
                Exchange.Got = OfferedItems(T, 5);
                if (Exchange.PartnerName.empty()) Exchange.PartnerName = TradeWindowPartner();
            } else if (T[0] == "exc_close" && !IsSend) {
                const bool Done = T.size() >= 2 && T[1] == "1";
                if (Done && Exchange.Open) {
                    NoteSelf();
                    Deal D;
                    D.Kind = Trade;
                    D.Partner = Exchange.Partner;
                    if (const auto Found = Names.find(Exchange.Partner); Found != Names.end()) D.PartnerName = Found->second;
                    if (D.PartnerName.empty()) D.PartnerName = Exchange.PartnerName;
                    D.GoldOut = Exchange.GoldOut;
                    D.GoldIn = Exchange.GoldIn;
                    D.BankOut = Exchange.BankOut;
                    D.BankIn = Exchange.BankIn;
                    D.Gave = Exchange.Gave;
                    D.Got = Exchange.Got;
                    for (Stack& S : D.Gave) {
                        const auto Found = S.Gear ? OwnInfos.find(S.Slot) : OwnInfos.end();
                        if (Found == OwnInfos.end() || InfoVnum(Found->second) != S.Vnum) continue;
                        S.Info = Found->second;
                        RarityFromInfo(S);
                    }
                    for (Stack& S : D.Got) {
                        const auto Found = S.Gear ? PartnerInfos.find(S.Slot) : PartnerInfos.end();
                        if (Found != PartnerInfos.end() && InfoVnum(Found->second) == S.Vnum) S.Info = Found->second;
                    }
                    Record(std::move(D));
                }
                Exchange = {};
            }
        }

        void OnPacket(const std::string& Text, const bool IsSend) {
            const auto T = Tokens(Text);
            if (T.empty()) return;
            const std::string& Header = T[0];
            if (Header == "exc_list" || Header == "exc_close") {
                OnTradePacket(T, IsSend);
            } else if (IsSend) {
                if (Header == "c_reg" && T.size() >= 11) {
                    Sent = {NowMs(), SlotVnum(static_cast<int>(Num(T[2])), static_cast<int>(Num(T[3]))), static_cast<int>(Num(T[8])),
                            Num(T[9]), Num(T[10])};
                } else if (Header == "c_scalc" && T.size() >= 2) {
                    Collecting = Num(T[1]);
                } else if (Header == "c_buy" && T.size() >= 2) {
                    Buying = Num(T[1]);
                } else if (Header == "eqinfo" && T.size() >= 3) {
                    AskedFor = T[1] == "1" ? AskedOwnSlot : T[1] == "5" ? AskedPartnerSlot : AskedNothing;
                    AskedSlot = static_cast<int>(Num(T[2]));
                }
            } else if (Header == "e_info") {
                const std::string Info = Text.substr(Text.find(' ') + 1);
                if (AskedFor == AskedOwnSlot) OwnInfos[AskedSlot] = Info;
                else if (AskedFor == AskedPartnerSlot) PartnerInfos[AskedSlot] = Info;
                AskedFor = AskedNothing;
            } else if (Header == "rc_blist") {
                OnSearch(T);
            } else if (Header == "rc_buy") {
                if (T.size() < 6 || T[1] != "1") return;
                NoteSelf();
                Deal D;
                D.Kind = Purchase;
                D.ListingId = Buying;
                D.Vnum = static_cast<int>(Num(T[2]));
                D.PartnerName = T[3];
                D.Listed = D.Sold = static_cast<int>(Num(T[4]));
                D.Price = Num(T[5]);
                if (const auto Found = Offers.find(Buying); Found != Offers.end()) {
                    D.Rare = Found->second.Rare;
                    D.Upgrade = Found->second.Upgrade;
                    D.Info = Found->second.Info;
                    D.Gear = !D.Info.empty();
                }
                Buying = 0;
                Record(std::move(D));
            } else if (Header == "rc_reg") {
                if (T.size() >= 2 && T[1] == "1" && Sent.At) Registered.push_back(Sent);
                Sent = {};
            } else if (Header == "rc_slist") {
                OnListings(T);
            } else if (Header == "rc_scalc") {
                OnCollected(T);
            } else if (Header == "inv" && T.size() >= 2) {
                const int Type = static_cast<int>(Num(T[1]));
                std::erase_if(Inventory, [&](const auto& Entry) { return Entry.first.first == Type; });
                for (size_t i = 2; i < T.size(); i++) NoteInventory(Type, T[i]);
            } else if (Header == "ivn" && T.size() >= 3) {
                NoteInventory(static_cast<int>(Num(T[1])), T[2]);
            } else if (Header == "in" && T.size() >= 5 && T[1] == "1") {
                Names[static_cast<long>(Num(T[4]))] = T[2];
            } else if (Header == "dlgi2" && T.size() >= 3 && T[1].starts_with("#req_exc^")) {
                const auto Parts = Split(T[1], '^');
                if (Parts.size() >= 3) Names[static_cast<long>(Num(Parts[2]))] = T.back();
            } else if (Header == "pinit") {
                for (size_t i = 2; i < T.size(); i++) {
                    const auto F = Split(T[i], '|');
                    if (F.size() > 4 && F[0] == "1") Names[static_cast<long>(Num(F[1]))] = F[4];
                }
            } else if (Header == "c_info" && T.size() >= 7) {
                SelfName = T[1];
                if (const long Id = static_cast<long>(Num(T[6])); Id && Id != SelfId) {
                    SelfId = Id;
                    Inventory.clear();
                    OwnInfos.clear();
                    Revision++;
                }
            }
        }


        std::wstring Thousands(const int64_t Value) {
            std::wstring Digits = std::to_wstring(Value < 0 ? -Value : Value);
            for (int At = static_cast<int>(Digits.size()) - 3; At > 0; At -= 3) Digits.insert(static_cast<size_t>(At), L",");
            return (Value < 0 ? L"-" : L"") + Digits;
        }

        std::wstring Signed(const int64_t Value) {
            return Value > 0 ? L"+" + Thousands(Value) : Thousands(Value);
        }

        std::wstring ItemName(const int Vnum) {
            if (Vnum == GoldVnum) return L"Gold";
            std::wstring Name = Vnum > 0 ? GameData::ItemName(Vnum) : L"";
            return Name.empty() ? (Vnum > 0 ? L"Item #" + std::to_wstring(Vnum) : L"Unknown item") : Name;
        }

        const wchar_t* RarityWord(const int Rare) { return Records::RarityWord(Rare); }
        Color RarityColor(const int Rare) { return Records::RarityColor(Rare); }

        std::wstring GearName(const int Vnum, const int Rare) {
            const std::wstring Word = RarityWord(Rare);
            return Word.empty() ? ItemName(Vnum) : Word + L" " + ItemName(Vnum);
        }

        std::wstring GearTitle(const int Vnum, const int Rare, const int Upgrade) {
            return GearName(Vnum, Rare) + (Upgrade ? L" +" + std::to_wstring(Upgrade) : L"");
        }

        std::wstring StackName(const Stack& S) {
            if (S.Gear) return GearTitle(S.Vnum, S.Rare, S.Upgrade);
            std::wstring Name = ItemName(S.Vnum);
            if (S.Amount != 1) Name += L" x" + Thousands(S.Amount);
            return Name;
        }

        int OutcomeOf(const Deal& D) {
            return D.Sold >= D.Listed ? SoldOut : D.Sold > 0 ? PartlySold : NotSold;
        }

        std::wstring OutcomeName(const int Value) {
            return Value == SoldOut ? L"Sold out" : Value == PartlySold ? L"Partly sold" : L"Not sold";
        }

        int64_t UnitPrice(const Deal& D) {
            return D.Package && D.Listed > 0 ? D.Price / D.Listed : D.Price;
        }

        int64_t Earned(const Deal& D) {
            return D.Kind == Trade ? D.GoldIn : D.Kind == Bazaar ? D.Received : 0;
        }

        int64_t Paid(const Deal& D) {
            return D.Price * D.Sold;
        }

        int64_t Spent(const Deal& D) {
            return D.Kind == Trade ? D.GoldOut : D.Kind == Bazaar ? std::max<int64_t>(0, D.Tax) : Paid(D);
        }

        bool TradeBuy(const Deal& D) {
            return D.Kind == Trade && D.GoldOut > 0 && !D.GoldIn && D.Gave.empty() && D.Got.size() == 1 && D.Got[0].Amount > 0;
        }

        bool TradeSale(const Deal& D) {
            return D.Kind == Trade && D.GoldIn > 0 && !D.GoldOut && D.Got.empty() && D.Gave.size() == 1 && D.Gave[0].Amount > 0;
        }

        std::wstring Span(const int64_t Ms) {
            const int64_t Minutes = std::max<int64_t>(0, Ms / 60'000);
            if (Minutes < 60) return std::to_wstring(Minutes) + (Minutes == 1 ? L" minute" : L" minutes");
            if (Minutes < 1440) return std::to_wstring(Minutes / 60) + L"h " + std::to_wstring(Minutes % 60) + L"m";
            return std::to_wstring(Minutes / 1440) + L"d " + std::to_wstring(Minutes % 1440 / 60) + L"h";
        }

        std::wstring PartnerName(const Deal& D) {
            return D.PartnerName.empty() ? L"#" + std::to_wstring(D.Partner) : Wide(D.PartnerName);
        }

        std::wstring Side(const int64_t Coins, const int64_t Bank, const std::vector<Stack>& Items) {
            std::wstring Text;
            if (Coins) Text = Thousands(Coins) + L" gold";
            if (Bank) Text += (Text.empty() ? L"" : L", ") + Thousands(Bank) + L" bank gold";
            for (const Stack& S : Items) Text += (Text.empty() ? L"" : L", ") + StackName(S);
            return Text.empty() ? L"nothing" : Text;
        }

        void SaySale(const Deal& D) {
            const Stack Item{D.Vnum, D.Sold, D.Rare, D.Upgrade, D.Gear};
            std::wstring Text;
            if (D.Kind == Bazaar) {
                Text = L"Sold " + StackName(Item) + L" on the NosBazaar for " + Thousands(Earned(D)) + L" gold";
            } else if (D.Kind == Purchase) {
                Text = L"Bought " + StackName(Item) + L" for " + Thousands(Paid(D)) + L" gold";
            } else {
                Text = L"Traded with " + PartnerName(D) + L": gave " + Side(D.GoldOut, D.BankOut, D.Gave) + L", got " +
                       Side(D.GoldIn, D.BankIn, D.Got);
            }
            Light::Say(Light::Line::Sale, Text);
        }

        void __cdecl OnSayChanged(void*) {
            Light::SaveSayFlags();
        }

        Color SideColor(const int64_t Coins, const int64_t Bank, const std::vector<Stack>& Items) {
            return !Coins && !Bank && Items.size() == 1 && Items[0].Gear ? RarityColor(Items[0].Rare) : Plain;
        }

        constexpr int16_t NothingIcon = -2;

        void SetSlot(TNTIconWidget* Icon, IconProperties* Block, const int16_t IconId) {
            if (!Icon || !Block) return;
            if (IconId == NothingIcon) {
                if (Icon->image) Icon->image = nullptr;
                Show(Icon, true);
                return;
            }
            if (!Icon->image) Icon->image = Block;
            WidgetKit::SetItemIcon(Icon, IconId >= 0 ? IconId : static_cast<int16_t>(-1));
        }

        int16_t FirstIcon(const std::vector<Stack>& Items, const int64_t Coins) {
            if (!Items.empty()) return GameData::ItemIcon(Items.front().Vnum);
            return Coins ? GameData::ItemIcon(GoldVnum) : NothingIcon;
        }

        enum class View { List, Stats };
        enum StatsKind { ByItem, ByPlayer };

        constexpr int MaxRows = 20;
        int TableRows = 15;
        constexpr int TableColumns = 8;
        constexpr int CardCount = 5;
        constexpr int16_t Top = 4;
        constexpr int16_t SideX = 12;
        constexpr int16_t SideWidth = 160;
        constexpr int16_t MainX = SideX + SideWidth + 14;
        constexpr int16_t CardHeight = (ListBottom - (Top + 26)) / CardCount;
        constexpr int SummaryLines = 7;
        constexpr int16_t IconSize = 16;

        TLBSWidget* PageWidget = nullptr;
        int16_t MainWidth = 0;
        TEWLabel* Heading = nullptr;
        TEWLabel* Lines[3]{};
        TEWLabel* Summary[SummaryLines]{};
        Table Grid;
        Pager Pages;
        Clicks Click;
        Clicks RightClick{VK_RBUTTON};
        TNTIconWidget* RowIcons[MaxRows]{};

        enum MenuItem { MenuCopy, MenuDelete, MenuCount };
        constexpr int16_t MenuWidth = 130;
        TLBSWidget* Menu = nullptr;
        TEWButtonWidget* MenuButtons[MenuCount]{};
        int MenuDeal = -1;
        bool ConfirmDelete = false;
        WidgetKit::Tab ListButton, StatsButton;
        TLBSWidget* OpenToggle = nullptr;
        bool ShowOpen = false;
        std::vector<int64_t> OpenShown;
        WidgetKit::Tab KindButtons[2];

        struct Card {
            TLBSWidget* Box = nullptr;
            TEWControlWidget* Strip = nullptr;
            TEWGuageWidget* Bar = nullptr;
            TNTIconWidget* Icon = nullptr;
            TNTIconWidget* Icon2 = nullptr;
            IconProperties* Block = nullptr;
            IconProperties* Block2 = nullptr;
            TEWGraphicButtonWidget* Hit = nullptr;
            TEWLabel* Name = nullptr;
            TEWLabel* Result = nullptr;
            TEWLabel* When = nullptr;
            TEWLabel* Line2 = nullptr;
            TEWLabel* Line3 = nullptr;
            TEWLabel* Tag2 = nullptr;
            TEWLabel* Tag3 = nullptr;
            TEWLabel* Net = nullptr;
        };
        constexpr int16_t CardTextX = 50;
        constexpr int16_t TagWidth = 34;
        Card Cards[CardCount];

        constexpr int FilterCount = 5;
        enum FilterKind { CharacterFilter, TypeFilter, ItemFilter, PlayerFilter, ResultFilter };
        constexpr int ThisCharacter = -2;
        WidgetKit::Dropdown* Pickers[FilterCount]{};
        std::vector<int> PickerValues[FilterCount];
        int Filters[FilterCount] = {ThisCharacter, -1, -1, -1, -1};
        size_t FilteredFrom = static_cast<size_t>(-1);

        View Current = View::List;
        int StatsBy = ByItem;
        int PageIndex = 0;
        std::vector<int> RowTargets;
        std::vector<std::pair<int64_t, int64_t>> RowListed;
        bool Dirty = true;
        int ShownRevision = -1;

        bool HasItem(const Deal& D, const int Vnum) {
            if (D.Kind != Trade) return D.Vnum == Vnum;
            auto Same = [&](const Stack& S) { return S.Vnum == Vnum; };
            return std::any_of(D.Gave.begin(), D.Gave.end(), Same) || std::any_of(D.Got.begin(), D.Got.end(), Same);
        }

        bool Matches(const Deal& D, const int Upto = FilterCount) {
            if (Filters[CharacterFilter] == ThisCharacter && SelfId && D.Self != SelfId) return false;
            if (Filters[CharacterFilter] >= 0 && D.Self != Filters[CharacterFilter]) return false;
            if (Upto > TypeFilter && Filters[TypeFilter] >= 0 && D.Kind != Filters[TypeFilter]) return false;
            if (Upto > ItemFilter && Filters[ItemFilter] >= 0 && !HasItem(D, Filters[ItemFilter])) return false;
            if (Upto > PlayerFilter && Filters[PlayerFilter] >= 0 && (D.Kind != Trade || D.Partner != Filters[PlayerFilter])) return false;
            if (Upto > ResultFilter && Filters[ResultFilter] >= 0 && (D.Kind != Bazaar || OutcomeOf(D) != Filters[ResultFilter])) return false;
            return true;
        }

        std::vector<int> Filtered() {
            std::vector<int> Order;
            for (int i = static_cast<int>(History.size()) - 1; i >= 0; i--) {
                if (Matches(History[i])) Order.push_back(i);
            }
            return Order;
        }

        const Deal* DealAt(const int Index) {
            return Index >= 0 && Index < static_cast<int>(History.size()) ? &History[Index] : nullptr;
        }

        int OpenTarget(const int Index) {
            return -2 - Index;
        }

        const Listing* OpenAt(const int Target) {
            const int Index = -2 - Target;
            if (Index < 0 || Index >= static_cast<int>(OpenShown.size())) return nullptr;
            const auto Found = Listings.find(OpenShown[Index]);
            return Found == Listings.end() ? nullptr : &Found->second;
        }

        std::vector<int64_t> OpenListings() {
            std::vector<int64_t> Ids;
            if (!ShowOpen || (Filters[TypeFilter] >= 0 && Filters[TypeFilter] != Bazaar) || Filters[PlayerFilter] >= 0 || Filters[ResultFilter] >= 0) {
                return Ids;
            }
            for (const auto& [Id, L] : Listings) {
                if (Filters[CharacterFilter] == ThisCharacter && SelfId && L.Self != SelfId) continue;
                if (Filters[CharacterFilter] >= 0 && L.Self != Filters[CharacterFilter]) continue;
                if (Filters[ItemFilter] >= 0 && L.Vnum != Filters[ItemFilter]) continue;
                Ids.push_back(Id);
            }
            std::stable_sort(Ids.begin(), Ids.end(), [](const int64_t A, const int64_t B) {
                const Listing& La = Listings[A];
                const Listing& Lb = Listings[B];
                if (!La.ListedAt != !Lb.ListedAt) return !La.ListedAt;
                return La.ListedAt > Lb.ListedAt;
            });
            return Ids;
        }

        std::map<int, std::wstring> PartnerNames;

        std::wstring PartnerById(const int Id) {
            const auto Found = PartnerNames.find(Id);
            return Found == PartnerNames.end() || Found->second.empty() ? L"#" + std::to_wstring(Id) : Found->second;
        }

        std::wstring TypeName(const int Value) {
            return Value == Trade ? L"Trades" : Value == Bazaar ? L"Bazaar sales" : L"Bazaar buys";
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
            FilteredFrom = History.size();
            std::map<int, std::wstring> Characters;
            PartnerNames.clear();
            for (const Deal& D : History) {
                if (!D.SelfName.empty()) Characters[static_cast<int>(D.Self)] = Wide(D.SelfName);
                else Characters.try_emplace(static_cast<int>(D.Self), L"#" + std::to_wstring(D.Self));
                if (D.Kind == Trade && !D.PartnerName.empty()) PartnerNames[static_cast<int>(D.Partner)] = Wide(D.PartnerName);
            }
            if (WidgetKit::Dropdown* Picker = Pickers[CharacterFilter]) {
                std::vector<std::wstring> Names{L"This character", L"All characters"};
                PickerValues[CharacterFilter] = {ThisCharacter, -1};
                int Selected = Filters[CharacterFilter] == -1 ? 1 : 0;
                std::vector<std::pair<int, std::wstring>> ByCharacterName(Characters.begin(), Characters.end());
                std::stable_sort(ByCharacterName.begin(), ByCharacterName.end(),
                                 [](const auto& A, const auto& B) { return lstrcmpiW(A.second.c_str(), B.second.c_str()) < 0; });
                for (const auto& [Id, Name] : ByCharacterName) {
                    if (Id == Filters[CharacterFilter]) Selected = static_cast<int>(Names.size());
                    Names.push_back(Name);
                    PickerValues[CharacterFilter].push_back(Id);
                }
                if (!Selected) Filters[CharacterFilter] = ThisCharacter;
                Picker->SetItems(std::move(Names));
                Picker->SetSelected(Selected);
            }

            std::set<int> Kinds;
            for (const Deal& D : History) {
                if (Matches(D, TypeFilter)) Kinds.insert(D.Kind);
            }
            FillPicker(TypeFilter, L"Everything", {Kinds.begin(), Kinds.end()}, &TypeName);

            std::set<int> ItemSet;
            for (const Deal& D : History) {
                if (!Matches(D, ItemFilter)) continue;
                if (D.Kind != Trade) ItemSet.insert(D.Vnum);
                for (const Stack& S : D.Gave) ItemSet.insert(S.Vnum);
                for (const Stack& S : D.Got) ItemSet.insert(S.Vnum);
            }
            ItemSet.erase(0);
            std::vector<int> Items(ItemSet.begin(), ItemSet.end());
            std::sort(Items.begin(), Items.end(), [](const int A, const int B) { return lstrcmpiW(ItemName(A).c_str(), ItemName(B).c_str()) < 0; });
            std::vector<int16_t> Icons;
            for (const int Vnum : Items) Icons.push_back(GameData::ItemIcon(Vnum));
            FillPicker(ItemFilter, L"All items", Items, &ItemName, std::move(Icons));

            std::map<int, int> Partners;
            for (const Deal& D : History) {
                if (D.Kind == Trade && Matches(D, PlayerFilter)) Partners[static_cast<int>(D.Partner)]++;
            }
            std::vector<int> Players;
            for (const auto& [Id, Count] : Partners) Players.push_back(Id);
            std::stable_sort(Players.begin(), Players.end(), [&](const int A, const int B) { return Partners[A] > Partners[B]; });
            FillPicker(PlayerFilter, L"Anyone", Players, &PartnerById);

            std::set<int> Outcomes;
            for (const Deal& D : History) {
                if (D.Kind == Bazaar && Matches(D, ResultFilter)) Outcomes.insert(OutcomeOf(D));
            }
            FillPicker(ResultFilter, L"Any result", {Outcomes.begin(), Outcomes.end()}, &OutcomeName);
        }

        bool AnyPickerOpen() {
            for (WidgetKit::Dropdown* Picker : Pickers) {
                if (Picker && Picker->IsOpen()) return true;
            }
            return false;
        }

        void SetLine(const int Index, const std::wstring& Text, const Color& Tint = Hint) {
            SetText(Lines[Index], Text, Tint, MainWidth);
        }

        void HideRowIcons() {
            for (TNTIconWidget* Icon : RowIcons) WidgetKit::SetItemIcon(Icon, -1);
        }

        void SetRowIcon(const int Slot, const int Column, const int16_t IconId) {
            TNTIconWidget* Icon = Slot >= 0 && Slot < MaxRows ? RowIcons[Slot] : nullptr;
            if (!Icon) return;
            const int16_t X = Grid.ColumnX(Column);
            const auto Y = static_cast<int16_t>(Grid.RowTop(Slot) + 1);
            Icon->rect = {X, Y, static_cast<int16_t>(X + IconSize), static_cast<int16_t>(Y + IconSize)};
            WidgetKit::SetItemIcon(Icon, IconId);
        }

        void ShowControls() {
            WidgetKit::SetTabActive(ListButton, Current == View::List);
            WidgetKit::SetTabActive(StatsButton, Current == View::Stats);
            for (int i = 0; i < 2; i++) {
                Show(KindButtons[i].Button, Current == View::Stats);
                WidgetKit::SetTabActive(KindButtons[i], StatsBy == i);
            }
            Show(Heading, Current == View::List);
            for (TEWLabel* Line : Lines) Show(Line, Current != View::List);
            for (Card& C : Cards) Show(C.Box, Current == View::List);
            Show(OpenToggle, Current == View::List);
            if (Current == View::List) Grid.SetColumns({});
        }

        void Go(const View Next) {
            Current = Next;
            PageIndex = 0;
            Dirty = true;
            ShowControls();
        }

        int PageCountFor(const int Count, const int PerPage) {
            return std::max(1, (Count + PerPage - 1) / PerPage);
        }

        template <typename RowFn>
        void FillRows(const int Count, RowFn&& Row) {
            const int PageCount = PageCountFor(Count, TableRows);
            PageIndex = std::clamp(PageIndex, 0, PageCount - 1);
            Grid.ClearRows();
            for (int Slot = 0; Slot < TableRows; Slot++) {
                const int At = PageIndex * TableRows + Slot;
                if (At < Count) Row(Slot, At);
            }
            Pages.Update(PageIndex, PageCount, TableRows, Count);
        }

        void RefreshSummary() {
            int Counts[3] = {};
            int64_t In = 0, Out = 0, Tax = 0, Listed = 0, Sold = 0, Best = 0;
            for (const int Index : Filtered()) {
                const Deal& D = History[Index];
                Counts[D.Kind]++;
                In += Earned(D);
                Out += Spent(D);
                if (D.Kind == Bazaar) {
                    Tax += std::max<int64_t>(0, D.Tax);
                    Listed += D.Listed;
                    Sold += D.Sold;
                }
                Best = std::max(Best, Earned(D));
            }
            const int64_t Net = In - Out;
            const std::wstring Texts[SummaryLines] = {
                std::to_wstring(Counts[Trade]) + L" trades, " + std::to_wstring(Counts[Bazaar]) + L" sales, " + std::to_wstring(Counts[Purchase])
                    + L" buys",
                L"Gold in " + Compact(In),
                L"Gold out " + Compact(Out),
                std::wstring(L"Net ") + (Net > 0 ? L"+" : Net < 0 ? L"-" : L"") + Compact(Net < 0 ? -Net : Net),
                L"Bazaar tax " + Compact(Tax),
                L"Sold " + Thousands(Sold) + L" of " + Thousands(Listed) + L" (" + Percent(Sold, Listed) + L")",
                L"Biggest sale " + (Best ? Thousands(Best) : L"-"),
            };
            for (int i = 0; i < SummaryLines; i++) {
                const Color& Tint = i == 0 ? Gold : i == 3 ? (Net > 0 ? Good : Net < 0 ? Bad : Hint) : Hint;
                SetText(Summary[i], Texts[i], Tint, SideWidth);
            }
        }

        void PlaceLine(TEWLabel* Line, const int16_t X, const int16_t Width) {
            if (!Line || (Line->rect.left == X && Line->pxPerLine == Width)) return;
            Line->rect = {X, Line->rect.top, static_cast<int16_t>(X + Width), Line->rect.bottom};
            Line->pxPerLine = Width;
        }

        void FillCard(Card& C, const Deal& D) {
            static const Color StripTrade(255, 40, 150, 255);
            static const Color StripSold(255, 40, 205, 60);
            static const Color StripNone(255, 225, 45, 40);
            static const Color StripBought(255, 170, 110, 255);
            const auto TextWidth = static_cast<int16_t>(MainWidth - 50);
            const int64_t Net = Earned(D) - Spent(D);
            SetText(C.When, Ago(D.At), Hint, 110);
            SetText(C.Net, Net ? Signed(Net) + L" gold" : L"", Net > 0 ? Good : Bad, 160);
            const bool Tagged = D.Kind == Trade;
            const int16_t Shift = Tagged ? TagWidth : 0;
            PlaceLine(C.Line2, static_cast<int16_t>(CardTextX + Shift), static_cast<int16_t>(TextWidth - Shift));
            PlaceLine(C.Line3, static_cast<int16_t>(CardTextX + Shift), static_cast<int16_t>(TextWidth - 166 - Shift));
            Show(C.Tag2, Tagged);
            Show(C.Tag3, Tagged);
            if (D.Kind == Trade) {
                SetColor(C.Strip, StripTrade);
                SetText(C.Name, L"Trade with " + PartnerName(D), Gold, TextWidth - 216);
                int GearCount = 0, SavedCount = 0;
                for (const auto* Items : {&D.Gave, &D.Got}) {
                    for (const Stack& S : *Items) {
                        if (!S.Gear) continue;
                        GearCount++;
                        if (!S.Info.empty()) SavedCount++;
                    }
                }
                if (!GearCount) SetText(C.Result, L"Trade", Plain, 90);
                else if (SavedCount == GearCount) SetText(C.Result, L"Details saved", Good, 90);
                else if (!SavedCount) SetText(C.Result, L"No details", Bad, 90);
                else SetText(C.Result, L"Details " + std::to_wstring(SavedCount) + L"/" + std::to_wstring(GearCount), Gold, 90);
                SetText(C.Tag2, L"Gave:", Hint, TagWidth);
                SetText(C.Tag3, L"Got:", Hint, TagWidth);
                SetText(C.Line2, Side(D.GoldOut, D.BankOut, D.Gave), SideColor(D.GoldOut, D.BankOut, D.Gave), TextWidth - TagWidth);
                SetText(C.Line3, Side(D.GoldIn, D.BankIn, D.Got), SideColor(D.GoldIn, D.BankIn, D.Got), TextWidth - 166 - TagWidth);
                SetSlot(C.Icon, C.Block, FirstIcon(D.Gave, D.GoldOut));
                SetSlot(C.Icon2, C.Block2, FirstIcon(D.Got, D.GoldIn));
                Show(C.Bar, false);
                return;
            }
            const int16_t ItemIconId = GameData::ItemIcon(D.Vnum);
            const int16_t GoldIconId = GameData::ItemIcon(GoldVnum);
            if (D.Kind == Purchase) {
                SetSlot(C.Icon, C.Block, GoldIconId);
                SetSlot(C.Icon2, C.Block2, ItemIconId);
            } else {
                SetSlot(C.Icon, C.Block, ItemIconId);
                SetSlot(C.Icon2, C.Block2, D.Received > 0 ? GoldIconId : NothingIcon);
            }
            if (D.Gear) SetText(C.Name, GearTitle(D.Vnum, D.Rare, D.Upgrade), RarityColor(D.Rare), TextWidth - 216);
            else SetText(C.Name, ItemName(D.Vnum) + L" x" + Thousands(D.Sold), Gold, TextWidth - 216);
            if (D.Kind == Purchase) {
                SetColor(C.Strip, StripBought);
                SetText(C.Result, L"Bought", Plain, 90);
                SetText(C.Line2, Thousands(D.Price) + L" each, paid " + Thousands(Paid(D)) + L" gold", Plain, TextWidth);
                SetText(C.Line3, L"From " + Wide(D.PartnerName) + L" on the bazaar", Hint, TextWidth - 166);
                Show(C.Bar, false);
                return;
            }
            const int Result = OutcomeOf(D);
            SetColor(C.Strip, Result == SoldOut ? StripSold : Result == PartlySold ? Gold : StripNone);
            SetText(C.Result, L"Sold " + std::to_wstring(D.Sold) + L"/" + std::to_wstring(D.Listed),
                    Result == SoldOut ? Good : Result == PartlySold ? Gold : Bad, 90);
            std::wstring Line2 = Thousands(UnitPrice(D)) + L" each, received " + Thousands(D.Received) + L" gold";
            if (D.Tax >= 0) Line2 += L", tax " + Thousands(D.Tax);
            SetText(C.Line2, Line2, Plain, TextWidth);
            std::wstring Line3 = OutcomeName(Result);
            if (D.ListedAt) Line3 += L", " + Span(D.At - D.ListedAt) + L" on the bazaar";
            SetText(C.Line3, Line3, Hint, TextWidth - 166);
            Show(C.Bar, true);
            if (C.Bar) {
                const float Fill = D.Listed > 0 ? std::clamp(static_cast<float>(D.Sold) / static_cast<float>(D.Listed), 0.0f, 1.0f) : 0.0f;
                if (C.Bar->fillPercent != Fill) C.Bar->fillPercent = Fill;
            }
        }

        void FillOpenCard(Card& C, const Listing& L) {
            static const Color StripOpen(255, 60, 190, 220);
            const auto TextWidth = static_cast<int16_t>(MainWidth - 50);
            PlaceLine(C.Line2, CardTextX, TextWidth);
            PlaceLine(C.Line3, CardTextX, static_cast<int16_t>(TextWidth - 166));
            Show(C.Tag2, false);
            Show(C.Tag3, false);
            SetColor(C.Strip, StripOpen);
            SetSlot(C.Icon, C.Block, GameData::ItemIcon(L.Vnum));
            SetSlot(C.Icon2, C.Block2, -1);
            if (!L.Info.empty()) SetText(C.Name, GearTitle(L.Vnum, L.Rare, L.Upgrade), RarityColor(L.Rare), TextWidth - 216);
            else SetText(C.Name, ItemName(L.Vnum) + L" x" + Thousands(L.Amount), Gold, TextWidth - 216);
            SetText(C.Result, L"On sale " + std::to_wstring(L.Sold) + L"/" + std::to_wstring(L.Amount), L.Sold ? Gold : Plain, 90);
            SetText(C.When, L.ListedAt ? Ago(L.ListedAt) : L"Time unknown", L.ListedAt ? Hint : Bad, 110);
            SetText(C.Net, L"", Plain, 160);
            const int64_t Unit = L.Package && L.Amount > 0 ? L.Price / L.Amount : L.Price;
            std::wstring Line2 = Thousands(Unit) + L" each, " + Thousands(L.Amount - L.Sold) + L" left";
            if (L.Tax >= 0) Line2 += L", tax " + Thousands(L.Tax);
            SetText(C.Line2, Line2, Plain, TextWidth);
            if (!L.ListedAt) SetText(C.Line3, L"Listing time was missed", Bad, TextWidth - 166);
            else SetText(C.Line3, L"On the bazaar for " + Span(NowMs() - L.ListedAt), Hint, TextWidth - 166);
            Show(C.Bar, true);
            if (C.Bar) {
                const float Fill = L.Amount > 0 ? std::clamp(static_cast<float>(L.Sold) / static_cast<float>(L.Amount), 0.0f, 1.0f) : 0.0f;
                if (C.Bar->fillPercent != Fill) C.Bar->fillPercent = Fill;
            }
        }

        void RefreshList() {
            const auto Order = Filtered();
            OpenShown = OpenListings();
            const int OpenCount = static_cast<int>(OpenShown.size());
            const int Total = OpenCount + static_cast<int>(Order.size());
            const int PageCount = PageCountFor(Total, CardCount);
            PageIndex = std::clamp(PageIndex, 0, PageCount - 1);
            SetText(Heading, !Total ? (History.empty() && !ShowOpen ? L"Nothing yet. Trades are saved when they end, bazaar sales when you collect them, buys right away."
                                                                    : L"Nothing matches these filters.")
                                    : OpenCount ? L"Open listings first, as of the last time you looked at them on the NosBazaar."
                                                : L"Newest first. Click equipment to see it like in game. Right-click to copy or delete.", Hint, MainWidth);
            RowTargets.assign(CardCount, -1);
            for (int Slot = 0; Slot < CardCount; Slot++) {
                const int At = PageIndex * CardCount + Slot;
                const bool Used = At < Total;
                Show(Cards[Slot].Box, Used);
                if (!Used) continue;
                if (At < OpenCount) {
                    RowTargets[Slot] = OpenTarget(At);
                    FillOpenCard(Cards[Slot], Listings[OpenShown[At]]);
                    continue;
                }
                RowTargets[Slot] = Order[At - OpenCount];
                FillCard(Cards[Slot], History[Order[At - OpenCount]]);
            }
            Pages.Update(PageIndex, PageCount, CardCount, Total);
        }

        struct ItemTally {
            int64_t Listed = 0;
            int64_t ListedSold = 0;
            int64_t Sold = 0;
            int64_t SoldValue = 0;
            int64_t Earned = 0;
            int64_t Bought = 0;
            int64_t BoughtValue = 0;
            int64_t Last = 0;
        };

        struct PlayerTally {
            int Trades = 0;
            int64_t GoldIn = 0;
            int64_t GoldOut = 0;
            int64_t ItemsIn = 0;
            int64_t ItemsOut = 0;
            int64_t Last = 0;
            std::wstring Name;
        };

        void RefreshStats() {
            const auto Order = Filtered();
            RowTargets.assign(TableRows, -1);
            RowListed.assign(TableRows, {0, 0});
            if (StatsBy == ByItem) {
                std::map<int, ItemTally> Items;
                for (const int Index : Order) {
                    const Deal& D = History[Index];
                    if (D.Kind == Bazaar) {
                        ItemTally& T = Items[D.Vnum];
                        T.Listed += D.Listed;
                        T.ListedSold += D.Sold;
                        T.Sold += D.Sold;
                        T.SoldValue += UnitPrice(D) * D.Sold;
                        T.Earned += D.Received;
                        T.Last = std::max(T.Last, D.At);
                    } else if (D.Kind == Purchase) {
                        ItemTally& T = Items[D.Vnum];
                        T.Bought += D.Sold;
                        T.BoughtValue += Paid(D);
                        T.Last = std::max(T.Last, D.At);
                    } else if (TradeSale(D)) {
                        ItemTally& T = Items[D.Gave[0].Vnum];
                        T.Sold += D.Gave[0].Amount;
                        T.SoldValue += D.GoldIn;
                        T.Earned += D.GoldIn;
                        T.Last = std::max(T.Last, D.At);
                    } else if (TradeBuy(D)) {
                        ItemTally& T = Items[D.Got[0].Vnum];
                        T.Bought += D.Got[0].Amount;
                        T.BoughtValue += D.GoldOut;
                        T.Last = std::max(T.Last, D.At);
                    }
                }
                std::vector<std::pair<int, ItemTally>> Sorted(Items.begin(), Items.end());
                std::stable_sort(Sorted.begin(), Sorted.end(), [](const auto& A, const auto& B) { return A.second.Last > B.second.Last; });
                Grid.SetColumns({{L"Item", 140, 1, IconSize + 4}, {L"Sold", 50, 2}, {L"Avg sell", 64, 2}, {L"Earned", 80, 2},
                                 {L"Bought", 50, 2}, {L"Avg buy", 64, 2}, {L"Spent", 0, 2}});
                Records::SortRows(Sorted, Grid, [&](const auto& E, const int Column) {
                    const ItemTally& T = E.second;
                    const auto Count = [](const int64_t V) { return V ? Records::SortKey::Of(static_cast<double>(V)) : Records::SortKey::Missing(); };
                    switch (Column) {
                        case 0: return Records::SortKey::Of(ItemName(E.first));
                        case 1: return Count(T.Sold);
                        case 2: return T.Sold ? Records::SortKey::Of(static_cast<double>(T.SoldValue) / static_cast<double>(T.Sold)) : Records::SortKey::Missing();
                        case 3: return Count(T.Earned);
                        case 4: return Count(T.Bought);
                        case 5: return T.Bought ? Records::SortKey::Of(static_cast<double>(T.BoughtValue) / static_cast<double>(T.Bought)) : Records::SortKey::Missing();
                        default: return Count(T.BoughtValue);
                    }
                });
                SetLine(0, std::to_wstring(Order.size()) + L" trades, sales and buys match the filters."
                           + (Grid.SortColumn() < 0 ? L" Last traded first; click a column title to sort." : L""), Gold);
                SetLine(1, L"Counts the bazaar and trades of gold for one kind of item. Mixed trades only show in History.");
                SetLine(2, L"Hover Sold for how much of your listings sold. Click an item to list its trades, sales and buys.");
                FillRows(static_cast<int>(Sorted.size()), [&](const int Slot, const int At) {
                    const auto& [Vnum, T] = Sorted[At];
                    RowTargets[Slot] = Vnum;
                    Grid.Set(Slot, 0, ItemName(Vnum));
                    SetRowIcon(Slot, 0, GameData::ItemIcon(Vnum));
                    Grid.Set(Slot, 1, T.Sold ? Thousands(T.Sold) : L"-");
                    Grid.Set(Slot, 2, T.Sold ? Thousands(T.SoldValue / T.Sold) : L"-");
                    Grid.Set(Slot, 3, T.Earned ? Thousands(T.Earned) : L"-", T.Earned ? Good : Plain);
                    Grid.Set(Slot, 4, T.Bought ? Thousands(T.Bought) : L"-");
                    Grid.Set(Slot, 5, T.Bought ? Thousands(T.BoughtValue / T.Bought) : L"-");
                    Grid.Set(Slot, 6, T.BoughtValue ? Thousands(T.BoughtValue) : L"-", T.BoughtValue ? Bad : Plain);
                    RowListed[Slot] = {T.ListedSold, T.Listed};
                });
                return;
            }
            std::map<int, PlayerTally> Players;
            for (const int Index : Order) {
                const Deal& D = History[Index];
                if (D.Kind != Trade) continue;
                PlayerTally& T = Players[static_cast<int>(D.Partner)];
                T.Trades++;
                T.GoldIn += D.GoldIn;
                T.GoldOut += D.GoldOut;
                for (const Stack& S : D.Got) T.ItemsIn += S.Amount;
                for (const Stack& S : D.Gave) T.ItemsOut += S.Amount;
                T.Last = std::max(T.Last, D.At);
                if (!D.PartnerName.empty()) T.Name = Wide(D.PartnerName);
            }
            std::vector<std::pair<int, PlayerTally>> Sorted(Players.begin(), Players.end());
            std::stable_sort(Sorted.begin(), Sorted.end(), [](const auto& A, const auto& B) { return A.second.Trades > B.second.Trades; });
            Grid.SetColumns({{L"Player", 140}, {L"Trades", 50, 2}, {L"Gold got", 90, 2}, {L"Gold given", 90, 2}, {L"Items got", 70, 2},
                             {L"Items given", 76, 2}, {L"Last trade", 0, 2}}, 1);
            Records::SortRows(Sorted, Grid, [&](const auto& E, const int Column) {
                const PlayerTally& T = E.second;
                switch (Column) {
                    case 0: return Records::SortKey::Of(T.Name.empty() ? L"#" + std::to_wstring(E.first) : T.Name);
                    case 1: return Records::SortKey::Of(static_cast<double>(T.Trades));
                    case 2: return Records::SortKey::Of(static_cast<double>(T.GoldIn));
                    case 3: return Records::SortKey::Of(static_cast<double>(T.GoldOut));
                    case 4: return Records::SortKey::Of(static_cast<double>(T.ItemsIn));
                    case 5: return Records::SortKey::Of(static_cast<double>(T.ItemsOut));
                    default: return Records::SortKey::Of(static_cast<double>(T.Last));
                }
            });
            SetLine(0, std::to_wstring(Sorted.size()) + (Sorted.size() == 1 ? L" player" : L" players") + L" you traded with.", Gold);
            SetLine(1, std::wstring(Grid.SortColumn() < 0 ? L"Most trades first; click a column title to sort. " : L"")
                       + L"Items count every piece, so 15 Gillion Stones count 15.");
            SetLine(2, L"Click a player to list your trades with them.");
            FillRows(static_cast<int>(Sorted.size()), [&](const int Slot, const int At) {
                const auto& [Id, T] = Sorted[At];
                RowTargets[Slot] = Id;
                Grid.Set(Slot, 0, T.Name.empty() ? L"#" + std::to_wstring(Id) : T.Name);
                Grid.Set(Slot, 1, std::to_wstring(T.Trades));
                Grid.Set(Slot, 2, Thousands(T.GoldIn), T.GoldIn ? Gold : Plain);
                Grid.Set(Slot, 3, Thousands(T.GoldOut));
                Grid.Set(Slot, 4, Thousands(T.ItemsIn));
                Grid.Set(Slot, 5, Thousands(T.ItemsOut));
                Grid.Set(Slot, 6, Ago(T.Last), Hint);
            });
        }

        void Refresh() {
            if (!PageWidget) return;
            if (FilteredFrom != History.size()) FillPickers();
            RefreshSummary();
            HideRowIcons();
            Grid.SetActive(Current != View::List);
            switch (Current) {
                case View::List: RefreshList(); break;
                case View::Stats: RefreshStats(); break;
            }
        }

        void SetFilter(const int Which, const int Value) {
            Filters[Which] = Value;
            FilteredFrom = static_cast<size_t>(-1);
            const auto& Values = PickerValues[Which];
            const auto Found = std::find(Values.begin(), Values.end(), Value);
            if (Pickers[Which]) Pickers[Which]->SetSelected(Found == Values.end() ? 0 : static_cast<int>(Found - Values.begin()));
        }

        void OpenRow(const int Slot) {
            if (Current != View::Stats || Slot < 0 || Slot >= static_cast<int>(RowTargets.size()) || RowTargets[Slot] == -1) return;
            SetFilter(StatsBy == ByItem ? ItemFilter : PlayerFilter, RowTargets[Slot]);
            Go(View::List);
        }

        void CloseMenu() {
            if (Menu) Menu->isVisible = false;
            MenuDeal = -1;
            ConfirmDelete = false;
        }

        void DeleteDeal(const int Index) {
            if (Index < 0 || Index >= static_cast<int>(History.size())) return;
            History.erase(History.begin() + Index);
            std::string Text;
            for (const Deal& D : History) Text += ToJson(D) + "\n";
            WriteFile(HistoryFile(), Text);
            FilteredFrom = static_cast<size_t>(-1);
            Revision++;
            Dirty = true;
            ShowControls();
        }

        std::wstring CopyText(const Deal& D) {
            if (D.Kind == Trade) {
                return L"Trade with " + PartnerName(D) + L" (" + WhenWithYear(D.At) + L"): gave " + Side(D.GoldOut, D.BankOut, D.Gave) + L"; got "
                     + Side(D.GoldIn, D.BankIn, D.Got);
            }
            if (D.Kind == Purchase) {
                return L"Bought " + ItemName(D.Vnum) + L" x" + Thousands(D.Sold) + L" at " + Thousands(D.Price) + L" each from "
                     + Wide(D.PartnerName) + L", paid " + Thousands(Paid(D)) + L" (" + WhenWithYear(D.At) + L")";
            }
            return ItemName(D.Vnum) + L": sold " + std::to_wstring(D.Sold) + L"/" + std::to_wstring(D.Listed) + L" at " + Thousands(UnitPrice(D))
                 + L" each, received " + Thousands(D.Received) + L" (" + WhenWithYear(D.At) + L")";
        }

        void __cdecl OnMenu(void* Argument) {
            const int Item = static_cast<int>(reinterpret_cast<intptr_t>(Argument));
            const int Index = MenuDeal;
            const Deal* D = DealAt(Index);
            if (!D) {
                CloseMenu();
                return;
            }
            if (Item == MenuCopy) {
                CopyToClipboard(CopyText(*D));
                CloseMenu();
            } else if (Item == MenuDelete) {
                if (!ConfirmDelete) {
                    ConfirmDelete = true;
                    if (MenuButtons[MenuDelete]) MenuButtons[MenuDelete]->SetCaption(L"Click again to delete");
                    return;
                }
                CloseMenu();
                DeleteDeal(Index);
            }
        }

        void OpenMenu(const int Index, const TickContext& Context) {
            if (!Menu || !PageWidget) return;
            int32_t X = 0, Y = 0;
            for (const TLBSWidget* At = PageWidget; At; At = At->parent) {
                X += At->rect.left;
                Y += At->rect.top;
            }
            const auto Height = static_cast<int16_t>(MenuCount * TEWButtonWidget::RowHeight);
            const auto Left = static_cast<int16_t>(std::min<int32_t>(Context.mouseX - X, PageWidget->rect.right - PageWidget->rect.left - MenuWidth));
            const auto TopY = static_cast<int16_t>(Context.mouseY - Y);
            Menu->rect = {Left, TopY, static_cast<int16_t>(Left + MenuWidth), static_cast<int16_t>(TopY + Height)};
            const wchar_t* Captions[MenuCount] = {L"Copy as text", L"Delete"};
            for (int i = 0; i < MenuCount; i++) {
                if (MenuButtons[i]) MenuButtons[i]->SetCaption(Captions[i]);
            }
            MenuDeal = Index;
            ConfirmDelete = false;
            Menu->isVisible = true;
        }

        void Attach(TLBSWidget* Parent, TLBSWidget* Child) {
            if (!Parent || !Child) return;
            Child->parent = Parent;
            Parent->childrenList->push_back(Child);
        }

        void BuildMenu(TLBSWidget* Page) {
            Menu = Widget::Create<TLBSWidget>(Host);
            if (!Menu) return;
            Menu->isVisible = false;
            Attach(Page, Menu);
            for (int i = 0; i < MenuCount; i++) {
                TEWButtonWidget* Button = Widget::Create<TEWButtonWidget>(Host);
                if (!Button) continue;
                Button->rect.left = 0;
                Button->rect.top = static_cast<int16_t>(i * TEWButtonWidget::RowHeight);
                Button->SetWidth(MenuWidth);
                WidgetKit::SetOnClick(Button, &OnMenu, reinterpret_cast<void*>(static_cast<intptr_t>(i)));
                Attach(Menu, Button);
                MenuButtons[i] = Button;
            }
        }

        const std::string* FirstInfo(const std::vector<Stack>& Items) {
            for (const Stack& S : Items) {
                if (!S.Info.empty()) return &S.Info;
            }
            return nullptr;
        }

        bool CanShowItems() {
            if (!Host) return false;
            MEMORY_BASIC_INFORMATION Fn{}, Table{};
            const void* Call = reinterpret_cast<const void*>(Host->InjectReceiveRawPacket);
            constexpr DWORD Executable = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
            return Call && VirtualQuery(Call, &Fn, sizeof(Fn)) && VirtualQuery(Host, &Table, sizeof(Table))
                && Fn.AllocationBase == Table.AllocationBase && (Fn.Protect & Executable);
        }

        void ShowItem(const int Slot, const TickContext& Context) {
            const int Target = Slot >= 0 && Slot < static_cast<int>(RowTargets.size()) ? RowTargets[Slot] : -1;
            if (const Listing* L = OpenAt(Target); L && !L->Info.empty() && CanShowItems()) {
                Host->InjectReceiveRawPacket(("e_info " + L->Info).c_str());
                return;
            }
            const Deal* D = DealAt(Target);
            if (!D || !CanShowItems()) return;
            const std::string* Info = nullptr;
            if (D->Kind != Trade) Info = D->Info.empty() ? nullptr : &D->Info;
            else if (Over(Cards[Slot].Line2, static_cast<int16_t>(MainWidth - 56), 16, Context)) Info = FirstInfo(D->Gave);
            else if (Over(Cards[Slot].Line3, static_cast<int16_t>(MainWidth - 222), 16, Context)) Info = FirstInfo(D->Got);
            else Info = FirstInfo(D->Got) ? FirstInfo(D->Got) : FirstInfo(D->Gave);
            if (Info) Host->InjectReceiveRawPacket(("e_info " + *Info).c_str());
        }

        int CardAt() {
            for (int Slot = 0; Slot < CardCount; Slot++) {
                if (Hovered(Cards[Slot].Hit)) return Slot;
            }
            return -1;
        }

        std::vector<std::wstring> ItemLines(const wchar_t* Title, const int64_t Coins, const int64_t Bank, const std::vector<Stack>& Items) {
            std::vector<std::wstring> Out{Title};
            if (Coins) Out.push_back(Thousands(Coins) + L" gold");
            if (Bank) Out.push_back(Thousands(Bank) + L" bank gold");
            for (const Stack& S : Items) Out.push_back(StackName(S));
            if (Out.size() == 1) Out.push_back(L"Nothing");
            return Out;
        }

        void __cdecl OnPick(void* Argument, const int Index) {
            const int Which = static_cast<int>(reinterpret_cast<intptr_t>(Argument));
            const auto& Values = PickerValues[Which];
            Filters[Which] = Index >= 0 && Index < static_cast<int>(Values.size()) ? Values[Index] : -1;
            FilteredFrom = static_cast<size_t>(-1);
            Go(Current == View::Stats ? View::Stats : View::List);
        }

        void __cdecl OnView(void* Argument) {
            Go(Argument ? View::Stats : View::List);
        }

        void __cdecl OnShowOpen(void*) {
            PageIndex = 0;
            Dirty = true;
        }

        void __cdecl OnKind(void* Argument) {
            StatsBy = static_cast<int>(reinterpret_cast<intptr_t>(Argument));
            Go(View::Stats);
        }

        WidgetKit::Tab AddButton(const int16_t X, const int16_t Y, const int16_t Width, const wchar_t* Text,
                                 const WidgetKit::ClickFn OnClick, const intptr_t Argument) {
            WidgetKit::Tab Button = WidgetKit::CreateTab(Host, X, Y, Width, Text, OnClick, reinterpret_cast<void*>(Argument));
            Attach(PageWidget, Button.Button);
            return Button;
        }

        TEWGuageWidget* AddBar(TLBSWidget* Parent, const int16_t X, const int16_t Y, const int16_t Width, const int16_t Height,
                               const Color& Tint) {
            auto* Bar = Widget::Create<TEWGuageWidget>(Host);
            if (!Bar) return nullptr;
            delete[] Bar->imageData.atlasFrames;
            Bar->imageData.imageName = 1593835568;
            Bar->imageData.frameCount = 2;
            Bar->imageData.atlasFrames = new AtlasFrame[2]{{30, 4, 1, 1}, {510, 1, 1, 1}};
            Bar->rect = {X, Y, static_cast<int16_t>(X + Width), static_cast<int16_t>(Y + Height)};
            Bar->fillPercent = 0.0f;
            Bar->gaugeColor = Tint;
            Bar->isInteractable = false;
            Attach(Parent, Bar);
            return Bar;
        }

        Card BuildCard(const int16_t Y) {
            Card C;
            C.Box = Widget::Create<TLBSWidget>(Host);
            if (!C.Box) return C;
            C.Box->rect = {MainX, Y, static_cast<int16_t>(MainX + MainWidth), static_cast<int16_t>(Y + CardHeight)};
            C.Box->isInteractable = false;
            Attach(PageWidget, C.Box);
            const int16_t TextX = CardTextX;
            const auto TextWidth = static_cast<int16_t>(MainWidth - TextX - 6);
            C.Strip = AddRect(Host, C.Box, 0, 2, 4, CardHeight - 8, Good);
            AddRect(Host, C.Box, 0, CardHeight - 3, MainWidth, 1, Color(255, 80, 80, 80));
            C.Icon = WidgetKit::CreateItemIcon(Host, 10, 3, 32, -1);
            if (C.Icon) C.Block = C.Icon->image;
            Attach(C.Box, C.Icon);
            C.Icon2 = WidgetKit::CreateItemIcon(Host, 10, CardHeight - 38, 32, -1);
            if (C.Icon2) C.Block2 = C.Icon2->image;
            Attach(C.Box, C.Icon2);
            C.Name = AddLabel(Host, C.Box, TextX, 3, static_cast<int16_t>(TextWidth - 216));
            C.Result = AddLabel(Host, C.Box, static_cast<int16_t>(MainWidth - 214), 3, 90, 2);
            C.When = AddLabel(Host, C.Box, static_cast<int16_t>(MainWidth - 116), 3, 110, 2);
            C.Line2 = AddLabel(Host, C.Box, TextX, 22, TextWidth);
            C.Line3 = AddLabel(Host, C.Box, TextX, 41, static_cast<int16_t>(TextWidth - 166));
            C.Tag2 = AddLabel(Host, C.Box, TextX, 22, TagWidth);
            C.Tag3 = AddLabel(Host, C.Box, TextX, 41, TagWidth);
            C.Net = AddLabel(Host, C.Box, static_cast<int16_t>(TextX + TextWidth - 160), 41, 160, 2);
            C.Bar = AddBar(C.Box, TextX, CardHeight - 13, TextWidth, 4, Good);
            C.Box->isInteractable = true;
            C.Hit = AddHitArea(Host, C.Box, 0, 0, MainWidth, CardHeight);
            return C;
        }
    }

    namespace {
        constexpr int TradeSlots = 10;
        const Color UnsavedText(255, 200, 150, 255);
        const Color UnsavedCover(80, 170, 90, 255);

        struct TradePanel {
            TLBSWidget* Panel = nullptr;
            TEWControlWidget* Covers[TradeSlots]{};
            bool Covered[TradeSlots]{};
        };
        TradePanel TradePanels[2];
        TEWLabel* TradeHint = nullptr;
        std::wstring TradeHintText;

        void Detach(TLBSWidget* Widget) {
            TLBSWidget* Parent = Widget ? Widget->parent : nullptr;
            if (Parent && Parent->childrenList && Parent->childrenList->index_of(Widget) >= 0) Parent->childrenList->remove(Widget);
        }

        void ForgetTradeWidgets() {
            for (TradePanel& P : TradePanels) P = {};
            TradeHint = nullptr;
            TradeHintText.clear();
        }

        void RemoveTradeWidgets() {
            for (TradePanel& P : TradePanels) {
                for (TEWControlWidget* Cover : P.Covers) Detach(Cover);
            }
            Detach(TradeHint);
            ForgetTradeWidgets();
        }

        bool BuildTradeWidgets(TLBSWidget* Root) {
            if (TradeHint) return true;
            TLBSWidget* Window = ChildOfClass(Root, "TNTItemExchangeWidget");
            for (int i = 0; i < 2; i++) TradePanels[i].Panel = ChildOfClass(Window, "TEWCustomPanelWidget", i + 1);
            if (!TradePanels[0].Panel || !TradePanels[1].Panel) return false;
            TradeHint = AddLabel(Host, TradePanels[1].Panel, 90, 7, 144, 2);
            Show(TradeHint, false);
            return true;
        }

        void Cover(TradePanel& P, const int Index, const bool On) {
            if (P.Covered[Index] == On) return;
            if (!P.Covers[Index]) {
                const TLBSWidget* Icon = ChildOfClass(P.Panel, "TNTIconWidget", Index + 1);
                if (!Icon) return;
                P.Covers[Index] = AddRect(Host, P.Panel, Icon->rect.left, Icon->rect.top, static_cast<int16_t>(Icon->rect.right - Icon->rect.left),
                                          static_cast<int16_t>(Icon->rect.bottom - Icon->rect.top), UnsavedCover);
            }
            Show(P.Covers[Index], On);
            P.Covered[Index] = On;
        }

        bool Saved(const Stack& S, const std::map<int, std::string>& Infos) {
            const auto Found = Infos.find(S.Slot);
            return Found != Infos.end() && InfoVnum(Found->second) == S.Vnum;
        }

        void TickTrade(TLBSWidget* Root) {
            if (!Host || !BuildTradeWidgets(Root)) return;
            bool Unsaved[2][TradeSlots]{};
            int Gear = 0, Left = 0;
            if (Exchange.Open) {
                for (size_t i = 0; i < Exchange.Gave.size(); i++) {
                    if (!Exchange.Gave[i].Gear) continue;
                    Gear++;
                    if (Saved(Exchange.Gave[i], OwnInfos)) continue;
                    Left++;
                    if (i < TradeSlots) Unsaved[1][i] = true;
                }
                for (const Stack& S : Exchange.Got) {
                    if (!S.Gear) continue;
                    Gear++;
                    if (Saved(S, PartnerInfos)) continue;
                    Left++;
                    if (S.Slot >= 0 && S.Slot < TradeSlots) Unsaved[0][S.Slot] = true;
                }
            }
            for (int Side = 0; Side < 2; Side++) {
                for (int i = 0; i < TradeSlots; i++) Cover(TradePanels[Side], i, Unsaved[Side][i]);
            }
            const std::wstring Text = !Gear ? L"" : Left ? L"Right-click to save " + std::to_wstring(Left) + (Left == 1 ? L" item" : L" items")
                                                         : L"Item details saved";
            if (Text == TradeHintText) return;
            TradeHintText = Text;
            SetText(TradeHint, Text, Left ? UnsavedText : Good, 144);
            Show(TradeHint, !Text.empty());
        }
    }

    void Startup(const ModHost* ModHost) {
        Host = ModHost;
        Load();
        SelfId = GameData::PlayerId();
    }

    void Shutdown() {
        RemoveTradeWidgets();
        ForgetPage();
        LastRoot = nullptr;
        Host = nullptr;
    }

    void Tick(TLBSWidget* Root) {
        if (Root != LastRoot) ForgetTradeWidgets();
        LastRoot = Root;
        TickTrade(Root);
    }

    void OnRawPacket(const char* Packet, const bool IsSend) {
        if (!Packet) return;
        std::string Text(Packet);
        while (!Text.empty() && (Text.back() == '\n' || Text.back() == '\r' || Text.back() == ' ')) Text.pop_back();
        if (!Text.empty()) OnPacket(Text, IsSend);
    }

    int16_t BuildPage(TLBSWidget* Page, const int16_t Width) {
        PageWidget = Page;
        MainWidth = static_cast<int16_t>(Width - MainX - 12);

        Heading = AddLabel(Host, Page, MainX, Top + 4, MainWidth);
        KindButtons[0] = AddButton(MainX, Top, 90, L"By item", &OnKind, ByItem);
        KindButtons[1] = AddButton(MainX + 96, Top, 90, L"Players", &OnKind, ByPlayer);
        int16_t Y = Top + 32;
        for (TEWLabel*& Line : Lines) {
            Line = AddLabel(Host, Page, MainX, Y, MainWidth);
            Y += 16;
        }
        Y += 6;
        Grid.Build(Host, Page, MainX, Y, MainWidth, MaxRows, 17, TableColumns);
        TableRows = std::clamp((ListBottom - Y) / 17 - 1, 1, MaxRows);
        Grid.SetShownRows(TableRows);
        for (auto& Icon : RowIcons) {
            Icon = WidgetKit::CreateItemIcon(Host, 0, 0, IconSize, -1);
            Attach(Page, Icon);
        }
        for (int Slot = 0; Slot < CardCount; Slot++) Cards[Slot] = BuildCard(static_cast<int16_t>(Top + 26 + Slot * CardHeight));
        Pages.Build(Host, Page, static_cast<int16_t>(MainX + MainWidth / 2), static_cast<int16_t>(ListBottom + 6));

        AddRect(Host, Page, static_cast<int16_t>(SideX + SideWidth + 6), Top, 1, static_cast<int16_t>(SideRuleHeight - Top), Color(255, 80, 80, 80));
        const wchar_t* FilterNames[FilterCount] = {L"Character", L"Type", L"Item", L"Traded with", L"Bazaar result"};
        Y = Top;
        int16_t PickerY[FilterCount];
        for (int i = 0; i < FilterCount; i++) {
            TEWLabel* Name = AddLabel(Host, Page, SideX, Y, SideWidth);
            SetText(Name, FilterNames[i], Hint, SideWidth);
            PickerY[i] = static_cast<int16_t>(Y + 16);
            Y += 40;
        }
        ListButton = AddButton(SideX, Y, 77, L"History", &OnView, 0);
        StatsButton = AddButton(SideX + 83, Y, 77, L"Stats", &OnView, 1);
        Y = static_cast<int16_t>(SideLastY - 20 - 8 - SummaryLines * 16);
        for (TEWLabel*& Line : Summary) {
            Line = AddLabel(Host, Page, SideX, Y, SideWidth);
            Y += 16;
        }
        Y += 8;
        ShowOpen = false;
        OpenToggle = WidgetKit::CreateLabeledCheckbox(Host, SideX, Y, L"Show open listings", SideWidth - 19, &ShowOpen, &OnShowOpen, nullptr);
        Attach(Page, OpenToggle);
        Y += 20;
        if (TLBSWidget* SayBox = WidgetKit::CreateLabeledCheckbox(Host, SideX, Y, L"Post sales to chat", SideWidth - 19,
                                                                  Light::SayFlag(Light::Line::Sale), &OnSayChanged, nullptr)) {
            Attach(Page, SayBox);
        }
        Y += 20;

        const wchar_t* Placeholders[FilterCount] = {L"This character", L"Everything", L"All items", L"Anyone", L"Any result"};
        for (int i = FilterCount - 1; i >= 0; i--) {
            WidgetKit::Dropdown::Desc Desc;
            Desc.X = SideX;
            Desc.Y = PickerY[i];
            Desc.Width = SideWidth - 17;
            Desc.Placeholder = Placeholders[i];
            Desc.Filterable = i == ItemFilter || i == PlayerFilter;
            Desc.ShowIcons = i == ItemFilter;
            Desc.OnPick = &OnPick;
            Desc.Argument = reinterpret_cast<void*>(static_cast<intptr_t>(i));
            Pickers[i] = WidgetKit::Dropdown::Create(Host, Desc);
            if (Pickers[i]) Attach(Page, Pickers[i]->Widget());
        }
        BuildMenu(Page);
        FilteredFrom = static_cast<size_t>(-1);
        ShowControls();
        Dirty = true;
        return PageHeight;
    }

    void ForgetPage() {
        PageWidget = nullptr;
        Heading = nullptr;
        for (auto& Line : Lines) Line = nullptr;
        for (auto& Line : Summary) Line = nullptr;
        for (auto& C : Cards) C = {};
        for (auto& Icon : RowIcons) Icon = nullptr;
        Menu = nullptr;
        for (auto& Button : MenuButtons) Button = nullptr;
        MenuDeal = -1;
        Grid.Forget();
        Pages.Forget();
        ListButton = StatsButton = {};
        OpenToggle = nullptr;
        OpenShown.clear();
        for (auto& Button : KindButtons) Button = {};
        for (auto& Picker : Pickers) Picker = nullptr;
    }

    void ResetView() {
        CloseMenu();
    }

    void TickPage(TLBSWidget* Root, const TickContext& Context) {
        if (!PageWidget) return;
        LastRoot = Root;
        if (const long Id = GameData::PlayerId(); Id && Id != SelfId) {
            SelfId = Id;
            FilteredFrom = static_cast<size_t>(-1);
            Revision++;
        }
        for (WidgetKit::Dropdown* Picker : Pickers) {
            if (Picker) Picker->Tick(Context);
        }
        const bool Blocked = AnyPickerOpen();
        const int Card = !Blocked && Current == View::List ? CardAt() : -1;
        const bool OverList = Current == View::List ? Card >= 0 : Grid.Contains(Context);
        if (Context.mouseWheel != 0 && !Blocked && OverList) {
            PageIndex += Context.mouseWheel > 0 ? -1 : 1;
            Dirty = true;
        }

        std::vector<std::wstring> HintLines;
        uint32_t HintTitle = 0xFFFFFFFF;
        const Deal* Hovering = Card >= 0 ? DealAt(RowTargets[Card]) : nullptr;
        const Listing* HoveringOpen = Card >= 0 ? OpenAt(RowTargets[Card]) : nullptr;
        if (HoveringOpen && Over(Cards[Card].When, 110, 16, Context)) {
            HintLines = {HoveringOpen->ListedAt ? L"Listed " + WhenWithYear(HoveringOpen->ListedAt)
                                                : L"The tracker didn't catch when this was listed"};
        } else if (HoveringOpen && !HoveringOpen->ListedAt && Over(Cards[Card].Line3, static_cast<int16_t>(MainWidth - 222), 16, Context)) {
            HintLines = {L"The tracker didn't catch when this was listed,", L"so its time on the bazaar and the tax stay unknown."};
        } else if (Hovering && Over(Cards[Card].When, 110, 16, Context)) {
            HintLines = {WhenWithYear(Hovering->At)};
        } else if (Hovering && Hovering->Kind == Trade && Over(Cards[Card].Line2, static_cast<int16_t>(MainWidth - 56), 16, Context)) {
            HintLines = ItemLines(L"You gave:", Hovering->GoldOut, Hovering->BankOut, Hovering->Gave);
            HintTitle = 0xFFFFD65C;
        } else if (Hovering && Hovering->Kind == Trade && Over(Cards[Card].Line3, static_cast<int16_t>(MainWidth - 222), 16, Context)) {
            HintLines = ItemLines(L"You got:", Hovering->GoldIn, Hovering->BankIn, Hovering->Got);
            HintTitle = 0xFFFFD65C;
        } else if (const int Row = !Blocked && Current == View::Stats && StatsBy == ByItem ? Grid.RowAt(Context) : -1;
                   Row >= 0 && Row < static_cast<int>(RowListed.size()) && Grid.OverCell(Row, 1, Context)) {
            const auto [ListedSold, Listed] = RowListed[Row];
            HintLines = {Listed ? L"Listed " + Thousands(Listed) + L" on the bazaar, " + Thousands(ListedSold) + L" sold ("
                                    + Percent(ListedSold, Listed) + L")"
                                : L"Never listed on the bazaar"};
        }
        if (HintLines.empty()) GameHint::Hide();
        else if (GameHint::Create(Host, Root)) GameHint::Show(HintLines, Context.mouseX, Context.mouseY, HintTitle);

        const bool MenuShown = Menu && Menu->isVisible;
        bool OverMenu = false;
        for (const TEWButtonWidget* Button : MenuButtons) {
            if (MenuShown && Button && Button->isVisible && Button->hovered) OverMenu = true;
        }
        if (MenuShown && Current != View::List) CloseMenu();
        if (RightClick.Pressed() && !Blocked) {
            if (Card >= 0 && RowTargets[Card] >= 0) OpenMenu(RowTargets[Card], Context);
            else CloseMenu();
        }
        const bool Pressed = Click.Pressed();
        if (MenuShown) {
            if (Pressed && !OverMenu) CloseMenu();
        } else if (Pressed && !Blocked) {
            if (const int Step = Pages.Clicked(Context)) {
                PageIndex += Step;
                Dirty = true;
            } else if (Current != View::List && Grid.HeaderClicked()) {
                PageIndex = 0;
                Dirty = true;
            } else {
                if (Current == View::List) ShowItem(Card, Context);
                else OpenRow(Grid.RowAt(Context));
            }
        }
        if (!Dirty && Revision == ShownRevision) return;
        Dirty = false;
        ShownRevision = Revision;
        Refresh();
        if (Grid.Relaid()) Dirty = true;
    }
}

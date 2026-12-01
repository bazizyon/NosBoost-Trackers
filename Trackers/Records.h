#pragma once
#include "ModContract.h"
#include "TEWLabel.h"
#include "TEWGraphicButtonWidget.h"
#include "TEWControlWidget.h"

#include <cstdint>
#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace Records {
    TLBSWidget* RootChildOfClass(const TLBSWidget* Root, const char* Name);
    constexpr int16_t PageTop = 76;
    constexpr int16_t PageHeight = 442;
    constexpr int16_t ListBottom = PageHeight - 32;
    constexpr int16_t SideLastY = PageHeight - 26;
    constexpr int16_t SideRuleHeight = PageHeight - 10;
    int64_t NowMs();
    std::filesystem::path DataDir();
    std::vector<std::string> Split(const std::string& Text, char By);
    int64_t Num(const std::string& Text);

    void Escape(std::string& Out, const std::string& Text);

    struct Json {
        enum Kind { Null, Number, String, Array, Object } Type = Null;
        double N = 0;
        std::string S;
        std::vector<Json> Items;
        std::vector<std::pair<std::string, Json>> Fields;

        const Json* operator[](const char* Key) const;
        int64_t Int(const char* Key, int64_t Default = 0) const;
        double Real(const char* Key, double Default = 0) const;
        std::string Str(const char* Key) const;
        int64_t At(size_t Index) const;
    };
    bool ParseJson(const std::string& Text, Json& Out);

    std::vector<std::string> ReadLines(const std::filesystem::path& File);
    void AppendLine(const std::filesystem::path& File, const std::string& Line);
    void WriteFile(const std::filesystem::path& File, const std::string& Text);

    std::wstring Wide(const std::string& Text);
    std::string Utf8(const std::wstring& Text);
    std::wstring FromUtf8(const std::string& Text);
    std::wstring Compact(int64_t Value);
    std::wstring Duration(int64_t Ms);
    std::wstring When(int64_t Ms);
    std::wstring WhenWithYear(int64_t Ms);
    std::wstring Ago(int64_t Ms);
    void CopyToClipboard(const std::wstring& Text);
    std::wstring Percent(int64_t Part, int64_t Whole);
    std::wstring Fit(const std::wstring& Text, int Width);
    std::wstring SpName(int Morph);
    std::wstring SkillLabel(int SkillVnum);
    int SkillKey(int SkillVnum, long Effect, int Card = 0);
    int16_t SkillIcon(int SkillVnum);
    std::wstring MapLabel(int MapId);
    std::wstring MinimapMapName(const TLBSWidget* Root);
    TLBSWidget* ChildOfClass(const TLBSWidget* Parent, const char* ClassName, int Nth = 1);
    int InventoryVnum(const TLBSWidget* Root, int Type, int Slot);

    inline const Color Plain(255, 255, 255, 255);
    inline const Color Hint(255, 190, 190, 190);
    inline const Color Gold(255, 255, 214, 92);
    inline const Color Good(255, 140, 220, 120);
    inline const Color Bad(255, 255, 110, 90);
    inline const Color Picked(255, 255, 240, 180);

    TEWLabel* AddLabel(const ModHost* Host, TLBSWidget* Parent, int16_t X, int16_t Y, int16_t Width, uint8_t Align = 1);
    void SetText(TEWLabel* Label, const std::wstring& Text, const Color& Tint, int Width);
    void Show(TLBSWidget* Widget, bool Visible);
    bool OverWindow(const TLBSWidget* Inside, const TickContext& Context);
    TEWGraphicButtonWidget* AddHitArea(const ModHost* Host, TLBSWidget* Parent, int16_t X, int16_t Y, int16_t Width, int16_t Height);
    bool Hovered(const TEWGraphicButtonWidget* Area);
    TEWControlWidget* AddRect(const ModHost* Host, TLBSWidget* Parent, int16_t X, int16_t Y, int16_t Width, int16_t Height, const Color& Tint);
    void SetColor(TEWControlWidget* Rect, const Color& Tint);
    TEWControlWidget* AddSprite(const ModHost* Host, TLBSWidget* Parent, int16_t X, int16_t Y, int16_t Width, int16_t Height, uint32_t Atlas,
                                int16_t FrameX, int16_t FrameY);
    const wchar_t* RarityWord(int Rare);
    Color RarityColor(int Rare);
    bool OnTop(const TLBSWidget* Widget, int32_t X, int32_t Y);
    bool OnTop(const TLBSWidget* Widget, const TickContext& Context);

    bool Over(const TLBSWidget* Widget, int16_t Width, int16_t Height, const TickContext& Context);

    enum class SortFirst : uint8_t { Auto, Up, Down, Never };
    struct Column {
        const wchar_t* Name;
        int16_t Width;
        uint8_t Align = 1;
        int16_t Indent = 0;
        SortFirst Sort = SortFirst::Auto;
    };

    struct SortKey {
        enum Type : uint8_t { None, Number, Text } Kind = None;
        double N = 0;
        std::wstring S;
        static SortKey Of(const double Value) { return {Number, Value, {}}; }
        static SortKey Of(const std::wstring& Value) {
            SortKey K{Text, 0, Value};
            for (wchar_t& C : K.S) C = static_cast<wchar_t>(std::towlower(C));
            return K;
        }
        static SortKey Missing() { return {}; }
    };

    class Table {
    public:
        static constexpr int MaxColumns = 12;
        void Build(const ModHost* Host, TLBSWidget* Parent, int16_t X, int16_t Y, int16_t Width, int Rows, int16_t RowStep = 17,
                   int ColumnCount = MaxColumns);
        void SetColumns(const std::vector<Column>& Columns, int DefaultSort = -1);
        void Place(const int16_t X, const int16_t TableWidth) { Left = X; Width = TableWidth; }
        void Set(int Row, int Column, const std::wstring& Text, const Color& Tint = Plain);
        void ClearRows();
        int Rows() const { return static_cast<int>(Cells.size()); }
        int RowAt(const TickContext& Context) const;
        bool OverCell(int Row, int Column, const TickContext& Context) const;
        int16_t RowTop(int Row) const { return static_cast<int16_t>(Top + HeaderStep + Row * Step); }
        int16_t ColumnX(int Column) const { return Column >= 0 && Column < MaxColumns ? Lefts[Column] : Left; }
        int16_t Bottom() const { return RowTop(Rows()); }
        bool Contains(const TickContext& Context) const;
        void SetActive(bool Active);
        void SetRows(int16_t Y, int16_t RowStep);
        void SetTop(int16_t Y) { SetRows(Y, Step); }
        int16_t RowHeight() const { return Step; }
        void SetShownRows(int Count);
        int16_t TopY() const { return Top; }
        void BuildHeaderHits(const ModHost* Host, TLBSWidget* Parent);
        void SetHeaderClicks(bool On);
        int HeaderAt() const;
        void SetHeaderTint(int Column, const Color& Tint);
        void Forget();
        bool HeaderClicked();
        int SortColumn() const { return Memory().SortColumn; }
        bool SortFlipped() const { return Memory().Flipped; }
        SortFirst SortHow(const int Column) const { return Column >= 0 && Column < MaxColumns ? Sorts[Column] : SortFirst::Auto; }
        bool Relaid() {
            const bool Was = Moved;
            Moved = false;
            return Was;
        }

    private:
        struct Memo {
            int16_t Needed[MaxColumns]{};
            int SortColumn = -1;
            bool Flipped = false;
            bool Picked = false;
        };
        std::map<std::wstring, Memo> Memos;
        std::wstring Key;
        const Memo& Memory() const {
            static const Memo Empty;
            const auto Found = Memos.find(Key);
            return Found != Memos.end() ? Found->second : Empty;
        }
        void Layout();
        void Tint();
        int16_t Requested[MaxColumns]{};
        uint8_t Aligns[MaxColumns]{};
        SortFirst Sorts[MaxColumns]{};
        int ColumnCount = 0;
        std::vector<std::vector<std::pair<std::wstring, Color>>> Texts;
        bool Moved = false;
        bool HitsBuilt = false;

        int16_t Left = 0;
        int16_t Top = 0;
        int16_t Width = 0;
        int16_t Step = 17;
        int16_t HeaderStep = 17;
        int16_t Widths[MaxColumns]{};
        int16_t Lefts[MaxColumns]{};
        int16_t Indents[MaxColumns]{};
        TEWLabel* Header[MaxColumns]{};
        std::wstring HeaderNames[MaxColumns];
        TEWGraphicButtonWidget* HeaderHits[MaxColumns]{};
        bool HeaderClicks = false;
        int Shown = 0;
        std::vector<std::vector<TEWLabel*>> Cells;
        std::vector<TEWGraphicButtonWidget*> Hits;
        bool Active = true;
    };

    template <class Item, class KeyOf>
    void SortRows(std::vector<Item>& Items, const Table& Grid, KeyOf Key) {
        const int Column = Grid.SortColumn();
        if (Column < 0) return;
        const SortFirst How = Grid.SortHow(Column);
        const bool Flip = Grid.SortFlipped();
        const bool TextDown = (How == SortFirst::Down) != Flip;
        const bool NumberDown = (How != SortFirst::Up) != Flip;
        std::vector<std::pair<SortKey, size_t>> Keys;
        Keys.reserve(Items.size());
        for (size_t i = 0; i < Items.size(); i++) Keys.push_back({Key(Items[i], Column), i});
        std::stable_sort(Keys.begin(), Keys.end(), [&](const auto& A, const auto& B) {
            const SortKey &KA = A.first, &KB = B.first;
            if (KA.Kind == SortKey::None || KB.Kind == SortKey::None) return KA.Kind != SortKey::None && KB.Kind == SortKey::None;
            if (KA.Kind != KB.Kind) return KA.Kind < KB.Kind;
            if (KA.Kind == SortKey::Text) return TextDown ? KA.S > KB.S : KA.S < KB.S;
            return NumberDown ? KA.N > KB.N : KA.N < KB.N;
        });
        std::vector<Item> Sorted;
        Sorted.reserve(Items.size());
        for (const auto& [K, i] : Keys) Sorted.push_back(std::move(Items[i]));
        Items = std::move(Sorted);
    }

    class Pager {
    public:
        void Build(const ModHost* Host, TLBSWidget* Parent, int16_t CenterX, int16_t Y);
        void Update(int Page, int Pages);
        void Update(int Page, int Pages, int PerPage, int Total);
        void Center(int16_t CenterX);
        int Clicked(const TickContext& Context) const;
        void Forget();

    private:
        TEWLabel* Prev = nullptr;
        TEWLabel* Text = nullptr;
        TEWLabel* Next = nullptr;
        TEWLabel* Range = nullptr;
        TEWGraphicButtonWidget* PrevHit = nullptr;
        TEWGraphicButtonWidget* NextHit = nullptr;
    };

    class Clicks {
    public:
        explicit Clicks(int Key = 1) : Key(Key) {}
        bool Pressed();

    private:
        int Key;
        bool WasDown = false;
    };
}

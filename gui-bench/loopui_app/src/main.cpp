#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>

#include "loopui/loopui.h"
#include "spec.h"

namespace App
{
    namespace
    {
        enum class Scenario : u8
        {
            App = 0,
            List,
        };

        Scenario s_scenario = Scenario::App;
        u32 s_rowCount = 100;

        // App state
        u32 s_activeNav = 0;
        i32 s_activeSegment = 0;
        bool s_compare = false;
        bool s_statusShown[4] = { true, true, true, true };
        bool s_sorted = false;
        bool s_live = false;
        u64 s_liveStartUs = 0;
        u64 s_liveTick = 0;

        UI::TextInput::State* s_searchInput = nullptr;
        UI::DropdownMenu::State* s_exportMenu = nullptr;
        UI::ListView::State* s_listView = nullptr;
        bool s_exportMenuOpenOnPress = false;
        u32 s_lastSearchRev = 0xFFFFFFFFu;

        // Data
        std::vector<Spec::Order> s_orders;
        std::vector<u32> s_orderIndices;
        std::vector<u32> s_sortedIndices;
        std::vector<Spec::Message> s_messages;
        std::string s_searchLower;

        void ParseCommandLine()
        {
            int argc = 0;
            LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
            if (!argv) return;
            for (int i = 1; i < argc; i++)
            {
                std::wstring arg = argv[i];
                std::wstring opt = arg;
                std::wstring val;
                bool hasVal = false;
                size_t eq = arg.find(L'=');
                if (eq != std::wstring::npos)
                {
                    opt = arg.substr(0, eq);
                    val = arg.substr(eq + 1);
                    hasVal = true;
                }
                if (opt == L"--scenario")
                {
                    if (!hasVal && i + 1 < argc) val = argv[++i];
                    if (val == L"list") s_scenario = Scenario::List;
                    else s_scenario = Scenario::App;
                }
                else if (opt == L"--rows")
                {
                    if (!hasVal && i + 1 < argc) val = argv[++i];
                    long n = wcstol(val.c_str(), nullptr, 10);
                    if (n > 0) s_rowCount = (u32)n;
                }
            }
            ::LocalFree(argv);
        }

        void SizeMainWindow(void* window)
        {
            HWND hwnd = (HWND)window;
            if (!hwnd) return;
            const UINT dpi = ::GetDpiForWindow(hwnd);
            RECT windowRect, clientRect;
            ::GetWindowRect(hwnd, &windowRect);
            ::GetClientRect(hwnd, &clientRect);
            const int width = ::MulDiv(Spec::WINDOW_W, (int)dpi, 96) + (windowRect.right - windowRect.left) - (clientRect.right - clientRect.left);
            const int height = ::MulDiv(Spec::WINDOW_H, (int)dpi, 96) + (windowRect.bottom - windowRect.top) - (clientRect.bottom - clientRect.top);
            MONITORINFO monitor = {};
            monitor.cbSize = sizeof(monitor);
            ::GetMonitorInfoW(::MonitorFromPoint({ 0, 0 }, MONITOR_DEFAULTTOPRIMARY), &monitor);
            const RECT& work = monitor.rcWork;
            const int x = work.left + ((work.right - work.left) - width) / 2;
            const int y = work.top + ((work.bottom - work.top) - height) / 2;
            ::SetWindowPos(hwnd, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
            ::SetWindowTextW(hwnd, s_scenario == Scenario::List ? L"gui-bench list" : L"gui-bench app");
        }

        inline UI::TextOptions Font(u16 size, Color color = Spec::TEXT)
        {
            return UI::TextOptions{}.FontFamily(S("Segoe UI")).FontSize(size).FontColor(color);
        }

        void RebuildSortedIndices()
        {
            s_sortedIndices.resize(s_rowCount);
            for (u32 i = 0; i < s_rowCount; i++) s_sortedIndices[i] = i;
            if (s_sorted)
            {
                std::stable_sort(s_sortedIndices.begin(), s_sortedIndices.end(),
                    [](u32 a, u32 b) { return Spec::OrderCents(a) > Spec::OrderCents(b); });
            }
        }

        void SyncSearchLower()
        {
            SString s = UI::TextInput::Text(s_searchInput);
            s_searchLower.clear();
            if (!s.Data || s.Data->Length == 0) return;
            s_searchLower.reserve(s.Data->Length);
            for (u32 i = 0; i < s.Data->Length; i++)
            {
                SChar ch = s.Data->Base[i];
                if (ch >= u'A' && ch <= u'Z') ch = (SChar)(ch - u'A' + u'a');
                if (ch < 128) s_searchLower.push_back((char)ch);
            }
        }

        bool OrderMatchesFilter(const Spec::Order& o)
        {
            if (!s_statusShown[(u8)o.OrderStatus]) return false;
            if (s_searchLower.empty()) return true;
            return o.CustomerLower.find(s_searchLower) != std::string::npos;
        }

        void BuildOrdersHeader(bool isList)
        {
            SArena* arena = UI::GetArena();
            UI::BeginContainer(S("tbl_hdr"),
                UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Height(UI::SizePixels(Spec::TABLE_HEADER_HEIGHT))
                    .FlexShrink(0)
                    .Row()
                    .AlignItems(UI::AlignItems::Center)
                    .BackgroundColor(Spec::TABLE_HEADER_BG)
                    .BorderRadius(isList ? UI::BorderRadius(0) : UI::BorderRadius(Spec::CARD_RADIUS, Spec::CARD_RADIUS, 0, 0))
                    .Border(UI::Border(0, 0, 1, 0))
                    .BorderColor(Spec::RULE));

            // ORDER: x 24..140
            UI::BeginContainer(S("h_ord"), UI::ElementOptions{}.Width(UI::SizePixels(116)).Margin(UI::Margin(0, 0, 0, 24)).FlexShrink(0));
            UI::Text(S("t"), SString_Literal(arena, S("ORDER")), Font(12, Spec::MUTED).Bold());
            UI::EndContainer();

            // CUSTOMER: x 140..440
            UI::BeginContainer(S("h_cus"), UI::ElementOptions{}.Width(UI::SizePixels(300)).FlexShrink(0));
            UI::Text(S("t"), SString_Literal(arena, S("CUSTOMER")), Font(12, Spec::MUTED).Bold());
            UI::EndContainer();

            // STATUS: x 440..600
            UI::BeginContainer(S("h_sta"), UI::ElementOptions{}.Width(UI::SizePixels(160)).FlexShrink(0));
            UI::Text(S("t"), SString_Literal(arena, S("STATUS")), Font(12, Spec::MUTED).Bold());
            UI::EndContainer();

            // PROGRESS: x 600..720
            UI::BeginContainer(S("h_prg"), UI::ElementOptions{}.Width(UI::SizePixels(120)).FlexShrink(0));
            UI::Text(S("t"), SString_Literal(arena, S("PROGRESS")), Font(12, Spec::MUTED).Bold());
            UI::EndContainer();

            // Spacer so AMOUNT ends 24 px from right edge (x = 968 in app card, x = 1256 in list)
            UI::BeginContainer(S("h_sp"), UI::ElementOptions{}.Width(UI::SizeFill()));
            UI::EndContainer();

            // AMOUNT clickable sort column (120 px wide, 24 px from right edge)
            UI::BeginContainer(S("h_amt"),
                UI::ElementOptions{}
                    .Width(UI::SizePixels(Spec::SORT_WIDTH))
                    .Height(UI::SizePixels(Spec::TABLE_HEADER_HEIGHT))
                    .Margin(UI::Margin(0, 24, 0, 0))
                    .FlexShrink(0)
                    .Row()
                    .JustifyContent(UI::JustifyContent::End)
                    .AlignItems(UI::AlignItems::Center)
                    .Clickable()
                    .Hoverable()
                    .SuppressHoverOverlay());
            UI::Text(S("t"), SString_Literal(arena, S("AMOUNT")), Font(12, s_sorted ? Spec::PRIMARY : Spec::MUTED).Bold());
            if (UI::EndContainer().MouseClicked(Input::PointerButton::Left))
            {
                s_sorted = !s_sorted;
                RebuildSortedIndices();
            }

            UI::EndContainer();
        }

        void BuildOrderRowContent(const Spec::Order& o)
        {
            SArena* arena = UI::GetArena();

            // Order number: x 24..140
            UI::BeginContainer(S("c_ord"), UI::ElementOptions{}.Width(UI::SizePixels(116)).Margin(UI::Margin(0, 0, 0, 24)).FlexShrink(0));
            UI::Text(S("t"), o.NumberText, Font(14, Spec::MUTED));
            UI::EndContainer();

            // Customer (avatar + name): x 140..440
            UI::BeginContainer(S("c_cus"), UI::ElementOptions{}.Width(UI::SizePixels(300)).FlexShrink(0).Row().AlignItems(UI::AlignItems::Center).Gap(12));
            {
                UI::BeginContainer(S("av"),
                    UI::ElementOptions{}
                        .Width(UI::SizePixels(Spec::AVATAR))
                        .Height(UI::SizePixels(Spec::AVATAR))
                        .FlexShrink(0)
                        .BorderRadius(UI::BorderRadius(Spec::AVATAR / 2))
                        .BackgroundColor(o.Avatar)
                        .Row()
                        .JustifyContent(UI::JustifyContent::Center)
                        .AlignItems(UI::AlignItems::Center));
                UI::Text(S("t"), o.Initials, Font(11, Spec::PRIMARY_TEXT).Bold());
                UI::EndContainer();

                UI::Text(S("n"), o.Customer, Font(14, Spec::TEXT));
            }
            UI::EndContainer();

            // Status pill: x 440..600
            UI::BeginContainer(S("c_sta"), UI::ElementOptions{}.Width(UI::SizePixels(160)).FlexShrink(0).Row().AlignItems(UI::AlignItems::Center));
            {
                Color bg, fg;
                Spec::StatusColors(o.OrderStatus, bg, fg);
                UI::BeginContainer(S("pill"),
                    UI::ElementOptions{}
                        .Height(UI::SizePixels(22))
                        .BorderRadius(UI::BorderRadius(11))
                        .Padding(UI::Padding(0, 10, 0, 10))
                        .BackgroundColor(bg)
                        .Row()
                        .AlignItems(UI::AlignItems::Center));
                UI::Text(S("t"), SString_FromCStr(arena, Spec::StatusLabel(o.OrderStatus)), Font(12, fg).Bold());
                UI::EndContainer();
            }
            UI::EndContainer();

            // Progress bar: x 600..720
            UI::BeginContainer(S("c_prg"), UI::ElementOptions{}.Width(UI::SizePixels(Spec::PROGRESS_WIDTH)).FlexShrink(0).Row().AlignItems(UI::AlignItems::Center));
            {
                UI::BeginContainer(S("trk"),
                    UI::ElementOptions{}
                        .Width(UI::SizePixels(Spec::PROGRESS_WIDTH))
                        .Height(UI::SizePixels(Spec::PROGRESS_HEIGHT))
                        .BorderRadius(UI::BorderRadius(3))
                        .BackgroundColor(Spec::TRACK)
                        .Overflow(UI::Overflow::Hidden));
                const u16 fillW = (u16)((o.Progress * Spec::PROGRESS_WIDTH + 50) / 100);
                if (fillW > 0)
                {
                    UI::BeginContainer(S("f"),
                        UI::ElementOptions{}
                            .Width(UI::SizePixels(fillW))
                            .Height(UI::SizePixels(Spec::PROGRESS_HEIGHT))
                            .BorderRadius(UI::BorderRadius(3))
                            .BackgroundColor(Spec::PRIMARY));
                    UI::EndContainer();
                }
                UI::EndContainer();
            }
            UI::EndContainer();

            // Flex spacer + right-aligned amount ending 24 px from right edge
            UI::BeginContainer(S("c_sp"), UI::ElementOptions{}.Width(UI::SizeFill()));
            UI::EndContainer();

            UI::BeginContainer(S("c_amt"),
                UI::ElementOptions{}
                    .Width(UI::SizePixels(Spec::SORT_WIDTH))
                    .Margin(UI::Margin(0, 24, 0, 0))
                    .FlexShrink(0)
                    .Row()
                    .JustifyContent(UI::JustifyContent::End)
                    .AlignItems(UI::AlignItems::Center));
            UI::Text(S("t"), o.AmountText, Font(14, Spec::TEXT).Bold());
            UI::EndContainer();
        }

        void BuildSidebar()
        {
            SArena* arena = UI::GetArena();
            UI::BeginContainer(S("sidebar"),
                UI::ElementOptions{}
                    .Width(UI::SizePixels(Spec::SIDEBAR_WIDTH))
                    .Height(UI::SizeFill())
                    .FlexShrink(0)
                    .Column()
                    .BackgroundColor(Spec::SIDEBAR_BG));

            // Brand header: height 80 so nav starts at y = 80
            UI::BeginContainer(S("brand"),
                UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Height(UI::SizePixels(Spec::NAV_TOP))
                    .FlexShrink(0)
                    .Row()
                    .AlignItems(UI::AlignItems::Start)
                    .Padding(UI::Padding(18, 20, 0, 20))
                    .Gap(12));
            {
                UI::BeginContainer(S("logo"),
                    UI::ElementOptions{}
                        .Width(UI::SizePixels(Spec::LOGO_SIZE))
                        .Height(UI::SizePixels(Spec::LOGO_SIZE))
                        .BorderRadius(UI::BorderRadius(Spec::LOGO_RADIUS))
                        .BackgroundColor(Spec::LOGO));
                UI::EndContainer();

                UI::BeginContainer(S("bname"), UI::ElementOptions{}.Height(UI::SizePixels(Spec::LOGO_SIZE)).Row().AlignItems(UI::AlignItems::Center));
                UI::Text(S("t"), SString_Literal(arena, S("Acme Analytics")), Font(16, Spec::PRIMARY_TEXT).Bold());
                UI::EndContainer();
            }
            UI::EndContainer();

            // 9 Nav items: x 12..228, y 80 + 44*i, height 40, gap 4
            UI::BeginContainer(S("nav"),
                UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Column()
                    .Padding(UI::Padding(0, Spec::NAV_X, 0, Spec::NAV_X))
                    .Gap(Spec::NAV_STRIDE - Spec::NAV_HEIGHT));
            for (u32 i = 0; i < 9; i++)
            {
                const bool active = (i == s_activeNav);
                UI::BeginContainer(S("nav_item"), i,
                    UI::ElementOptions{}
                        .Width(UI::SizeFill())
                        .Height(UI::SizePixels(Spec::NAV_HEIGHT))
                        .Row()
                        .AlignItems(UI::AlignItems::Center)
                        .Padding(UI::Padding(0, 12, 0, 16))
                        .BorderRadius(UI::BorderRadius(Spec::NAV_RADIUS))
                        .BackgroundColor(active ? Spec::NAV_ACTIVE : Spec::SIDEBAR_BG)
                        .Hoverable()
                        .SuppressHoverOverlay()
                        .Clickable());
                {
                    UI::BeginContainer(S("ic"),
                        UI::ElementOptions{}
                            .Width(UI::SizePixels(Spec::NAV_ICON))
                            .Height(UI::SizePixels(Spec::NAV_ICON))
                            .Margin(UI::Margin(0, 12, 0, 0))
                            .BorderRadius(UI::BorderRadius(4))
                            .BackgroundColor(active ? Spec::NAV_ICON_ACTIVE : Spec::NAV_ICON_COLOR));
                    UI::EndContainer();

                    UI::Text(S("lbl"), SString_FromCStr(arena, Spec::NAV_ITEMS[i]),
                        Font(14, active ? Spec::PRIMARY_TEXT : Spec::SIDEBAR_TEXT));

                    if (i == Spec::BADGE_ITEM)
                    {
                        UI::BeginContainer(S("sp"), UI::ElementOptions{}.Width(UI::SizeFill()));
                        UI::EndContainer();
                        UI::BeginContainer(S("bdg"),
                            UI::ElementOptions{}
                                .Height(UI::SizePixels(20))
                                .BorderRadius(UI::BorderRadius(10))
                                .Padding(UI::Padding(0, 7, 0, 7))
                                .BackgroundColor(Spec::BADGE_BG)
                                .Row()
                                .AlignItems(UI::AlignItems::Center));
                        UI::Text(S("t"), SString_Literal(arena, S("3")), Font(12, Spec::PRIMARY_TEXT).Bold());
                        UI::EndContainer();
                    }
                }
                UI::ElementResult res = UI::EndContainer();
                if (!active && res.Hovering() && res.Box)
                {
                    res.Box->Style.BackgroundColor = Spec::NAV_HOVER;
                }
                if (res.MouseClicked(Input::PointerButton::Left))
                {
                    s_activeNav = i;
                }
            }
            UI::EndContainer();

            // Spacer to push user block to bottom (y = 720)
            UI::BeginContainer(S("sb_sp"), UI::ElementOptions{}.Height(UI::SizeFill()));
            UI::EndContainer();

            // User block: height 80 at bottom
            UI::BeginContainer(S("user"),
                UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Height(UI::SizePixels(80))
                    .FlexShrink(0)
                    .Row()
                    .AlignItems(UI::AlignItems::Center)
                    .Padding(UI::Padding(0, 20, 0, 20))
                    .Gap(12)
                    .Border(UI::Border(1, 0, 0, 0))
                    .BorderColor(Spec::SIDEBAR_RULE));
            {
                UI::BeginContainer(S("uav"),
                    UI::ElementOptions{}
                        .Width(UI::SizePixels(Spec::USER_AVATAR))
                        .Height(UI::SizePixels(Spec::USER_AVATAR))
                        .BorderRadius(UI::BorderRadius(Spec::USER_AVATAR / 2))
                        .BackgroundColor(Spec::USER_COLOR)
                        .Row()
                        .JustifyContent(UI::JustifyContent::Center)
                        .AlignItems(UI::AlignItems::Center));
                UI::Text(S("t"), SString_Literal(arena, S("AL")), Font(12, Spec::PRIMARY_TEXT).Bold());
                UI::EndContainer();

                UI::BeginContainer(S("uinfo"), UI::ElementOptions{}.Column().Gap(2));
                UI::Text(S("n"), SString_Literal(arena, S("Ada Lovelace")), Font(14, Spec::PRIMARY_TEXT));
                UI::Text(S("r"), SString_Literal(arena, S("Admin")), Font(12, Spec::SIDEBAR_MUTED));
                UI::EndContainer();
            }
            UI::EndContainer();

            UI::EndContainer();
        }

        void BuildTopBar()
        {
            SArena* arena = UI::GetArena();
            UI::BeginContainer(S("topbar"),
                UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Height(UI::SizePixels(Spec::TOPBAR_HEIGHT))
                    .FlexShrink(0)
                    .Row()
                    .AlignItems(UI::AlignItems::Center)
                    .BackgroundColor(Spec::TOPBAR_BG)
                    .Border(UI::Border(0, 0, 1, 0))
                    .BorderColor(Spec::RULE));

            // Title at window x = 264
            UI::BeginContainer(S("tb_title"), UI::ElementOptions{}.Margin(UI::Margin(0, 0, 0, 24)).FlexShrink(0));
            UI::Text(S("t"), SString_FromCStr(arena, Spec::NAV_ITEMS[s_activeNav]), Font(20, Spec::TEXT).Bold());
            UI::EndContainer();

            UI::BeginContainer(S("tb_sp"), UI::ElementOptions{}.Width(UI::SizeFill()));
            UI::EndContainer();

            // Search input: window x = 676..956 (280x36)
            UI::TextInput::Build(S("search"), s_searchInput,
                UI::TextInput::Options{}
                    .Width(UI::SizePixels(Spec::SEARCH_WIDTH))
                    .Height(UI::SizePixels(Spec::CONTROL_HEIGHT))
                    .Margin(UI::Margin(0, 20, 0, 0))
                    .FlexShrink(0)
                    .BackgroundColor(Spec::INPUT_BG)
                    .BorderColor(Spec::INPUT_BORDER)
                    .BorderRadius(UI::BorderRadius(8))
                    .FontFamily(S("Segoe UI"))
                    .FontSize(14)
                    .FontColor(Spec::TEXT)
                    .Placeholder(S("Search customers")));
            {
                SString s = UI::TextInput::Text(s_searchInput);
                u32 rev = s.Data ? s.Data->Revision : 0;
                if (rev != s_lastSearchRev)
                {
                    s_lastSearchRev = rev;
                    SyncSearchLower();
                }
            }

            // Live switch: window x = 976..1016, y = 21..43 (40x22)
            UI::BeginContainer(S("live_wrap"),
                UI::ElementOptions{}
                    .Width(UI::SizePixels(Spec::SWITCH_WIDTH))
                    .Height(UI::SizePixels(Spec::SWITCH_HEIGHT))
                    .Margin(UI::Margin(0, 24, 0, 0))
                    .FlexShrink(0)
                    .Row()
                    .AlignItems(UI::AlignItems::Center)
                    .JustifyContent(UI::JustifyContent::Center));
            if (UI::Toggle(S("live_toggle"), s_live,
                    UI::ToggleOptions{}
                        .Size(UI::ComponentSize::Large)
                        .OnColor(Spec::PRIMARY)
                        .OffColor(Spec::SWITCH_OFF))
                    .Toggled)
            {
                s_live = !s_live;
                if (s_live)
                {
                    s_liveStartUs = UI::GetFrameTimeUs();
                    s_liveTick = 0;
                    UI::RequestNextFrame(UI::FrameReason::Animation);
                }
                else
                {
                    s_liveTick = 0;
                }
            }
            UI::EndContainer();

            // Spinner slot: window x = 1040..1064 (24x24)
            UI::BeginContainer(S("spin_wrap"),
                UI::ElementOptions{}
                    .Width(UI::SizePixels(Spec::SPINNER_SIZE))
                    .Height(UI::SizePixels(Spec::SPINNER_SIZE))
                    .Margin(UI::Margin(0, 36, 0, 0))
                    .FlexShrink(0)
                    .Row()
                    .AlignItems(UI::AlignItems::Center)
                    .JustifyContent(UI::JustifyContent::Center));
            if (s_live)
            {
                UI::Spinner(S("live_spinner"),
                    UI::SpinnerOptions{}
                        .Diameter(Spec::SPINNER_SIZE)
                        .Period(Spec::SPINNER_PERIOD_MS)
                        .Color(Spec::PRIMARY));
            }
            UI::EndContainer();

            // Export button: window x = 1100..1196 (96x36)
            const bool menuOpenBeforeBtn = UI::DropdownMenu::IsOpen(s_exportMenu);
            UI::ButtonResult exportBtn = UI::Button(S("export_btn"), SString_Literal(arena, S("Export")),
                UI::ButtonOptions{}
                    .Primary()
                    .Width(UI::SizePixels(Spec::EXPORT_WIDTH))
                    .Height(UI::SizePixels(Spec::CONTROL_HEIGHT))
                    .Margin(UI::Margin(0, 24, 0, 0))
                    .FlexShrink(0)
                    .BackgroundColor(Spec::PRIMARY)
                    .BorderRadius(UI::BorderRadius(8))
                    .BoxShadow(Spec::SHADOW_SMALL)
                    .FontFamily(S("Segoe UI"))
                    .FontSize(14));
            if (exportBtn.MousePressed(Input::PointerButton::Left))
            {
                s_exportMenuOpenOnPress = menuOpenBeforeBtn;
            }
            if (exportBtn.MouseClicked(Input::PointerButton::Left))
            {
                if (s_exportMenuOpenOnPress || UI::DropdownMenu::IsOpen(s_exportMenu)) UI::DropdownMenu::Close(s_exportMenu);
                else UI::DropdownMenu::Open(s_exportMenu);
                s_exportMenuOpenOnPress = false;
            }

            // Export DropdownMenu anchored below Export button (x = 1100..1260, y ~ 54)
            UI::DropdownMenu::Params menuParams = UI::DropdownMenu::Params::FromResult(exportBtn, UI::Overlay::Anchor::Bottom);
            UI::DropdownMenu::Begin(S("export_menu"), s_exportMenu, menuParams,
                UI::DropdownMenu::Options{}
                    .PanelMinWidth(Spec::MENU_WIDTH)
                    .PanelMaxWidth(Spec::MENU_WIDTH)
                    .BackgroundColor(Spec::CARD_BG)
                    .BorderColor(Spec::RULE)
                    .BorderRadius(UI::BorderRadius(8)));
            if (UI::DropdownMenu::AcceptsContent(s_exportMenu))
            {
                for (u32 m = 0; m < 3; m++)
                {
                    SChar mid[16];
                    SStr_Format(mid, S("m_%u"), m);
                    UI::DropdownMenu::Item(mid, s_exportMenu, SString_FromCStr(arena, Spec::MENU_ITEMS[m]),
                        UI::DropdownMenu::ItemOptions{}
                            .Height(UI::SizePixels(Spec::MENU_ITEM_HEIGHT))
                            .FontFamily(S("Segoe UI"))
                            .FontSize(14)
                            .FontColor(Spec::TEXT));
                }
            }
            UI::DropdownMenu::End(s_exportMenu);

            // Topbar user avatar: window x = 1220..1256 (36x36)
            UI::BeginContainer(S("tb_av"),
                UI::ElementOptions{}
                    .Width(UI::SizePixels(36))
                    .Height(UI::SizePixels(36))
                    .Margin(UI::Margin(0, 24, 0, 0))
                    .FlexShrink(0)
                    .BorderRadius(UI::BorderRadius(18))
                    .BackgroundColor(Spec::USER_COLOR)
                    .Row()
                    .JustifyContent(UI::JustifyContent::Center)
                    .AlignItems(UI::AlignItems::Center));
            UI::Text(S("t"), SString_Literal(arena, S("AL")), Font(13, Spec::PRIMARY_TEXT).Bold());
            UI::EndContainer();

            UI::EndContainer();
        }

        void BuildOverviewPage()
        {
            SArena* arena = UI::GetArena();

            // 1. Metric cards row: y = 88..200 (height 112)
            UI::BeginContainer(S("kpis"),
                UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Height(UI::SizePixels(Spec::KPI_HEIGHT))
                    .FlexShrink(0)
                    .Row()
                    .Gap(Spec::GAP));
            for (u32 k = 0; k < Spec::KPI_COUNT; k++)
            {
                const Spec::Kpi& kpi = Spec::KPIS[k];
                UI::BeginContainer(S("kpi"), k,
                    UI::ElementOptions{}
                        .Width(UI::SizeFill())
                        .Height(UI::SizePixels(Spec::KPI_HEIGHT))
                        .Row()
                        .JustifyContent(UI::JustifyContent::SpaceBetween)
                        .Padding(UI::Padding(16, 20, 16, 20))
                        .BackgroundColor(Spec::CARD_BG)
                        .BorderRadius(UI::BorderRadius(Spec::CARD_RADIUS))
                        .BoxShadow(Spec::SHADOW_CARD));
                {
                    UI::BeginContainer(S("l"), UI::ElementOptions{}.Column().Gap(4));
                    UI::Text(S("lbl"), SString_FromCStr(arena, kpi.Label), Font(13, Spec::MUTED));
                    UI::Text(S("val"), Spec::KpiValue(arena, k, s_liveTick), Font(22, Spec::TEXT).Bold());
                    UI::BeginContainer(S("dp"),
                        UI::ElementOptions{}
                            .Height(UI::SizePixels(22))
                            .BorderRadius(UI::BorderRadius(11))
                            .Padding(UI::Padding(0, 8, 0, 8))
                            .BackgroundColor(kpi.Up ? Spec::UP_BG : Spec::DOWN_BG)
                            .Row()
                            .AlignItems(UI::AlignItems::Center));
                    UI::Text(S("t"), SString_FromCStr(arena, kpi.Delta), Font(12, kpi.Up ? Spec::UP_TEXT : Spec::DOWN_TEXT).Bold());
                    UI::EndContainer();
                    UI::EndContainer();

                    // Sparkline
                    UI::BeginContainer(S("spk"),
                        UI::ElementOptions{}
                            .Row()
                            .AlignItems(UI::AlignItems::End)
                            .AlignSelf(UI::AlignSelf::End)
                            .Gap(3));
                    for (u32 b = 0; b < Spec::SPARK_BARS; b++)
                    {
                        UI::BeginContainer(S("sb"), b,
                            UI::ElementOptions{}
                                .Width(UI::SizePixels(Spec::SPARK_BAR_WIDTH))
                                .Height(UI::SizePixels(kpi.Spark[b]))
                                .BorderRadius(UI::BorderRadius(2))
                                .BackgroundColor(Spec::SPARK));
                        UI::EndContainer();
                    }
                    UI::EndContainer();
                }
                UI::EndContainer();
            }
            UI::EndContainer();

            // 2. Row 2: Chart + Filters (y = 216..536, height 320)
            UI::BeginContainer(S("row2"),
                UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Height(UI::SizePixels(Spec::ROW2_HEIGHT))
                    .FlexShrink(0)
                    .Row()
                    .Gap(Spec::GAP));
            {
                // Chart card (flexible, 640 at 1280px)
                UI::BeginContainer(S("chart_card"),
                    UI::ElementOptions{}
                        .Width(UI::SizeFill())
                        .Height(UI::SizePixels(Spec::ROW2_HEIGHT))
                        .Column()
                        .Padding(UI::Padding(Spec::CARD_PADDING))
                        .BackgroundColor(Spec::CARD_BG)
                        .BorderRadius(UI::BorderRadius(Spec::CARD_RADIUS))
                        .BoxShadow(Spec::SHADOW_CARD));
                {
                    // Header row: height 32
                    UI::BeginContainer(S("ch_hdr"),
                        UI::ElementOptions{}
                            .Width(UI::SizeFill())
                            .Height(UI::SizePixels(32))
                            .FlexShrink(0)
                            .Row()
                            .JustifyContent(UI::JustifyContent::SpaceBetween)
                            .AlignItems(UI::AlignItems::Center));
                    UI::Text(S("t"), SString_Literal(arena, S("Revenue")), Font(16, Spec::TEXT).Bold());

                    UI::SegmentedButtonItem segItems[3] = {
                        { SString_Literal(arena, S("Day")), {} },
                        { SString_Literal(arena, S("Week")), {} },
                        { SString_Literal(arena, S("Month")), {} },
                    };
                    UI::SegmentedButtonResult segRes = UI::SegmentedButton(S("seg"), segItems, 3, s_activeSegment,
                        UI::SegmentedButtonOptions{}
                            .Width(UI::SizePixels(196))
                            .Height(UI::SizePixels(32))
                            .BackgroundColor(Spec::SEGMENT_TRACK)
                            .ActiveBgColor(Spec::CARD_BG)
                            .ActiveFontColor(Spec::TEXT)
                            .InactiveFontColor(Spec::MUTED)
                            .BorderRadius(UI::BorderRadius(8)));
                    if (segRes.ClickedIndex >= 0) s_activeSegment = segRes.ClickedIndex;
                    UI::EndContainer();

                    // Gap so plot starts at y = 216 + 20 + 32 + 20 = 288
                    UI::BeginContainer(S("ch_sp"), UI::ElementOptions{}.Height(UI::SizePixels(20)).FlexShrink(0));
                    UI::EndContainer();

                    // Plot area: height 228 (y = 288..516)
                    const u16 plotH = Spec::PLOT_BOTTOM - Spec::PLOT_TOP;
                    UI::BeginContainer(S("plot"),
                        UI::ElementOptions{}
                            .Width(UI::SizeFill())
                            .Height(UI::SizePixels(plotH))
                            .FlexShrink(0)
                            .Overflow(UI::Overflow::Hidden));
                    {
                        for (u32 g = 0; g < 4; g++)
                        {
                            UI::BeginContainer(S("gl"), g,
                                UI::ElementOptions{}
                                    .Position(UI::Position::Absolute)
                                    .Inset(UI::Inset(Spec::GRID_LINES[g] - Spec::PLOT_TOP, 0, 0, 0))
                                    .Width(UI::SizeFill())
                                    .Height(UI::SizePixels(1))
                                    .BackgroundColor(Spec::GRID));
                            UI::EndContainer();
                        }

                        UI::BeginContainer(S("bars"),
                            UI::ElementOptions{}
                                .Width(UI::SizeFill())
                                .Height(UI::SizePixels(plotH))
                                .Row()
                                .AlignItems(UI::AlignItems::End));
                        for (u32 b = 0; b < Spec::CHART_BARS; b++)
                        {
                            UI::BeginContainer(S("bs"), b,
                                UI::ElementOptions{}
                                    .Width(UI::SizeFill())
                                    .Height(UI::SizePixels(plotH))
                                    .Row()
                                    .AlignItems(UI::AlignItems::End)
                                    .JustifyContent(UI::JustifyContent::Center)
                                    .Gap(2));
                            if (s_compare)
                            {
                                UI::BeginContainer(S("bp"),
                                    UI::ElementOptions{}
                                        .Width(UI::SizePixels(8))
                                        .Height(UI::SizePixels(Spec::PreviousHeight((u32)s_activeSegment, b)))
                                        .BorderRadius(UI::BorderRadius(4, 4, 0, 0))
                                        .BackgroundColor(Spec::BAR_PREVIOUS));
                                UI::EndContainer();
                                UI::BeginContainer(S("bc"),
                                    UI::ElementOptions{}
                                        .Width(UI::SizePixels(8))
                                        .Height(UI::SizePixels(Spec::BarHeight((u32)s_activeSegment, b)))
                                        .BorderRadius(UI::BorderRadius(4, 4, 0, 0))
                                        .BackgroundColor(Spec::BAR));
                                UI::EndContainer();
                            }
                            else
                            {
                                UI::BeginContainer(S("bc"),
                                    UI::ElementOptions{}
                                        .Width(UI::SizePixels(17))
                                        .Height(UI::SizePixels(Spec::BarHeight((u32)s_activeSegment, b)))
                                        .BorderRadius(UI::BorderRadius(4, 4, 0, 0))
                                        .BackgroundColor(Spec::BAR));
                                UI::EndContainer();
                            }
                            UI::EndContainer();
                        }
                        UI::EndContainer();
                    }
                    UI::EndContainer();
                }
                UI::EndContainer();

                // Filter card: x = 920..1256 (336x320)
                UI::BeginContainer(S("filter_card"),
                    UI::ElementOptions{}
                        .Width(UI::SizePixels(Spec::FILTERS_WIDTH))
                        .Height(UI::SizePixels(Spec::ROW2_HEIGHT))
                        .FlexShrink(0)
                        .Column()
                        .Padding(UI::Padding(Spec::CARD_PADDING))
                        .BackgroundColor(Spec::CARD_BG)
                        .BorderRadius(UI::BorderRadius(Spec::CARD_RADIUS))
                        .BoxShadow(Spec::SHADOW_CARD));
                {
                    UI::BeginContainer(S("ft"), UI::ElementOptions{}.Height(UI::SizePixels(24)).Margin(UI::Margin(0, 0, 12, 0)).FlexShrink(0));
                    UI::Text(S("t"), SString_Literal(arena, S("Filters")), Font(16, Spec::TEXT).Bold());
                    UI::EndContainer();

                    // 4 status checkboxes: y = 272 + 32*k, box at x = 940
                    for (u32 k = 0; k < 4; k++)
                    {
                        SChar cid[16];
                        SStr_Format(cid, S("chk_%u"), k);
                        UI::BeginContainer(S("ckr"), k,
                            UI::ElementOptions{}
                                .Width(UI::SizeFill())
                                .Height(UI::SizePixels(Spec::CHECK_STRIDE))
                                .FlexShrink(0)
                                .Row()
                                .AlignItems(UI::AlignItems::Center));
                        if (UI::Checkbox(cid, s_statusShown[k], SString_FromCStr(arena, Spec::StatusLabel((Spec::Status)k)),
                                UI::CheckboxOptions{}
                                    .CheckedColor(Spec::PRIMARY)
                                    .UncheckedColor(Spec::CARD_BG)
                                    .Label(Font(14, Spec::TEXT)))
                                .Toggled)
                        {
                            s_statusShown[k] = !s_statusShown[k];
                        }
                        UI::EndContainer();
                    }

                    // Spacer 12px so compare row starts at y = 272 + 128 + 12 = 412
                    UI::BeginContainer(S("f_sp1"), UI::ElementOptions{}.Height(UI::SizePixels(12)).FlexShrink(0));
                    UI::EndContainer();

                    // Compare row: y = 412..440, switch at x = 1196..1236
                    UI::BeginContainer(S("cmp_row"),
                        UI::ElementOptions{}
                            .Width(UI::SizeFill())
                            .Height(UI::SizePixels(28))
                            .FlexShrink(0)
                            .Row()
                            .JustifyContent(UI::JustifyContent::SpaceBetween)
                            .AlignItems(UI::AlignItems::Center));
                    UI::Text(S("t"), SString_Literal(arena, S("Compare to previous period")), Font(14, Spec::TEXT));
                    if (UI::Toggle(S("cmp_toggle"), s_compare,
                            UI::ToggleOptions{}
                                .Size(UI::ComponentSize::Large)
                                .OnColor(Spec::PRIMARY)
                                .OffColor(Spec::SWITCH_OFF))
                            .Toggled)
                    {
                        s_compare = !s_compare;
                    }
                    UI::EndContainer();

                    // Spacer 40px so buttons row starts at y = 480
                    UI::BeginContainer(S("f_sp2"), UI::ElementOptions{}.Height(UI::SizePixels(40)).FlexShrink(0));
                    UI::EndContainer();

                    // Buttons row: y = 480..516
                    UI::BeginContainer(S("f_btns"),
                        UI::ElementOptions{}
                            .Width(UI::SizeFill())
                            .Height(UI::SizePixels(Spec::CONTROL_HEIGHT))
                            .FlexShrink(0)
                            .Row()
                            .JustifyContent(UI::JustifyContent::End)
                            .Gap(12));
                    if (UI::Button(S("reset_btn"), SString_Literal(arena, S("Reset")),
                            UI::ButtonOptions{}
                                .Secondary()
                                .Width(UI::SizePixels(Spec::BUTTON_WIDTH))
                                .Height(UI::SizePixels(Spec::CONTROL_HEIGHT))
                                .BackgroundColor(Spec::SECONDARY_BG)
                                .BorderColor(Spec::SECONDARY_BORDER)
                                .BorderRadius(UI::BorderRadius(8))
                                .FontFamily(S("Segoe UI"))
                                .FontSize(14))
                                .MouseClicked(Input::PointerButton::Left))
                    {
                        for (int k = 0; k < 4; k++) s_statusShown[k] = true;
                        s_compare = false;
                        s_activeSegment = 0;
                        UI::TextInput::Clear(s_searchInput);
                        s_searchLower.clear();
                    }
                    UI::Button(S("apply_btn"), SString_Literal(arena, S("Apply")),
                        UI::ButtonOptions{}
                            .Primary()
                            .Width(UI::SizePixels(Spec::BUTTON_WIDTH))
                            .Height(UI::SizePixels(Spec::CONTROL_HEIGHT))
                            .BackgroundColor(Spec::PRIMARY)
                            .BorderRadius(UI::BorderRadius(8))
                            .BoxShadow(Spec::SHADOW_SMALL)
                            .FontFamily(S("Segoe UI"))
                            .FontSize(14));
                    UI::EndContainer();
                }
                UI::EndContainer();
            }
            UI::EndContainer();

            // 3. Orders card: y = 552, x = 264..1256 (unvirtualized real rows)
            UI::BeginContainer(S("orders_card"),
                UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .FlexShrink(0)
                    .Column()
                    .BackgroundColor(Spec::CARD_BG)
                    .BorderRadius(UI::BorderRadius(Spec::CARD_RADIUS))
                    .BoxShadow(Spec::SHADOW_CARD));
            BuildOrdersHeader(false);

            const std::vector<u32>& indices = s_sorted ? s_sortedIndices : s_orderIndices;
            for (u32 idx : indices)
            {
                const Spec::Order& o = s_orders[idx];
                if (!OrderMatchesFilter(o)) continue;

                UI::BeginContainer(S("orow"), o.Number,
                    UI::ElementOptions{}
                        .Width(UI::SizeFill())
                        .Height(UI::SizePixels(Spec::ORDER_ROW_HEIGHT))
                        .FlexShrink(0)
                        .Row()
                        .AlignItems(UI::AlignItems::Center)
                        .BackgroundColor(Spec::CARD_BG)
                        .Border(UI::Border(0, 0, 1, 0))
                        .BorderColor(Spec::ROW_RULE)
                        .Hoverable()
                        .SuppressHoverOverlay());
                BuildOrderRowContent(o);
                UI::ElementResult r = UI::EndContainer();
                if (r.Hovering() && r.Box)
                {
                    r.Box->Style.BackgroundColor = Spec::ROW_HOVER;
                }
            }

            UI::EndContainer();
        }

        void BuildMessagesPage()
        {
            UI::BeginContainer(S("msgs"), UI::ElementOptions{}.Width(UI::SizeFill()).FlexShrink(0).Column().Gap(Spec::MESSAGE_GAP));
            for (u32 i = 0; i < (u32)s_messages.size(); i++)
            {
                const Spec::Message& m = s_messages[i];
                UI::BeginContainer(S("msg"), i,
                    UI::ElementOptions{}
                        .Width(UI::SizeFill())
                        .FlexShrink(0)
                        .Row()
                        .AlignItems(UI::AlignItems::Start)
                        .Padding(UI::Padding(Spec::MESSAGE_PAD_V, Spec::MESSAGE_PAD_H, Spec::MESSAGE_PAD_V, Spec::MESSAGE_PAD_H))
                        .Gap(12)
                        .BackgroundColor(Spec::CARD_BG)
                        .BorderRadius(UI::BorderRadius(Spec::CARD_RADIUS))
                        .BoxShadow(Spec::SHADOW_CARD));
                {
                    UI::BeginContainer(S("av"),
                        UI::ElementOptions{}
                            .Width(UI::SizePixels(Spec::MESSAGE_AVATAR))
                            .Height(UI::SizePixels(Spec::MESSAGE_AVATAR))
                            .FlexShrink(0)
                            .BorderRadius(UI::BorderRadius(Spec::MESSAGE_AVATAR / 2))
                            .BackgroundColor(m.Avatar)
                            .Row()
                            .JustifyContent(UI::JustifyContent::Center)
                            .AlignItems(UI::AlignItems::Center));
                    UI::Text(S("t"), m.Initials, Font(13, Spec::PRIMARY_TEXT).Bold());
                    UI::EndContainer();

                    UI::BeginContainer(S("mb"), UI::ElementOptions{}.Width(UI::SizeFill()).Column().Gap(4));
                    {
                        UI::BeginContainer(S("mh"), UI::ElementOptions{}.Row().AlignItems(UI::AlignItems::Center).Gap(8));
                        UI::Text(S("a"), m.Author, Font(14, Spec::TEXT).Bold());
                        UI::Text(S("tm"), m.Time, Font(13, Spec::MUTED));
                        UI::EndContainer();

                        UI::Text(S("bd"), m.Body, Font(14, Spec::TEXT).Width(UI::SizeFill()).TextWrap(UI::TextWrap::Wrap));
                    }
                    UI::EndContainer();
                }
                UI::EndContainer();
            }
            UI::EndContainer();
        }

        void BuildAppScenario()
        {
            SArena* arena = UI::GetArena();

            // Update live tick every 100 ms while live updates are enabled
            if (s_live)
            {
                const u64 now = UI::GetFrameTimeUs();
                const u64 elapsed = now >= s_liveStartUs ? (now - s_liveStartUs) : 0;
                s_liveTick = 1 + elapsed / Spec::LIVE_INTERVAL_US;
                UI::RequestNextFrame(UI::FrameReason::Animation);
            }

            UI::BeginContainer(S("root"),
                UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Height(UI::SizeFill())
                    .Row()
                    .BackgroundColor(Spec::PAGE_BG));

            BuildSidebar();

            UI::BeginContainer(S("main"), UI::ElementOptions{}.Width(UI::SizeFill()).Height(UI::SizeFill()).Column());
            {
                BuildTopBar();

                UI::BeginContainer(S("content"),
                    UI::ElementOptions{}
                        .Width(UI::SizeFill())
                        .Height(UI::SizeFill())
                        .Column()
                        .Overflow(UI::Overflow::Auto)
                        .Padding(UI::Padding(Spec::CONTENT_PADDING))
                        .Gap(Spec::GAP)
                        .BackgroundColor(Spec::PAGE_BG));
                {
                    const Spec::Page p = Spec::PageOf(s_activeNav);
                    if (p == Spec::Page::Overview)
                    {
                        BuildOverviewPage();
                    }
                    else if (p == Spec::Page::Messages)
                    {
                        BuildMessagesPage();
                    }
                    else
                    {
                        UI::BeginContainer(S("empty"),
                            UI::ElementOptions{}
                                .Width(UI::SizeFill())
                                .Padding(UI::Padding(Spec::EMPTY_TOP - Spec::CONTENT_PADDING, 0, 0, 0))
                                .Row()
                                .JustifyContent(UI::JustifyContent::Center));
                        UI::Text(S("t"), SString_Literal(arena, S("Nothing here yet")), Font(14, Spec::MUTED));
                        UI::EndContainer();
                    }
                }
                UI::EndContainer();
            }
            UI::EndContainer();

            UI::EndContainer();
        }

        void BuildListScenario()
        {
            SArena* arena = UI::GetArena();

            UI::BeginContainer(S("root"),
                UI::ElementOptions{}
                    .Width(UI::SizeFill())
                    .Height(UI::SizeFill())
                    .Column()
                    .BackgroundColor(Spec::CARD_BG));

            BuildOrdersHeader(true);

            UI::ListView::Params params = {};
            params.Rows = { .Count = (i64)s_rowCount, .UniformRowHeight = (f32)Spec::ORDER_ROW_HEIGHT };
            UI::ListView::Begin(S("orders_list"), s_listView, params,
                UI::ListView::Options{}.Width(UI::SizeFill()).Height(UI::SizeFill()).BackgroundColor(Spec::CARD_BG));

            const i64 count = UI::ListView::BuildRowCount(s_listView);
            for (i64 i = 0; i < count; i++)
            {
                const i64 row = UI::ListView::BuildRowIndex(s_listView, i);
                const u32 orderIdx = s_sorted ? s_sortedIndices[(size_t)row] : (u32)row;
                const Spec::Order o = Spec::MakeOrder(arena, orderIdx);

                UI::ListView::BeginRow(s_listView, row,
                    UI::ElementOptions{}
                        .Width(UI::SizeFill())
                        .Height(UI::SizePixels(Spec::ORDER_ROW_HEIGHT))
                        .Row()
                        .AlignItems(UI::AlignItems::Center)
                        .BackgroundColor(Spec::CARD_BG)
                        .Border(UI::Border(0, 0, 1, 0))
                        .BorderColor(Spec::ROW_RULE)
                        .Hoverable()
                        .SuppressHoverOverlay());
                BuildOrderRowContent(o);
                UI::ElementResult r = UI::ListView::EndRow(s_listView);
                if (r.Hovering() && r.Box)
                {
                    r.Box->Style.BackgroundColor = Spec::ROW_HOVER;
                }
            }

            UI::ListView::End(s_listView);
            UI::EndContainer();
        }

        HWND FindMainWindow()
        {
            struct FindCtx { DWORD Pid; HWND Found; } ctx = { ::GetCurrentProcessId(), nullptr };
            ::EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL
            {
                auto* c = (FindCtx*)lp;
                DWORD pid = 0;
                ::GetWindowThreadProcessId(hwnd, &pid);
                if (pid == c->Pid && ::GetWindow(hwnd, GW_OWNER) == nullptr
                    && (::GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_OVERLAPPEDWINDOW) == WS_OVERLAPPEDWINDOW)
                {
                    c->Found = hwnd;
                    return FALSE;
                }
                return TRUE;
            }, (LPARAM)&ctx);
            return ctx.Found;
        }
    }

    void Configure(Host::Config& config)
    {
        config.AppName = S("LoopUIGuiBench");
    }

    void Initialize(SArena* permanentArena, SArena*, const SChar*)
    {
        ParseCommandLine();

        UI::Settings::SetThemeMode(UI::Settings::ThemeMode::Light);
        UI::Settings::SetShadowsEnabled(true);
        SizeMainWindow(FindMainWindow());

        s_searchInput = UI::TextInput::MakeState(permanentArena);
        s_exportMenu = UI::DropdownMenu::MakeState(permanentArena);
        s_listView = UI::ListView::MakeState(permanentArena);

        if (s_scenario == Scenario::App)
        {
            s_orders.reserve(s_rowCount);
            s_orderIndices.resize(s_rowCount);
            s_messages.reserve(s_rowCount);
            for (u32 i = 0; i < s_rowCount; i++)
            {
                s_orders.push_back(Spec::MakeOrder(permanentArena, i));
                s_orderIndices[i] = i;
                s_messages.push_back(Spec::MakeMessage(permanentArena, i));
            }
        }
    }

    void Begin() {}

    void Build()
    {
        if (s_scenario == Scenario::List) BuildListScenario();
        else BuildAppScenario();
    }

    void End() {}

    void Shutdown() {}
}

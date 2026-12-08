#pragma once
// Exact C++ port of zortax/gui-bench apps/shared/dashboard.rs so LoopUI draws the exact same
// geometry, colors, text, orders, and messages as every other framework in the suite.

#include "loopui/core/types/basictypes.h"
#include "loopui/core/types/sstring.h"
#include "loopui/platform/renderer/types.h"
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace Spec
{
    // Window size in logical pixels
    inline constexpr i32 WINDOW_W = 1280;
    inline constexpr i32 WINDOW_H = 800;

    // Geometry
    inline constexpr u16 SIDEBAR_WIDTH = 240;
    inline constexpr u16 TOPBAR_HEIGHT = 64;
    inline constexpr u16 CONTENT_PADDING = 24;
    inline constexpr u16 GAP = 16;
    inline constexpr u16 CARD_RADIUS = 12;
    inline constexpr u16 CARD_PADDING = 20;

    inline constexpr u16 LOGO_SIZE = 28;
    inline constexpr u16 LOGO_RADIUS = 8;
    inline constexpr u16 NAV_X = 12;
    inline constexpr u16 NAV_WIDTH = 216;
    inline constexpr u16 NAV_TOP = 80;
    inline constexpr u16 NAV_HEIGHT = 40;
    inline constexpr u16 NAV_STRIDE = 44;
    inline constexpr u16 NAV_RADIUS = 8;
    inline constexpr u16 NAV_ICON = 16;
    inline constexpr u32 BADGE_ITEM = 6;
    inline constexpr u32 BADGE_COUNT = 3;
    inline constexpr u16 USER_RULE_Y = 720;
    inline constexpr u16 USER_AVATAR = 32;

    inline constexpr u16 SEARCH_X = 676;
    inline constexpr u16 SEARCH_WIDTH = 280;
    inline constexpr u16 CONTROL_HEIGHT = 36;
    inline constexpr u16 EXPORT_X = 1100;
    inline constexpr u16 EXPORT_WIDTH = 96;
    inline constexpr u16 TOPBAR_AVATAR_X = 1220;

    inline constexpr u32 KPI_COUNT = 4;
    inline constexpr u16 KPI_HEIGHT = 112;
    inline constexpr u16 KPI_WIDTH = 236;
    inline constexpr u32 SPARK_BARS = 12;
    inline constexpr u16 SPARK_BAR_WIDTH = 6;
    inline constexpr u16 SPARK_STEP = 9;

    inline constexpr u16 ROW2_HEIGHT = 320;
    inline constexpr u16 CHART_WIDTH = 640;
    inline constexpr u16 FILTERS_WIDTH = 336;

    inline constexpr u16 SEGMENT_WIDTH = 64;
    inline constexpr u16 SEGMENT_HEIGHT = 28;
    inline constexpr u16 PLOT_X = 284;
    inline constexpr u16 PLOT_TOP = 288;
    inline constexpr u16 PLOT_BOTTOM = 516;
    inline constexpr u32 CHART_BARS = 24;
    inline constexpr u16 CHART_SLOT = 25;
    inline constexpr u16 GRID_LINES[4] = { 300, 354, 408, 462 };

    inline constexpr u16 CHECK_TOP = 272;
    inline constexpr u16 CHECK_STRIDE = 32;
    inline constexpr u16 CHECK_X = 940;
    inline constexpr u16 CHECK_SIZE = 18;
    inline constexpr u16 COMPARE_Y = 412;
    inline constexpr u16 SWITCH_X = 1196;
    inline constexpr u16 SWITCH_Y = 415;
    inline constexpr u16 SWITCH_WIDTH = 40;
    inline constexpr u16 SWITCH_HEIGHT = 22;
    inline constexpr u16 BUTTONS_Y = 480;
    inline constexpr u16 BUTTON_WIDTH = 100;

    inline constexpr u16 TABLE_TOP = 552;
    inline constexpr u16 TABLE_HEADER_HEIGHT = 44;
    inline constexpr u16 ORDER_ROW_HEIGHT = 52;
    inline constexpr u16 COL_ORDER = 24;
    inline constexpr u16 COL_CUSTOMER = 140;
    inline constexpr u16 COL_STATUS = 440;
    inline constexpr u16 COL_PROGRESS = 600;
    inline constexpr u16 COL_AMOUNT_END = 968;
    inline constexpr u16 PROGRESS_WIDTH = 120;
    inline constexpr u16 PROGRESS_HEIGHT = 6;
    inline constexpr u16 AVATAR = 28;

    inline constexpr u16 SORT_X = 848;
    inline constexpr u16 SORT_WIDTH = 120;

    inline constexpr u16 LIVE_X = 976;
    inline constexpr u16 LIVE_Y = 21;
    inline constexpr u64 LIVE_INTERVAL_US = 100000; // 100 ms
    inline constexpr u16 SPINNER_X = 1040;
    inline constexpr u16 SPINNER_SIZE = 24;
    inline constexpr u16 SPINNER_RADIUS = 6;
    inline constexpr f32 SPINNER_PERIOD_MS = 1000.0f;

    inline constexpr u16 MENU_X = 1100;
    inline constexpr u16 MENU_Y = 54;
    inline constexpr u16 MENU_WIDTH = 160;
    inline constexpr u16 MENU_PADDING = 4;
    inline constexpr u16 MENU_ITEM_HEIGHT = 36;

    inline constexpr u16 MESSAGE_GAP = 12;
    inline constexpr u16 MESSAGE_PAD_V = 16;
    inline constexpr u16 MESSAGE_PAD_H = 20;
    inline constexpr u16 MESSAGE_AVATAR = 36;
    inline constexpr u16 MESSAGE_TEXT_X = 68;
    inline constexpr u16 EMPTY_TOP = 72;
    inline constexpr u16 LIST_ROWS_TOP = 44;

    inline constexpr u16 FONT_SIZE = 14;
    inline constexpr u16 TITLE_FONT = 16;

    // Colors
    inline constexpr Color PAGE_BG = Color::Rgb(0xf3f4f6);
    inline constexpr Color CARD_BG = Color::Rgb(0xffffff);
    inline constexpr Color TEXT = Color::Rgb(0x111827);
    inline constexpr Color MUTED = Color::Rgb(0x6b7280);
    inline constexpr Color RULE = Color::Rgb(0xe5e7eb);

    inline constexpr Color SIDEBAR_BG = Color::Rgb(0x111827);
    inline constexpr Color SIDEBAR_TEXT = Color::Rgb(0xd1d5db);
    inline constexpr Color SIDEBAR_MUTED = Color::Rgb(0x9ca3af);
    inline constexpr Color SIDEBAR_RULE = Color::Rgb(0x1f2937);
    inline constexpr Color NAV_ACTIVE = Color::Rgb(0x1f2937);
    inline constexpr Color NAV_HOVER = Color::Rgb(0x374151);
    inline constexpr Color NAV_ICON_COLOR = Color::Rgb(0x4b5563);
    inline constexpr Color NAV_ICON_ACTIVE = Color::Rgb(0x818cf8);
    inline constexpr Color LOGO = Color::Rgb(0x6366f1);
    inline constexpr Color BADGE_BG = Color::Rgb(0xef4444);

    inline constexpr Color TOPBAR_BG = Color::Rgb(0xffffff);
    inline constexpr Color INPUT_BG = Color::Rgb(0xf9fafb);
    inline constexpr Color INPUT_BORDER = Color::Rgb(0xd1d5db);
    inline constexpr Color PRIMARY = Color::Rgb(0x4f46e5);
    inline constexpr Color PRIMARY_TEXT = Color::Rgb(0xffffff);
    inline constexpr Color SECONDARY_BG = Color::Rgb(0xffffff);
    inline constexpr Color SECONDARY_BORDER = Color::Rgb(0xd1d5db);
    inline constexpr Color USER_COLOR = Color::Rgb(0xf59e0b);

    inline constexpr Color SPARK = Color::Rgb(0xc7d2fe);
    inline constexpr Color UP_BG = Color::Rgb(0xdcfce7);
    inline constexpr Color UP_TEXT = Color::Rgb(0x166534);
    inline constexpr Color DOWN_BG = Color::Rgb(0xfee2e2);
    inline constexpr Color DOWN_TEXT = Color::Rgb(0x991b1b);

    inline constexpr Color SEGMENT_TRACK = Color::Rgb(0xf3f4f6);
    inline constexpr Color GRID = Color::Rgb(0xeef0f3);
    inline constexpr Color BAR = Color::Rgb(0x6366f1);
    inline constexpr Color BAR_PREVIOUS = Color::Rgb(0xc7d2fe);
    inline constexpr Color SWITCH_OFF = Color::Rgb(0xd1d5db);

    inline constexpr Color TABLE_HEADER_BG = Color::Rgb(0xf9fafb);
    inline constexpr Color ROW_RULE = Color::Rgb(0xf3f4f6);
    inline constexpr Color ROW_HOVER = Color::Rgb(0xeef2ff);
    inline constexpr Color TRACK = Color::Rgb(0xe5e7eb);
    inline constexpr Color MENU_HOVER = Color::Rgb(0xf3f4f6);

    inline constexpr Color AVATAR_COLORS[8] = {
        Color::Rgb(0xf87171), Color::Rgb(0xfb923c), Color::Rgb(0xfbbf24), Color::Rgb(0x34d399),
        Color::Rgb(0x22d3ee), Color::Rgb(0x60a5fa), Color::Rgb(0xa78bfa), Color::Rgb(0xf472b6),
    };

    inline constexpr Renderer::ShadowStyle SHADOW_CARD = { Color(0x11, 0x18, 0x27, 26), 12.0f, 0.0f, 4.0f, 0.0f };
    inline constexpr Renderer::ShadowStyle SHADOW_SMALL = { Color(0x11, 0x18, 0x27, 64), 3.0f, 0.0f, 1.0f, 0.0f };

    // Strings
    inline constexpr const SChar* NAV_ITEMS[9] = {
        S("Overview"), S("Orders"), S("Customers"), S("Products"), S("Analytics"),
        S("Reports"), S("Messages"), S("Settings"), S("Help"),
    };
    inline constexpr const SChar* SEGMENTS[3] = { S("Day"), S("Week"), S("Month") };
    inline constexpr const SChar* MENU_ITEMS[3] = { S("Export CSV"), S("Export PDF"), S("Print") };
    inline constexpr const SChar* COLUMNS[5] = { S("ORDER"), S("CUSTOMER"), S("STATUS"), S("PROGRESS"), S("AMOUNT") };

    enum class Page : u8
    {
        Overview = 0,
        Messages,
        Empty,
    };

    inline constexpr u32 MESSAGES_ITEM = BADGE_ITEM;

    inline Page PageOf(u32 item)
    {
        if (item == 0) return Page::Overview;
        if (item == MESSAGES_ITEM) return Page::Messages;
        return Page::Empty;
    }

    struct Kpi
    {
        const SChar* Label;
        const SChar* Value;
        const SChar* Delta;
        bool Up;
        u16 Spark[SPARK_BARS];
    };

    inline constexpr Kpi KPIS[KPI_COUNT] = {
        { S("Total revenue"), S("$84,254"), S("+12.4%"), true, { 14, 18, 16, 22, 20, 26, 24, 30, 28, 34, 38, 44 } },
        { S("Active users"), S("2,431"), S("+4.1%"), true, { 20, 22, 18, 24, 26, 22, 28, 30, 26, 32, 30, 34 } },
        { S("Conversion"), S("3.28%"), S("-0.6%"), false, { 36, 34, 38, 30, 32, 28, 30, 24, 26, 22, 20, 18 } },
        { S("Avg. order"), S("$94.12"), S("+1.9%"), true, { 24, 26, 22, 28, 24, 30, 28, 26, 32, 30, 34, 32 } },
    };

    inline std::string Thousands(u64 value)
    {
        std::string text = std::to_string(value);
        for (i32 at = (i32)text.size() - 3; at > 0; at -= 3) text.insert((size_t)at, 1, ',');
        return text;
    }

    inline SString FromAscii(SArena* arena, const char* str, u32 len)
    {
        SString result = {};
        result.Data = (SStringData*)SArena_Alloc(arena, sizeof(SStringData) + sizeof(SChar) * ((size_t)len + 1), alignof(SStringData));
        result.Data->OwnedArena = nullptr;
        result.Data->Length = len;
        result.Data->Capacity = len + 1;
        result.Data->Revision = 0;
        for (u32 i = 0; i < len; i++) result.Data->Base[i] = (SChar)(u8)str[i];
        result.Data->Base[len] = u'\0';
        return result;
    }

    inline SString FromAscii(SArena* arena, const std::string& s)
    {
        return FromAscii(arena, s.data(), (u32)s.size());
    }

    inline SString KpiValue(SArena* arena, u32 k, u64 tick)
    {
        if (tick == 0) return SString_FromCStr(arena, KPIS[k].Value);
        const u64 step = (tick * 37 + (u64)k * 11) % 97;
        char buf[64];
        switch (k)
        {
        case 0:
            snprintf(buf, sizeof(buf), "$%s", Thousands(84000 + step * 13).c_str());
            break;
        case 1:
            snprintf(buf, sizeof(buf), "%s", Thousands(2400 + step).c_str());
            break;
        case 2:
            snprintf(buf, sizeof(buf), "3.%02llu%%", (unsigned long long)step);
            break;
        default:
            snprintf(buf, sizeof(buf), "$%llu.%02llu", (unsigned long long)(90 + step % 9), (unsigned long long)step);
            break;
        }
        return FromAscii(arena, buf, (u32)strlen(buf));
    }

    inline u16 BarHeight(u32 series, u32 i)
    {
        static constexpr u32 wave[12] = { 0, 22, 48, 70, 88, 96, 90, 74, 52, 30, 12, 4 };
        const u32 base = wave[(i + series * 3) % 12];
        const u32 jitter = (i * 37 + series * 53) % 41;
        return (u16)(40 + base + jitter + 20 * series);
    }

    inline u16 PreviousHeight(u32 series, u32 i)
    {
        return (u16)((f32)BarHeight(series, (i + 5) % CHART_BARS) * 0.8f + 0.5f);
    }

    enum class Status : u8
    {
        Paid = 0,
        Pending = 1,
        Shipped = 2,
        Refunded = 3,
    };

    inline const SChar* StatusLabel(Status s)
    {
        switch (s)
        {
        case Status::Paid: return S("Paid");
        case Status::Pending: return S("Pending");
        case Status::Shipped: return S("Shipped");
        case Status::Refunded: return S("Refunded");
        }
        return S("");
    }

    inline void StatusColors(Status s, Color& bg, Color& fg)
    {
        switch (s)
        {
        case Status::Paid: bg = Color::Rgb(0xdcfce7); fg = Color::Rgb(0x166534); return;
        case Status::Refunded: bg = Color::Rgb(0xfee2e2); fg = Color::Rgb(0x991b1b); return;
        case Status::Shipped: bg = Color::Rgb(0xdbeafe); fg = Color::Rgb(0x1e40af); return;
        case Status::Pending: bg = Color::Rgb(0xfef3c7); fg = Color::Rgb(0x92400e); return;
        }
    }

    inline constexpr const char* FIRST_NAMES[16] = {
        "Olivia", "Liam", "Emma", "Noah", "Ava", "Elias", "Mia", "Lucas",
        "Sofia", "Mateo", "Clara", "Jonas", "Lea", "Felix", "Hanna", "Theo",
    };
    inline constexpr const char* LAST_NAMES[13] = {
        "Schmidt", "Garcia", "Nguyen", "Okafor", "Rossi", "Kowalski", "Silva",
        "Tanaka", "Dubois", "Moreau", "Larsen", "Novak", "Petrov",
    };

    inline constexpr const char* SENTENCES[12] = {
        "The export for last quarter is ready and I attached the summary to the ticket.",
        "Could you take another look at the numbers for the northern region before the call?",
        "We shipped the fix this morning.",
        "Refunds are up a little this week, mostly from one campaign that ran with the wrong price.",
        "Thanks, that works for me.",
        "I moved the review to Thursday so that everyone from the warehouse team can join us.",
        "The new dashboard loads much faster on the old laptops, which the support team noticed at once.",
        "Please confirm the address.",
        "Two orders are still waiting for the customs papers and should go out early next week.",
        "Let me know if anything is missing.",
        "Conversion went down after the redesign of the checkout, so we are testing the old layout again.",
        "Great work on the launch!",
    };

    inline u64 OrderCents(u32 i) { return (((u64)i * 7919ULL) % 500000ULL) + 1000ULL; }

    struct Order
    {
        u32 Number;
        std::string CustomerLower;
        SString Customer;
        SString Initials;
        SString NumberText;
        SString AmountText;
        Color Avatar;
        Status OrderStatus;
        u32 Progress;
        u64 Cents;
    };

    inline Order MakeOrder(SArena* arena, u32 i)
    {
        const char* first = FIRST_NAMES[(i * 7) % 16];
        const char* last = LAST_NAMES[(i * 5 + i / 3) % 13];
        static constexpr Status cycle[4] = { Status::Paid, Status::Refunded, Status::Shipped, Status::Pending };
        Order o = {};
        o.Number = 10200 + i;
        std::string customer = std::string(first) + " " + last;
        o.CustomerLower = customer;
        for (char& c : o.CustomerLower)
        {
            if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        }
        char initials[3] = { first[0], last[0], '\0' };
        char numBuf[32];
        snprintf(numBuf, sizeof(numBuf), "#%u", o.Number);
        o.Cents = OrderCents(i);
        char amt[48];
        snprintf(amt, sizeof(amt), "$%s.%02llu", Thousands(o.Cents / 100).c_str(), (unsigned long long)(o.Cents % 100));

        o.Customer = FromAscii(arena, customer);
        o.Initials = FromAscii(arena, initials, 2);
        o.NumberText = FromAscii(arena, numBuf, (u32)strlen(numBuf));
        o.AmountText = FromAscii(arena, amt, (u32)strlen(amt));
        o.Avatar = AVATAR_COLORS[(i * 5) % 8];
        o.OrderStatus = cycle[i % 4];
        o.Progress = (i * 37) % 101;
        return o;
    }

    struct Message
    {
        SString Author;
        SString Initials;
        Color Avatar;
        SString Time;
        SString Body;
    };

    inline Message MakeMessage(SArena* arena, u32 i)
    {
        const char* first = FIRST_NAMES[(i * 3 + 1) % 16];
        const char* last = LAST_NAMES[(i * 7 + 2) % 13];
        Message m = {};
        std::string author = std::string(first) + " " + last;
        char initials[3] = { first[0], last[0], '\0' };
        char tbuf[16];
        snprintf(tbuf, sizeof(tbuf), "%02u:%02u", 8 + (i / 6) % 10, (i * 7) % 60);
        std::string body;
        for (u32 k = 0; k <= (i % 3); k++)
        {
            if (k > 0) body.push_back(' ');
            body += SENTENCES[(i * 5 + k * 7) % 12];
        }
        m.Author = FromAscii(arena, author);
        m.Initials = FromAscii(arena, initials, 2);
        m.Avatar = AVATAR_COLORS[(i * 3) % 8];
        m.Time = FromAscii(arena, tbuf, (u32)strlen(tbuf));
        m.Body = FromAscii(arena, body);
        return m;
    }
}

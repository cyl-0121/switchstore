// =============================================================================
//  ui.cpp  --  SwitchShop pages, input handling and drawing.
//
//  Four pages: catalogue list, app detail, downloads and settings.  The list
//  keeps an index indirection (s_visible) so sorting never invalidates the app
//  indices stored by in-flight downloads.
// =============================================================================
#include "shop.hpp"

#include <algorithm>

// -----------------------------------------------------------------------------
// Layout constants (1280x720)
// -----------------------------------------------------------------------------
#define SCR_W        1280
#define SCR_H        720
#define HEADER_H     72
#define TABS_Y       80
#define TABS_H       40
#define LIST_TOP     132
#define ROW_H        92
#define ROW_GAP      10
#define LIST_ROWS    5
#define FOOTER_H     64
#define FOOTER_Y     (SCR_H - FOOTER_H)

#define SIDE_PAD     24

// -----------------------------------------------------------------------------
// Category table
// -----------------------------------------------------------------------------
namespace
{

struct Category
{
    const char* id;
    const char* name;
};

const Category kCategories[] = {
    { "all",      "全部" },
    { "game",     "游戏" },
    { "tool",     "工具" },
    { "emulator", "模拟器" },
    { "system",   "系统" },
    { "theme",    "主题" },
    { "other",    "其他" },
};

const int kCategoryCount = (int)(sizeof(kCategories) / sizeof(kCategories[0]));

std::vector<int> s_visible;
int              s_visibleSignature = -1;

std::string      s_toast;
u64              s_toastUntil = 0;

u64 NowTick()
{
    return armGetSystemTick();
}

int CompareApps(const AppEntry& a, const AppEntry& b)
{
    if (g.sortMode == "size")
    {
        if (a.size < b.size) return -1;
        if (a.size > b.size) return 1;
        return 0;
    }
    if (g.sortMode == "category")
    {
        int c = a.category.compare(b.category);
        if (c != 0) return c;
    }
    return a.name.compare(b.name);
}

void RebuildVisible()
{
    s_visible.clear();
    for (size_t i = 0; i < g.catalog.apps.size(); i++)
    {
        const AppEntry& a = g.catalog.apps[i];
        if (g.categoryFilter > 0 && g.categoryFilter < kCategoryCount)
        {
            if (a.category != kCategories[g.categoryFilter].id)
                continue;
        }
        s_visible.push_back((int)i);
    }

    // Insertion sort keeps std::stable behaviour for the small lists involved.
    for (size_t i = 1; i < s_visible.size(); i++)
    {
        int key = s_visible[i];
        size_t j = i;
        while (j > 0 && CompareApps(g.catalog.apps[key], g.catalog.apps[s_visible[j - 1]]) < 0)
        {
            s_visible[j] = s_visible[j - 1];
            j--;
        }
        s_visible[j] = key;
    }
}

// Cheap signature so we only rebuild when something actually changed.
int VisibleSignature()
{
    return (int)g.catalog.apps.size() * 31 + g.categoryFilter * 7 +
           (g.sortMode == "size" ? 1 : (g.sortMode == "category" ? 2 : 0)) +
           (int)(g.catalog.loaded ? 100000 : 0);
}

void EnsureVisible()
{
    int sig = VisibleSignature();
    if (sig != s_visibleSignature)
    {
        RebuildVisible();
        s_visibleSignature = sig;
        if (g.selected >= (int)s_visible.size())
            g.selected = (int)s_visible.size() - 1;
        if (g.selected < 0)
            g.selected = 0;
    }
}

u32 IconColor(const std::string& id)
{
    unsigned h = 2166136261u;
    for (size_t i = 0; i < id.size(); i++)
        h = (h ^ (unsigned char)id[i]) * 16777619u;

    static const u32 palette[] = {
        RGB(0x3D, 0x6F, 0xC9), RGB(0x7A, 0x4F, 0xC2), RGB(0x2E, 0x9E, 0x8F),
        RGB(0xC9, 0x5A, 0x4A), RGB(0xB8, 0x86, 0x2E), RGB(0x4A, 0x8C, 0x3D),
        RGB(0x5A, 0x6B, 0xC9), RGB(0x9E, 0x3D, 0x7A),
    };
    return palette[h % (sizeof(palette) / sizeof(palette[0]))];
}

// First UTF-8 codepoint of a string, used for the letter tile.
std::string FirstGlyph(const std::string& s)
{
    if (s.empty())
        return "?";
    unsigned char c = (unsigned char)s[0];
    int len = 1;
    if ((c & 0xE0) == 0xC0) len = 2;
    else if ((c & 0xF0) == 0xE0) len = 3;
    else if ((c & 0xF8) == 0xF0) len = 4;
    if ((size_t)len > s.size())
        len = (int)s.size();
    return s.substr(0, (size_t)len);
}

const char* StateLabel(const AppEntry& app, int appIndex, u32* color)
{
    DownloadItem* dl = DownloadFindByApp(appIndex);

    if (dl)
    {
        switch (dl->state)
        {
            case DL_RUNNING:
                *color = COLOR_WARN;
                return "下载中";
            case DL_DONE:
                *color = COLOR_OK;
                return "已完成";
            case DL_FAILED:
                *color = COLOR_ERR;
                return "失败";
            case DL_CANCELLED:
                *color = COLOR_TEXT_DIM;
                return "已取消";
            default:
                break;
        }
    }

    if (app.installed)
    {
        *color = COLOR_OK;
        return "已安装";
    }
    *color = COLOR_TEXT_DIM;
    return "未安装";
}

void DrawPill(int x, int y, int w, const char* text, u32 bg, u32 fg)
{
    GfxRect(x, y, w, 24, bg);
    int tw = GfxTextWidth(text);
    GfxText(x + (w - tw) / 2, y + 4, fg, text);
}

void DrawButtonHint(int x, int y, const char* key, const char* label)
{
    int kw = GfxTextWidth(key);
    GfxRect(x, y, kw + 12, 24, COLOR_PANEL_HI);
    GfxText(x + 6, y + 4, COLOR_ACCENT2, key);
    GfxText(x + kw + 20, y + 4, COLOR_TEXT_DIM, label);
}

int HintWidth(const char* key, const char* label)
{
    return GfxTextWidth(key) + 12 + 20 + GfxTextWidth(label) + 18;
}

// -----------------------------------------------------------------------------
// Header / footer / tabs
// -----------------------------------------------------------------------------
void DrawHeader()
{
    GfxRect(0, 0, SCR_W, HEADER_H, COLOR_PANEL);
    GfxRect(0, HEADER_H - 2, SCR_W, 2, COLOR_PANEL_HI);

    GfxTextScaled(SIDE_PAD, 12, 2, COLOR_TEXT, "SwitchShop");
    GfxText(SIDE_PAD + 4, 50, COLOR_TEXT_DIM, "硬破应用商店 v" SHOP_VERSION);

    // Right hand status cluster.
    char buf[128];
    int right = SCR_W - SIDE_PAD;

    const char* netText = g.networkReady ? "网络正常" : "网络未就绪";
    u32 netColor = g.networkReady ? COLOR_OK : COLOR_ERR;
    int nw = GfxTextWidth(netText);
    GfxText(right - nw, 14, netColor, netText);

    snprintf(buf, sizeof(buf), "空闲 %s", FormatSize(g.freeSpace).c_str());
    int sw = GfxTextWidth(buf);
    GfxText(right - sw, 44, COLOR_TEXT_DIM, buf);

    if (!g.catalog.title.empty())
    {
        std::string t = g.catalog.title;
        GfxTextTruncated(right - nw - 260, 44, 240, COLOR_TEXT_DIM, t.c_str());
    }
}

void DrawTabs()
{
    int x = SIDE_PAD;
    for (int i = 0; i < kCategoryCount; i++)
    {
        const char* name = kCategories[i].name;
        int w = GfxTextWidth(name) + 28;
        bool active = (i == g.categoryFilter);

        if (active)
        {
            GfxRect(x, TABS_Y, w, TABS_H - 4, COLOR_ACCENT);
            GfxText(x + 14, TABS_Y + 10, RGB(0xFF, 0xFF, 0xFF), name);
        }
        else
        {
            GfxRect(x, TABS_Y, w, TABS_H - 4, COLOR_PANEL);
            GfxText(x + 14, TABS_Y + 10, COLOR_TEXT_DIM, name);
        }
        x += w + 8;
    }
}

// Touch sensitive footer buttons (filled in by DrawFooter, consumed by input).
int s_footerRefresh[4]  = { 0, 0, 0, 0 };
int s_footerSettings[4] = { 0, 0, 0, 0 };

void DrawFooter(const char* pageHint)
{
    GfxRect(0, FOOTER_Y, SCR_W, FOOTER_H, COLOR_PANEL);
    GfxRect(0, FOOTER_Y, SCR_W, 2, COLOR_PANEL_HI);

    int y = FOOTER_Y + 20;
    int x = SIDE_PAD;
    DrawButtonHint(x, y, "A", "选择");   x += HintWidth("A", "选择");
    DrawButtonHint(x, y, "B", "返回");   x += HintWidth("B", "返回");
    DrawButtonHint(x, y, "X", "详情");   x += HintWidth("X", "详情");

    // Right hand touch buttons: bigger targets than the hint chips.
    const int bw = 128;
    const int bh = 44;
    const int by = FOOTER_Y + 10;

    s_footerSettings[0] = SCR_W - SIDE_PAD - bw;
    s_footerSettings[1] = by;
    s_footerSettings[2] = bw;
    s_footerSettings[3] = bh;
    GfxRect(s_footerSettings[0], by, bw, bh, COLOR_PANEL_HI);
    GfxFrame(s_footerSettings[0], by, bw, bh, COLOR_ACCENT);
    GfxText(s_footerSettings[0] + (bw - GfxTextWidth("设置")) / 2, by + 14, COLOR_TEXT, "设置");

    s_footerRefresh[0] = s_footerSettings[0] - bw - 12;
    s_footerRefresh[1] = by;
    s_footerRefresh[2] = bw;
    s_footerRefresh[3] = bh;
    GfxRect(s_footerRefresh[0], by, bw, bh, COLOR_PANEL_HI);
    GfxFrame(s_footerRefresh[0], by, bw, bh, COLOR_PANEL_HI);
    GfxText(s_footerRefresh[0] + (bw - GfxTextWidth("刷新")) / 2, by + 14, COLOR_TEXT_DIM, "刷新");

    // Contextual hint sits between the key hints and the buttons.
    if (pageHint && pageHint[0])
    {
        int limit = s_footerRefresh[0] - 20;
        int available = limit - x - 12;
        if (available > 80)
            GfxTextTruncated(x + 12, y + 4, available, COLOR_TEXT_DIM, pageHint);
    }
}

// 0 = none, 1 = refresh, 2 = settings
int HitTestFooter(int x, int y)
{
    if (y < FOOTER_Y)
        return 0;
    if (x >= s_footerRefresh[0] && x <= s_footerRefresh[0] + s_footerRefresh[2] &&
        y >= s_footerRefresh[1] && y <= s_footerRefresh[1] + s_footerRefresh[3])
        return 1;
    if (x >= s_footerSettings[0] && x <= s_footerSettings[0] + s_footerSettings[2] &&
        y >= s_footerSettings[1] && y <= s_footerSettings[1] + s_footerSettings[3])
        return 2;
    return 0;
}

// -----------------------------------------------------------------------------
// List page
// -----------------------------------------------------------------------------
void DrawRow(int rowY, int visiblePos, bool selected)
{
    int appIndex = s_visible[visiblePos];
    const AppEntry& app = g.catalog.apps[appIndex];

    int x = SIDE_PAD;
    int w = SCR_W - SIDE_PAD * 2;

    u32 bg = selected ? COLOR_PANEL_HI : COLOR_PANEL;
    GfxRect(x, rowY, w, ROW_H, bg);

    if (selected)
    {
        GfxRect(x, rowY, 4, ROW_H, COLOR_ACCENT);
        GfxFrame(x, rowY, w, ROW_H, COLOR_ACCENT);
    }

    // Letter tile.
    int tile = 60;
    int tx = x + 16;
    int ty = rowY + (ROW_H - tile) / 2;
    u32 icol = IconColor(app.id);
    GfxRect(tx, ty, tile, tile, icol);
    GfxRect(tx + 4, ty + 4, tile - 8, tile - 8, RGB(0x12, 0x15, 0x1B));

    std::string letter = FirstGlyph(app.name);
    int gw = GfxTextWidth(letter.c_str());
    GfxTextScaled(tx + (tile - gw * 2) / 2, ty + (tile - 32) / 2, 2, icol, letter.c_str());

    // Name and meta line.
    int textX = tx + tile + 18;
    int textW = w - (textX - x) - 190;
    GfxTextTruncated(textX, rowY + 16, textW, COLOR_TEXT, app.name.c_str());

    char meta[256];
    snprintf(meta, sizeof(meta), "%s  v%s  %s", app.author.c_str(), app.version.c_str(),
             app.size > 0 ? FormatSize(app.size).c_str() : "大小未知");
    GfxTextTruncated(textX, rowY + 42, textW, COLOR_TEXT_DIM, meta);

    if (!app.desc.empty())
    {
        GfxTextTruncated(textX, rowY + 66, textW, COLOR_TEXT_DIM, app.desc.c_str());
    }

    // State badge on the right.
    u32 stateColor = COLOR_TEXT_DIM;
    const char* state = StateLabel(app, appIndex, &stateColor);
    DownloadItem* dl = DownloadFindByApp(appIndex);

    char badge[64];
    if (dl && dl->state == DL_RUNNING && dl->total > 0)
    {
        snprintf(badge, sizeof(badge), "%s %d%%", state,
                 (int)(dl->receivedAtomic.load() * 100 / dl->total));
    }
    else
    {
        snprintf(badge, sizeof(badge), "%s", state);
    }

    int bw = GfxTextWidth(badge) + 24;
    DrawPill(x + w - bw - 16, rowY + 20, bw, badge, COLOR_PANEL_HI, stateColor);

    if (dl && dl->state == DL_RUNNING && dl->total > 0)
    {
        int barY = rowY + 56;
        int barW = 160;
        int barX = x + w - barW - 16;
        int pct = (int)(dl->receivedAtomic.load() * 100 / dl->total);
        if (pct < 0) pct = 0;
        if (pct > 100) pct = 100;
        GfxRect(barX, barY, barW, 6, COLOR_PANEL_HI);
        GfxRect(barX, barY, barW * pct / 100, 6, COLOR_WARN);
    }
}

void DrawListPage()
{
    // Empty / loading states.
    if (g.catalog.apps.empty())
    {
        int cx = SCR_W / 2;
        if (g.catalog.error.empty())
        {
            GfxTextScaled(cx - GfxTextWidth("正在加载商店") * 2 / 2, 300, 2, COLOR_TEXT_DIM, "正在加载商店");
            GfxText(cx - GfxTextWidth(g.catalogStatus.c_str()) / 2, 350, COLOR_TEXT_DIM, g.catalogStatus.c_str());
        }
        else
        {
            GfxTextScaled(cx - 96, 280, 2, COLOR_ERR, "商店加载失败");
            std::vector<std::string> lines;
            GfxWrapText(g.catalog.error.c_str(), 720, &lines);
            for (size_t i = 0; i < lines.size() && i < 4; i++)
                GfxText(cx - GfxTextWidth(lines[i].c_str()) / 2, 340 + (int)i * 26, COLOR_TEXT_DIM, lines[i].c_str());
            GfxText(cx - GfxTextWidth("按 Y 重新加载") / 2, 470, COLOR_ACCENT2, "按 Y 重新加载");
        }
        return;
    }

    if (s_visible.empty())
    {
        GfxText(SIDE_PAD, LIST_TOP + 40, COLOR_TEXT_DIM, "该分类下暂时没有应用");
        return;
    }

    if (g.selected < 0)
        g.selected = 0;
    if (g.selected >= (int)s_visible.size())
        g.selected = (int)s_visible.size() - 1;

    if (g.selected < g.scroll)
        g.scroll = g.selected;
    if (g.selected >= g.scroll + LIST_ROWS)
        g.scroll = g.selected - LIST_ROWS + 1;
    if (g.scroll < 0)
        g.scroll = 0;

    for (int r = 0; r < LIST_ROWS; r++)
    {
        int pos = g.scroll + r;
        if (pos >= (int)s_visible.size())
            break;
        int rowY = LIST_TOP + r * (ROW_H + ROW_GAP);
        DrawRow(rowY, pos, pos == g.selected);
    }

    // Scroll bar.
    if ((int)s_visible.size() > LIST_ROWS)
    {
        int trackY = LIST_TOP;
        int trackH = LIST_ROWS * (ROW_H + ROW_GAP) - ROW_GAP;
        int total = (int)s_visible.size();
        int thumbH = trackH * LIST_ROWS / total;
        if (thumbH < 40) thumbH = 40;
        int maxScroll = total - LIST_ROWS;
        int thumbY = trackY;
        if (maxScroll > 0)
            thumbY = trackY + (trackH - thumbH) * g.scroll / maxScroll;

        GfxRectAlpha(SCR_W - 10, trackY, 4, trackH, COLOR_TEXT, 40);
        GfxRect(SCR_W - 10, thumbY, 4, thumbH, COLOR_ACCENT);
    }
}

// -----------------------------------------------------------------------------
// Detail page
// -----------------------------------------------------------------------------
int DetailsButtonRect(int* x, int* y, int* w, int* h)
{
    *x = SIDE_PAD;
    *y = 596;
    *w = 240;
    *h = 52;
    return 0;
}

void DrawDetailPage()
{
    if (g.detailApp < 0 || g.detailApp >= (int)g.catalog.apps.size())
    {
        g.page = PAGE_LIST;
        return;
    }

    const AppEntry& app = g.catalog.apps[g.detailApp];

    GfxRect(0, 0, SCR_W, SCR_H, COLOR_BG);
    GfxRect(0, 0, SCR_W, 6, IconColor(app.id));

    // Hero header.
    GfxRect(SIDE_PAD, 40, 96, 96, IconColor(app.id));
    std::string letter = FirstGlyph(app.name);
    int gw = GfxTextWidth(letter.c_str());
    GfxTextScaled(SIDE_PAD + (96 - gw * 3) / 2, 40 + (96 - 48) / 2, 3, RGB(0xFF, 0xFF, 0xFF), letter.c_str());

    GfxTextScaled(SIDE_PAD + 120, 52, 2, COLOR_TEXT, app.name.c_str());
    char meta[256];
    snprintf(meta, sizeof(meta), "作者 %s   版本 %s   分类 %s", app.author.c_str(), app.version.c_str(),
             app.category.c_str());
    GfxText(SIDE_PAD + 120, 92, COLOR_TEXT_DIM, meta);

    snprintf(meta, sizeof(meta), "大小 %s", app.size > 0 ? FormatSize(app.size).c_str() : "未知");
    GfxText(SIDE_PAD + 120, 116, COLOR_TEXT_DIM, meta);

    // Description panel.
    GfxRect(SIDE_PAD, 168, SCR_W - SIDE_PAD * 2, 380, COLOR_PANEL);
    GfxText(SIDE_PAD + 24, 188, COLOR_ACCENT2, "应用简介");

    std::vector<std::string> lines;
    GfxWrapText(app.desc.c_str(), SCR_W - SIDE_PAD * 2 - 48, &lines);
    int maxLines = 14;
    for (size_t i = 0; i < lines.size() && (int)i < maxLines; i++)
        GfxText(SIDE_PAD + 24, 224 + (int)i * 24, COLOR_TEXT, lines[i].c_str());

    if (!app.homepage.empty())
        GfxTextTruncated(SIDE_PAD + 24, 520, SCR_W - SIDE_PAD * 2 - 48, COLOR_ACCENT, app.homepage.c_str());

    // Action button.
    int bx, by, bw, bh;
    DetailsButtonRect(&bx, &by, &bw, &bh);

    const char* label = "开始下载";
    u32 btnColor = COLOR_ACCENT;
    DownloadItem* dl = DownloadFindByApp(g.detailApp);
    if (dl && dl->state == DL_RUNNING)
    {
        label = "下载中 (按 A 取消)";
        btnColor = COLOR_WARN;
    }
    else if (app.installed)
    {
        label = "重新下载";
        btnColor = COLOR_PANEL_HI;
    }

    GfxRect(SIDE_PAD, by, 420, bh, btnColor);
    GfxText(SIDE_PAD + 20, by + 16, RGB(0xFF, 0xFF, 0xFF), label);

    GfxText(SIDE_PAD + 460, by + 16, COLOR_TEXT_DIM, "B 返回列表");

    // Install note.
    if (app.installed)
        GfxText(SIDE_PAD, 660, COLOR_OK, "该应用已安装，可在主菜单的 homebrew 菜单中运行");
    else
        GfxText(SIDE_PAD, 660, COLOR_TEXT_DIM, "下载完成后文件保存在 sdmc:/switch 目录，重启 homebrew 菜单即可看到");
}

// -----------------------------------------------------------------------------
// Download page
// -----------------------------------------------------------------------------
void DrawDownloadsPage()
{
    GfxRect(0, 0, SCR_W, HEADER_H, COLOR_PANEL);
    GfxTextScaled(SIDE_PAD, 16, 2, COLOR_TEXT, "下载管理");
    GfxRect(0, HEADER_H - 2, SCR_W, 2, COLOR_PANEL_HI);

    if (g.downloads.empty())
    {
        GfxText(SIDE_PAD, 200, COLOR_TEXT_DIM, "还没有下载任务，回到商店选择应用开始下载");
        return;
    }

    int y = 110;
    for (size_t i = 0; i < g.downloads.size() && i < 6; i++)
    {
        DownloadItem* it = g.downloads[i];
        GfxRect(SIDE_PAD, y, SCR_W - SIDE_PAD * 2, 80, COLOR_PANEL);

        std::string name = "任务";
        if (it->appIndex >= 0 && it->appIndex < (int)g.catalog.apps.size())
            name = g.catalog.apps[it->appIndex].name;

        GfxTextTruncated(SIDE_PAD + 16, y + 12, 520, COLOR_TEXT, name.c_str());

        u32 c = COLOR_TEXT_DIM;
        if (it->state == DL_RUNNING) c = COLOR_WARN;
        if (it->state == DL_DONE) c = COLOR_OK;
        if (it->state == DL_FAILED) c = COLOR_ERR;
        GfxText(SIDE_PAD + 16, y + 40, c, it->message);

        // Progress bar.
        int barX = SIDE_PAD + 560;
        int barW = SCR_W - SIDE_PAD * 2 - 600;
        int pct = 0;
        if (it->total > 0)
            pct = (int)(it->receivedAtomic.load() * 100 / it->total);
        if (pct < 0) pct = 0;
        if (pct > 100) pct = 100;

        GfxRect(barX, y + 24, barW, 10, COLOR_PANEL_HI);
        GfxRect(barX, y + 24, barW * pct / 100, 10, it->state == DL_FAILED ? COLOR_ERR : COLOR_ACCENT);

        char buf[96];
        snprintf(buf, sizeof(buf), "%d%%  %s / %s", pct, FormatSize(it->receivedAtomic.load()).c_str(),
                 it->total > 0 ? FormatSize(it->total).c_str() : "?");
        GfxText(barX, y + 44, COLOR_TEXT_DIM, buf);

        y += 90;
    }

    GfxText(SIDE_PAD, FOOTER_Y - 40, COLOR_TEXT_DIM, "按 Y 清除已结束的任务");
}

// -----------------------------------------------------------------------------
// Settings page
// -----------------------------------------------------------------------------
void DrawSettingsPage()
{
    GfxRect(0, 0, SCR_W, HEADER_H, COLOR_PANEL);
    GfxTextScaled(SIDE_PAD, 16, 2, COLOR_TEXT, "设置");
    GfxRect(0, HEADER_H - 2, SCR_W, 2, COLOR_PANEL_HI);

    int y = 110;
    const int lineH = 96;

    const char* rows[] = {
        "商店源地址",
        "排序方式",
        "重新扫描已安装",
        "清除下载记录",
    };
    const int rowCount = 4;

    for (int i = 0; i < rowCount; i++)
    {
        bool sel = (i == g.settingsSel);
        GfxRect(SIDE_PAD, y, SCR_W - SIDE_PAD * 2, lineH - 12, sel ? COLOR_PANEL_HI : COLOR_PANEL);
        if (sel)
            GfxRect(SIDE_PAD, y, 4, lineH - 12, COLOR_ACCENT);

        GfxText(SIDE_PAD + 20, y + 16, sel ? COLOR_TEXT : COLOR_TEXT_DIM, rows[i]);

        if (i == 0)
        {
            std::vector<std::string> lines;
            GfxWrapText(g.catalogUrl.c_str(), SCR_W - SIDE_PAD * 2 - 60, &lines);
            for (size_t k = 0; k < lines.size() && k < 2; k++)
                GfxText(SIDE_PAD + 20, y + 42 + (int)k * 20, COLOR_ACCENT, lines[k].c_str());
        }
        else if (i == 1)
        {
            const char* sort = "按名称";
            if (g.sortMode == "size") sort = "按大小";
            if (g.sortMode == "category") sort = "按分类";
            GfxText(SIDE_PAD + 20, y + 46, COLOR_ACCENT, sort);
        }
        else if (i == 2)
        {
            GfxText(SIDE_PAD + 20, y + 46, COLOR_TEXT_DIM, "重新读取 sdmc:/switch 下的 homebrew");
        }
        else
        {
            GfxText(SIDE_PAD + 20, y + 46, COLOR_TEXT_DIM, "移除已完成或失败的下载任务");
        }

        y += lineH;
    }

    GfxText(SIDE_PAD, 560, COLOR_TEXT_DIM, "配置文件: sdmc:/switch/switchshop/config.json");
    GfxText(SIDE_PAD, 586, COLOR_TEXT_DIM, "直接编辑该文件可以更换商店源，保存后重启商店生效");

    char ver[128];
    snprintf(ver, sizeof(ver), "%s v%s  基于 libnx + libcurl", SHOP_NAME, SHOP_VERSION);
    GfxText(SIDE_PAD, 640, COLOR_TEXT_DIM, ver);
}

// -----------------------------------------------------------------------------
// Toast
// -----------------------------------------------------------------------------
void DrawToast()
{
    if (s_toast.empty() || NowTick() > s_toastUntil)
        return;

    int w = GfxTextWidth(s_toast.c_str()) + 48;
    int x = (SCR_W - w) / 2;
    int y = FOOTER_Y - 76;
    GfxRect(x, y, w, 44, RGB(0x25, 0x2C, 0x38));
    GfxFrame(x, y, w, 44, COLOR_ACCENT);
    GfxText(x + 24, y + 14, COLOR_TEXT, s_toast.c_str());
}

} // namespace

// -----------------------------------------------------------------------------
// Public helpers used by main.cpp
// -----------------------------------------------------------------------------
const char* CategoryName(int index)
{
    if (index < 0 || index >= kCategoryCount)
        return "";
    return kCategories[index].name;
}

int CategoryCount()
{
    return kCategoryCount;
}

int UiVisibleCount()
{
    EnsureVisible();
    return (int)s_visible.size();
}

int UiVisibleAppIndex(int visiblePos)
{
    EnsureVisible();
    if (visiblePos < 0 || visiblePos >= (int)s_visible.size())
        return -1;
    return s_visible[visiblePos];
}

void UiToast(const char* text)
{
    s_toast = text ? text : "";
    s_toastUntil = NowTick() + armGetSystemTickFreq() * 2;
}

void UiRender()
{
    EnsureVisible();

    GfxBeginFrame();
    GfxClear(COLOR_BG);

    switch (g.page)
    {
        case PAGE_LIST:
            DrawHeader();
            DrawTabs();
            DrawListPage();
            if (g.demoMode)
                DrawFooter("演示模式：编辑 config.json 配置你自己的商店源");
            else
                DrawFooter("B 退出  - 下载列表");
            break;

        case PAGE_DETAIL:
            DrawDetailPage();
            break;

        case PAGE_DOWNLOADS:
            DrawDownloadsPage();
            DrawFooter("B 返回");
            break;

        case PAGE_SETTINGS:
            DrawSettingsPage();
            DrawFooter("A 修改  B 返回");
            break;

        default:
            break;
    }

    DrawToast();
    GfxEndFrame();
}

// -----------------------------------------------------------------------------
// Input
// -----------------------------------------------------------------------------
namespace
{

void MoveSelection(int delta)
{
    int n = (int)s_visible.size();
    if (n <= 0)
        return;
    g.selected += delta;
    if (g.selected < 0)
        g.selected = 0;
    if (g.selected >= n)
        g.selected = n - 1;
}

void CycleCategory(int delta)
{
    g.categoryFilter += delta;
    if (g.categoryFilter < 0)
        g.categoryFilter = kCategoryCount - 1;
    if (g.categoryFilter >= kCategoryCount)
        g.categoryFilter = 0;
    g.selected = 0;
    g.scroll = 0;
}

void StartSelectedDownload()
{
    int appIndex = UiVisibleAppIndex(g.selected);
    if (appIndex < 0)
        return;

    DownloadItem* dl = DownloadFindByApp(appIndex);
    if (dl && dl->state == DL_RUNNING)
    {
        DownloadCancel(dl);
        UiToast("已取消下载");
        return;
    }

    std::string err;
    if (DownloadStart(appIndex, &err))
        UiToast("已加入下载队列");
    else
        UiToast(err.c_str());
}

void OpenDetail()
{
    int appIndex = UiVisibleAppIndex(g.selected);
    if (appIndex < 0)
        return;
    g.detailApp = appIndex;
    g.page = PAGE_DETAIL;
}

void RefreshCatalogue()
{
    g.catalogLoading = true;
    UiToast("正在刷新商店索引");
}

void SettingsActivate()
{
    switch (g.settingsSel)
    {
        case 0:
            UiToast("请编辑 config.json 修改商店源");
            break;
        case 1:
            if (g.sortMode == "name")
                g.sortMode = "size";
            else if (g.sortMode == "size")
                g.sortMode = "category";
            else
                g.sortMode = "name";
            ConfigSave();
            s_visibleSignature = -1;
            UiToast("排序方式已更新");
            break;
        case 2:
            ScanInstalledOnce();
            RefreshInstalledFlags();
            UiToast("已重新扫描 SD 卡");
            break;
        case 3:
            DownloadsResetFinished();
            UiToast("已清除结束的任务");
            break;
        default:
            break;
    }
}

// Touch helpers -------------------------------------------------------------
int HitTestTabs(int x, int y)
{
    if (y < TABS_Y || y > TABS_Y + TABS_H)
        return -1;
    int cx = SIDE_PAD;
    for (int i = 0; i < kCategoryCount; i++)
    {
        int w = GfxTextWidth(kCategories[i].name) + 28;
        if (x >= cx && x <= cx + w)
            return i;
        cx += w + 8;
    }
    return -1;
}

int HitTestRow(int x, int y)
{
    if (y < LIST_TOP)
        return -1;
    for (int r = 0; r < LIST_ROWS; r++)
    {
        int rowY = LIST_TOP + r * (ROW_H + ROW_GAP);
        if (y >= rowY && y <= rowY + ROW_H)
        {
            int pos = g.scroll + r;
            if (pos < (int)s_visible.size())
                return pos;
        }
    }
    return -1;
}

} // namespace

void UiHandleInput(u64 kDown, const TouchHit* touch)
{
    // Page independent keys.
    if (kDown & HidNpadButton_Plus)
    {
        g.page = (g.page == PAGE_SETTINGS) ? PAGE_LIST : PAGE_SETTINGS;
        g.settingsSel = 0;
        return;
    }
    if (kDown & HidNpadButton_Minus)
    {
        g.page = (g.page == PAGE_DOWNLOADS) ? PAGE_LIST : PAGE_DOWNLOADS;
        return;
    }
    if (kDown & HidNpadButton_Y)
    {
        if (g.page == PAGE_DOWNLOADS)
        {
            DownloadsResetFinished();
            UiToast("已清除结束的任务");
        }
        else
        {
            RefreshCatalogue();
        }
        return;
    }

    switch (g.page)
    {
        case PAGE_LIST:
        {
            if (kDown & HidNpadButton_Up)
                MoveSelection(-1);
            if (kDown & HidNpadButton_Down)
                MoveSelection(1);
            if (kDown & HidNpadButton_Left)
                CycleCategory(-1);
            if (kDown & HidNpadButton_Right)
                CycleCategory(1);
            if (kDown & HidNpadButton_L)
                CycleCategory(-1);
            if (kDown & HidNpadButton_R)
                CycleCategory(1);
            // Fast paging for the long catalogue.
            if (kDown & HidNpadButton_ZL)
                MoveSelection(-6);
            if (kDown & HidNpadButton_ZR)
                MoveSelection(6);
            if (kDown & HidNpadButton_A)
                OpenDetail();
            if (kDown & HidNpadButton_X)
                StartSelectedDownload();

            if (touch && touch->pressed)
            {
                int footer = HitTestFooter(touch->x, touch->y);
                if (footer == 1)
                {
                    RefreshCatalogue();
                    return;
                }
                if (footer == 2)
                {
                    g.page = PAGE_SETTINGS;
                    g.settingsSel = 0;
                    return;
                }

                int tab = HitTestTabs(touch->x, touch->y);
                if (tab >= 0)
                {
                    g.categoryFilter = tab;
                    g.selected = 0;
                    g.scroll = 0;
                    s_visibleSignature = -1;
                    return;
                }

                // A single tap on a row selects it and opens the detail page.
                int row = HitTestRow(touch->x, touch->y);
                if (row >= 0)
                {
                    g.selected = row;
                    OpenDetail();
                    return;
                }
            }
            break;
        }

        case PAGE_DETAIL:
        {
            int bx, by, bw, bh;
            DetailsButtonRect(&bx, &by, &bw, &bh);
            bool pressButton = (kDown & HidNpadButton_A) != 0;
            if (touch && touch->pressed && touch->x >= bx && touch->x <= bx + 420 && touch->y >= by &&
                touch->y <= by + bh)
                pressButton = true;

            if (pressButton)
            {
                DownloadItem* dl = DownloadFindByApp(g.detailApp);
                if (dl && dl->state == DL_RUNNING)
                {
                    DownloadCancel(dl);
                    UiToast("已取消下载");
                }
                else
                {
                    std::string err;
                    if (DownloadStart(g.detailApp, &err))
                        UiToast("已加入下载队列");
                    else
                        UiToast(err.c_str());
                }
            }
            if (kDown & HidNpadButton_B)
                g.page = PAGE_LIST;
            break;
        }

        case PAGE_DOWNLOADS:
        {
            if (kDown & HidNpadButton_B)
                g.page = PAGE_LIST;
            break;
        }

        case PAGE_SETTINGS:
        {
            if (kDown & HidNpadButton_Up)
                g.settingsSel = (g.settingsSel + 3) % 4;
            if (kDown & HidNpadButton_Down)
                g.settingsSel = (g.settingsSel + 1) % 4;
            if (kDown & HidNpadButton_A)
                SettingsActivate();
            if (kDown & HidNpadButton_B)
                g.page = PAGE_LIST;
            break;
        }

        default:
            break;
    }
}

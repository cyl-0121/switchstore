// =============================================================================
//  shop.hpp  --  SwitchShop shared types and globals
//
//  A homebrew app store client for the Nintendo Switch.  The whole UI is drawn
//  with a software framebuffer, so the only runtime dependencies are libnx and
//  libcurl (from the devkitPro switch-curl package).
// =============================================================================
#pragma once

#include <switch.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#define SHOP_VERSION   "1.0.0"
#define SHOP_NAME      "SwitchShop"

// Mount points used by the store.
#define DS_SHOOT_ROOT  "sdmc:/switch/switchshop"
#define DS_CONFIG      "sdmc:/switch/switchshop/config.json"
#define DS_CACHE_DIR   "sdmc:/switch/switchshop/cache"
#define DS_NRO_ROOT    "sdmc:/switch"

// Default catalogue endpoint.  The user can override it in the settings page;
// the value is persisted in config.json.
// Served through jsDelivr from the project repository (public), which is far
// more reliable on console Wi-Fi than raw.githubusercontent.com.
#define DEFAULT_CATALOG_URL "https://cdn.jsdelivr.net/gh/cyl-0121/switchstore@main/server/data/catalog.json"

// -----------------------------------------------------------------------------
// Catalogue model
// -----------------------------------------------------------------------------
struct AppEntry
{
    std::string id;
    std::string name;
    std::string author;
    std::string version;
    std::string category;   // game | tool | emulator | system | theme | other
    std::string desc;
    std::string url;        // direct download of the .nro
    std::string filename;   // file name inside sdmc:/switch/<id>/
    std::string homepage;
    int64_t     size;       // bytes, 0 when unknown
    bool        installed;
};

struct Catalog
{
    std::string           title;
    std::string           updated;
    std::vector<AppEntry> apps;
    bool                  loaded;
    std::string           error;

    Catalog() : loaded(false) {}
};

// -----------------------------------------------------------------------------
// Download model
// -----------------------------------------------------------------------------
enum DlState
{
    DL_IDLE = 0,
    DL_RUNNING,
    DL_DONE,
    DL_FAILED,
    DL_CANCELLED
};

struct DownloadItem
{
    int             appIndex;
    DlState         state;
    int64_t         received;
    int64_t         total;
    char            message[128];
    std::string     path;
    std::atomic<bool> abort;
    std::atomic<int64_t> receivedAtomic;

    DownloadItem() : appIndex(-1), state(DL_IDLE), received(0), total(0), abort(false), receivedAtomic(0)
    {
        message[0] = 0;
    }
};

// -----------------------------------------------------------------------------
// Application wide state
// -----------------------------------------------------------------------------
struct ShopState
{
    Catalog      catalog;
    bool         catalogLoading;
    std::string  catalogStatus;   // last status / error text shown in the UI

    std::string  catalogUrl;
    std::string  sortMode;        // name | size | category

    std::vector<DownloadItem*> downloads;
    std::mutex   downloadsMutex;

    int          page;            // see PageId
    int          selected;        // index inside the filtered list
    int          scroll;          // first visible row
    int          categoryFilter;  // index into the category table, 0 = all
    int          settingsSel;
    int          detailApp;       // app index shown on the detail page
    bool         networkReady;
    s64          freeSpace;
    int          frame;
    bool         demoMode;          // showing the built-in demo catalogue
    std::atomic<bool> installedDirty;

    ShopState() : catalogLoading(false), sortMode("name"), page(0), selected(0), scroll(0),
                  categoryFilter(0), settingsSel(0), detailApp(0), networkReady(false),
                  freeSpace(0), frame(0), demoMode(false), installedDirty(false) {}
};

enum PageId
{
    PAGE_LIST = 0,
    PAGE_DETAIL,
    PAGE_DOWNLOADS,
    PAGE_SETTINGS
};

// The one and only global instance.
extern ShopState g;

// -----------------------------------------------------------------------------
// json.cpp  --  minimal DOM parser (no exceptions, no external deps)
// -----------------------------------------------------------------------------
struct JsonValue;

struct JsonMember
{
    std::string key;
    JsonValue*  value;
};

struct JsonValue
{
    enum Kind { NUL, BOOL, NUMBER, STRING, ARRAY, OBJECT };

    Kind                      kind;
    bool                      b;
    double                    num;
    int64_t                   i64;
    bool                      isInt;
    std::string               str;
    std::vector<JsonValue*>   arr;
    std::vector<JsonMember>   obj;

    JsonValue() : kind(NUL), b(false), num(0.0), i64(0), isInt(false) {}
    ~JsonValue();

    const JsonValue* get(const char* key) const;
    // Convenience accessors, all null safe.
    std::string       getString(const char* key, const char* def = "") const;
    int64_t           getInt(const char* key, int64_t def = 0) const;
    bool              getBool(const char* key, bool def = false) const;
};

// Parses `text` into a DOM.  Returns NULL on failure and fills `err`.
JsonValue* JsonParse(const std::string& text, std::string* err);
void       JsonFree(JsonValue* v);

// -----------------------------------------------------------------------------
// net.cpp  --  libcurl wrappers
// -----------------------------------------------------------------------------
// Downloads `url` into memory.  Returns true on success.  `body` receives the
// payload (only when success).  `cancel` may be NULL.
bool NetFetchToMemory(const std::string& url, std::string* body, std::string* err,
                      std::atomic<bool>* cancel, std::string* contentType);

// Downloads `url` to the file at `dstPath`, reporting progress through the
// atomics supplied.  Returns true on success.  Existing files are truncated.
bool NetDownloadToFile(const std::string& url, const std::string& dstPath,
                       std::atomic<bool>* abort,
                       std::atomic<int64_t>* received, std::atomic<int64_t>* total,
                       std::string* err);

bool NetGlobalInit();
void NetGlobalExit();

// -----------------------------------------------------------------------------
// shop.cpp  --  catalogue, storage, configuration
// -----------------------------------------------------------------------------
void        ShopInit();
void        ShopExit();

// Loads config.json (creating it with defaults when missing).
void        ConfigLoad();
bool        ConfigSave();
void        ConfigSetCatalogUrl(const std::string& url);

// Starts the background catalogue download.  Safe to call from the UI thread.
void        CatalogReloadAsync();
bool        CatalogReloadSync();          // blocking, used by the worker thread

// Returns true when the app looks installed on the SD card.
bool        IsAppInstalled(const AppEntry& app);
void        RefreshInstalledFlags();
void        ScanInstalledOnce();

// Directory helpers.
bool        EnsureDir(const char* path);
std::string PathJoin(const std::string& a, const std::string& b);
std::string SanitizeFilePart(const std::string& s);
std::string FormatSize(int64_t bytes);

// Download queue.
DownloadItem* DownloadFindByApp(int appIndex);
bool          DownloadStart(int appIndex, std::string* err);
void          DownloadCancel(DownloadItem* item);
void          DownloadsResetFinished();
int           DownloadActiveCount();

// -----------------------------------------------------------------------------
// gfx.cpp  --  software renderer + bitmap font
// -----------------------------------------------------------------------------
bool  GfxInit();
void  GfxExit();
void  GfxBeginFrame();
void  GfxEndFrame();

// 24 bit RGB colour helpers.
static inline u32 RGB(u32 r, u32 g, u32 b) { return 0xFF000000u | (b << 16) | (g << 8) | r; }

extern u32 COLOR_BG;
extern u32 COLOR_PANEL;
extern u32 COLOR_PANEL_HI;
extern u32 COLOR_TEXT;
extern u32 COLOR_TEXT_DIM;
extern u32 COLOR_ACCENT;
extern u32 COLOR_ACCENT2;
extern u32 COLOR_OK;
extern u32 COLOR_WARN;
extern u32 COLOR_ERR;

void GfxClear(u32 color);
void GfxRect(int x, int y, int w, int h, u32 color);
void GfxFrame(int x, int y, int w, int h, u32 color);
void GfxRectAlpha(int x, int y, int w, int h, u32 color, int alpha);
void GfxCircle(int cx, int cy, int r, u32 color);

int  GfxTextWidth(const char* utf8);
void GfxText(int x, int y, u32 color, const char* utf8);
void GfxTextClipped(int x, int y, int maxW, u32 color, const char* utf8);
void GfxTextTruncated(int x, int y, int maxW, u32 color, const char* utf8);
// Draws text scaled by an integer factor (2 = double size).
void GfxTextScaled(int x, int y, int scale, u32 color, const char* utf8);

// Wraps UTF-8 text into lines no wider than maxW, returns the line count.
int  GfxWrapText(const char* utf8, int maxW, std::vector<std::string>* lines);

// -----------------------------------------------------------------------------
// ui.cpp  --  pages, input handling
// -----------------------------------------------------------------------------
void UiHandleInput(u64 kDown, const struct TouchHit* touch);
void UiRender();
void UiToast(const char* text);

struct TouchHit
{
    bool pressed;
    int  x;
    int  y;
};

// The filtered view currently on screen.
int  UiVisibleCount();
int  UiVisibleAppIndex(int visiblePos);
const char* CategoryName(int index);
int  CategoryCount();

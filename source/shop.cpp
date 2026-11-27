// =============================================================================
//  shop.cpp  --  catalogue loading, configuration, SD card scanning, downloads.
// =============================================================================
#include "shop.hpp"

#include <dirent.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <algorithm>

ShopState g;

namespace
{

std::vector<std::string> g_installedNro;   // lower case file names found on the SD card
bool                     g_installedScanned = false;

std::string ToLower(const std::string& s)
{
    std::string r = s;
    for (size_t i = 0; i < r.size(); i++)
    {
        char c = r[i];
        if (c >= 'A' && c <= 'Z')
            r[i] = (char)(c - 'A' + 'a');
    }
    return r;
}

bool EndsWithNoCase(const std::string& s, const char* suffix)
{
    std::string a = ToLower(s);
    std::string b = ToLower(std::string(suffix));
    if (b.size() > a.size())
        return false;
    return a.compare(a.size() - b.size(), b.size(), b) == 0;
}

} // namespace

// -----------------------------------------------------------------------------
// Path helpers
// -----------------------------------------------------------------------------
std::string PathJoin(const std::string& a, const std::string& b)
{
    if (a.empty())
        return b;
    if (b.empty())
        return a;
    if (a[a.size() - 1] == '/')
        return a + b;
    return a + "/" + b;
}

std::string SanitizeFilePart(const std::string& s)
{
    std::string r;
    for (size_t i = 0; i < s.size() && r.size() < 64; i++)
    {
        char c = s[i];
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')
            r.push_back(c);
        else if (c >= 'A' && c <= 'Z')
            r.push_back((char)(c - 'A' + 'a'));
        else if (c == ' ')
            r.push_back('_');
    }
    if (r.empty())
        r = "app";
    return r;
}

bool EnsureDir(const char* path)
{
    struct stat st;
    if (stat(path, &st) == 0)
        return S_ISDIR(st.st_mode);

    // Create parents recursively.
    std::string p(path);
    size_t pos = p.find(":/");
    size_t start = (pos == std::string::npos) ? 0 : pos + 2;
    for (size_t i = start + 1; i <= p.size(); i++)
    {
        if (i == p.size() || p[i] == '/')
        {
            std::string sub = p.substr(0, i);
            if (stat(sub.c_str(), &st) != 0)
            {
                if (mkdir(sub.c_str(), 0777) != 0)
                    return false;
            }
        }
    }
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

std::string FormatSize(int64_t bytes)
{
    char buf[64];
    if (bytes < 0)
        return "?";
    if (bytes < 1024)
    {
        snprintf(buf, sizeof(buf), "%lld B", (long long)bytes);
    }
    else if (bytes < 1024LL * 1024)
    {
        snprintf(buf, sizeof(buf), "%.1f KB", (double)bytes / 1024.0);
    }
    else if (bytes < 1024LL * 1024 * 1024)
    {
        snprintf(buf, sizeof(buf), "%.1f MB", (double)bytes / (1024.0 * 1024.0));
    }
    else
    {
        snprintf(buf, sizeof(buf), "%.2f GB", (double)bytes / (1024.0 * 1024.0 * 1024.0));
    }
    return std::string(buf);
}

// -----------------------------------------------------------------------------
// Configuration
// -----------------------------------------------------------------------------
namespace
{

bool ReadWholeFile(const char* path, std::string* out)
{
    FILE* fp = fopen(path, "rb");
    if (!fp)
        return false;
    char buf[4096];
    size_t n;
    out->clear();
    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0)
        out->append(buf, n);
    fclose(fp);
    return true;
}

bool WriteWholeFile(const char* path, const std::string& data)
{
    FILE* fp = fopen(path, "wb");
    if (!fp)
        return false;
    size_t n = fwrite(data.data(), 1, data.size(), fp);
    fflush(fp);
    fclose(fp);
    return n == data.size();
}

} // namespace

void ConfigLoad()
{
    g.catalogUrl = DEFAULT_CATALOG_URL;
    g.sortMode = "name";

    EnsureDir(DS_SHOOT_ROOT);

    std::string text;
    if (!ReadWholeFile(DS_CONFIG, &text))
    {
        ConfigSave();
        return;
    }

    std::string err;
    JsonValue* root = JsonParse(text, &err);
    if (!root)
    {
        g.catalogStatus = "配置文件解析失败，已重置";
        ConfigSave();
        return;
    }

    std::string url = root->getString("catalog_url", "");
    if (!url.empty())
        g.catalogUrl = url;

    std::string sort = root->getString("sort", "name");
    if (!sort.empty())
        g.sortMode = sort;

    JsonFree(root);
}

bool ConfigSave()
{
    EnsureDir(DS_SHOOT_ROOT);

    std::string s;
    s += "{\n";
    s += "  \"catalog_url\": \"";
    for (size_t i = 0; i < g.catalogUrl.size(); i++)
    {
        char c = g.catalogUrl[i];
        if (c == '"' || c == '\\')
            s.push_back('\\');
        s.push_back(c);
    }
    s += "\",\n";
    s += "  \"sort\": \"";
    s += g.sortMode;
    s += "\",\n";
    s += "  \"version\": 1\n";
    s += "}\n";

    return WriteWholeFile(DS_CONFIG, s);
}

void ConfigSetCatalogUrl(const std::string& url)
{
    g.catalogUrl = url;
    ConfigSave();
}

// -----------------------------------------------------------------------------
// SD card scanning for installed homebrew
// -----------------------------------------------------------------------------
void ScanInstalledOnce()
{
    g_installedNro.clear();

    struct ScanRoot
    {
        const char* path;
    } roots[1] = { { DS_NRO_ROOT } };

    for (int r = 0; r < 1; r++)
    {
        DIR* d = opendir(roots[r].path);
        if (!d)
            continue;

        struct dirent* ent;
        while ((ent = readdir(d)) != NULL)
        {
            if (ent->d_name[0] == '.')
                continue;

            std::string child = PathJoin(roots[r].path, ent->d_name);
            struct stat st;
            if (stat(child.c_str(), &st) != 0)
                continue;

            if (S_ISDIR(st.st_mode))
            {
                DIR* sub = opendir(child.c_str());
                if (!sub)
                    continue;
                struct dirent* e2;
                while ((e2 = readdir(sub)) != NULL)
                {
                    if (EndsWithNoCase(e2->d_name, ".nro"))
                        g_installedNro.push_back(ToLower(e2->d_name));
                }
                closedir(sub);
            }
            else if (EndsWithNoCase(ent->d_name, ".nro"))
            {
                g_installedNro.push_back(ToLower(ent->d_name));
            }
        }
        closedir(d);
    }

    g_installedScanned = true;
}

void RefreshInstalledFlags()
{
    if (!g_installedScanned)
        ScanInstalledOnce();

    for (size_t i = 0; i < g.catalog.apps.size(); i++)
    {
        AppEntry& app = g.catalog.apps[i];
        std::string fn = app.filename;
        if (fn.empty())
            fn = app.id + ".nro";
        std::string lower = ToLower(fn);
        app.installed = false;
        for (size_t k = 0; k < g_installedNro.size(); k++)
        {
            if (g_installedNro[k] == lower)
            {
                app.installed = true;
                break;
            }
        }
    }
}

bool IsAppInstalled(const AppEntry& app)
{
    return app.installed;
}

// -----------------------------------------------------------------------------
// Catalogue parsing
// -----------------------------------------------------------------------------
static std::string ResolveUrl(const std::string& base, const std::string& rel)
{
    if (rel.empty())
        return rel;
    if (rel.compare(0, 7, "http://") == 0 || rel.compare(0, 8, "https://") == 0)
        return rel;

    // Relative to the directory the catalogue itself was fetched from.
    std::string dir = base;
    size_t slash = dir.find_last_of('/');
    if (slash != std::string::npos)
        dir = dir.substr(0, slash + 1);
    else
        dir.clear();

    if (!rel.empty() && rel[0] == '/')
        return dir + rel.substr(1);
    return dir + rel;
}

static void ParseCatalogue(const std::string& body, const std::string& baseUrl, Catalog* out)
{
    std::string err;
    JsonValue* root = JsonParse(body, &err);
    if (!root)
    {
        out->error = "索引解析失败: " + err;
        out->loaded = false;
        return;
    }

    out->title = root->getString("shop", "SwitchShop 商店");
    out->updated = root->getString("updated", "");

    const JsonValue* apps = root->get("apps");
    if (!apps || apps->kind != JsonValue::ARRAY)
    {
        out->error = "索引缺少 apps 数组";
        out->loaded = false;
        JsonFree(root);
        return;
    }

    out->apps.clear();
    for (size_t i = 0; i < apps->arr.size(); i++)
    {
        const JsonValue* a = apps->arr[i];
        if (!a || a->kind != JsonValue::OBJECT)
            continue;

        AppEntry e;
        e.id = a->getString("id", "");
        e.name = a->getString("name", "");
        if (e.id.empty() || e.name.empty())
            continue;

        e.author = a->getString("author", "未知");
        e.version = a->getString("version", "1.0");
        e.category = a->getString("category", "other");
        e.desc = a->getString("desc", "");
        e.url = ResolveUrl(baseUrl, a->getString("url", ""));
        e.filename = a->getString("filename", "");
        e.homepage = a->getString("homepage", "");
        e.size = a->getInt("size", 0);
        e.installed = false;

        if (e.filename.empty())
            e.filename = e.id + ".nro";

        if (e.url.empty())
            continue;   // nothing to download, skip

        out->apps.push_back(e);
    }

    out->loaded = true;
    out->error.clear();
    JsonFree(root);
}

// -----------------------------------------------------------------------------
// Built-in demo catalogue
//
// Shown when the configured catalogue URL cannot be reached (which is the case
// on a fresh install, before the user edits config.json).  Every entry points at
// a real, legal, open source homebrew release so the store is immediately useful
// instead of showing an empty error page.
// -----------------------------------------------------------------------------
namespace
{

struct DemoAppDef
{
    const char* id;
    const char* name;
    const char* author;
    const char* ver;
    const char* cat;
    const char* desc;
    int64_t     size;
    const char* url;
    const char* fn;
};

const DemoAppDef kDemoApps[] = {
    { "ftpd", "ftpd", "mtheall", "3.2.1", "tool",
      "轻量 FTP 服务器。在电脑上用文件管理器直接访问 Switch 内存卡，传游戏和自制软件很方便。",
      1533963,
      "https://github.com/mtheall/ftpd/releases/download/v3.2.1/ftpd.nro", "ftpd.nro" },

    { "hbappstore", "HB App Store", "for the users", "2.3.2", "tool",
      "老牌自制软件商店，可以安装各种开源工具和游戏，与本商店互为补充。",
      11104808,
      "https://github.com/fortheusers/hb-appstore/releases/download/v2.3.2/appstore.nro", "appstore.nro" },

    { "nxdumptool", "nxdumptool", "DarkMatterCore", "1.1.15", "system",
      "备份工具。可以把卡带、补丁和已安装的游戏导出成文件，配合自家服务器做离线商店。",
      2818645,
      "https://github.com/DarkMatterCore/nxdumptool/releases/download/v1.1.15/nxdumptool.nro",
      "nxdumptool.nro" },

    { "moonlight", "Moonlight", "XITRIX", "1.5.0", "tool",
      "串流工具。把电脑上的游戏画面串流到 Switch 上玩，需要 NVIDIA 显卡。",
      17677907,
      "https://github.com/XITRIX/Moonlight-Switch/releases/download/v1.5.0/Moonlight-Switch.nro",
      "Moonlight-Switch.nro" },
};

void FillDemoCatalog(Catalog* out)
{
    out->title = "演示商店（未配置源）";
    out->updated = "";
    out->loaded = true;
    out->error.clear();
    out->apps.clear();

    const int n = (int)(sizeof(kDemoApps) / sizeof(kDemoApps[0]));
    for (int i = 0; i < n; i++)
    {
        AppEntry e;
        e.id = kDemoApps[i].id;
        e.name = kDemoApps[i].name;
        e.author = kDemoApps[i].author;
        e.version = kDemoApps[i].ver;
        e.category = kDemoApps[i].cat;
        e.desc = kDemoApps[i].desc;
        e.url = kDemoApps[i].url;
        e.filename = kDemoApps[i].fn;
        e.size = kDemoApps[i].size;
        e.installed = false;
        out->apps.push_back(e);
    }
}

} // namespace

bool CatalogReloadSync()
{
    std::string body;
    std::string err;

    std::string url = g.catalogUrl;
    g.catalogStatus = "正在连接商店...";

    if (!NetFetchToMemory(url, &body, &err, NULL, NULL))
    {
        g.catalogStatus = "获取商店索引失败: " + err;

        // First run (nothing configured yet): fall back to the demo catalogue so
        // the user can still browse and download something useful.
        if (g.catalog.apps.empty())
        {
            Catalog demo;
            FillDemoCatalog(&demo);
            g.catalog = demo;
            g.demoMode = true;
            RefreshInstalledFlags();
            g.catalogStatus = "未配置商店源，已载入内置演示";
        }
        else
        {
            g.catalog.error = g.catalogStatus;
        }
        return false;
    }

    Catalog fresh;
    ParseCatalogue(body, url, &fresh);
    if (!fresh.loaded)
    {
        g.catalogStatus = fresh.error;
        if (g.catalog.apps.empty())
        {
            Catalog demo;
            FillDemoCatalog(&demo);
            g.catalog = demo;
            g.demoMode = true;
            RefreshInstalledFlags();
            g.catalogStatus = "商店源格式错误，已载入内置演示";
        }
        else
        {
            g.catalog.error = g.catalogStatus;
        }
        return false;
    }

    g.catalog = fresh;
    g.demoMode = false;
    g.catalogStatus = "商店索引已更新";
    RefreshInstalledFlags();
    return true;
}

void CatalogReloadAsync()
{
    g.catalogLoading = true;
}

// -----------------------------------------------------------------------------
// Downloads
// -----------------------------------------------------------------------------
namespace
{

struct DlArg
{
    DownloadItem* item;
    int           appIndex;
};

void* DownloadThread(void* raw)
{
    DlArg* arg = (DlArg*)raw;
    DownloadItem* item = arg->item;
    int appIndex = arg->appIndex;
    delete arg;

    // Copy the entry so a catalogue refresh cannot pull it from under us.
    AppEntry app;
    if (appIndex >= 0 && appIndex < (int)g.catalog.apps.size())
        app = g.catalog.apps[appIndex];
    else
    {
        item->state = DL_FAILED;
        snprintf(item->message, sizeof(item->message), "%s", "应用不存在");
        return NULL;
    }

    std::string dir = PathJoin(DS_NRO_ROOT, SanitizeFilePart(app.id));
    EnsureDir(DS_CACHE_DIR);
    EnsureDir(dir.c_str());

    std::string finalPath = PathJoin(dir, app.filename);
    std::string partPath = finalPath + ".part";

    item->path = finalPath;
    item->total = app.size;
    item->state = DL_RUNNING;
    snprintf(item->message, sizeof(item->message), "%s", "下载中");

    std::string err;
    std::atomic<int64_t> totalProbe(0);
    bool ok = NetDownloadToFile(app.url, partPath, &item->abort,
                                &item->receivedAtomic, &totalProbe, &err);

    int64_t got = item->receivedAtomic.load();
    item->received = got;

    if (!ok)
    {
        remove(partPath.c_str());
        if (item->abort.load())
        {
            item->state = DL_CANCELLED;
            snprintf(item->message, sizeof(item->message), "%s", "已取消");
        }
        else
        {
            item->state = DL_FAILED;
            snprintf(item->message, sizeof(item->message), "%s",
                     err.empty() ? "下载失败" : err.c_str());
        }
        return NULL;
    }

    // Replace the previous copy, if any.
    remove(finalPath.c_str());
    if (rename(partPath.c_str(), finalPath.c_str()) != 0)
    {
        remove(partPath.c_str());
        item->state = DL_FAILED;
        snprintf(item->message, sizeof(item->message), "%s", "无法保存到 SD 卡");
        return NULL;
    }

    item->received = got;
    if (totalProbe.load() > 0)
        item->total = totalProbe.load();
    else if (item->total <= 0)
        item->total = got;
    item->state = DL_DONE;
    snprintf(item->message, sizeof(item->message), "%s", "下载完成");

    // The UI thread rescans the SD card on the next frame (installedDirty).
    g.installedDirty.store(true);
    return NULL;
}

} // namespace

DownloadItem* DownloadFindByApp(int appIndex)
{
    for (size_t i = 0; i < g.downloads.size(); i++)
    {
        if (g.downloads[i]->appIndex == appIndex)
            return g.downloads[i];
    }
    return NULL;
}

bool DownloadStart(int appIndex, std::string* err)
{
    if (appIndex < 0 || appIndex >= (int)g.catalog.apps.size())
    {
        if (err)
            *err = "应用不存在";
        return false;
    }

    DownloadItem* existing = DownloadFindByApp(appIndex);
    if (existing)
    {
        if (existing->state == DL_RUNNING)
        {
            if (err)
                *err = "已经在下载中";
            return false;
        }
        // Restart a finished/failed entry.
        for (size_t i = 0; i < g.downloads.size(); i++)
        {
            if (g.downloads[i] == existing)
            {
                g.downloads.erase(g.downloads.begin() + (long)i);
                break;
            }
        }
        delete existing;
    }

    DownloadItem* item = new DownloadItem();
    item->appIndex = appIndex;
    item->state = DL_IDLE;

    g.downloads.push_back(item);

    DlArg* arg = new DlArg();
    arg->item = item;
    arg->appIndex = appIndex;

    pthread_t th;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    int rc = pthread_create(&th, &attr, DownloadThread, arg);
    pthread_attr_destroy(&attr);

    if (rc != 0)
    {
        delete arg;
        g.downloads.pop_back();
        delete item;
        if (err)
            *err = "无法创建下载线程";
        return false;
    }
    return true;
}

void DownloadCancel(DownloadItem* item)
{
    if (!item)
        return;
    item->abort.store(true);
}

void DownloadsResetFinished()
{
    for (size_t i = 0; i < g.downloads.size();)
    {
        DownloadItem* it = g.downloads[i];
        if (it->state == DL_DONE || it->state == DL_FAILED || it->state == DL_CANCELLED)
        {
            g.downloads.erase(g.downloads.begin() + (long)i);
            delete it;
        }
        else
        {
            i++;
        }
    }
}

int DownloadActiveCount()
{
    int n = 0;
    for (size_t i = 0; i < g.downloads.size(); i++)
    {
        if (g.downloads[i]->state == DL_RUNNING)
            n++;
    }
    return n;
}

// -----------------------------------------------------------------------------
// Lifecycle
// -----------------------------------------------------------------------------
void ShopInit()
{
    EnsureDir(DS_SHOOT_ROOT);
    ConfigLoad();
    ScanInstalledOnce();
}

void ShopExit()
{
    for (size_t i = 0; i < g.downloads.size(); i++)
        delete g.downloads[i];
    g.downloads.clear();
}

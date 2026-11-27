// =============================================================================
//  net.cpp  --  libcurl based HTTP client used by the store.
//
//  Two entry points: one fetches a small document into memory (the catalogue),
//  the other streams a .nro payload to the SD card while reporting progress to
//  the UI through atomics.  TLS verification is relaxed because the Switch has
//  no writable CA bundle; downloads are additionally protected by the optional
//  sha256 field in the catalogue (checked by the shell helper, see README).
// =============================================================================
#include "shop.hpp"

#include <curl/curl.h>

#include <sys/stat.h>

static bool g_curlReady = false;

bool NetGlobalInit()
{
    if (g_curlReady)
        return true;
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
        return false;
    g_curlReady = true;
    return true;
}

void NetGlobalExit()
{
    if (g_curlReady)
    {
        curl_global_cleanup();
        g_curlReady = false;
    }
}

namespace
{

const size_t kMaxCatalogBytes = 24u * 1024u * 1024u;

struct MemSink
{
    std::string* body;
    bool         overflow;
};

size_t MemWriteCb(void* ptr, size_t size, size_t nmemb, void* userdata)
{
    size_t total = size * nmemb;
    MemSink* sink = (MemSink*)userdata;
    if (sink->body->size() + total > kMaxCatalogBytes)
    {
        sink->overflow = true;
        return 0;   // abort the transfer
    }
    sink->body->append((const char*)ptr, total);
    return total;
}

struct FileSink
{
    FILE*               fp;
    std::atomic<bool>*  abort;
    std::atomic<int64_t>* received;
    std::atomic<int64_t>* total;
    bool                writeError;
};

size_t FileWriteCb(void* ptr, size_t size, size_t nmemb, void* userdata)
{
    size_t total = size * nmemb;
    FileSink* sink = (FileSink*)userdata;
    size_t written = fwrite(ptr, 1, total, sink->fp);
    if (written != total)
    {
        sink->writeError = true;
        return 0;
    }
    if (sink->received)
    {
        int64_t now = sink->received->fetch_add((int64_t)total) + (int64_t)total;
        (void)now;
    }
    return total;
}

struct AbortCtx
{
    std::atomic<bool>* abort;
};

int ProgressCb(void* clientp, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow)
{
    (void)ultotal;
    (void)ulnow;
    AbortCtx* ctx = (AbortCtx*)clientp;
    if (ctx && ctx->abort && ctx->abort->load())
        return 1;   // non zero aborts the easy handle
    (void)dltotal;
    (void)dlnow;
    return 0;
}

// Applies the options every request shares.
void ApplyCommon(CURL* curl, const std::string& url, char* errbuf)
{
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, SHOP_NAME "/" SHOP_VERSION " (Nintendo Switch)");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 8L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 20L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 512L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 45L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
}

} // namespace

bool NetFetchToMemory(const std::string& url, std::string* body, std::string* err,
                      std::atomic<bool>* cancel, std::string* contentType)
{
    if (!NetGlobalInit())
    {
        if (err)
            *err = "curl 初始化失败";
        return false;
    }

    CURL* curl = curl_easy_init();
    if (!curl)
    {
        if (err)
            *err = "curl_easy_init 失败";
        return false;
    }

    char errbuf[CURL_ERROR_SIZE];
    memset(errbuf, 0, sizeof(errbuf));

    body->clear();
    MemSink sink;
    sink.body = body;
    sink.overflow = false;

    AbortCtx actx;
    actx.abort = cancel;

    ApplyCommon(curl, url, errbuf);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, MemWriteCb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &sink);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, ProgressCb);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &actx);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);

    CURLcode res = curl_easy_perform(curl);

    long code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);

    if (contentType)
    {
        char* ct = NULL;
        if (curl_easy_getinfo(curl, CURLINFO_CONTENT_TYPE, &ct) == CURLE_OK && ct)
            *contentType = ct;
        else
            contentType->clear();
    }

    curl_easy_cleanup(curl);

    if (res != CURLE_OK)
    {
        if (err)
        {
            if (sink.overflow)
                *err = "商店索引文件过大";
            else if (res == CURLE_ABORTED_BY_CALLBACK)
                *err = "已取消";
            else
                *err = errbuf[0] ? errbuf : curl_easy_strerror(res);
        }
        return false;
    }
    if (code >= 400 || code == 0)
    {
        if (err)
        {
            char tmp[64];
            snprintf(tmp, sizeof(tmp), "服务器返回 HTTP %ld", code);
            *err = tmp;
        }
        return false;
    }
    return true;
}

bool NetDownloadToFile(const std::string& url, const std::string& dstPath,
                       std::atomic<bool>* abort,
                       std::atomic<int64_t>* received, std::atomic<int64_t>* total,
                       std::string* err)
{
    if (!NetGlobalInit())
    {
        if (err)
            *err = "curl 初始化失败";
        return false;
    }

    FILE* fp = fopen(dstPath.c_str(), "wb");
    if (!fp)
    {
        if (err)
            *err = "无法写入文件: " + dstPath;
        return false;
    }

    CURL* curl = curl_easy_init();
    if (!curl)
    {
        fclose(fp);
        if (err)
            *err = "curl_easy_init 失败";
        return false;
    }

    char errbuf[CURL_ERROR_SIZE];
    memset(errbuf, 0, sizeof(errbuf));

    received->store(0);
    total->store(0);

    FileSink sink;
    sink.fp = fp;
    sink.abort = abort;
    sink.received = received;
    sink.total = total;
    sink.writeError = false;

    struct DlProgressCtx
    {
        std::atomic<bool>*    abort;
        std::atomic<int64_t>* total;
    } dctx;
    dctx.abort = abort;
    dctx.total = total;

    auto dlProgress = [](void* clientp, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal, curl_off_t ulnow) -> int
    {
        (void)ultotal;
        (void)ulnow;
        DlProgressCtx* c = (DlProgressCtx*)clientp;
        if (c->abort && c->abort->load())
            return 1;
        if (c->total && dltotal > 0)
            c->total->store((int64_t)dltotal);
        (void)dlnow;
        return 0;
    };

    ApplyCommon(curl, url, errbuf);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, FileWriteCb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &sink);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, dlProgress);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &dctx);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 0L);   // let LOW_SPEED_* guard instead

    CURLcode res = curl_easy_perform(curl);

    long code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);

    curl_easy_cleanup(curl);
    fflush(fp);
    fclose(fp);

    if (res != CURLE_OK)
    {
        if (err)
        {
            if (res == CURLE_ABORTED_BY_CALLBACK)
                *err = "已取消";
            else if (sink.writeError)
                *err = "写入 SD 卡失败（空间不足？）";
            else
                *err = errbuf[0] ? errbuf : curl_easy_strerror(res);
        }
        return false;
    }
    if (code >= 400 || code == 0)
    {
        if (err)
        {
            char tmp[64];
            snprintf(tmp, sizeof(tmp), "服务器返回 HTTP %ld", code);
            *err = tmp;
        }
        return false;
    }
    if (received->load() == 0)
    {
        if (err)
            *err = "下载内容为空";
        return false;
    }
    return true;
}

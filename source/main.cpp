// =============================================================================
//  main.cpp  --  SwitchShop entry point.
//
//  Boot sequence:
//    1. mount the SD card, bring up the socket stack, libcurl
//    2. load config.json, scan sdmc:/switch for already installed homebrew
//    3. create the framebuffer and run the UI loop
//
//  The catalogue fetch is performed synchronously, but only after a frame has
//  been presented, so the user always sees the "loading" screen instead of a
//  frozen black display.
// =============================================================================
#include "shop.hpp"

#include <sys/stat.h>

static PadState s_pad;

static void UpdateFreeSpace()
{
    FsFileSystem* fs = fsdevGetDeviceFileSystem("sdmc");
    if (!fs)
        return;
    s64 freeBytes = 0;
    if (R_SUCCEEDED(fsFsGetFreeSpace(fs, "/", &freeBytes)))
        g.freeSpace = freeBytes;
}

static bool ReadTouch(TouchHit* out)
{
    out->pressed = false;
    out->x = 0;
    out->y = 0;

    HidTouchScreenState ts;
    memset(&ts, 0, sizeof(ts));
    size_t n = hidGetTouchScreenStates(&ts, 1);
    if (n < 1 || ts.count < 1)
        return false;

    const HidTouchState* t = &ts.touches[0];
    if (!(t->attributes & HidTouchAttribute_Start))
        return false;

    out->pressed = true;
    out->x = (int)t->x;
    out->y = (int)t->y;
    return true;
}

int main(int argc, char* argv[])
{
    // ---- platform init -----------------------------------------------------
    Result rc = fsdevMountSdmc();
    bool sdOk = R_SUCCEEDED(rc);
    (void)sdOk;

    bool netOk = R_SUCCEEDED(socketInitializeDefault());
    g.networkReady = netOk;

    hidInitializeTouchScreen();

    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&s_pad);

    NetGlobalInit();
    ShopInit();
    UpdateFreeSpace();

    if (!GfxInit())
    {
        // Without a framebuffer there is nothing sensible to show; fall back to
        // the text console so the failure is at least visible.
        consoleInit(NULL);
        printf("SwitchShop: framebuffer initialisation failed.\n");
        consoleUpdate(NULL);
        svcSleepThread(3000000000ULL);
        consoleExit(NULL);
        return 1;
    }

    g.catalogLoading = true;

    // ---- main loop ---------------------------------------------------------
    u64 frameCounter = 0;

    while (appletMainLoop())
    {
        padUpdate(&s_pad);
        u64 kDown = padGetButtonsDown(&s_pad);

        TouchHit touch;
        ReadTouch(&touch);

        if (g.catalogLoading)
        {
            // Present the current frame first, then block on the network.
            UiRender();
            g.catalogLoading = false;
            CatalogReloadSync();
            g.selected = 0;
            g.scroll = 0;
            continue;
        }

        // A finished download asks for an SD card rescan (done on the UI thread
        // so the worker never touches catalogue state concurrently).
        if (g.installedDirty.exchange(false))
        {
            ScanInstalledOnce();
            RefreshInstalledFlags();
        }

        // B on the catalogue page exits back to hbmenu; sub pages handle B
        // themselves inside UiHandleInput.
        if (g.page == PAGE_LIST && (kDown & HidNpadButton_B))
            break;

        UiHandleInput(kDown, &touch);
        UiRender();

        frameCounter++;
        if ((frameCounter % 120) == 0)
            UpdateFreeSpace();
    }

    // ---- shutdown ----------------------------------------------------------
    if (envHasNextLoad())
    {
        const char* next = (argc > 0 && argv && argv[0]) ? argv[0] : "/switch/switchshop/switchshop.nro";
        envSetNextLoad(next, NULL);
    }

    GfxExit();
    ShopExit();
    NetGlobalExit();
    if (netOk)
        socketExit();
    fsdevUnmountAll();
    return 0;
}

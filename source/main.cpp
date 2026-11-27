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

// Analog stick threshold.  The stick reports -32768..32767 with a deadzone
// applied by the system already; 11000 is roughly 33 % which feels right for
// menu navigation without accidentally scrolling.
#define STICK_THRESHOLD 11000
#define STICK_REPEAT_DELAY 9

static u64 StickToButtons()
{
    static int cooldown = 0;
    if (cooldown > 0)
    {
        cooldown--;
        return 0;
    }

    HidAnalogStickState st = padGetStickPos(&s_pad, 0);

    u64 btn = 0;
    if (st.y > STICK_THRESHOLD)
        btn = HidNpadButton_Up;
    else if (st.y < -STICK_THRESHOLD)
        btn = HidNpadButton_Down;
    else if (st.x > STICK_THRESHOLD)
        btn = HidNpadButton_Right;
    else if (st.x < -STICK_THRESHOLD)
        btn = HidNpadButton_Left;

    if (btn)
        cooldown = STICK_REPEAT_DELAY;

    return btn;
}

// Holding a d-pad direction should keep scrolling the list.
static u64 HoldToButtons(u64 kDown, u64 kHeld)
{
    static u64 repeatFor = 0;
    static int delay = 0;

    u64 nav = kDown & (HidNpadButton_Up | HidNpadButton_Down | HidNpadButton_Left | HidNpadButton_Right);
    if (nav)
    {
        repeatFor = nav;
        delay = 16;
        return 0;
    }

    if (repeatFor == 0)
        return 0;

    if (!(kHeld & repeatFor))
    {
        repeatFor = 0;
        return 0;
    }

    if (delay > 0)
    {
        delay--;
        if (delay == 0)
            return repeatFor;
        return 0;
    }

    delay = 4;
    return repeatFor;
}

static void UpdateFreeSpace()
{
    FsFileSystem* fs = fsdevGetDeviceFileSystem("sdmc");
    if (!fs)
        return;
    s64 freeBytes = 0;
    if (R_SUCCEEDED(fsFsGetFreeSpace(fs, "/", &freeBytes)))
        g.freeSpace = freeBytes;
}

static void ReadTouch(TouchHit* out)
{
    out->pressed = false;
    out->x = 0;
    out->y = 0;

    HidTouchScreenState ts;
    memset(&ts, 0, sizeof(ts));
    size_t n = hidGetTouchScreenStates(&ts, 1);
    if (n < 1 || ts.count < 1)
        return;

    const HidTouchState* t = &ts.touches[0];
    if (!(t->attributes & HidTouchAttribute_Start))
        return;

    out->pressed = true;
    out->x = (int)t->x;
    out->y = (int)t->y;
}

int main(int argc, char* argv[])
{
    (void)argv;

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
        u64 kHeld = padGetButtons(&s_pad);

        // Analog stick and held d-pad both feed synthetic "pressed" events so
        // the rest of the UI only ever deals with kDown.
        kDown |= StickToButtons();
        kDown |= HoldToButtons(kDown, kHeld);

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
        // themselves inside UiHandleInput.  (+) is kept as a hard escape hatch
        // in case the applet refuses to return to hbmenu.
        if (g.page == PAGE_LIST && (kDown & HidNpadButton_B))
            break;

        UiHandleInput(kDown, &touch);
        UiRender();

        frameCounter++;
        if ((frameCounter % 120) == 0)
            UpdateFreeSpace();
    }

    // ---- shutdown ----------------------------------------------------------
    // Stop any in-flight download so the worker thread is not writing to the SD
    // card while the process is torn down.
    for (size_t i = 0; i < g.downloads.size(); i++)
    {
        if (g.downloads[i])
            g.downloads[i]->abort.store(true);
    }

    // Give the worker threads a moment to notice the abort flag.
    svcSleepThread(300000000ULL);

    // Keep the shutdown path minimal: closing the framebuffer is all that is
    // really required, the rest is reclaimed when the process exits.  Doing
    // curl/socket/fs teardown here has been observed to hang on some setups,
    // which made the B button look like it did nothing.
    GfxExit();

    return 0;
}

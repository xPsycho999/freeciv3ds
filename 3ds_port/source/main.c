#include <sys/stat.h>
#include <malloc.h>
#include <3ds.h>
#include <citro2d.h>

#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "guest.h"
#include "multiplayer.h"
#include "game_loop.h"
#include "engine_times.h"
#include "fc3ds_server.h"
#include "menu_scene.h"
#include "options.h"
#include "perf_log.h"
#include "render.h"
#include "render_iso.h"
#include "save_job.h"
#include "save_list.h"
#include "ui_anim.h"
#include "ui_hotseat.h"
#include "view.h"
#include "audio.h"
#include "ui.h"


// Screen dimensions
#define SCREEN_WIDTH_TOP  400
#define SCREEN_HEIGHT_TOP 240
#define SCREEN_WIDTH_BOT  320
#define SCREEN_HEIGHT_BOT 240

void __real_exit(int status);

// Override exit to prevent libctru exit handlers from crashing the main thread
// and to ensure logs are fully flushed to the SD card.
void __wrap_exit(int status) {
    // During app shutdown, the Freeciv server thread runs server_quit() which
    // ends in exit(). Turn that into a clean end of *just that thread* so the
    // main thread can then tear libctru down without a racing thread.
    if (fc3ds_server_is_quitting()) {
        threadExit(0); // never returns
    }

    if (status == 0) {
        __real_exit(status);
    }

    void *caller = __builtin_return_address(0);
    printf("FATAL EXIT: %d from %p\n", status, caller);
    fflush(stdout);
    fflush(stderr);
    
    // Close files to ensure FAT tables are updated
    fclose(stdout);
    fclose(stderr);
    
    // Halt the thread infinitely so the main thread keeps rendering
    // and libctru doesn't unmap shared memory
    while (1) {
        svcSleepThread(1000000000);
    }
}

void __wrap_abort(void) {
    void *caller = __builtin_return_address(0);
    printf("FATAL ABORT from %p\n", caller);
    fflush(stdout);
    fflush(stderr);
    fclose(stdout);
    fclose(stderr);
    while (1) {
        svcSleepThread(1000000000);
    }
}

#define UI_START { .mode = UI_MAP, .sel_x = -1, .sel_y = -1, .unit_id = -1 }
UiState ui = UI_START;
static bool s_fanfare_played = false;
static bool s_was_busy = false;
static uint32_t s_busy_start = 0;
static int s_logged_turn = 0; // 0: no game yet

// C2D_SceneSize() wants the framebuffer's own portrait size (240 wide) plus
// tilt=true. The landscape size gives a wrongly scaled picture on hardware.
static void begin_screen(C3D_RenderTarget *target, u32 gsp_height, u32 color)
{
    C2D_TargetClear(target, color);
    C2D_SceneBegin(target);
    C2D_SceneSize(GSP_SCREEN_WIDTH, gsp_height, true);
}

static void draw_menu(C3D_RenderTarget *top, C3D_RenderTarget *bottom, AudioStatus audio)
{
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
    begin_screen(top, GSP_SCREEN_HEIGHT_TOP, C2D_Color32(0x14, 0x1C, 0x28, 0xFF));
    menu_draw_top(audio);
    begin_screen(bottom, GSP_SCREEN_HEIGHT_BOTTOM, C2D_Color32(0x10, 0x10, 0x10, 0xFF));
    menu_draw_bottom();
    C3D_FrameEnd(0);
}

static void draw_game(C3D_RenderTarget *top, C3D_RenderTarget *bottom, bool busy)
{
    // The same while the server is busy: these show through at unknown tiles
    // and behind the text, so other colours would flash on every turn.
    const u32 top_bg = C2D_Color32(0x18, 0x24, 0x38, 0xFF);
    const u32 bottom_bg = C2D_Color32(0x10, 0x10, 0x10, 0xFF);
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
    if (busy && ui.mode == UI_MAP) {
        // Keep the last map frame (or the menu landscape before the first turn)
        // on screen without reading game state, overlaid with a calm status strip.
        bool starting = !fc3ds_server_is_ready();
        ProcessingReason reason = starting ? (fc3ds_server_is_saved_game() ? PROC_OPENING : PROC_LOADING)
                                  : ui.saving ? PROC_SAVING
                                              : PROC_TURN;
        begin_screen(top, GSP_SCREEN_HEIGHT_TOP, top_bg);
        if (starting) {
            menu_scene_draw_top(g_options.anim_on);
        } else {
            map_draw_top_cached();
        }
        render_busy_strip(SCREEN_WIDTH_TOP, SCREEN_HEIGHT_TOP, reason, s_busy_start, g_options.anim_on);
        begin_screen(bottom, GSP_SCREEN_HEIGHT_BOTTOM, bottom_bg);
        if (starting) {
            menu_scene_draw_bottom(g_options.anim_on);
        } else {
            map_draw_bottom_cached();
        }
        render_busy_strip(SCREEN_WIDTH_BOT, SCREEN_HEIGHT_BOT, reason, s_busy_start, g_options.anim_on);
    } else {
        bool map = ui.mode == UI_MAP;
        begin_screen(top, GSP_SCREEN_HEIGHT_TOP, top_bg);
        if (map) map_draw_top(); else panel_draw_top();
        if (busy) render_busy_indicator(SCREEN_WIDTH_TOP);
        begin_screen(bottom, GSP_SCREEN_HEIGHT_BOTTOM, bottom_bg);
        if (map) map_draw_bottom(); else panel_draw_bottom();
        if (busy) render_busy_indicator(SCREEN_WIDTH_BOT);
    }
    C3D_FrameEnd(0);
}

// The engine has finished what it did. For perf.log.
static void log_step(void)
{
    char what[32];
    int turn = get_game_turn();
    if (s_logged_turn == 0) {
        snprintf(what, sizeof(what), "start of the game");
    } else if (turn != s_logged_turn) {
        snprintf(what, sizeof(what), "turn %d", turn);
    } else {
        snprintf(what, sizeof(what), ui.saving ? "save" : "command");
    }
    perf_step(what, fc3ds_server_take_save_ms());
    engine_times_log();
    float ms = save_job_take_ms();
    if (ms > 0.0f) {
        perf_printf("  the autosave before took %.0f ms in the background", ms);
    }
    if (turn != s_logged_turn) {
        perf_printf("  memory: %u KB of the heap used, %lu KB linear free",
                    (unsigned)mallinfo().uordblks / 1024, (unsigned long)linearSpaceFree() / 1024);
    }
    s_logged_turn = turn;
}

// Everything but drawing. Returns whether the server is in the middle of a step.
static bool run_game_frame(u32 kDown, u32 kHeld)
{
    // Before any input: the tap that opens a city must not also count as a tap
    // inside its panel.
    UiMode mode_at_start = ui.mode;

    map_shortcuts(kDown);
    if (ui.mode == UI_MAP) {
        map_keys(kDown, kHeld);
    } else {
        panel_keys(kDown);
    }
    if (ui.mode == UI_MAP) map_pan();

    // Before the busy check, so that a step queued above counts as busy.
    fc3ds_server_pump();
    bool busy = fc3ds_server_is_busy();
    if (busy && !s_was_busy) {
        s_busy_start = ui_anim_frame();
    }
    if (busy && ui_anim_frame() - s_busy_start == UI_ANIM_STRIP_DELAY) {
        // A long step, so probably a turn: nobody notices the slow SD card now.
        perf_summary();
        perf_save();
    }
    if (!busy && s_was_busy) log_step();
    s_was_busy = busy;
    if (!busy) {
        ui.saving = false;
        audio_pump();
    }
    if (!s_fanfare_played && fc3ds_server_is_ready()) {
        s_fanfare_played = true;
        audio_play(SOUND_FANFARE);
    }
    map_tick(busy);

    // From here on, only while the server is parked: these read game state.
    if (!busy) {
        if (!mp_playing()) hotseat_tick();
        if (ui.mode == UI_MAP && (kHeld & KEY_TOUCH)) map_touch(kDown);
        if (mode_at_start != UI_MAP && ui.mode == mode_at_start && (kDown & KEY_TOUCH)) {
            panel_touch();
            if (ui.mode == UI_MAP) map_ignore_touch(); // the tap on Close
        }
        map_refresh();
        if (ui.mode != UI_MAP) panel_refresh();
    }
    return busy;
}

// Back to the start menu. The server frees the game in the background, so nothing
// here or later may read it.
static void leave_game(void)
{
    if (mp_state() == MP_FAILED) {
        // A guest whose host is gone. The menu shows why. The engine here never started.
    } else if (guest_on()) {
        mp_leave();
    } else {
        mp_leave();
        fc3ds_server_return_to_menu();
    }
    ui = (UiState)UI_START;
    map_reset();
    hotseat_reset();
    render_forget_map();
    menu_reset();
    s_fanfare_played = false;
    s_was_busy = false;
    s_logged_turn = 0;
    perf_summary();
    perf_printf("back to the start menu");
    perf_save();
}

// The user name of the console, for the others in a game over the network.
static void set_console_name(void)
{
    u16 name16[16] = { 0 }; // 10 characters and what follows them in the block
    u8 name8[40] = { 0 };
    if (R_SUCCEEDED(cfguInit())) {
        if (R_SUCCEEDED(CFGU_GetConfigInfoBlk2(0x1C, 0x000A0000, name16))) {
            name16[10] = 0;
            ssize_t n = utf16_to_utf8(name8, name16, NET_NAME_LEN - 1);
            if (n > 0 && n < NET_NAME_LEN) name8[n] = 0;
        }
        cfguExit();
    }
    mp_set_name((const char *)name8);
}

int main(int argc, char* argv[])
{
    // Redirect output to SD card to catch fatal errors
    freopen("sdmc:/freeciv_out.log", "w", stdout);
    freopen("sdmc:/freeciv_err.log", "w", stderr);
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);

    u32 linearFree = osGetMemRegionFree(MEMREGION_BASE);
    u32 appFree = osGetMemRegionFree(MEMREGION_APPLICATION);
    printf("Linear free: %lu bytes\n", linearFree);
    printf("App free: %lu bytes\n", appFree);
    fflush(stdout);

    // On New3DS hardware, request the higher L2-cache/clock-speed mode
    // (804MHz CPU vs the Old3DS's 268MHz). No-op on Old3DS.
    bool isNew3DS = false;
    if (R_SUCCEEDED(APT_CheckNew3DS(&isNew3DS)) && isNew3DS) {
        osSetSpeedupEnable(true);
        printf("New3DS detected: clock speedup enabled\n");
    }
    fflush(stdout);
    mkdir("sdmc:/3ds", 0777);
    mkdir("sdmc:/3ds/freeciv", 0777);
    perf_start("sdmc:/3ds/freeciv");
    perf_printf("built %s %s, %s 3DS", __DATE__, __TIME__, isNew3DS ? "New" : "old");

    // Initialize graphics
    gfxInitDefault();
    romfsInit();
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    // Twice the default: the minimap of a Large map can take up to 5000.
    C2D_Init(2 * C2D_DEFAULT_MAX_OBJECTS);
    C2D_Prepare();
    render_init();
    AudioStatus audio_status = audio_init();

    // Initialize Freeciv data path to point to romfs
    setenv("FREECIV_DATA_PATH", "romfs:/data", 1);

    g_spriteSheet = C2D_SpriteSheetLoad("romfs:/gfx/sprites.t3x");
    if (!g_spriteSheet) {
        printf("Failed to load sprites.t3x\n");
    } else {
        // Default bilinear filtering blends fully-transparent atlas pixels
        // (stored as RGB 255,255,255 / alpha 0) into their opaque neighbours,
        // showing up as a white halo around every masked sprite edge - most
        // visible on the coast overlay sprites. Point-sample instead; this is
        // also the crisper look for a pixel-art tileset anyway.
        C2D_Image img0 = C2D_SpriteSheetGetImage(g_spriteSheet, 0);
        if (img0.tex) {
            C3D_TexSetFilter(img0.tex, GPU_NEAREST, GPU_NEAREST);
        }
    }

    // The saved choice sets the view. Without the sprites there is no isometric
    // map, so the overhead one is used for this run only: g_options keeps the
    // choice, and options_save() never writes the fallback.
    options_load();
    g_view = g_options.iso_view ? VIEW_ISO : VIEW_OVERHEAD;
    if (!render_iso_init()) {
        g_view = VIEW_OVERHEAD;
    }

    // Create screens
    C3D_RenderTarget* top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    C3D_RenderTarget* bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);

    // The server thread waits until the start menu has picked a game.
    init_freeciv(isNew3DS);
    set_console_name();

    bool in_game = false;
    PerfKind kind = PERF_MENU;
    float logic_ms = 0.0f;
    u64 last = svcGetSystemTick();
    while (aptMainLoop()) {
        u64 now = svcGetSystemTick();
        perf_frame(kind, (now - last) / CPU_TICKS_PER_MSEC,
                   logic_ms + C3D_GetProcessingTime(), C3D_GetDrawingTime());
        last = now;
        ui_anim_tick();
        mp_poll((uint32_t)osGetTime());
        hidScanInput();
        u32 kDown = hidKeysDown();
        u32 kHeld = hidKeysHeld();
        if (kDown & KEY_START) {
            break;
        }
        if (!in_game) {
            in_game = menu_input(kDown, kHeld);
            kind = PERF_MENU;
            logic_ms = (svcGetSystemTick() - now) / CPU_TICKS_PER_MSEC;
            draw_menu(top, bottom, audio_status);
        } else {
            bool busy = run_game_frame(kDown, kHeld);
            if ((ui.leave && !busy) || mp_state() == MP_FAILED) {
                leave_game();
                in_game = false;
                continue; // drawing would read the game
            }
            kind = busy ? PERF_BUSY : ui.mode == UI_MAP ? PERF_MAP : PERF_PANEL;
            logic_ms = (svcGetSystemTick() - now) / CPU_TICKS_PER_MSEC;
            draw_game(top, bottom, busy);
        }
    }

    // Exit path.
    //
    // fc3ds_server_shutdown() marks the game over, drives the (possibly
    // parked) server coroutine to consume it, and joins the thread
    // (bounded) so NO background thread is holding FS/SOC sessions or
    // touching romfs while we tear libctru down. __wrap_exit() turns the
    // server thread's own exit() into threadExit(). Then the normal return
    // does a clean libctru shutdown (proper APT close handshake), which
    // returns to the Homebrew Launcher without a crash or hang.
    mp_leave(); // so that the others notice at once
    save_list_wait();
    perf_summary();
    perf_printf("end");
    perf_save();
    fc3ds_server_shutdown();

    render_deinit();
    render_iso_deinit();
    audio_exit();


    if (g_spriteSheet) {
        C2D_SpriteSheetFree(g_spriteSheet);
    }
    C2D_Fini();
    C3D_Fini();
    gfxExit();
    return 0;
}

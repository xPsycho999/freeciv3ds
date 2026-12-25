#include "fc3ds_server.h"

#include <3ds.h>
#include <stdio.h>
#include <sys/stat.h>

#include "fc_config.h"
#include "fc_types.h"
#include "srv_main.h"
#include "map.h"
#include <string.h>

// `go` is signalled by the main thread to release the server for one step.
// `parked` is signalled by the server, sticky, when it parks again, and is the
// only thing fc3ds_server_is_busy() looks at. These are LightEvents because the
// server runs on another core on New 3DS: they carry the memory barriers that
// polling a volatile bool would lack.
static LightEvent s_ev_go;
static LightEvent s_ev_parked;
static Thread     s_srv_thread;

static volatile bool s_paused       = false;
static volatile bool s_quitting     = false;
static volatile bool s_ready        = false;
static volatile bool s_work_pending = false;

// Start-choice gate: the server thread parks here,
// before touching anything Freeciv-specific, until the main thread calls
// fc3ds_server_begin_new_game()/_begin_load_game(). RESET_ONESHOT since it
// only ever fires once per app run - unlike s_ev_go, nothing needs to
// re-arm it.
static LightEvent s_ev_start_chosen;
static char s_pending_load_filename[512];
static const char *s_pending_script = "romfs:/start.serv";
static bool s_pending_has_load = false;

static aptHookCookie s_apt_cookie;

// APT dispatches hooks on the main thread. fc3ds_server_pause() stops
// pump() from ever signalling `go` again, but that alone isn't enough: if
// suspend arrives while the server is mid-step (e.g. inside the FS call in
// save_game_auto(), srv_main.c) it's still mid-service-call the instant
// pause() returns and APT freezes the process - exactly the HOME-button
// hang this design exists to prevent. So if busy, block here (bounded)
// until the server actually reaches its next park before returning control
// to APT. Cheap in the common case: if already parked, LightEvent_WaitTimeout
// on a sticky-signalled event returns immediately.
static void fc3ds_apt_hook(APT_HookType hook, void *param)
{
    switch (hook) {
    case APTHOOK_ONSUSPEND:
    case APTHOOK_ONSLEEP:
        fc3ds_server_pause();
        if (LightEvent_WaitTimeout(&s_ev_parked, 5ULL * 1000 * 1000 * 1000) != 0) {
            // Timed out with the server still mid-step - a stuck step is a
            // separate bug class; don't hang APT suspend forever over it.
            printf("fc3ds_server: APT suspend timed out waiting for park\n");
        }
        break;
    case APTHOOK_ONRESTORE:
    case APTHOOK_ONWAKEUP:
        fc3ds_server_resume();
        break;
    default:
        break;
    }
}

static void fc3ds_server_coro(void *arg)
{
    // Block until the main thread's start menu picks New Game or Load Game
    // - see fc3ds_server_begin_new_game()/_begin_load_game() below. Nothing
    // Freeciv-specific has run yet (srv_init() hasn't even been called), so
    // this costs nothing beyond the wait itself.
    LightEvent_Wait(&s_ev_start_chosen);

    srv_init(); // resets srvarg, including load_filename - must run first

    if (s_pending_has_load) {
        // Bare filename, same contract save_game() itself uses - resolved
        // against the saves-dir cwd (init_freeciv(), game_loop.c).
        strncpy(srvarg.load_filename, s_pending_load_filename,
                sizeof(srvarg.load_filename) - 1);
        srvarg.load_filename[sizeof(srvarg.load_filename) - 1] = '\0';
    } else {
        // The ruleset start.serv and dev.serv ask for. Without this the engine
        // first loads its own default, civ2civ3, only to replace it, which is
        // nearly half the wait for a new game.
        srvarg.ruleset = "classic";
    }

    init_game_seed();

    // srv_main() runs this script on every launch, also for a loaded game.
    // start.serv must not run then: its `aitoggle Human` would hand the human
    // player back to the AI. See load.serv.
    srvarg.script_filename = (char *)(s_pending_has_load ? "romfs:/load.serv" : s_pending_script);

    // Never returns: falls out via server_quit() -> exit(), which
    // __wrap_exit() (main.c) turns into threadExit() for this thread while
    // fc3ds_server_is_quitting() is true.
    srv_main();
}

void fc3ds_server_start(bool is_new_3ds)
{
    LightEvent_Init(&s_ev_go, RESET_ONESHOT);
    LightEvent_Init(&s_ev_parked, RESET_STICKY);
    LightEvent_Init(&s_ev_start_chosen, RESET_ONESHOT);

    s_paused = false;
    s_quitting = false;
    s_ready = false;
    s_work_pending = false;
    s_pending_has_load = false;
    s_pending_script = "romfs:/start.serv";
    s_pending_load_filename[0] = '\0';

    s32 priority = 0;
    svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
    int dest_core = is_new_3ds ? 2 : -1;
    s_srv_thread = threadCreate(fc3ds_server_coro, NULL, 512 * 1024, priority + 1, dest_core, false);

    // Registered once; the pause/resume it drives is a no-op if a suspend
    // arrives before the server thread reaches its first park (fc3ds_server_
    // pump() just won't tick it, same as any other paused window).
    aptHook(&s_apt_cookie, fc3ds_apt_hook, NULL);
}

void fc3ds_server_begin_new_game(bool dev, const NewGameConfig *cfg)
{
    s_pending_has_load = false;
    if (dev) {
        s_pending_script = "romfs:/dev.serv";
    } else if (cfg) {
        mkdir("sdmc:/3ds", 0777);
        mkdir("sdmc:/3ds/freeciv", 0777);
        if (newgame_write_script(cfg, "romfs:/start.serv", NEWGAME_SCRIPT_PATH)) {
            s_pending_script = NEWGAME_SCRIPT_PATH;
        } else {
            printf("fc3ds_server: could not write %s, falling back to romfs:/start.serv\n",
                   NEWGAME_SCRIPT_PATH);
            s_pending_script = "romfs:/start.serv";
        }
    } else {
        s_pending_script = "romfs:/start.serv";
    }
    LightEvent_Signal(&s_ev_start_chosen);
}

void fc3ds_server_begin_load_game(const char *filename)
{
    strncpy(s_pending_load_filename, filename, sizeof(s_pending_load_filename) - 1);
    s_pending_load_filename[sizeof(s_pending_load_filename) - 1] = '\0';
    s_pending_has_load = true;
    LightEvent_Signal(&s_ev_start_chosen);
}

bool fc3ds_server_is_ready(void)
{
    return s_ready;
}

bool fc3ds_server_is_busy(void)
{
    // TryWait on a RESET_STICKY event just checks current state (doesn't
    // consume it) and carries the arbitration barrier plain volatile reads
    // lack - see the s_ev_parked comment up top. Not signalled == the
    // server hasn't reached the park point since the last time pump()
    // cleared it (i.e. still busy, or hasn't parked for the first time yet).
    return !LightEvent_TryWait(&s_ev_parked);
}

void fc3ds_server_mark_work_pending(void)
{
    s_work_pending = true;
}

void fc3ds_server_request_end_turn(void)
{
    // Guard matches the pre-refactor freeciv_end_turn(): no game yet, no
    // turn to end.
    if (!map_is_empty()) {
        force_end_of_sniff = TRUE;
        s_work_pending = true;
    }
}

void fc3ds_server_pump(void)
{
    if (s_paused || s_quitting || fc3ds_server_is_busy()) {
        return; // don't tick a paused, quitting, or already-running server
    }
    if (!s_work_pending) {
        return; // nothing to do - stay parked, zero CPU
    }
    s_work_pending = false;
    // Consume the park signal before releasing the server - otherwise
    // is_busy() would keep reporting "parked" (stale) the instant the
    // server starts running again, since RESET_STICKY doesn't self-clear.
    LightEvent_Clear(&s_ev_parked);
    LightEvent_Signal(&s_ev_go);
}

void fc3ds_server_pause(void)
{
    s_paused = true;
}

void fc3ds_server_resume(void)
{
    s_paused = false;
}

bool fc3ds_server_is_quitting(void)
{
    return s_quitting;
}

void fc3ds_server_shutdown(void)
{
    s_quitting = true;
    srvarg.exit_on_end = TRUE;
    set_server_state(S_S_OVER);
    force_end_of_sniff = TRUE;

    // Unconditionally allow ticking so a suspend that arrived just before
    // quit doesn't deadlock the join below.
    s_paused = false;

    // If the server is currently parked (waiting on s_ev_go), wake it so it
    // can observe S_S_OVER and unwind to server_quit(). If it's already
    // busy (mid-step), it's already running free and will reach the same
    // outcome on its own - server_state() != S_S_RUNNING now, so the next
    // fc3ds_server_yield() call returns immediately instead of parking.
    if (!fc3ds_server_is_busy()) {
        LightEvent_Clear(&s_ev_parked);
        LightEvent_Signal(&s_ev_go);
    }

    threadJoin(s_srv_thread, 5ULL * 1000 * 1000 * 1000);
    s_quitting = false;
}

// Called from freeciv/server/sernet.c's server_sniff_all_input(), on the
// server thread, once per sniff loop iteration (see
// port-patches/freeciv-core.patch). This is the ONE yield/park point: it
// only blocks during the interactive S_S_RUNNING turn loop, so setup
// (srv_prepare, pregame, srv_ready's map generation) and the postgame/quit
// tail run through untouched, exactly as they did in the free-running
// model.
void fc3ds_server_yield(void)
{
    if (server_state() != S_S_RUNNING) {
        return;
    }

    if (!s_ready) {
        s_ready = true; // first RUNNING park == map generated, units placed
    }
    // Publishes this step's game-state writes to whichever core observes
    // fc3ds_server_is_busy() next - see the s_ev_parked comment up top.
    LightEvent_Signal(&s_ev_parked);

    LightEvent_Wait(&s_ev_go); // PARK - zero CPU until the main loop ticks us
}

// Called from freeciv/server/srv_main.c on the server thread, after a victory
// or a defeat ended the game and before the server would free it (see
// port-patches/freeciv-core.patch). Keeps parking, so that the main thread can
// still read the map and the scores. fc3ds_server_shutdown() ends it: srv_main()
// then quits, because exit_on_end is set. Commands sent meanwhile do nothing.
void freeciv3ds_game_over(void)
{
    while (!s_quitting) {
        LightEvent_Signal(&s_ev_parked);
        LightEvent_Wait(&s_ev_go);
    }
}

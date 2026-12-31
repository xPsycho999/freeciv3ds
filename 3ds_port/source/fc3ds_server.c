#include "fc3ds_server.h"

#include <3ds.h>
#include <stdio.h>
#include <sys/stat.h>

#include "fc_config.h"
#include "fc_types.h"
#include "srv_main.h"
#include "game.h"
#include "map.h"
#include "engine_times.h"
#include "game_loop.h"
#include "save_job.h"
#include "save_list.h"
#include <stdlib.h>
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
static volatile bool s_to_menu      = false; // leaving a game, until it is freed
static volatile bool s_choosing     = false; // no game: waiting for the start menu

// Start-choice gate: the server thread waits here, before the first game and
// between two games, until the main thread calls fc3ds_server_begin_new_game()/
// _begin_load_game(). RESET_ONESHOT: a choice made while the server still frees
// the old game stays signalled until it gets here.
static LightEvent s_ev_start_chosen;
static char s_pending_load_filename[512];
static const char *s_pending_script = "romfs:/start.serv";
static bool s_pending_has_load = false;

static aptHookCookie s_apt_cookie;

// Every save goes through here (--wrap in the Makefile). The autosave of a turn
// uses Freeciv's own setting for saving in a thread, and the two functions below
// give it save_job.c as that thread. All other saves are complete on return.
static float s_save_ms = 0.0f; // for perf.log
static const char *s_job_name; // of the autosave that is being made
static void *s_job_thread;     // what Freeciv takes for its thread
void __real_save_game(const char *orig_filename, const char *save_reason, bool scenario);
void __wrap_save_game(const char *orig_filename, const char *save_reason, bool scenario)
{
    u64 start = svcGetSystemTick();
    save_job_wait();
    bool turn = !strcmp(save_reason, "Autosave") && server_state() == S_S_RUNNING;
    s_job_name = turn ? orig_filename : NULL;
    game.server.threaded_save = turn;
    int before = engine_times_enter(TIMES_SAVE_COLLECT);
    __real_save_game(orig_filename, save_reason, scenario);
    engine_times_leave(before);
    game.server.threaded_save = false;
    s_job_name = NULL;
    if (!turn) {
        before = engine_times_enter(TIMES_TIDY);
        saves_after_autosave(orig_filename);
        engine_times_leave(before);
    }
    s_save_ms += (svcGetSystemTick() - start) / CPU_TICKS_PER_MSEC;
}

int __real_fc_thread_start(void *thread, void (*function)(void *arg), void *arg);
int __wrap_fc_thread_start(void *thread, void (*function)(void *arg), void *arg);
int __wrap_fc_thread_start(void *thread, void (*function)(void *arg), void *arg)
{
    if (!s_job_name) {
        return __real_fc_thread_start(thread, function, arg);
    }
    s_job_thread = thread;
    save_job_start(function, arg, s_job_name);
    return 0;
}

void __real_fc_thread_wait(void *thread);
void __wrap_fc_thread_wait(void *thread);
void __wrap_fc_thread_wait(void *thread)
{
    if (thread != s_job_thread) {
        __real_fc_thread_wait(thread);
        return;
    }
    save_job_wait();
}

float fc3ds_server_take_save_ms(void)
{
    float ms = s_save_ms;
    s_save_ms = 0.0f;
    return ms;
}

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
        save_list_wait(); // it must not be inside an FS call either
        if (s_choosing) {
            save_job_wait();
            break; // idle in the start menu, and never parked there
        }
        if (LightEvent_WaitTimeout(&s_ev_parked, 5ULL * 1000 * 1000 * 1000) != 0) {
            // Timed out with the server still mid-step - a stuck step is a
            // separate bug class; don't hang APT suspend forever over it.
            printf("fc3ds_server: APT suspend timed out waiting for park\n");
        }
        save_job_wait(); // after the park, because a turn can start one
        break;
    case APTHOOK_ONRESTORE:
    case APTHOOK_ONWAKEUP:
        fc3ds_server_resume();
        break;
    default:
        break;
    }
}

// Blocks until the start menu picks New Game or Load Game, see
// fc3ds_server_begin_new_game()/_begin_load_game() below.
static void wait_for_choice(void)
{
    s_choosing = true;
    LightEvent_Wait(&s_ev_start_chosen);
    s_choosing = false;
    if (s_quitting) {
        exit(0); // __wrap_exit() (main.c) ends only this thread
    }
}

// Puts the choice into srvarg. srv_main() runs the script for a loaded game too.
// start.serv must not run then: its `aitoggle Human` would hand the human player
// back to the AI. See load.serv.
static void apply_choice(void)
{
    // The ruleset start.serv and dev.serv ask for. Without this the engine first
    // loads its own default, civ2civ3, only to replace it, which is nearly half
    // the wait for a new game. A saved game brings its own.
    srvarg.ruleset = "classic";
    // Bare filename, same contract save_game() itself uses - resolved against the
    // saves-dir cwd (init_freeciv(), game_loop.c).
    snprintf(srvarg.load_filename, sizeof(srvarg.load_filename), "%s",
             s_pending_has_load ? s_pending_load_filename : "");
    srvarg.script_filename = (char *)(s_pending_has_load ? "romfs:/load.serv" : s_pending_script);
    init_game_seed();
}

static void fc3ds_server_coro(void *arg)
{
    // Nothing Freeciv-specific has run yet, so this costs nothing beyond the wait.
    wait_for_choice();
    srv_init(); // resets srvarg - must run first
    apply_choice();
    // Never returns: falls out via server_quit() -> exit(), which __wrap_exit()
    // turns into threadExit() for this thread while fc3ds_server_is_quitting().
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

    save_job_init();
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

bool fc3ds_server_is_saved_game(void)
{
    return s_pending_has_load;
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
    // Not while the engine runs: it looks at the flag once more before it parks,
    // after the autosave, and would end the next turn before the player sees it.
    if (fc3ds_server_is_busy() || map_is_empty()) {
        return;
    }
    force_end_of_sniff = TRUE;
    s_work_pending = true;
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

    // Unconditionally allow ticking so a suspend that arrived just before
    // quit doesn't deadlock the join below.
    s_paused = false;

    // In a turn: srv_running() then stops at its end, without playing the next one.
    if (s_ready) {
        set_server_state(S_S_OVER);
    }

    // Wakes the server if it is parked. If it is busy, the signal stays until it
    // would park. Either way fc3ds_server_yield() then ends the game. Not all from
    // here, because the engine sets its state and flags itself while it runs.
    LightEvent_Clear(&s_ev_parked);
    LightEvent_Signal(&s_ev_go);

    // If it waits for the start menu, or gets there: quit instead of a game.
    LightEvent_Signal(&s_ev_start_chosen);

    // Freeing a game or an AI turn can take some seconds. Tearing down romfs and the
    // SD card under a running server would crash.
    threadJoin(s_srv_thread, 20ULL * 1000 * 1000 * 1000);
    save_job_wait();
    s_quitting = false;
}

void fc3ds_server_return_to_menu(void)
{
    s_to_menu = true;
    s_ready = false;
    s_work_pending = false;
    // No "-final" save: it shows the whole map and would be the newest one to load.
    game.server.autosaves &= ~(1 << AS_GAME_OVER);
    set_server_state(S_S_OVER); // ends srv_running() like a finished game
    force_end_of_sniff = TRUE;
    LightEvent_Clear(&s_ev_parked);
    LightEvent_Signal(&s_ev_go);
}

// Server thread. Makes srv_main() leave its loops and call server_quit().
static void end_for_quit(void)
{
    if (!s_ready) {
        // The player has not seen this game, so there is nothing to save.
        game.server.autosaves &= ~(1 << AS_GAME_OVER);
    }
    srvarg.exit_on_end = TRUE;
    set_server_state(S_S_OVER);
    force_end_of_sniff = TRUE;
}

// Called from freeciv/server/sernet.c's server_sniff_all_input(), on the
// server thread, once per sniff loop iteration (see
// port-patches/freeciv-core.patch). This is the ONE yield/park point: it
// only blocks during the interactive S_S_RUNNING turn loop, so setup
// (srv_prepare, pregame, srv_ready's map generation) and the postgame/quit
// tail run through untouched, exactly as they did in the free-running
// model. When the app quits, it ends the game instead, also during the setup.
void fc3ds_server_yield(void)
{
    if (s_quitting) {
        end_for_quit();
        return;
    }
    if (server_state() != S_S_RUNNING) {
        return;
    }

    if (!s_ready) {
        s_ready = true; // first RUNNING park == map generated, units placed
    }
    extern void freeciv3ds_spaceship_autoplace(void);
    freeciv3ds_spaceship_autoplace();
    // Publishes this step's game-state writes to whichever core observes
    // fc3ds_server_is_busy() next - see the s_ev_parked comment up top.
    LightEvent_Signal(&s_ev_parked);

    LightEvent_Wait(&s_ev_go); // PARK - zero CPU until the main loop ticks us
    if (s_quitting) {
        end_for_quit();
    }
}

// The next two are called from freeciv/server/srv_main.c on the server thread, see
// port-patches/freeciv-core.patch.

// After a victory or a defeat, before the server would free the game. Keeps
// parking, so that the main thread can still read the map and the scores. Ends
// when the player goes to the start menu or quits. Commands sent meanwhile do
// nothing.
void freeciv3ds_game_over(void)
{
    while (!s_quitting && !s_to_menu) {
        LightEvent_Signal(&s_ev_parked);
        LightEvent_Wait(&s_ev_go);
    }
    if (s_quitting) {
        srvarg.exit_on_end = TRUE;
    }
}

// When the old game is freed. Never parks: the start menu must not read a game.
void freeciv3ds_next_game(void)
{
    freeciv3ds_forget_game();
    s_to_menu = false;
    force_end_of_sniff = FALSE; // left over from leaving the old game
    wait_for_choice();
    apply_choice();
}

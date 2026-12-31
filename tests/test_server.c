// Tests when fc3ds_server.c lets the engine run, without a 3DS. The test is the
// engine: it calls fc3ds_server_yield() where the real one parks. When that waits,
// the main thread's part runs. Between two yields the engine is busy.

#include "fc_config.h"

#include <stdio.h>
#include <ucontext.h>

#include <3ds.h>

#include "game.h"
#include "map.h"
#include "srv_main.h"

#include "engine_times.h"
#include "fc3ds_server.h"
#include "game_loop.h"
#include "save_job.h"
#include "save_list.h"

static int s_checks, s_failures;
#define CHECK(cond, ...) do { \
    s_checks++; \
    if (!(cond)) { s_failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } \
} while (0)

// --- libctru: bit 0 is the signal, bit 1 says that a wait keeps it ---
static void (*s_main_thread)(void); // runs once, when the engine waits

void LightEvent_Init(LightEvent *e, int reset) { *e = reset == RESET_STICKY ? 2 : 0; }
void LightEvent_Signal(LightEvent *e) { *e |= 1; }
void LightEvent_Clear(LightEvent *e) { *e &= ~1; }
int LightEvent_TryWait(LightEvent *e)
{
    int signalled = *e & 1;
    if (!(*e & 2)) *e &= ~1;
    return signalled;
}
void LightEvent_Wait(LightEvent *e)
{
    if (s_main_thread) {
        void (*run)(void) = s_main_thread;
        s_main_thread = NULL;
        run();
    }
    CHECK(LightEvent_TryWait(e), "the engine waits for ever");
}
int LightEvent_WaitTimeout(LightEvent *e, s64 ns) { return !LightEvent_TryWait(e); }
Thread threadCreate(ThreadFunc entry, void *arg, size_t stack, int prio, int core, bool detached)
{
    return (Thread)&s_main_thread;
}
static void (*s_engine)(void); // the rest of the engine's work, when quitting
Result threadJoin(Thread thread, u64 ns)
{
    if (s_engine) s_engine();
    return 0;
}
Result svcGetThreadPriority(s32 *out, Handle h) { *out = 0x30; return 0; }
u64 svcGetSystemTick(void) { return 0; }
void aptHook(aptHookCookie *cookie, aptHookFn callback, void *param) {}

// --- The engine ---
struct civ_game game;
struct server_arguments srvarg;
bool force_end_of_sniff;
static bool s_no_map;
static int s_map_reads;
static enum server_states s_state = S_S_INITIAL;

bool map_is_empty(void) { s_map_reads++; return s_no_map; }
enum server_states server_state(void) { return s_state; }
void set_server_state(enum server_states state) { s_state = state; }
void init_game_seed(void) {}
void srv_init(void) {}
void srv_main(void) { exit(1); }
void __real_save_game(const char *name, const char *reason, bool scenario) {}
int __real_fc_thread_start(void *thread, void (*function)(void *arg), void *arg) { return 0; }
void __real_fc_thread_wait(void *thread) {}

// --- The rest of the client ---
void freeciv3ds_spaceship_autoplace(void) {}
void freeciv3ds_forget_game(void) {}
int saves_after_autosave(const char *name) { return 0; }
bool newgame_write_script(const NewGameConfig *cfg, const char *base, const char *path) { return true; }
void save_job_init(void) {}
void save_job_start(void (*write)(void *arg), void *arg, const char *name) {}
void save_job_wait(void) {}
void save_list_wait(void) {}
int engine_times_enter(TimesOwn part) { return 0; }
void engine_times_leave(int before) {}

// The engine calls it, so no header has it.
void fc3ds_server_yield(void);
void freeciv3ds_game_over(void);

// --- What the main thread does while the engine is parked ---
static void press_a(void)
{
    CHECK(!fc3ds_server_is_busy(), "busy while parked");
    fc3ds_server_request_end_turn();
    CHECK(force_end_of_sniff, "A does not end the turn");
    fc3ds_server_pump();
    CHECK(fc3ds_server_is_busy(), "not busy after A");
}

static void only_a_command(void)
{
    fc3ds_server_pump();
    CHECK(!fc3ds_server_is_busy(), "an A from before still runs the engine");

    s_no_map = true;
    fc3ds_server_request_end_turn();
    CHECK(!force_end_of_sniff, "A ends a turn without a map");
    s_no_map = false;

    fc3ds_server_mark_work_pending();
    fc3ds_server_pump();
    CHECK(fc3ds_server_is_busy(), "a command does not run the engine");
}

static void press_a_while_busy(const char *when)
{
    CHECK(fc3ds_server_is_busy(), "not busy %s", when);
    s_map_reads = 0;
    fc3ds_server_request_end_turn();
    CHECK(!force_end_of_sniff, "A %s skips the next turn", when);
    CHECK(s_map_reads == 0, "A %s reads the map", when);
    force_end_of_sniff = FALSE;
}

// --- START, at any time: the engine must end by itself, or the app hangs ---
static bool s_quit_ok;

// server_sniff_all_input() in sernet.c. Returns false if it would never end.
static bool sniff_ends(void)
{
    for (int i = 0; i < 3; i++) {
        if (!force_end_of_sniff) fc3ds_server_yield();
        if (force_end_of_sniff) {
            force_end_of_sniff = FALSE;
            return true;
        }
    }
    return false;
}

// The end of srv_main(): the turn ends, and the game if it is over.
static void engine_ends(void)
{
    s_quit_ok = sniff_ends() && s_state == S_S_OVER;
    freeciv3ds_game_over();
    s_quit_ok = s_quit_ok && srvarg.exit_on_end;
}

static void engine_in_setup(void)
{
    srvarg.exit_on_end = FALSE;  // srv_init()
    s_state = S_S_INITIAL;       // srv_main()
    engine_ends();
}

static void engine_in_map_generation(void)
{
    s_state = S_S_RUNNING;       // the end of srv_ready()
    force_end_of_sniff = FALSE;  // srv_running(), before the autosave
    engine_ends();
}

static void engine_in_turn(void)
{
    CHECK(s_state == S_S_OVER, "START while the AI moves: one more turn is played");
    force_end_of_sniff = FALSE;
    engine_ends();
}

static void quit_while(const char *what, enum server_states state, void (*engine)(void))
{
    fc3ds_server_start(true);
    s_state = state;
    srvarg.exit_on_end = FALSE;
    force_end_of_sniff = FALSE;
    game.server.autosaves = 1 << AS_GAME_OVER;
    if (engine == engine_in_turn) {
        s_main_thread = press_a;
        fc3ds_server_yield();
    }
    s_engine = engine;
    s_quit_ok = false;
    fc3ds_server_shutdown();
    s_engine = NULL;
    CHECK(s_quit_ok, "START while %s hangs", what);
    bool saves = game.server.autosaves & (1 << AS_GAME_OVER);
    CHECK(saves == (engine == engine_in_turn), "START while %s: %s save", what, saves ? "a" : "no");
}

// The usual case is START in the player's turn, when the engine waits in the middle of
// a yield. It needs a stack of its own, to continue while shutdown() waits for it.
static ucontext_t s_main_stack, s_engine_stack;

static void to_main(void) { swapcontext(&s_engine_stack, &s_main_stack); }
static void to_engine(void) { swapcontext(&s_main_stack, &s_engine_stack); }

static void parked_engine(void)
{
    s_main_thread = to_main;
    fc3ds_server_yield();
    engine_ends();
}

static void test_quit(void)
{
    quit_while("the game is set up", S_S_INITIAL, engine_in_setup);
    quit_while("the map is made", S_S_INITIAL, engine_in_map_generation);
    quit_while("the AI moves", S_S_RUNNING, engine_in_turn);

    static char stack[64 * 1024];
    fc3ds_server_start(true);
    s_state = S_S_RUNNING;
    srvarg.exit_on_end = FALSE;
    force_end_of_sniff = FALSE;
    game.server.autosaves = 1 << AS_GAME_OVER;
    getcontext(&s_engine_stack);
    s_engine_stack.uc_stack.ss_sp = stack;
    s_engine_stack.uc_stack.ss_size = sizeof(stack);
    s_engine_stack.uc_link = &s_main_stack;
    makecontext(&s_engine_stack, parked_engine, 0);
    to_engine();
    CHECK(!fc3ds_server_is_busy(), "the engine is not parked");
    s_quit_ok = false;
    s_engine = to_engine;
    fc3ds_server_shutdown();
    s_engine = NULL;
    CHECK(s_quit_ok, "START in the player's turn hangs");
    CHECK(game.server.autosaves & (1 << AS_GAME_OVER), "START in the player's turn: no save");
}

int main(void)
{
    fc3ds_server_start(true);

    // The first autosave of a new game, before the player's first turn.
    s_state = S_S_RUNNING;
    press_a_while_busy("while the game starts");

    s_main_thread = press_a;
    fc3ds_server_yield();
    CHECK(fc3ds_server_is_ready(), "not ready after the first park");
    CHECK(force_end_of_sniff, "the engine does not see the end of the turn");
    force_end_of_sniff = FALSE; // server_sniff_all_input() does this

    // The autosave of the next turn: the engine looks at the flag right after it.
    press_a_while_busy("during the autosave");

    s_main_thread = only_a_command;
    fc3ds_server_yield();
    CHECK(!force_end_of_sniff, "a command ends the turn");

    // And A works again.
    s_main_thread = press_a;
    fc3ds_server_yield();
    CHECK(force_end_of_sniff, "the second turn does not end");

    test_quit();

    printf("%s: %d checks, %d failed\n", s_failures ? "FAILED" : "OK", s_checks, s_failures);
    return s_failures != 0;
}

// Draws the client's real screens into PNG files, on a PC. scripts/preview.sh
// builds and runs it. It plays a game like tests/test_client.c and then calls
// the client's own drawing functions, with citro2d replaced by soft2d.c.
#include "fc_config.h"
#include <getopt.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "city.h"
#include "cityturn.h"
#include "game.h"
#include "improvement.h"
#include "map.h"
#include "player.h"
#include "specialist.h"
#include "srv_main.h"
#include "terrain.h"
#include "tile.h"
#include "unit.h"
#include "unittools.h"
#include "unittype.h"

#include "maphand.h"

#include "advice.h"
#include "audio.h"
#include "game_loop.h"
#include "government.h"
#include "map_anim.h"
#include "menu_scene.h"
#include "multiplayer.h"
#include "options.h"
#include "render.h"
#include "render_iso.h"
#include "render_lobby.h"
#include "render_spaceship.h"
#include "render_treaty.h"
#include "spacerace.h"
#include "spaceship.h"
#include "ui.h"
#include "ui_anim.h"
#include "view.h"

#include "showcase.h"
#include "soft2d.h"

extern void client_process_pending_actions(void);
extern struct player *get_pov_player(void);
extern void freeciv3ds_on_unit_move(struct unit *punit, struct tile *from, struct tile *to);
extern void freeciv3ds_on_combat(struct unit *attacker, struct unit *defender);

#define MAX_PANELS 16

static struct {
    int turns, scale, seed, tile_x, tile_y, city_size, frame, pressed;
    bool reveal, showcase, found_city, has_tile, anim_on, has_anim;
    const char *prefix, *panels[MAX_PANELS], *player_name;
    int n_panels;
} opt = { .turns = -1, .scale = 1, .seed = 1, .found_city = true, .pressed = -1, .anim_on = true };

static C3D_RenderTarget *s_top, *s_bottom;
static bool s_loaded; // from a save

// --- What the client expects from the rest of the app and from libctru --------

UiState ui = { .mode = UI_MAP, .sel_x = -1, .sel_y = -1, .unit_id = -1 }; // as in main.c
static touchPosition s_touch;
void hidTouchRead(touchPosition *pos) { *pos = s_touch; }
void hidCircleRead(circlePosition *pos) { *pos = (circlePosition){ 0, 0 }; }
u32 hidKeysDownRepeat(void) { return 0; }
void audio_play(SoundID id) {}
void fc3ds_server_start(bool is_new_3ds) {}
void fc3ds_server_mark_work_pending(void) {}
void fc3ds_server_request_end_turn(void) {}
void fc3ds_server_begin_new_game(bool dev, const NewGameConfig *cfg) {}
void fc3ds_server_begin_load_game(const char *filename) {}
static bool s_preview_busy = false;
bool fc3ds_server_is_busy(void) { return s_preview_busy; }

// --- Stand-in for multiplayer.h (used by --panel lobby) ----------------------
static MpState s_mp_state = MP_OFF;
static char s_mp_error[128] = "";
static MpLobby s_mp_lobby;
static NetHost s_mp_hosts[LOBBY_MAX_HOSTS];
static int s_mp_host_count = 0;

MpState mp_state(void) { return s_mp_state; }
const char *mp_error(void) { return s_mp_error; }
const MpLobby *mp_lobby(void) { return &s_mp_lobby; }
bool mp_host(MpNetwork network) { s_mp_lobby.network = network; return true; }
bool mp_search(MpNetwork network) { s_mp_lobby.network = network; return true; }
int mp_hosts(NetHost *out, int max)
{
    int n = s_mp_host_count < max ? s_mp_host_count : max;
    for (int i = 0; i < n; i++) out[i] = s_mp_hosts[i];
    return n;
}
bool mp_join(const NetHost *host) { (void)host; return true; }
bool mp_join_address(const char *ip) { (void)ip; return true; }
void mp_leave(void) { s_mp_state = MP_OFF; }
void mp_set_nation(int nation) { (void)nation; }
void mp_set_ready(bool ready) { (void)ready; }
void mp_set_game(const NewGameConfig *game, const TurnRules *rules)
{
    if (game) s_mp_lobby.game = *game;
    if (rules) s_mp_lobby.rules = *rules;
}
void mp_set_save(const char *filename)
{
    snprintf(s_mp_lobby.save, sizeof(s_mp_lobby.save), "%s", filename ? filename : "");
}
bool mp_can_start(void)
{
    int guests = 0;
    for (int i = 1; i < MP_MAX_SEATS; i++) {
        if (s_mp_lobby.seats[i].taken) {
            guests++;
            if (!s_mp_lobby.seats[i].ready) return false;
        }
    }
    return s_mp_lobby.host && guests > 0;
}
bool mp_start(void) { return true; }
void mp_poll(uint32_t now_ms) { (void)now_ms; }

// --- Drawing ----------------------------------------------------------------

typedef void (*DrawFn)(void);
static void start_top(void) { menu_draw_top(AUDIO_OK); }
static void start_top_nosound(void) { menu_draw_top(AUDIO_NO_FIRMWARE); }
static void start_bot_pressed(void) { render_start_menu_anim(0, g_options.anim_on, opt.pressed); }
static void loading_top(void)
{
    menu_scene_draw_top(g_options.anim_on);
    render_busy_strip(400, 240, PROC_LOADING, 0, g_options.anim_on);
}
static void loading_bot(void)
{
    menu_scene_draw_bottom(g_options.anim_on);
    render_busy_strip(320, 240, PROC_LOADING, 0, g_options.anim_on);
}
static ProcessingReason s_busy_reason = PROC_TURN;
static void busy_top(void)
{
    map_draw_top_cached();
    render_busy_strip(400, 240, s_busy_reason, 0, g_options.anim_on);
}
static void busy_bot(void)
{
    map_draw_bottom_cached();
    render_busy_strip(320, 240, s_busy_reason, 0, g_options.anim_on);
}
void save_job_wait(void) {}

// save_list.c without its thread.
static SaveFile s_saves[MAX_SAVE_FILES];
static int s_num_saves;
void save_list_start(void) { s_num_saves = get_save_files(s_saves, MAX_SAVE_FILES); }
void save_list_wait(void) {}
const SaveFile *save_list_get(int *count) { *count = s_num_saves; return s_saves; }

static void banner_bot(void)
{
    map_draw_bottom_cached();
    render_turn_banner("Turn 27 - 2700 BC", 0, g_options.anim_on);
}
static void toast_bot(void)
{
    map_draw_bottom_cached();
    float y_off = 0.0f;
    if (g_options.anim_on) {
        int e = (int)ui_anim_frame();
        if (e < UI_ANIM_TOAST_IN) {
            y_off = -34.0f * (1.0f - ui_anim_ease_out((float)e / (float)UI_ANIM_TOAST_IN));
        } else if (e >= 90 - UI_ANIM_TOAST_OUT) {
            y_off = -34.0f * ui_anim_ease_in((float)(e - (90 - UI_ANIM_TOAST_OUT)) / (float)UI_ANIM_TOAST_OUT);
        }
    }
    render_toast_at("Saved", y_off);
}

// The frame, as draw_game() in main.c draws it.
static void frame(DrawFn top, DrawFn bottom)
{
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
    C2D_TargetClear(s_top, C2D_Color32(0x18, 0x24, 0x38, 0xFF));
    C2D_SceneBegin(s_top);
    top();
    C2D_TargetClear(s_bottom, C2D_Color32(0x10, 0x10, 0x10, 0xFF));
    C2D_SceneBegin(s_bottom);
    bottom();
    C3D_FrameEnd(0);
}

static int write_picture(const C3D_RenderTarget *target, const char *name, const char *screen)
{
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s%s-%s.png", opt.prefix, name, screen);
    if (!soft2d_write_png(target, path, opt.scale)) {
        exit(1);
    }
    DrawCount n = soft2d_count(target);
    int total = n.images + n.rects + n.glyphs + n.lost;
    printf("%s: %d sprites, %d rects, %d glyphs\n", path, n.images, n.rects, n.glyphs);
    return total;
}

static void picture(const char *name, DrawFn top, DrawFn bottom)
{
    frame(top, bottom);
    int total = write_picture(s_top, name, "top") + write_picture(s_bottom, name, "bottom");
    if (total > C2D_DEFAULT_MAX_OBJECTS) {
        printf("WARNING: %s needs %d objects in one frame, the console stops at %d\n",
               name, total, C2D_DEFAULT_MAX_OBJECTS);
    }
}

// The top screen's minimap reads only a few rows of the map each frame.
static void map_picture(const char *name)
{
    int w, h;
    get_map_dimensions(&w, &h);
    for (int i = 0; i <= h; i++) {
        frame(map_draw_top, map_draw_bottom);
    }
    picture(name, map_draw_top, map_draw_bottom);
}

static const char *view_name(void)
{
    return g_view == VIEW_ISO ? "iso" : "overhead";
}

static struct city *first_city(void)
{
    struct player *pov = get_pov_player();
    return city_list_size(pov->cities) ? city_list_get(pov->cities, 0) : NULL;
}

// The treaty with the first other player, who is at peace with us. "war" also
// taps the header button, so the question shows. The taps go through
// panel_touch(), as on the device.
static bool diplomacy_picture(const char *panel, bool question, bool senate)
{
    struct player *pov = get_pov_player();
    PlayerOption players[32];
    int n = get_other_players(players, 32);
    struct player *other = n > 0 ? player_by_number(players[0].player_id) : NULL;
    if (!other) {
        fprintf(stderr, "preview: no other player to negotiate with\n");
        return false;
    }
    // Before the picker reads the names, which the panel keeps for the header.
    if (opt.player_name) {
        snprintf(other->name, sizeof(other->name), "%s", opt.player_name);
    }
    open_panel(UI_DIPLOMACY);
    ui_anim_set_frame(ui_anim_frame() + 60); // show settled panel, not mid-slide
    panel_refresh();
    // Peace on both sides, as a treaty sets it. A senate (Republic) blocks the cancel.
    player_diplstate_get(pov, other)->type = DS_PEACE;
    player_diplstate_get(other, pov)->type = DS_PEACE;
    if (senate) {
        pov->government = government_by_rule_name("Republic");
    }

    s_touch = (touchPosition){ 20, TREATY_PLAYER_LIST_Y + 8 }; // the first player in the list
    panel_touch();
    panel_refresh();
    if (question) {
        s_touch = (touchPosition){ DIPLO_CANCEL_BTN_X + 4, DIPLO_CANCEL_BTN_Y + 4 };
        panel_touch();
        panel_refresh();
    }
    picture(panel, panel_draw_top, panel_draw_bottom);
    ui.mode = UI_MAP;
    return true;
}

static TreatyOption sample_topt(ClauseGiver g, int type, int val, bool is_gold, bool sel,
                                const char *text, const char *note)
{
    TreatyOption o;
    memset(&o, 0, sizeof(o));
    o.giver = g;
    o.type = type;
    o.value = val;
    o.is_gold = is_gold;
    o.selectable = sel;
    snprintf(o.text, sizeof(o.text), "%s", text);
    snprintf(o.note, sizeof(o.note), "%s", note ? note : "");
    return o;
}

static TreatyView s_preview_tv;
static void preview_treaty_top(void) { render_treaty_top(&s_preview_tv); }
static void preview_treaty_bot(void) { render_treaty_panel(&s_preview_tv); }

static void treaty_showcase_pictures(void)
{
    static const PlayerOption PLAYERS[2] = {
        { .player_id = 1, .name = "Bismarck", .diplstate = 3 },
        { .player_id = 2, .name = "Hatshepsut", .diplstate = 1 },
    };
    static const TreatyOption PACTS[1] = {
        { .type = DIPLO_CLAUSE_ALLIANCE, .giver = CLAUSE_FROM_BOTH, .selectable = true, .text = "Alliance" },
    };
    static DiploState s_st;
    static DiploInfo s_empty, s_3, s_many;
    static int s_order3[3] = { 0, 1, 2 };
    static int s_order8[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };
    static TreatyOption s_add_self[9], s_add_noemb[5];

    memset(&s_st, 0, sizeof(s_st));
    s_st.state = 3; // Peace
    s_st.cancel_state = 1; // War
    s_st.cancel = CANCEL_ALLOWED;
    snprintf(s_st.attitude, sizeof(s_st.attitude), "Neutral");
    snprintf(s_st.last_reply, sizeof(s_st.last_reply),
             "I simply do not trust you with an alliance yet, Human.");

    memset(&s_empty, 0, sizeof(s_empty));
    s_empty.active = true;

    TreatyView v;
    memset(&v, 0, sizeof(v));
    v.counterpart_name = "Bismarck";
    v.players = PLAYERS;
    v.player_count = 2;
    v.diplo = &s_empty;
    v.state = &s_st;
    v.pacts = PACTS;
    v.pact_count = 1;
    v.stage = TREATY_STAGE_TREATY;

    // Empty treaty (top screen also shows attitude + last AI reply).
    s_preview_tv = v;
    picture("treaty-empty", preview_treaty_top, preview_treaty_bot);

    // 3 clauses: pact + you give + they give.
    memset(&s_3, 0, sizeof(s_3));
    s_3.active = true;
    s_3.accept_self = true;
    s_3.clause_count = 3;
    s_3.clauses[0] = (ClauseInfo){ .type = DIPLO_CLAUSE_ALLIANCE, .giver = CLAUSE_FROM_BOTH, .desc = "Alliance" };
    s_3.clauses[1] = (ClauseInfo){ .type = DIPLO_CLAUSE_GOLD, .value = 120, .giver = CLAUSE_FROM_SELF, .desc = "120 Gold" };
    s_3.clauses[2] = (ClauseInfo){ .type = DIPLO_CLAUSE_ADVANCE, .value = 10, .giver = CLAUSE_FROM_OTHER, .desc = "Tech: Horseback Riding" };
    s_preview_tv = v;
    s_preview_tv.diplo = &s_3;
    s_preview_tv.clause_order = s_order3;
    picture("treaty-3", preview_treaty_top, preview_treaty_bot);

    // Many clauses (8), showing scrollbar.
    memset(&s_many, 0, sizeof(s_many));
    s_many.active = true;
    s_many.clause_count = 8;
    s_many.clauses[0] = (ClauseInfo){ .giver = CLAUSE_FROM_BOTH,  .desc = "Ceasefire" };
    s_many.clauses[1] = (ClauseInfo){ .giver = CLAUSE_FROM_SELF,  .desc = "Embassy" };
    s_many.clauses[2] = (ClauseInfo){ .giver = CLAUSE_FROM_SELF,  .desc = "Sea Map" };
    s_many.clauses[3] = (ClauseInfo){ .giver = CLAUSE_FROM_SELF,  .desc = "80 Gold" };
    s_many.clauses[4] = (ClauseInfo){ .giver = CLAUSE_FROM_SELF,  .desc = "Tech: Mathematics" };
    s_many.clauses[5] = (ClauseInfo){ .giver = CLAUSE_FROM_OTHER, .desc = "World Map" };
    s_many.clauses[6] = (ClauseInfo){ .giver = CLAUSE_FROM_OTHER, .desc = "Shared Vision" };
    s_many.clauses[7] = (ClauseInfo){ .giver = CLAUSE_FROM_OTHER, .desc = "Tech: Horseback Riding" };
    s_preview_tv = v;
    s_preview_tv.diplo = &s_many;
    s_preview_tv.clause_order = s_order8;
    s_preview_tv.clause_scroll = 1;
    picture("treaty-many", preview_treaty_top, preview_treaty_bot);

    // Add clause list (You give...).
    s_add_self[0] = sample_topt(CLAUSE_FROM_SELF, DIPLO_CLAUSE_EMBASSY, 0, false, true, "Embassy", "");
    s_add_self[1] = sample_topt(CLAUSE_FROM_SELF, DIPLO_CLAUSE_SEAMAP, 0, false, true, "Sea Map", "");
    s_add_self[2] = sample_topt(CLAUSE_FROM_SELF, DIPLO_CLAUSE_MAP, 0, false, true, "World Map", "");
    s_add_self[3] = sample_topt(CLAUSE_FROM_SELF, DIPLO_CLAUSE_VISION, 0, false, true, "Shared Vision", "");
    s_add_self[4] = sample_topt(CLAUSE_FROM_SELF, DIPLO_CLAUSE_GOLD, 350, true, true, "Gold", "max 350");
    s_add_self[5] = sample_topt(CLAUSE_FROM_SELF, DIPLO_CLAUSE_ADVANCE, 1, false, true, "Alphabet", "Tech");
    s_add_self[6] = sample_topt(CLAUSE_FROM_SELF, DIPLO_CLAUSE_ADVANCE, 2, false, true, "Bronze Working", "Tech");
    s_add_self[7] = sample_topt(CLAUSE_FROM_SELF, DIPLO_CLAUSE_ADVANCE, 3, false, true, "Ceremonial Burial", "Tech");
    s_add_self[8] = sample_topt(CLAUSE_FROM_SELF, DIPLO_CLAUSE_ADVANCE, 4, false, true, "Horseback Riding", "Tech");
    s_preview_tv = v;
    s_preview_tv.stage = TREATY_STAGE_ADD;
    s_preview_tv.add_giver = CLAUSE_FROM_SELF;
    s_preview_tv.options = s_add_self;
    s_preview_tv.option_count = 9;
    s_preview_tv.option_sel = 4;
    picture("treaty-add", preview_treaty_top, preview_treaty_bot);

    // Add clause list without embassy (They give...).
    s_add_noemb[0] = sample_topt(CLAUSE_FROM_OTHER, DIPLO_CLAUSE_SEAMAP, 0, false, true, "Sea Map", "");
    s_add_noemb[1] = sample_topt(CLAUSE_FROM_OTHER, DIPLO_CLAUSE_MAP, 0, false, true, "World Map", "");
    s_add_noemb[2] = sample_topt(CLAUSE_FROM_OTHER, DIPLO_CLAUSE_VISION, 0, false, true, "Shared Vision", "");
    s_add_noemb[3] = sample_topt(CLAUSE_FROM_OTHER, -1, 0, false, false, "You need an embassy to see their gold", "");
    s_add_noemb[4] = sample_topt(CLAUSE_FROM_OTHER, -1, 0, false, false, "You need an embassy to see their technologies", "");
    s_preview_tv = v;
    s_preview_tv.stage = TREATY_STAGE_ADD;
    s_preview_tv.add_giver = CLAUSE_FROM_OTHER;
    s_preview_tv.options = s_add_noemb;
    s_preview_tv.option_count = 5;
    s_preview_tv.option_sel = 0;
    picture("treaty-add-noemb", preview_treaty_top, preview_treaty_bot);

    // Gold picker.
    s_preview_tv = v;
    s_preview_tv.stage = TREATY_STAGE_GOLD;
    s_preview_tv.add_giver = CLAUSE_FROM_SELF;
    s_preview_tv.gold_amount = 120;
    s_preview_tv.gold_max = 350;
    picture("treaty-gold", preview_treaty_top, preview_treaty_bot);
}

static HumanInfo s_human;
static NewGameConfig s_people_cfg;
static bool s_human_ready;
static void handoff_top(void) { render_handoff_top(&s_human, 47, s_human.offer ? "Player 1, Player 4" : ""); }
static void handoff_bot(void) { render_handoff_panel(&s_human, s_human_ready); }
static void people_top(void) { render_newgame_top(&s_people_cfg, NEWGAME_ROW_NATION); }
static void people_bot(void) { render_newgame_setup(&s_people_cfg, NEWGAME_ROW_NATION); }
static void nation_bot(void) { render_nation_picker(&s_people_cfg, 2, 11, 7, newgame_nation_count() + 1); }
static void person_top(void)
{
    HudInfo hud;
    memset(&hud, 0, sizeof(hud));
    get_civ_info(&hud.civ);
    snprintf(hud.person, sizeof(hud.person), "Player 3, Mongolians");
    render_top_screen(NULL, &hud, -1, -1, -1, 0, 0, TAP_SELECTS, 0, 0);
}

// Several people at one console: the screen between two of them, the menu, and
// the top screen with the name.
// Advisor badge on the map (both views) and panel states (1, 6, 20, long, empty).
static Advice s_adv_items[20];
static int    s_adv_count = 0;
static int    s_adv_scroll = 0;
static int    s_adv_sel = 0;
static int    s_adv_badge_n = 0;
static bool   s_adv_badge_urgent = false;

static void draw_adv_map_bot(void)
{
    if (g_view == VIEW_ISO && render_iso_ready() && get_game_turn() > 0) {
        render_iso_map(ui.cam_x, ui.cam_y, ui.sel_x, ui.sel_y, ui.unit_id, -1, -1);
    } else {
        render_bottom_screen(ui.cam_x, ui.cam_y, ui.sel_x, ui.sel_y, ui.unit_id, -1, -1, -1, -1);
    }
    render_action_bar();
    render_advice_badge(s_adv_badge_n, s_adv_badge_urgent);
}

static void draw_adv_top(void)
{
    const Advice *sel = s_adv_count > 0 ? &s_adv_items[s_adv_sel] : NULL;
    render_advice_top(sel, s_adv_sel, s_adv_count);
}

static void draw_adv_bot(void)
{
    render_advice_panel(s_adv_items, s_adv_count, s_adv_scroll, s_adv_sel);
}

static Advice make_adv(AdviceKind kind, AdviceTarget target, const char *text, const char *hint)
{
    Advice a;
    memset(&a, 0, sizeof(a));
    a.kind = kind;
    a.target = target;
    snprintf(a.text, sizeof(a.text), "%s", text);
    snprintf(a.hint, sizeof(a.hint), "%s", hint);
    return a;
}

static void advice_pictures(void)
{
    ViewMode saved_view = g_view;
    int saved_cam_x = ui.cam_x, saved_cam_y = ui.cam_y;
    s_adv_badge_n = 3;
    s_adv_badge_urgent = true;
    g_view = VIEW_ISO;
    view_center_camera(ui.sel_x, ui.sel_y, &ui.cam_x, &ui.cam_y);
    picture("advice-map-iso-urgent", map_draw_top, draw_adv_map_bot);
    s_adv_badge_n = 2;
    s_adv_badge_urgent = false;
    picture("advice-map-iso-normal", map_draw_top, draw_adv_map_bot);

    g_view = VIEW_OVERHEAD;
    view_center_camera(ui.sel_x, ui.sel_y, &ui.cam_x, &ui.cam_y);
    s_adv_badge_n = 20;
    s_adv_badge_urgent = true;
    picture("advice-map-overhead-urgent", map_draw_top, draw_adv_map_bot);
    s_adv_badge_n = 4;
    s_adv_badge_urgent = false;
    picture("advice-map-overhead-normal", map_draw_top, draw_adv_map_bot);
    g_view = saved_view;
    ui.cam_x = saved_cam_x;
    ui.cam_y = saved_cam_y;

    s_adv_items[0] = make_adv(ADVICE_RIOTS, ADVICE_GO_CITY, "Riots in Rome",
                              "Raise luxury in TAX, or make a worker an entertainer.");
    s_adv_count = 1;
    s_adv_scroll = 0;
    s_adv_sel = 0;
    picture("advice-1", draw_adv_top, draw_adv_bot);

    s_adv_items[1] = make_adv(ADVICE_ENEMY_NEAR, ADVICE_GO_CITY, "Enemies near Veii",
                              "Move a defender or buy one in Veii.");
    s_adv_items[2] = make_adv(ADVICE_STARVING, ADVICE_GO_CITY, "Antium starves in 2 turns",
                              "Work tiles with more food, or adjust Citizens.");
    s_adv_items[3] = make_adv(ADVICE_UNDEFENDED, ADVICE_GO_CITY, "Cumae has no defender",
                              "Move a land unit here or build a defender.");
    s_adv_items[4] = make_adv(ADVICE_TREASURY, ADVICE_GO_RATES, "Treasury empty in 4 turns",
                              "Raise tax in TAX, or sell unused buildings.");
    s_adv_items[5] = make_adv(ADVICE_NO_RESEARCH, ADVICE_GO_RESEARCH, "No research chosen",
                              "Open RES and pick a technology to study.");
    s_adv_count = 6;
    s_adv_scroll = 0;
    s_adv_sel = 2;
    picture("advice-6", draw_adv_top, draw_adv_bot);

    for (int i = 6; i < 18; i++) {
        char t[64], h[96];
        snprintf(t, sizeof(t), "City %02d has no defender", i + 1);
        snprintf(h, sizeof(h), "Move a land unit here or build a defender in City %02d.", i + 1);
        s_adv_items[i] = make_adv(ADVICE_UNDEFENDED, ADVICE_GO_CITY, t, h);
    }
    s_adv_items[18] = make_adv(ADVICE_GOVERNMENT, ADVICE_GO_GOVERNMENT,
                               "Better government available",
                               "Switch from Despotism to Monarchy in GOV.");
    s_adv_items[19] = make_adv(ADVICE_IDLE_UNITS, ADVICE_GO_UNIT,
                               "12 units wait for orders",
                               "Go to Warriors to move or fortify it.");
    s_adv_count = 20;
    s_adv_scroll = 6;
    s_adv_sel = 8;
    picture("advice-20", draw_adv_top, draw_adv_bot);

    s_adv_items[0] = make_adv(ADVICE_SIZE_LIMIT, ADVICE_GO_CITY,
                              "Augusta Treverorum needs Sewer System",
                              "Size limit 12 reached. Build Sewer System to grow.");
    s_adv_items[1] = make_adv(ADVICE_RIOTS, ADVICE_GO_CITY,
                              "Riots in Constantinopolis-on-the-Bosphorus",
                              "Raise luxury in TAX, or make a worker an entertainer.");
    s_adv_items[2] = make_adv(ADVICE_STARVING, ADVICE_GO_CITY,
                              "Llanfairpwllgwyngyll starves in 3 turns",
                              "Work tiles with more food, or adjust Citizens.");
    s_adv_items[3] = make_adv(ADVICE_ENEMY_NEAR, ADVICE_GO_CITY,
                              "Enemies near Augusta Treverorum",
                              "Move a defender or buy one in Augusta Treverorum.");
    s_adv_items[4] = make_adv(ADVICE_NO_PRODUCTION, ADVICE_GO_CITY,
                              "Constantinopolis-on-the-Bosphorus builds nothing",
                              "No shield surplus. Work hills, forests, or mines.");
    s_adv_items[5] = make_adv(ADVICE_GOVERNMENT, ADVICE_GO_GOVERNMENT,
                              "Better government available",
                              "Switch from Despotism to Representative Democracy in GOV.");
    s_adv_count = 6;
    s_adv_scroll = 0;
    s_adv_sel = 1;
    picture("advice-long", draw_adv_top, draw_adv_bot);

    s_adv_count = 0;
    s_adv_scroll = 0;
    s_adv_sel = 0;
    picture("advice-empty", draw_adv_top, draw_adv_bot);
}

static void hotseat_pictures(void)
{
    s_human = (HumanInfo){ .player_id = 1, .number = 2, .name = "Player 2", .nation = "Mongolians" };
    picture("hotseat-wait", handoff_top, handoff_bot);
    s_human.offer = true;
    s_human_ready = true;
    picture("hotseat-offer", handoff_top, handoff_bot);
    newgame_defaults(&s_people_cfg);
    s_people_cfg.humans = 4;
    s_people_cfg.opponents = 2;
    s_people_cfg.nation[0] = 9;
    s_people_cfg.nation[1] = 10;
    s_people_cfg.nation[3] = 12;
    picture("hotseat-newgame", people_top, people_bot);
    picture("hotseat-nation", person_top, nation_bot);
}

static UnitMenuItem sample_menu_item(const char *text, const char *note, bool confirm)
{
    UnitMenuItem it;
    memset(&it, 0, sizeof(it));
    snprintf(it.text, sizeof(it.text), "%s", text);
    snprintf(it.note, sizeof(it.note), "%s", note);
    it.confirm = confirm;
    return it;
}

static void draw_unitmenu_3(void)
{
    UnitMenuItem items[3] = {
        sample_menu_item("Found City", "", false),
        sample_menu_item("123456789012345678901234567890123456789", "12345678901234567890123", false),
        sample_menu_item("Disband", "", true),
    };
    render_unit_menu_panel("Settlers", items, 3, 0, 0, false);
}

static void draw_unitmenu_targets(void)
{
    static const char *names[] = { "Veii", "Neapolis", "Constantinopolis", "Ravenna",
                                   "Augusta Treverorum", "Roma", "Pompeii", "Antium" };
    UnitMenuItem items[8] = { 0 };
    for (int i = 0; i < 8; i++) {
        snprintf(items[i].text, sizeof(items[i].text), "%s", names[i]);
        snprintf(items[i].note, sizeof(items[i].note), "%d tiles", 4 + 3 * i);
    }
    render_unit_menu_panel("Paratroopers: Airlift to", items, 8, 0, 1, true);
}

static void draw_unitmenu_20(void)
{
    UnitMenuItem items[20];
    items[0] = sample_menu_item("Establish Embassy in Foreign Capital", "120 gold, diplomatic", false);
    items[1] = sample_menu_item("123456789012345678901234567890123456789", "12345678901234567890123", false);
    items[2] = sample_menu_item("Incite a Revolt in Enemy City", "450 gold, starts war", true);
    for (int i = 3; i < 19; i++) {
        char text[40], note[24];
        snprintf(text, sizeof(text), "Unit Action Row %02d Long Sample Label", i + 1);
        snprintf(note, sizeof(note), "Cost %d gold, %d turns", i * 10, i);
        items[i] = sample_menu_item(text, note, (i % 5) == 0);
    }
    items[19] = sample_menu_item("Disband", "", true);
    render_unit_menu_panel("Diplomat: Constantinople", items, 20, 0, 1, false);
}

static void draw_unitask(void)
{
    render_unit_menu_ask("123456789012345678901234567890123456789?",
                         "12345678901234567890123");
}

static GameResult s_sample_result;

static void fill_sample_scores(GameEndState state, const char *reason)
{
    static const struct {
        int id, score;
        const char *name, *nation;
        bool known, alive, winner, human;
    } ROWS[GAME_RESULT_MAX_PLAYERS] = {
        { 0, 1480, "Maximilian von Hohenzollern-Sigmaringen", "Holy Roman Empire", true, true, false, true },
        { 1, 1620, "Alexandria Theodora Palaiologina", "Byzantine Empire", true, true, false, false },
        { 2, 1295, "Bartholomeus van den Berghe-Kessel", "United Netherlands", true, true, false, false },
        { 3, 940,  "Catherina Elizabeth Romanova", "Russian Federation", true, false, false, false },
        { 4, 810,  "Darius Artaxerxes Achaemenid", "Persian Empire", false, true, false, false },
        { 5, 420,  "Elisabeth Charlotte Wittelsbach", "Bavarian Kingdom", false, false, false, false },
    };
    memset(&s_sample_result, 0, sizeof(s_sample_result));
    s_sample_result.state = state;
    snprintf(s_sample_result.reason, sizeof(s_sample_result.reason), "%s", reason);
    s_sample_result.turn = 187;
    snprintf(s_sample_result.year, sizeof(s_sample_result.year), "1870 AD");
    s_sample_result.player_count = GAME_RESULT_MAX_PLAYERS;
    for (int i = 0; i < GAME_RESULT_MAX_PLAYERS; i++) {
        ScoreLine *p = &s_sample_result.players[i];
        p->player_id = ROWS[i].id;
        snprintf(p->name, sizeof(p->name), "%s", ROWS[i].name);
        snprintf(p->nation, sizeof(p->nation), "%s", ROWS[i].nation);
        p->score = (state == GAME_RUNNING && !ROWS[i].known) ? -1 : ROWS[i].score;
        p->score_known = (state != GAME_RUNNING) || ROWS[i].known;
        p->alive = ROWS[i].alive;
        p->winner = (state == GAME_WON && i == 0) || (state == GAME_LOST && i == 1);
        p->is_human = ROWS[i].human;
    }
    if (state == GAME_WON) {
        // Put the winner first by score.
        s_sample_result.players[0].score = 1750;
        s_sample_result.players[1].score = 1420;
    } else if (state == GAME_DEFEATED) {
        s_sample_result.players[0].alive = false;
        s_sample_result.players[0].winner = false;
        ScoreLine tmp = s_sample_result.players[0];
        s_sample_result.players[0] = s_sample_result.players[1];
        s_sample_result.players[1] = tmp;
    } else if (state == GAME_RUNNING) {
        ScoreLine tmp = s_sample_result.players[0];
        s_sample_result.players[0] = s_sample_result.players[1];
        s_sample_result.players[1] = tmp;
    } else if (state == GAME_LOST) {
        s_sample_result.players[0].alive = false;
        ScoreLine tmp = s_sample_result.players[0];
        s_sample_result.players[0] = s_sample_result.players[1];
        s_sample_result.players[1] = tmp;
    }
}

static void draw_scores_top(void) { render_scores_top(&s_sample_result); }
static void draw_scores_bot(void) { render_scores_panel(&s_sample_result); }

static SpaceshipInfo s_sample_ship;
static int s_sample_ship_idx, s_sample_ship_count;
static bool s_sample_ship_ask;
static void draw_ship_top(void) { render_spaceship_top(&s_sample_ship, s_sample_ship_idx, s_sample_ship_count); }
static void draw_ship_bot(void) { render_spaceship_panel(&s_sample_ship, s_sample_ship_idx, s_sample_ship_count, s_sample_ship_ask); }

static void spaceship_pictures(void)
{
    struct player *pov = get_pov_player();
    struct player_spaceship saved = pov->spaceship;
    int pov_id = player_number(pov);

    // Empty ship.
    spaceship_init(&pov->spaceship);
    get_spaceship(pov_id, &s_sample_ship);
    s_sample_ship_idx = 0; s_sample_ship_count = 1; s_sample_ship_ask = false;
    picture("spaceship-empty", draw_ship_top, draw_ship_bot);

    // Half-built ship.
    spaceship_init(&pov->spaceship);
    pov->spaceship.state = SSHIP_STARTED;
    pov->spaceship.structurals = 16;
    pov->spaceship.components = 6;
    pov->spaceship.modules = 4;
    client_process_pending_actions();
    get_spaceship(pov_id, &s_sample_ship);
    s_sample_ship_idx = 0; s_sample_ship_count = 2; s_sample_ship_ask = false;
    picture("spaceship-half", draw_ship_top, draw_ship_bot);

    // Full ship + launch confirmation question.
    spaceship_init(&pov->spaceship);
    pov->spaceship.state = SSHIP_STARTED;
    pov->spaceship.structurals = NUM_SS_STRUCTURALS;
    pov->spaceship.components = NUM_SS_COMPONENTS;
    pov->spaceship.modules = NUM_SS_MODULES;
    client_process_pending_actions();
    get_spaceship(pov_id, &s_sample_ship);
    s_sample_ship_idx = 0; s_sample_ship_count = 2; s_sample_ship_ask = false;
    picture("spaceship-full", draw_ship_top, draw_ship_bot);

    s_sample_ship_ask = true;
    picture("spaceship-ask", draw_ship_top, draw_ship_bot);

    // Launched ship with exhaust plumes and turns left.
    pov->spaceship.state = SSHIP_LAUNCHED;
    pov->spaceship.launch_year = game.info.year;
    get_spaceship(pov_id, &s_sample_ship);
    s_sample_ship_ask = false;
    picture("spaceship-launched", draw_ship_top, draw_ship_bot);

    pov->spaceship = saved;
}

static bool anim_picture(const char *panel, bool is_fight, bool pov_loses)
{
    struct player *pov = get_pov_player();
    PlayerOption players[32];
    int n_other = get_other_players(players, 32);
    struct player *other = n_other > 0 ? player_by_number(players[0].player_id) : NULL;
    if (is_fight && !other) {
        fprintf(stderr, "preview: no other player for %s\n", panel);
        return false;
    }

    int cx = opt.has_tile ? opt.tile_x : wld.map.xsize / 2;
    int cy = opt.has_tile ? opt.tile_y : wld.map.ysize / 2;
    struct terrain *grass = terrain_by_rule_name("Grassland");
    if (!grass) {
        return false;
    }
    for (int dy = -2; dy <= 2; dy++) {
        for (int dx = -2; dx <= 2; dx++) {
            struct tile *t = native_pos_to_tile(&(wld.map), cx + dx, cy + dy);
            if (!t) continue;
            tile_change_terrain(t, grass);
            map_show_tile(pov, t);
            unit_list_iterate_safe(t->units, u) {
                wipe_unit(u, ULR_HP_LOSS, NULL);
            } unit_list_iterate_safe_end;
        }
    }
    struct tile *t_a = native_pos_to_tile(&(wld.map), cx, cy);
    struct tile *t_b = native_pos_to_tile(&(wld.map), cx + 1, cy);
    if (!t_a || !t_b) {
        return false;
    }

    struct unit *attacker = create_unit(pov, t_a, unit_type_by_rule_name("Legion"), 0, 0, -1);
    struct unit *defender = is_fight
        ? create_unit(other, t_b, unit_type_by_rule_name("Phalanx"), 0, 0, -1)
        : NULL;
    if (!attacker || (is_fight && !defender)) {
        return false;
    }

    // Center between the two tiles with no selection box over them.
    int saved_sel_x = ui.sel_x, saved_sel_y = ui.sel_y, saved_unit = ui.unit_id;
    ui.sel_x = ui.sel_y = -1;
    ui.unit_id = -1;
    view_center_camera(cx, cy, &ui.cam_x, &ui.cam_y);
    if (g_view == VIEW_ISO) {
        ui.cam_x += 16;
        ui.cam_y += 8;
    } else {
        ui.cam_x += 15;
    }

    map_anim_reset();
    UnitEvent drop;
    while (freeciv_take_unit_event(&drop)) {}
    map_refresh();
    // Populate the cached map before the event changes it (as on a busy turn).
    frame(map_draw_top, map_draw_bottom);

    ui_anim_set_frame(0);
    if (is_fight) {
        attacker->hp = pov_loses ? 0 : 7;
        defender->hp = pov_loses ? 4 : 0;
        freeciv3ds_on_combat(attacker, defender);
    } else {
        freeciv3ds_on_unit_move(attacker, t_a, t_b);
    }

    map_tick(true);
    for (int f = 0; f < opt.frame; f++) {
        ui_anim_tick();
        map_tick(true);
    }
    s_preview_busy = true;
    picture(panel, map_draw_top_cached, map_draw_bottom_cached);
    s_preview_busy = false;

    map_anim_reset();
    if (attacker) wipe_unit(attacker, ULR_HP_LOSS, NULL);
    if (defender) wipe_unit(defender, ULR_HP_LOSS, NULL);
    ui.sel_x = saved_sel_x;
    ui.sel_y = saved_sel_y;
    ui.unit_id = saved_unit;
    return true;
}

static bool s_lobby_nation_taken(int nation, void *ctx)
{
    (void)ctx;
    if (nation <= 0) return false;
    for (int i = 0; i < MP_MAX_SEATS; i++) {
        if (s_mp_lobby.seats[i].taken && !s_mp_lobby.seats[i].me
            && s_mp_lobby.seats[i].nation == nation) {
            return true;
        }
    }
    return false;
}

static SaveFile s_lobby_saves[4] = {
    { .filename = "freeciv-europe-turn142-2026.sav.gz" },
    { .filename = "3ds-T45.sav.gz" },
    { .filename = "3ds-T12.sav.gz" },
    { .filename = "autosave-10.sav.gz" },
};
static int s_lobby_tab_p, s_lobby_sel_p;
static void lobby_draw_choose_top_p(void) { render_lobby_choose_top(s_mp_lobby.network, s_lobby_sel_p, ""); }
static void lobby_draw_choose_bot_p(void) { render_lobby_choose(s_mp_lobby.network, s_lobby_sel_p, ""); }
static void lobby_draw_join_top_p(void)
{
    render_lobby_join_top(s_mp_lobby.network, s_mp_hosts, s_mp_host_count, s_lobby_sel_p, false, "");
}
static void lobby_draw_join_bot_p(void)
{
    render_lobby_join(s_mp_lobby.network, s_mp_hosts, s_mp_host_count, s_lobby_sel_p, 0, false, "");
}
static void lobby_draw_top_p(void) { render_lobby_top(&s_mp_lobby, mp_can_start()); }
static void lobby_draw_host_bot_p(void)
{
    render_lobby_host(&s_mp_lobby, s_lobby_tab_p, s_lobby_sel_p, mp_can_start());
}
static void lobby_draw_guest_bot_p(void) { render_lobby_guest(&s_mp_lobby, s_lobby_sel_p); }
static void lobby_draw_nations_bot_p(void)
{
    render_set_slide(0.0f, 0.7f);
    render_nation_picker_ex("Choose Nation", s_lobby_nation_taken, NULL, 9, 6, newgame_nation_count() + 1);
    render_set_slide(0.0f, 0.0f);
}
static void lobby_draw_saves_bot_p(void)
{
    render_lobby_saves(s_lobby_saves, 4, 0, s_mp_lobby.save);
}
static void lobby_draw_confirm_bot_p(void) { render_lobby_confirm_leave(3); }
static void lobby_draw_start_top_p(void) { render_lobby_starting_top(&s_mp_lobby); }
static void lobby_draw_start_bot_p(void) { render_lobby_starting(); }
static void lobby_draw_err_top_p(void) { render_lobby_failed_top(s_mp_error); }
static void lobby_draw_err_bot_p(void) { render_lobby_failed(s_mp_error); }

static void lobby_pictures(void)
{
    ui_anim_set_frame(0);
    menu_reset();
    ui_anim_set_frame(60);
    picture("lobby-startmenu", start_top, menu_draw_bottom);

    // Choose screens
    memset(&s_mp_lobby, 0, sizeof(s_mp_lobby));
    newgame_defaults(&s_mp_lobby.game);
    s_mp_lobby.network = NET_WLAN;
    s_lobby_sel_p = 0;
    picture("lobby-choose-wifi", lobby_draw_choose_top_p, lobby_draw_choose_bot_p);

    s_mp_lobby.network = NET_LOCAL;
    s_lobby_sel_p = 2;
    picture("lobby-choose-local", lobby_draw_choose_top_p, lobby_draw_choose_bot_p);

    // Join screens: empty, 8 hosts (longest 23-char names + other version), local wireless
    s_mp_lobby.network = NET_WLAN;
    s_mp_host_count = 0;
    s_lobby_sel_p = 0;
    picture("lobby-join-empty", lobby_draw_join_top_p, lobby_draw_join_bot_p);

    static const char *const HOST_NAMES[8] = {
        "AlexanderTheGreatOn3DS!",
        "KonstantinopelStrategie",
        "Player Two From Berlin!",
        "OtherVersionConsoleTest",
        "Fifth Host In The List!",
        "Sixth Host On Same Wifi",
        "Seventh Host 1234567890",
        "Eighth Host VeryLongNm!",
    };
    s_mp_host_count = 8;
    for (int i = 0; i < 8; i++) {
        snprintf(s_mp_hosts[i].ip, sizeof(s_mp_hosts[i].ip), "192.168.100.%d", 10 + i);
        snprintf(s_mp_hosts[i].name, sizeof(s_mp_hosts[i].name), "%s", HOST_NAMES[i]);
        s_mp_hosts[i].port = NET_PORT;
        s_mp_hosts[i].same_build = (i != 1 && i != 3);
    }
    s_lobby_sel_p = 0;
    picture("lobby-join-hosts", lobby_draw_join_top_p, lobby_draw_join_bot_p);

    s_mp_lobby.network = NET_LOCAL;
    s_mp_host_count = 2;
    s_mp_hosts[0].ip[0] = '\0';
    s_mp_hosts[1].ip[0] = '\0';
    s_mp_hosts[1].same_build = false;
    picture("lobby-join-local", lobby_draw_join_top_p, lobby_draw_join_bot_p);

    // Full 4-seat lobby with 23-char names and longest nation names
    memset(&s_mp_lobby, 0, sizeof(s_mp_lobby));
    newgame_defaults(&s_mp_lobby.game);
    s_mp_lobby.host = true;
    s_mp_lobby.network = NET_WLAN;
    strcpy(s_mp_lobby.address, "192.168.100.142");
    s_mp_lobby.game.opponents = 2;
    s_mp_lobby.game.difficulty = NEWGAME_DIFF_NORMAL;
    s_mp_lobby.game.map_size = NEWGAME_SIZE_LARGE;
    s_mp_lobby.game.land = NEWGAME_LAND_CONTINENTS;
    s_mp_lobby.rules = (TurnRules){ .alternate = false, .limit_s = 120, .wait_s = 20 };
    s_mp_lobby.seats[0] = (MpSeat){
        .taken = true, .ready = true, .me = true,
        .nation = newgame_find_nation("Carthaginian"),
        .name = "MaximilianHostPlayer23!",
    };
    s_mp_lobby.seats[1] = (MpSeat){
        .taken = true, .ready = true, .me = false,
        .nation = newgame_find_nation("Babylonian"),
        .name = "ConstantinGuestOneName!",
    };
    s_mp_lobby.seats[2] = (MpSeat){
        .taken = true, .ready = false, .me = false,
        .nation = newgame_find_nation("Indonesian"),
        .name = "BartholomewGuestTwoNm23",
    };
    s_mp_lobby.seats[3] = (MpSeat){
        .taken = true, .ready = true, .me = false,
        .nation = newgame_find_nation("Polynesian"),
        .name = "AlexandriaGuestThree23!",
    };
    s_lobby_tab_p = LOBBY_TAB_GAME;
    s_lobby_sel_p = LOBBY_GAME_NATION;
    picture("lobby-host-game", lobby_draw_top_p, lobby_draw_host_bot_p);

    // Everyone ready, Turns & Save tab
    s_mp_lobby.seats[2].ready = true;
    s_lobby_tab_p = LOBBY_TAB_RULES;
    s_lobby_sel_p = LOBBY_RULE_COUNT; // Start selected
    picture("lobby-host-rules", lobby_draw_top_p, lobby_draw_host_bot_p);

    // Saved game selected -> new-game rows gray
    strcpy(s_mp_lobby.save, "freeciv-europe-turn142-2026.sav.gz");
    s_lobby_tab_p = LOBBY_TAB_GAME;
    s_lobby_sel_p = LOBBY_GAME_OPPONENTS;
    picture("lobby-host-saved", lobby_draw_top_p, lobby_draw_host_bot_p);

    // Nation picker with 3 taken nations grayed out
    picture("lobby-nations", lobby_draw_top_p, lobby_draw_nations_bot_p);

    // Saved game picker
    picture("lobby-saves", lobby_draw_top_p, lobby_draw_saves_bot_p);

    // Confirm leave
    picture("lobby-confirm-leave", lobby_draw_top_p, lobby_draw_confirm_bot_p);

    // Guest screens (not ready, then ready)
    s_mp_lobby.save[0] = '\0';
    s_mp_lobby.host = false;
    s_mp_lobby.seats[0].me = false;
    s_mp_lobby.seats[2].me = true;
    s_mp_lobby.seats[2].ready = false;
    s_lobby_sel_p = 1;
    picture("lobby-guest", lobby_draw_top_p, lobby_draw_guest_bot_p);

    s_mp_lobby.seats[2].ready = true;
    picture("lobby-guest-ready", lobby_draw_top_p, lobby_draw_guest_bot_p);

    // Starting and error screens
    strcpy(s_mp_lobby.save, "freeciv-europe-turn142-2026.sav.gz");
    picture("lobby-starting", lobby_draw_start_top_p, lobby_draw_start_bot_p);

    strcpy(s_mp_error, "Lost connection to the host. Check your Wi-Fi signal and try to join again.");
    picture("lobby-error", lobby_draw_err_top_p, lobby_draw_err_bot_p);
}

static bool panel_picture(const char *panel)
{
    if (!strcmp(panel, "victory")) {
        fill_sample_scores(GAME_WON, "Conquest");
        picture("victory", draw_scores_top, draw_scores_bot);
        return true;
    }
    if (!strcmp(panel, "defeat")) {
        fill_sample_scores(GAME_DEFEATED, "Defeated");
        picture("defeat", draw_scores_top, draw_scores_bot);
        return true;
    }
    if (!strcmp(panel, "scores")) {
        fill_sample_scores(GAME_RUNNING, "");
        picture("scores", draw_scores_top, draw_scores_bot);
        return true;
    }
    if (!strcmp(panel, "spaceship")) {
        spaceship_pictures();
        return true;
    }
    if (!strcmp(panel, "unitmenu")) {
        picture("unitmenu", map_draw_top, draw_unitmenu_3);
        picture("unitmenu-20", map_draw_top, draw_unitmenu_20);
        picture("unitmenu-targets", map_draw_top, draw_unitmenu_targets);
        return true;
    }
    if (!strcmp(panel, "unitask")) {
        picture("unitask", map_draw_top, draw_unitask);
        return true;
    }
    if (!strcmp(panel, "hotseat")) {
        hotseat_pictures();
        return true;
    }
    if (!strcmp(panel, "advice")) {
        advice_pictures();
        return true;
    }
    if (!strcmp(panel, "treaty-ui")) {
        treaty_showcase_pictures();
        return true;
    }
    if (!strcmp(panel, "lobby")) {
        lobby_pictures();
        return true;
    }
    if (!strcmp(panel, "treaty") || !strcmp(panel, "war") || !strcmp(panel, "treaty-senate")) {
        return diplomacy_picture(panel, !strcmp(panel, "war"), !strcmp(panel, "treaty-senate"));
    }
    static const struct { const char *name; UiMode mode; } PANELS[] = {
        { "research", UI_RESEARCH }, { "techtree", UI_RESEARCH }, { "rates", UI_RATES },
        { "government", UI_GOVERNMENT }, { "diplomacy", UI_DIPLOMACY },
        { "messages", UI_MESSAGES }, { "options", UI_OPTIONS },
    };
    if (!strcmp(panel, "menu-nosound")) {
        ui_anim_set_frame(0);
        menu_reset();
        ui_anim_set_frame((uint32_t)opt.frame);
        picture("menu-nosound", start_top_nosound, start_bot_pressed);
        return true;
    }
    if (!strcmp(panel, "menu-fallback")) {
        C2D_SpriteSheet t = g_isoTerrain, o = g_isoObjects;
        g_isoTerrain = g_isoObjects = NULL;
        ui_anim_set_frame(0);
        menu_reset();
        ui_anim_set_frame((uint32_t)opt.frame);
        picture("menu-fallback", start_top, start_bot_pressed);
        g_isoTerrain = t;
        g_isoObjects = o;
        return true;
    }
    if (!strcmp(panel, "loading")) {
        ui_anim_set_frame((uint32_t)opt.frame);
        s_preview_busy = true;
        picture("loading", loading_top, loading_bot);
        s_preview_busy = false;
        return true;
    }
    if (!strcmp(panel, "turn-busy") || !strcmp(panel, "turn-saving")) {
        s_busy_reason = !strcmp(panel, "turn-saving") ? PROC_SAVING : PROC_TURN;
        ui_anim_set_frame((uint32_t)opt.frame);
        s_preview_busy = true;
        picture(panel, busy_top, busy_bot);
        s_preview_busy = false;
        return true;
    }
    if (!strcmp(panel, "turn-banner")) {
        ui_anim_set_frame((uint32_t)opt.frame);
        s_preview_busy = true;
        picture("turn-banner", map_draw_top_cached, banner_bot);
        s_preview_busy = false;
        return true;
    }
    if (!strcmp(panel, "toast")) {
        ui_anim_set_frame((uint32_t)opt.frame);
        s_preview_busy = true;
        picture("toast", map_draw_top_cached, toast_bot);
        s_preview_busy = false;
        return true;
    }
    if (!strcmp(panel, "move")) {
        return anim_picture("move", false, false);
    }
    if (!strcmp(panel, "fight")) {
        return anim_picture("fight", true, false);
    }
    if (!strcmp(panel, "fight-loss")) {
        return anim_picture("fight-loss", true, true);
    }
    if (!strcmp(panel, "menu") || !strcmp(panel, "load")
        || !strcmp(panel, "newgame") || !strcmp(panel, "nations")) {
        ui_anim_set_frame(0);
        menu_reset();
        if (!strcmp(panel, "load")) {
            s_touch = (touchPosition){ STARTMENU_BTN_X + 1, STARTMENU_LOAD_Y + 1 };
            menu_input(KEY_TOUCH, 0);
            menu_input(0, 0); // takes the list
        } else if (!strcmp(panel, "newgame") || !strcmp(panel, "nations")) {
            s_touch = (touchPosition){ STARTMENU_BTN_X + 1, STARTMENU_NEW_Y + 1 };
            menu_input(KEY_TOUCH, 0);
            if (!strcmp(panel, "nations")) {
                s_touch = (touchPosition){ 100, NEWGAME_LIST_Y + NEWGAME_ROW_NATION * NEWGAME_ROW_H + 5 };
                menu_input(KEY_TOUCH, 0);
            }
        }
        ui_anim_set_frame((uint32_t)opt.frame);
        if (!strcmp(panel, "menu") && opt.pressed >= 0) {
            picture(panel, start_top, start_bot_pressed);
        } else {
            picture(panel, start_top, menu_draw_bottom);
        }
        return true;
    }

    if (!strcmp(panel, "city") || !strcmp(panel, "citizens") || !strcmp(panel, "buildings")) {
        struct city *pcity = first_city();
        if (!pcity) {
            fprintf(stderr, "preview: no city to open\n");
            return false;
        }
        if (opt.city_size > 0) {
            // Classic limits city growth without Aqueduct (8) and Sewer System (12).
            if (opt.city_size > 8) {
                static const char *const GROWTH_IMPRS[] = { "Aqueduct", "Sewer System" };
                for (size_t k = 0; k < sizeof(GROWTH_IMPRS) / sizeof(GROWTH_IMPRS[0]); k++) {
                    struct impr_type *imp = improvement_by_rule_name(GROWTH_IMPRS[k]);
                    if (imp && !city_has_building(pcity, imp)) {
                        city_add_improvement(pcity, imp);
                    }
                }
            }
            int cur = city_size_get(pcity);
            if (opt.city_size > cur) {
                for (int s = cur + 1; s <= opt.city_size; s++) {
                    city_change_size(pcity, s, get_pov_player(), DEFAULT_SPECIALIST, "preview");
                }
            } else if (opt.city_size < cur) {
                city_change_size(pcity, opt.city_size, get_pov_player(), DEFAULT_SPECIALIST, "preview");
            }
            if (!strcmp(panel, "buildings")) {
                static const char *const IMPRS[] = { "Granary", "Temple", "Library", "Barracks",
                                                     "Marketplace", "City Walls", "Pyramids" };
                for (size_t k = 0; k < sizeof(IMPRS) / sizeof(IMPRS[0]); k++) {
                    struct impr_type *imp = improvement_by_rule_name(IMPRS[k]);
                    if (imp && !city_has_building(pcity, imp)) {
                        city_add_improvement(pcity, imp);
                    }
                }
            }
            auto_arrange_workers(pcity);
            city_refresh(pcity);
        }
        ui_anim_set_frame(0);
        open_city(pcity->id);
        int tab = !strcmp(panel, "citizens") ? CITY_PAGE_CITIZENS
                  : !strcmp(panel, "buildings") ? CITY_PAGE_BUILDINGS
                                                : CITY_PAGE_BUILD;
        s_touch = (touchPosition){ CITY_TAB_X(tab) + 12, CITY_TAB_Y + 10 };
        panel_touch();
        ui_anim_set_frame(0);
        panel_mark_opened();
    } else {
        int i = 0, n = sizeof(PANELS) / sizeof(PANELS[0]);
        while (i < n && strcmp(panel, PANELS[i].name)) i++;
        if (i == n) {
            fprintf(stderr, "preview: no panel \"%s\"\n", panel);
            return false;
        }
        ui_anim_set_frame(0);
        open_panel(PANELS[i].mode);
        if (!strcmp(panel, "techtree")) {
            panel_keys(KEY_Y);
        }
    }
    panel_refresh();
    ui_anim_set_frame((uint32_t)opt.frame);
    picture(panel, panel_draw_top, panel_draw_bottom);
    ui.mode = UI_MAP;
    return true;
}

static void center_on(int x, int y)
{
    view_center_camera(x, y, &ui.cam_x, &ui.cam_y);
}

static void draw_everything(void)
{
    char name[64];
    map_refresh(); // once: centres on the first unit and selects it

    if (opt.showcase) {
        Scene scenes[SHOWCASE_SCENES];
        if (!showcase_setup(scenes)) {
            exit(1);
        }
        if (opt.reveal) {
            map_show_all(get_pov_player());
        }
        for (int i = 0; i < SHOWCASE_SCENES; i++) {
            center_on(scenes[i].x, scenes[i].y);
            ui.unit_id = scenes[i].unit_id;
            ui.sel_x = ui.sel_y = -1;
            map_refresh();
            snprintf(name, sizeof(name), "%s-show%d-%s", view_name(), i + 1, scenes[i].name);
            map_picture(name);
        }
    } else {
        if (opt.reveal) {
            map_show_all(get_pov_player());
        }
        int x, y;
        if (opt.has_tile) {
            center_on(opt.tile_x, opt.tile_y);
        } else if (!find_pov_unit_tile(&x, &y) && first_city()) {
            index_to_native_pos(&x, &y, tile_index(city_tile(first_city())));
            center_on(x, y);
        }
        map_refresh();
        map_picture(view_name());
    }

    for (int i = 0; i < opt.n_panels; i++) {
        if (!panel_picture(opt.panels[i])) {
            exit(1);
        }
    }
}

// --- The game ---------------------------------------------------------------

// The engine calls this when the game ends. No picture needs that.
void freeciv3ds_game_over(void)
{
    fprintf(stderr, "preview: the game ended\n");
    exit(1);
}

void freeciv3ds_next_game(void)
{
}

void freeciv3ds_process_pending_actions(void)
{
    static int first_turn = -1, last_turn = -1;

    if (server_state() != S_S_RUNNING || map_is_empty() || !get_pov_player()) {
        return;
    }
    client_process_pending_actions();
    if (game.info.turn == last_turn) {
        return;
    }
    last_turn = game.info.turn;

    if (first_turn < 0) {
        first_turn = last_turn;
        // Nobody else founds the human player's cities.
        int x, y;
        if (opt.found_city && !s_loaded && find_pov_unit_tile(&x, &y)) {
            freeciv_request_unit_action(select_founder_on_tile(x, y), UNIT_ACTION_CONTEXT);
            client_process_pending_actions();
        }
    }
    if (last_turn - first_turn >= opt.turns) {
        printf("turn %d, %dx%d map\n", last_turn, wld.map.xsize, wld.map.ysize);
        draw_everything();
        fflush(stdout);
        _exit(0);
    }
    force_end_of_sniff = TRUE; // what the A button does
}

// Writes the .serv script the server runs, changed for this run.
static void write_script(const char *from, const char *to)
{
    FILE *in = fopen(from, "r"), *out = fopen(to, "w");
    if (!in || !out) {
        perror(!in ? from : to);
        exit(1);
    }
    char line[1024];
    while (fgets(line, sizeof(line), in)) {
        if (!s_loaded && !strncmp(line, "start", 5)) {
            // The 3DS build only has gzip. rulesetdir resets this, so set it here.
            fprintf(out, "set compresstype LIBZ\n");
            if (opt.seed) {
                fprintf(out, "set mapseed %d\nset gameseed %d\n", opt.seed, opt.seed);
            }
            if (opt.showcase) {
                fprintf(out, "set mapsize XYSIZE\nset xsize 48\nset ysize 32\n");
            }
        }
        fputs(line, out);
    }
    fclose(in);
    fclose(out);
}

static void usage(void)
{
    puts("Usage: scripts/preview.sh [options]\n"
         "  --serv FILE      .serv script for a new game (start.serv; dev.serv is small)\n"
         "  --load SAVE      continue a saved game instead\n"
         "  --turns N        turns to play first (5, with --showcase 0)\n"
         "  --view V         overhead or iso (iso if its sprites exist)\n"
         "  --tile X,Y       centre the map here (default: first unit or city)\n"
         "  --reveal         reveal the whole map (still fogged outside your sight)\n"
         "  --showcase       edit the game so that three screens show nearly everything\n"
         "  --panel NAME     also draw city, citizens, buildings, research, techtree, rates, government,\n"
         "                   diplomacy, treaty, war, treaty-senate, messages, options,\n"
         "                   unitmenu, unitask, victory, defeat, scores, spaceship, menu, load,\n"
         "                   newgame, nations, hotseat, advice, lobby, menu-nosound, menu-fallback, loading, turn-busy,\n"
         "                   turn-saving, turn-banner, toast, move, fight or fight-loss; can be repeated.\n"
         "                   The treaty pictures show the first other player at peace; war has the\n"
         "                   pictures show the first other player at peace; war has the\n"
         "                   question open; treaty-senate has a senate that blocks the cancel\n"
         "  --frame N        animation frame number (60 fps; default 0)\n"
         "  --anim on|off    set Animations option (default on)\n"
         "  --pressed N      show start menu button N (0..2) pressed in\n"
         "  --player-name N  the name of that player for treaty and war\n"
         "  --city-size N    grow/shrink the first city before city/citizens/buildings\n"
         "  --out PREFIX     start of the file names, in tests/build/preview/\n"
         "  --scale N        enlarge the PNGs N times\n"
         "  --seed N         map and game seed (1; 0 picks a random one)\n"
         "  --no-city        don't found a city on the first turn");
}

int main(int argc, char **argv)
{
    static const struct option LONG[] = {
        { "serv", 1, 0, 's' }, { "load", 1, 0, 'l' }, { "turns", 1, 0, 't' },
        { "view", 1, 0, 'v' }, { "tile", 1, 0, 'c' }, { "reveal", 0, 0, 'r' },
        { "showcase", 0, 0, 'S' }, { "panel", 1, 0, 'p' }, { "out", 1, 0, 'o' },
        { "scale", 1, 0, 'x' }, { "seed", 1, 0, 'e' }, { "no-city", 0, 0, 'n' },
        { "player-name", 1, 0, 'N' }, { "city-size", 1, 0, 'Z' },
        { "frame", 1, 0, 'f' }, { "anim", 1, 0, 'a' }, { "pressed", 1, 0, 'P' },
        { "help", 0, 0, 'h' }, { 0 }
    };
    // Set by preview.sh: where to work, and where the .serv files are.
    const char *run_dir = getenv("PREVIEW_RUN_DIR"), *romfs = getenv("PREVIEW_ROMFS");
    const char *out_dir = getenv("PREVIEW_OUT"), *serv = NULL, *load = NULL, *view = NULL;
    const char *prefix = "";
    int c;
    while ((c = getopt_long(argc, argv, "", LONG, NULL)) != -1) {
        switch (c) {
        case 's': serv = optarg; break;
        case 'l': load = optarg; break;
        case 't': opt.turns = atoi(optarg); break;
        case 'v': view = optarg; break;
        case 'c':
            if (sscanf(optarg, "%d,%d", &opt.tile_x, &opt.tile_y) != 2) {
                usage();
                return 2;
            }
            opt.has_tile = true;
            break;
        case 'r': opt.reveal = true; break;
        case 'S': opt.showcase = true; break;
        case 'p':
            if (opt.n_panels < MAX_PANELS) opt.panels[opt.n_panels++] = optarg;
            break;
        case 'o': prefix = optarg; break;
        case 'x': opt.scale = atoi(optarg) > 1 ? atoi(optarg) : 1; break;
        case 'e': opt.seed = atoi(optarg); break;
        case 'n': opt.found_city = false; break;
        case 'N': opt.player_name = optarg; break;
        case 'Z': opt.city_size = atoi(optarg); break;
        case 'f': opt.frame = atoi(optarg); break;
        case 'a':
            opt.has_anim = true;
            if (!strcmp(optarg, "on")) opt.anim_on = true;
            else if (!strcmp(optarg, "off")) opt.anim_on = false;
            else { usage(); return 2; }
            break;
        case 'P': opt.pressed = atoi(optarg); break;
        case 'h': usage(); return 0;
        default: usage(); return 2;
        }
    }
    if (optind < argc || !run_dir || !romfs || !out_dir
        || (view && strcmp(view, "iso") && strcmp(view, "overhead"))) {
        usage();
        return 2;
    }
    if (opt.turns < 0) {
        opt.turns = opt.showcase ? 0 : 5;
    }
    s_loaded = load != NULL;

    static char out_prefix[PATH_MAX], script[PATH_MAX], source[PATH_MAX], save[PATH_MAX];
    snprintf(out_prefix, sizeof(out_prefix), "%s%s%s%s", prefix[0] == '/' ? "" : out_dir,
             prefix[0] == '/' ? "" : "/", prefix,
             prefix[0] && prefix[strlen(prefix) - 1] != '/' ? "-" : "");
    opt.prefix = out_prefix;

    // Files are named relative to the caller's directory, but the server has to
    // run in the run directory.
    if (serv && access(serv, R_OK) != 0) {
        snprintf(source, sizeof(source), "%s/%s", romfs, serv);
    } else if (!serv) {
        snprintf(source, sizeof(source), "%s/%s", romfs, load ? "load.serv" : "start.serv");
    } else if (!realpath(serv, source)) {
        perror(serv);
        return 1;
    }
    snprintf(script, sizeof(script), "%s/preview.serv", run_dir);
    write_script(source, script);
    if (load && !realpath(load, save)) {
        perror(load);
        return 1;
    }

    g_options.anim_on = opt.anim_on;
    setvbuf(stdout, NULL, _IOLBF, 0);
    s_top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    s_bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    render_init();
    g_spriteSheet = C2D_SpriteSheetLoad("romfs:/gfx/sprites.t3x");
    if (!g_spriteSheet) {
        fprintf(stderr, "preview: can't load the sprites in 3ds_port/gfx\n");
        return 1;
    }
    bool iso = render_iso_init();
    if (!iso || (view && !strcmp(view, "overhead"))) {
        if (view && !strcmp(view, "iso")) {
            printf("No isometric sprites, drawing the overhead view\n");
        }
        g_view = VIEW_OVERHEAD;
    }

    if (chdir(run_dir) != 0) {
        perror(run_dir);
        return 1;
    }
    srv_init();
    // Seeds the random numbers now; the script's "set gameseed" comes too late
    // for the nations of the AI players. 0 takes the time, as the client does.
    game.server.seed_setting = opt.seed;
    init_game_seed();
    srvarg.script_filename = script;
    srvarg.port = 5600 + getpid() % 4000;
    if (load) {
        // The server loads saves by name, from its current directory.
        const char *base = strrchr(save, '/') + 1;
        unlink(base);
        if (symlink(save, base) != 0) {
            perror(base);
            return 1;
        }
        snprintf(srvarg.load_filename, sizeof(srvarg.load_filename), "%s", base);
    } else {
        srvarg.ruleset = "classic"; // as in fc3ds_server.c
    }
    srv_main();
    return 1;
}

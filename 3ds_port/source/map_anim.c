#include "map_anim.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui_anim.h"
#include "view.h"

// At most this many events a frame. The engine holds 64, and more would mean a
// frame of its own.
#define EVENTS_PER_TICK 64
#define LABEL_FADE      9    // frames at the end of the label
#define LUNGE_REACH     0.4f // of a tile
#define FADE_END        (MAP_ANIM_HIT_FRAME + MAP_ANIM_FADE_FRAMES)
#define EXPLODE_END     (MAP_ANIM_HIT_FRAME + MAP_ANIM_EXPLODE_STEP * MAP_ANIM_EXPLODE_PICS)

enum { KIND_FREE, KIND_GLIDE, KIND_FIGHT };
enum {
    F_FROM_UNSEEN = 1,  // glide: comes out of the fog
    F_TO_UNSEEN   = 2,  // glide: goes into the fog
    F_LEFT        = 4,  // glide: the leave edit is done
    F_CHAINED     = 8,  // glide: another hop of the same unit is next to it
    F_NO_MOTION   = 16  // fight: animations are off, only the label shows
};

typedef struct {
    int     id;
    int16_t hp, x, y;
    int8_t  owner;
    char    name[24]; // longer than any rule name of the rulesets
} AUnit;

// A glide uses a for the unit and d for the tile it goes to. A fight uses a
// for the attacker and d for the defender.
typedef struct {
    uint8_t  kind, flags;
    int8_t   dx, dy;   // glide: the step. fight: from a to d. Across the seam too
    uint16_t dur;
    uint32_t start;
    AUnit    a, d;
} Slot;

static Slot s_slots[MAP_ANIM_SLOTS]; // under 1 KB
static int  s_map_w, s_map_h, s_pov = -1;
static bool s_wraps_x, s_wraps_y;

void map_anim_reset(void)
{
    memset(s_slots, 0, sizeof(s_slots));
    s_pov = -1;
}

void map_anim_set_world(int map_w, int map_h, bool wraps_x, bool wraps_y, int pov)
{
    s_map_w = map_w;
    s_map_h = map_h;
    s_wraps_x = wraps_x;
    s_wraps_y = wraps_y;
    s_pov = pov;
}

static int elapsed(const Slot *s)
{
    return (int)(int32_t)(ui_anim_frame() - s->start);
}

// The shortest way from a to b on an axis that may wrap.
static int axis_delta(int a, int b, int size, bool wraps)
{
    int d = b - a;
    if (wraps && size > 0) {
        if (d > size / 2) d -= size;
        else if (d < -size / 2) d += size;
    }
    return d;
}

static int clamp_step(int d)
{
    return d < -100 ? -100 : d > 100 ? 100 : d;
}

static void set_unit(AUnit *u, const EventUnit *e)
{
    u->id = e->id;
    u->hp = (int16_t)e->hp;
    u->x = (int16_t)e->x;
    u->y = (int16_t)e->y;
    u->owner = (int8_t)e->owner;
    size_t n = strnlen(e->name, sizeof(u->name) - 1);
    memcpy(u->name, e->name, n);
    u->name[n] = '\0';
}

static void send_edit(const MapAnimHooks *h, MapEditType type, int x, int y, const AUnit *u)
{
    if (!h || !h->edit) return;
    MapEdit e = { .type = type, .x = x, .y = y, .id = u->id, .owner = u->owner };
    snprintf(e.name, sizeof(e.name), "%s", u->name);
    h->edit(&e);
}

static bool seen(const MapAnimHooks *h, int x, int y)
{
    return !h || !h->visibility || h->visibility(x, y) == 2;
}

static Slot *free_slot(void)
{
    for (int i = 0; i < MAP_ANIM_SLOTS; i++) {
        if (s_slots[i].kind == KIND_FREE) return &s_slots[i];
    }
    return NULL;
}

// --- Events -------------------------------------------------------------------

static void start_move(const UnitEvent *ev, bool anim_on, const MapAnimHooks *h)
{
    AUnit u;
    set_unit(&u, &ev->unit);
    int tx = ev->to_x, ty = ev->to_y;
    int dx = axis_delta(u.x, tx, s_map_w, s_wraps_x);
    int dy = axis_delta(u.y, ty, s_map_h, s_wraps_y);
    bool near = abs(dx) <= 1 && abs(dy) <= 1 && (dx || dy);
    bool from_seen = seen(h, u.x, u.y), to_seen = seen(h, tx, ty);
    Slot *s = anim_on && near && (from_seen || to_seen) ? free_slot() : NULL;
    if (!s) {
        // A jump: a teleport, no room, no animations, or nothing to see.
        send_edit(h, MAP_EDIT_LEAVE, u.x, u.y, &u);
        send_edit(h, MAP_EDIT_ARRIVE, tx, ty, &u);
        return;
    }

    // Behind the hops of this unit that are still to run.
    uint32_t start = ui_anim_frame();
    int waiting = 0;
    for (int i = 0; i < MAP_ANIM_SLOTS; i++) {
        Slot *o = &s_slots[i];
        if (o->kind != KIND_GLIDE || o->a.id != u.id) continue;
        waiting++;
        o->flags |= F_CHAINED;
        uint32_t end = o->start + o->dur;
        if ((int32_t)(end - start) > 0) start = end;
    }
    memset(s, 0, sizeof(*s));
    s->kind = KIND_GLIDE;
    s->flags = (waiting ? F_CHAINED : 0) | (from_seen ? 0 : F_FROM_UNSEEN) | (to_seen ? 0 : F_TO_UNSEEN);
    s->dx = (int8_t)dx;
    s->dy = (int8_t)dy;
    s->start = start;
    int dur = MAP_ANIM_GLIDE_FRAMES - 2 * (waiting < 2 ? waiting : 2);
    s->dur = (uint16_t)(dur < MAP_ANIM_GLIDE_MIN ? MAP_ANIM_GLIDE_MIN : dur);
    s->a = u;
    s->d.x = (int16_t)tx;
    s->d.y = (int16_t)ty;
}

static void start_fight(const UnitEvent *ev, bool anim_on, const MapAnimHooks *h)
{
    AUnit a, d;
    set_unit(&a, &ev->unit);
    set_unit(&d, &ev->defender);
    if (!seen(h, a.x, a.y) && !seen(h, d.x, d.y)) {
        return;
    }
    // The loser is not drawn on its tile any more, the fight draws it.
    if (a.hp <= 0) send_edit(h, MAP_EDIT_LEAVE, a.x, a.y, &a);
    if (d.hp <= 0) send_edit(h, MAP_EDIT_LEAVE, d.x, d.y, &d);
    Slot *s = free_slot();
    if (!s) return;
    memset(s, 0, sizeof(*s));
    s->kind = KIND_FIGHT;
    s->flags = anim_on ? 0 : F_NO_MOTION;
    s->dx = (int8_t)clamp_step(axis_delta(a.x, d.x, s_map_w, s_wraps_x));
    s->dy = (int8_t)clamp_step(axis_delta(a.y, d.y, s_map_h, s_wraps_y));
    s->start = ui_anim_frame();
    s->dur = anim_on ? MAP_ANIM_FIGHT_FRAMES : MAP_ANIM_LABEL_FRAMES;
    s->a = a;
    s->d = d;
}

// --- Time ---------------------------------------------------------------------

// Does what is due, oldest first: a hop ends before the next one starts.
static void advance(const MapAnimHooks *h)
{
    int32_t now = (int32_t)ui_anim_frame();
    for (int guard = 0; guard < 4 * MAP_ANIM_SLOTS; guard++) {
        Slot *pick = NULL;
        bool is_end = false;
        int32_t at = 0;
        for (int i = 0; i < MAP_ANIM_SLOTS; i++) {
            Slot *s = &s_slots[i];
            if (s->kind == KIND_FREE) continue;
            int32_t end = (int32_t)(s->start + s->dur) - now;
            int32_t begin = (int32_t)s->start - now;
            bool due_end = end <= 0;
            bool due_begin = s->kind == KIND_GLIDE && !(s->flags & F_LEFT) && begin <= 0;
            if (!due_end && !due_begin) continue;
            int32_t t = due_end ? end : begin;
            if (!pick || t < at || (t == at && due_end && !is_end)) {
                pick = s;
                at = t;
                is_end = due_end;
            }
        }
        if (!pick) return;
        if (pick->kind == KIND_GLIDE) {
            if (!(pick->flags & F_LEFT)) {
                send_edit(h, MAP_EDIT_LEAVE, pick->a.x, pick->a.y, &pick->a);
                pick->flags |= F_LEFT;
            }
            if (is_end) {
                send_edit(h, MAP_EDIT_ARRIVE, pick->d.x, pick->d.y, &pick->a);
                pick->kind = KIND_FREE;
            }
        } else {
            pick->kind = KIND_FREE;
        }
    }
}

void map_anim_tick(bool anim_on, bool show, const MapAnimHooks *hooks)
{
    if (!show) {
        UnitEvent drop;
        for (int i = 0; i < EVENTS_PER_TICK && freeciv_take_unit_event(&drop); i++) {
        }
        memset(s_slots, 0, sizeof(s_slots));
        return;
    }
    advance(hooks);
    UnitEvent ev;
    for (int i = 0; i < EVENTS_PER_TICK && freeciv_take_unit_event(&ev); i++) {
        if (ev.type == UNIT_EVENT_MOVE) {
            start_move(&ev, anim_on, hooks);
        } else if (ev.type == UNIT_EVENT_COMBAT) {
            start_fight(&ev, anim_on, hooks);
        }
    }
    advance(hooks);
}

bool map_anim_active(void)
{
    for (int i = 0; i < MAP_ANIM_SLOTS; i++) {
        if (s_slots[i].kind != KIND_FREE) return true;
    }
    return false;
}

// --- What the map must leave out ----------------------------------------------

static bool attacker_drawn(const Slot *s, int e)
{
    if (s->flags & F_NO_MOTION) return false;
    return e < MAP_ANIM_LUNGE_FRAMES || (s->a.hp <= 0 && e < FADE_END);
}

static bool defender_drawn(const Slot *s, int e)
{
    return !(s->flags & F_NO_MOTION) && s->d.hp <= 0 && e < FADE_END;
}

bool map_anim_hides(int unit_id)
{
    for (int i = 0; i < MAP_ANIM_SLOTS; i++) {
        const Slot *s = &s_slots[i];
        if (s->kind == KIND_GLIDE && s->a.id == unit_id) return true;
        if (s->kind == KIND_FIGHT) {
            int e = elapsed(s);
            if (s->a.id == unit_id && attacker_drawn(s, e)) return true;
            if (s->d.id == unit_id && defender_drawn(s, e)) return true;
        }
    }
    return false;
}

int map_anim_units_left(int num_units, int top_id, bool *show_top)
{
    *show_top = !map_anim_hides(top_id);
    return *show_top || num_units <= 0 ? num_units : num_units - 1;
}

// --- The cache ----------------------------------------------------------------

void map_edit_apply(TileInfo *info, const MapEdit *e)
{
    if (e->type == MAP_EDIT_LEAVE) {
        if (info->num_units <= 0) return;
        if (info->unit_id == e->id) {
            if (info->num_units <= 1) {
                info->num_units = 0;
                info->unit_owner = -1;
                info->unit_id = -1;
                info->unit_name[0] = '\0';
                info->city_occupied = false;
            } else {
                // Who is under it is not known: the sprite stays as it is.
                info->num_units--;
                info->unit_id = -1;
            }
        } else if (info->num_units > 1) {
            info->num_units--;
        }
        return;
    }
    if (info->visibility != 2) return;
    // The map was read again while the unit was on its way, so it is there already.
    if (info->num_units > 0 && info->unit_id == e->id) return;
    if (info->num_units <= 0 || info->unit_owner < 0) {
        info->num_units = 1;
        info->unit_owner = e->owner;
        info->unit_id = e->id;
        snprintf(info->unit_name, sizeof(info->unit_name), "%s", e->name);
        if (info->city_owner >= 0) info->city_occupied = true;
    } else {
        info->num_units++;
    }
}

// --- Drawing ------------------------------------------------------------------

static void tile_origin(int x, int y, int cam_x, int cam_y, float *ox, float *oy)
{
    int bw = g_view == VIEW_ISO ? ISO_TILE_W : OVERHEAD_TILE_PX;
    int bh = g_view == VIEW_ISO ? ISO_TILE_H : OVERHEAD_TILE_PX;
    int kmax = s_wraps_x && s_map_w > 0 ? 2 : 0;
    int jmax = s_wraps_y && s_map_h > 0 ? 2 : 0;
    long best = -1;
    for (int j = -jmax; j <= jmax; j++) {
        for (int k = -kmax; k <= kmax; k++) {
            int wx, wy;
            view_tile_to_world(x + k * s_map_w, y + j * s_map_h, &wx, &wy);
            int sx = wx - cam_x, sy = wy - cam_y;
            long d = labs((long)sx + bw / 2 - 160) + labs((long)sy + bh / 2 - 120);
            if (best < 0 || d < best) {
                best = d;
                *ox = (float)sx;
                *oy = (float)sy;
            }
        }
    }
}

// The screen distance of a step of dx, dy tiles.
static void step_px(int x, int y, int dx, int dy, float *px, float *py)
{
    int ax, ay, bx, by;
    view_tile_to_world(x, y, &ax, &ay);
    view_tile_to_world(x + dx, y + dy, &bx, &by);
    *px = (float)(bx - ax);
    *py = (float)(by - ay);
}

static int sign(int v) { return v < 0 ? -1 : v > 0; }

static bool push(MapDraw *out, int *n, int max, MapDraw d)
{
    if (*n >= max) return false;
    out[(*n)++] = d;
    return true;
}

static void draw_glide(const Slot *s, int cam_x, int cam_y, MapDraw *out, int *n, int max)
{
    if (elapsed(s) < 0 || elapsed(s) >= s->dur) {
        return; // waits for the hop before it, or is over and the next one draws
    }
    float px, py, sx, sy;
    tile_origin(s->a.x, s->a.y, cam_x, cam_y, &px, &py);
    step_px(s->a.x, s->a.y, s->dx, s->dy, &sx, &sy);
    float lin = ui_anim_progress(s->start, s->dur);
    float t = (s->flags & F_CHAINED) ? lin : ui_anim_ease_in_out(lin);
    float along = t, alpha = 1.0f;
    if ((s->flags & F_FROM_UNSEEN) && !(s->flags & F_TO_UNSEEN)) {
        along = 0.5f + 0.5f * t; // appears at the edge of the tile
        alpha = lin;
    } else if ((s->flags & F_TO_UNSEEN) && !(s->flags & F_FROM_UNSEEN)) {
        along = 0.5f * t;        // goes away at the edge
        alpha = 1.0f - lin;
    }
    MapDraw d = { .kind = MAP_DRAW_UNIT, .x = px + sx * along, .y = py + sy * along,
                  .alpha = alpha, .owner = s->a.owner, .name = s->a.name };
    push(out, n, max, d);
}

static float fade_alpha(int e)
{
    if (e <= MAP_ANIM_HIT_FRAME) return 1.0f;
    float a = 1.0f - (float)(e - MAP_ANIM_HIT_FRAME) / (float)MAP_ANIM_FADE_FRAMES;
    return a < 0.0f ? 0.0f : a;
}

static void draw_fight(const Slot *s, int cam_x, int cam_y, MapDraw *out, int *n, int max)
{
    int e = elapsed(s);
    if (e < 0) e = 0;
    float ax, ay, sx, sy;
    tile_origin(s->a.x, s->a.y, cam_x, cam_y, &ax, &ay);
    step_px(s->a.x, s->a.y, s->dx, s->dy, &sx, &sy);
    float dxp = ax + sx, dyp = ay + sy; // the defender's tile
    bool loser_a = s->a.hp <= 0, loser_d = s->d.hp <= 0;
    bool motion = !(s->flags & F_NO_MOTION);

    float lunge = 0.0f, lx = 0.0f, ly = 0.0f;
    if (e < MAP_ANIM_LUNGE_FRAMES) {
        float lt = (float)e / (float)MAP_ANIM_LUNGE_FRAMES;
        lunge = LUNGE_REACH * 4.0f * lt * (1.0f - lt); // out and back
    }
    step_px(s->a.x, s->a.y, sign(s->dx), sign(s->dy), &lx, &ly);
    float apx = ax + lx * lunge, apy = ay + ly * lunge;

    // Draw the defender before the lunging attacker so alpha-0 pixels of the
    // attacker's sprite box never depth-clip the defender behind it.
    if (motion && defender_drawn(s, e)) {
        MapDraw d = { .kind = MAP_DRAW_UNIT, .x = dxp, .y = dyp, .alpha = fade_alpha(e),
                      .owner = s->d.owner, .name = s->d.name };
        push(out, n, max, d);
    }
    if (motion && attacker_drawn(s, e)) {
        MapDraw d = { .kind = MAP_DRAW_UNIT, .x = apx, .y = apy,
                      .alpha = loser_a ? fade_alpha(e) : 1.0f,
                      .front = e < MAP_ANIM_LUNGE_FRAMES,
                      .owner = s->a.owner, .name = s->a.name };
        push(out, n, max, d);
    }
    if (motion && (loser_a || loser_d) && e >= MAP_ANIM_HIT_FRAME && e < EXPLODE_END) {
        MapDraw d = { .kind = MAP_DRAW_EXPLOSION, .alpha = 1.0f,
                      .frame = (e - MAP_ANIM_HIT_FRAME) / MAP_ANIM_EXPLODE_STEP };
        // Follow a losing attacker so the blast lands on its lunging body.
        d.x = loser_d ? dxp : apx;
        d.y = loser_d ? dyp : apy;
        push(out, n, max, d);
    }

    // The label: over the winner. With no winner over the defender, in white.
    int le = e - (motion ? MAP_ANIM_HIT_FRAME : 0);
    if (le >= 0 && le < MAP_ANIM_LABEL_FRAMES) {
        const AUnit *w = loser_d ? &s->a : &s->d;
        bool over_attacker = loser_d && !loser_a;
        MapDraw d = { .kind = MAP_DRAW_LABEL, .hp = w->hp, .alpha = 1.0f, .tone = MAP_LABEL_NEUTRAL };
        d.x = over_attacker ? ax : dxp;
        d.y = over_attacker ? ay : dyp;
        if (loser_a != loser_d && s_pov >= 0) {
            if (w->owner == s_pov) d.tone = MAP_LABEL_WIN;
            else if ((loser_a ? s->a.owner : s->d.owner) == s_pov) d.tone = MAP_LABEL_LOSS;
        }
        int left = MAP_ANIM_LABEL_FRAMES - le;
        if (left < LABEL_FADE) d.alpha = (float)left / (float)LABEL_FADE;
        d.rise = 8.0f * ui_anim_ease_out(le / 20.0f);
        push(out, n, max, d);
    }
}

int map_anim_draw_list(int cam_x, int cam_y, MapDraw *out, int max)
{
    int n = 0;
    for (int i = 0; i < MAP_ANIM_SLOTS; i++) {
        const Slot *s = &s_slots[i];
        if (s->kind == KIND_GLIDE) draw_glide(s, cam_x, cam_y, out, &n, max);
        else if (s->kind == KIND_FIGHT) draw_fight(s, cam_x, cam_y, out, &n, max);
    }
    return n;
}

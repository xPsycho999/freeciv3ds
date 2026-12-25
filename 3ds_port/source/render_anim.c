#include "render_anim.h"

#include <stdio.h>

#include "render.h"
#include "render_iso.h"
#include "sprites.h"
#include "view.h"

#define TEXT_SCALE 0.4f
#define TEXT_H     12 // a line of the system font at TEXT_SCALE
#define LABEL_GAP  3

_Static_assert(ANIM_Z_UNIT > 0.75f && ANIM_Z_LABEL + 0.001f < 0.9f,
               "the animations are above the map, and below the buttons and the turn banner");

// What each kind costs in sprites and rectangles.
#define COST_UNIT      4
#define COST_EXPLOSION 1
#define COST_LABEL     6

static C2D_TextBuf s_buf;
static C2D_Text    s_digits[10], s_hp;
static float       s_digit_w[10], s_hp_w;

// Parsing text is slow: the digits and "HP" are parsed once.
static void init_text(void)
{
    if (s_buf) {
        return;
    }
    s_buf = C2D_TextBufNew(32);
    for (int i = 0; i < 10; i++) {
        const char str[2] = { (char)('0' + i), '\0' };
        C2D_TextParse(&s_digits[i], s_buf, str);
        C2D_TextOptimize(&s_digits[i]);
        C2D_TextGetDimensions(&s_digits[i], TEXT_SCALE, TEXT_SCALE, &s_digit_w[i], NULL);
    }
    C2D_TextParse(&s_hp, s_buf, "HP");
    C2D_TextOptimize(&s_hp);
    C2D_TextGetDimensions(&s_hp, TEXT_SCALE, TEXT_SCALE, &s_hp_w, NULL);
}

u32 render_anim_alpha(u32 color, float alpha)
{
    if (alpha >= 1.0f) {
        return color;
    }
    u32 a = (u32)((float)(color >> 24) * (alpha < 0.0f ? 0.0f : alpha));
    return (color & 0x00FFFFFFu) | (a << 24);
}

static void draw_label(const MapDraw *d)
{
    init_text();
    int hp = d->hp < 0 ? 0 : d->hp > 999 ? 999 : d->hp;
    int digits[3], n = 0;
    do {
        digits[n++] = hp % 10;
        hp /= 10;
    } while (hp > 0);
    float w = s_hp_w + LABEL_GAP;
    for (int i = 0; i < n; i++) w += s_digit_w[digits[i]];

    bool iso = g_view == VIEW_ISO;
    float x = d->x + (iso ? ISO_TILE_W / 2 : OVERHEAD_TILE_PX / 2) - w / 2;
    float y = d->y + (iso ? -18 : -14) - d->rise;
    u32 color = d->tone == MAP_LABEL_WIN  ? C2D_Color32(0x60, 0xE8, 0x60, 0xFF)
              : d->tone == MAP_LABEL_LOSS ? C2D_Color32(0xFF, 0x58, 0x50, 0xFF)
                                          : C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    color = render_anim_alpha(color, d->alpha);
    C2D_DrawRectSolid(x - 2, y, ANIM_Z_LABEL, w + 4, TEXT_H,
                      render_anim_alpha(C2D_Color32(0, 0, 0, 0xB0), d->alpha));
    float tx = x;
    for (int i = n - 1; i >= 0; i--) {
        C2D_DrawText(&s_digits[digits[i]], C2D_WithColor, tx, y, ANIM_Z_LABEL + 0.001f,
                     TEXT_SCALE, TEXT_SCALE, color);
        tx += s_digit_w[digits[i]];
    }
    C2D_DrawText(&s_hp, C2D_WithColor, tx + LABEL_GAP, y, ANIM_Z_LABEL + 0.001f,
                 TEXT_SCALE, TEXT_SCALE, color);
}

static void draw_explosion(const MapDraw *d)
{
    if (!g_spriteSheet) {
        return;
    }
    static const int pics[MAP_ANIM_EXPLODE_PICS] = {
        sprites_explode_unit_0_idx, sprites_explode_unit_1_idx, sprites_explode_unit_2_idx,
        sprites_explode_unit_3_idx, sprites_explode_unit_4_idx,
    };
    int f = d->frame < 0 ? 0 : d->frame >= MAP_ANIM_EXPLODE_PICS ? MAP_ANIM_EXPLODE_PICS - 1 : d->frame;
    bool iso = g_view == VIEW_ISO;
    // On the unit: in the isometric view it stands in the lower half of its box.
    C2D_DrawImageAt(C2D_SpriteSheetGetImage(g_spriteSheet, pics[f]),
                    d->x + (iso ? 17 : 0), d->y + (iso ? -2 : 0), ANIM_Z_EXPLOSION, NULL, 1.0f, 1.0f);
}

void render_anim_draw(int cam_x, int cam_y, AnimUnitFn unit)
{
    if (!map_anim_active()) {
        return;
    }
    MapDraw list[12];
    int n = map_anim_draw_list(cam_x, cam_y, list, 12), budget = ANIM_MAX_OBJECTS;
    // The units first: one that is left out would be missing for the whole fight.
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < n; i++) {
            const MapDraw *d = &list[i];
            int cost = d->kind == MAP_DRAW_UNIT ? COST_UNIT
                     : d->kind == MAP_DRAW_EXPLOSION ? COST_EXPLOSION : COST_LABEL;
            if ((d->kind == MAP_DRAW_UNIT) != (pass == 0) || cost > budget) {
                continue;
            }
            budget -= cost;
            if (d->kind == MAP_DRAW_UNIT) unit(d);
            else if (d->kind == MAP_DRAW_EXPLOSION) draw_explosion(d);
            else draw_label(d);
        }
    }
}

// --- The cache of the current view ------------------------------------------------

static int hook_visibility(int x, int y)
{
    return g_view == VIEW_ISO && render_iso_ready() ? render_iso_probe(x, y)
                                                    : render_bottom_probe(x, y);
}

static void hook_edit(const MapEdit *e)
{
    if (g_view == VIEW_ISO && render_iso_ready()) {
        render_iso_cache_edit(e);
    } else {
        render_bottom_cache_edit(e);
    }
}

const MapAnimHooks *render_anim_hooks(void)
{
    static const MapAnimHooks hooks = { .visibility = hook_visibility, .edit = hook_edit };
    return &hooks;
}

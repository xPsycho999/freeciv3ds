// Checks 3ds_port/source/view.c on a PC. Run it with scripts/check.sh.
#include <stdio.h>

#include "view.h"

static int s_checks, s_failures;
#define CHECK(cond, ...) do { \
    s_checks++; \
    if (!(cond)) { s_failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); \
                   printf(__VA_ARGS__); putchar('\n'); } \
} while (0)

// Points inside a diamond, away from its edges, belong to its tile.
static void test_round_trip(void)
{
    for (int y = -20; y <= 20; y++) {
        for (int x = -20; x <= 20; x++) {
            int wx, wy, cx, cy;
            view_tile_to_world(x, y, &wx, &wy);
            int w = g_view == VIEW_ISO ? ISO_TILE_W : OVERHEAD_TILE_PX;
            int h = g_view == VIEW_ISO ? ISO_TILE_H : OVERHEAD_TILE_PX;
            const int at[5][2] = { { w / 2, h / 2 }, { w / 2, 2 }, { w / 2, h - 2 },
                                   { 4, h / 2 }, { w - 4, h / 2 } };
            for (int i = 0; i < 5; i++) {
                view_world_to_tile(wx + at[i][0], wy + at[i][1], &cx, &cy);
                CHECK(cx == x && cy == y, "view %d: tile (%d,%d) point %d gives (%d,%d)",
                      g_view, x, y, i, cx, cy);
            }
            view_center_camera(x, y, &cx, &cy);
            view_world_to_tile(cx + 160, cy + 120, &cx, &cy);
            CHECK(cx == x && cy == y, "view %d: the camera misses (%d,%d)", g_view, x, y);
        }
    }
}

// With by_map false, a press must move that way on the screen. With by_map true,
// it must move that way on the map, in both views.
static void test_directions(void)
{
    static const int step[8][2] = { { 0, -1 }, { 1, -1 }, { 1, 0 }, { 1, 1 },
                                    { 0, 1 }, { -1, 1 }, { -1, 0 }, { -1, -1 } };
    for (int d = 0; d < 8; d++) {
        MoveDir m = view_dpad_to_map_dir((MoveDir)d, false);
        int x0, y0, x1, y1;
        view_tile_to_world(0, 0, &x0, &y0);
        view_tile_to_world(step[m][0], step[m][1], &x1, &y1);
        int dx = (x1 > x0) - (x1 < x0), dy = (y1 > y0) - (y1 < y0);
        CHECK(dx == step[d][0] && dy == step[d][1], "view %d: direction %d moves (%d,%d)",
              g_view, d, dx, dy);
        m = view_dpad_to_map_dir((MoveDir)d, true);
        CHECK(m == (MoveDir)d, "view %d: map direction %d gives %d", g_view, d, m);
    }
}

typedef struct { int n, last_sy, covered[240][320]; } Seen;
static Seen s_seen;

static void see(int x, int y, int sx, int sy, void *ctx)
{
    Seen *s = ctx;
    CHECK(sy >= s->last_sy, "tile (%d,%d) is not in back to front order", x, y);
    s->last_sy = sy;
    s->n++;
    for (int py = sy < 0 ? 0 : sy; py < sy + ISO_TILE_H && py < 240; py++) {
        for (int px = sx < 0 ? 0 : sx; px < sx + ISO_TILE_W && px < 320; px++) {
            int tx, ty;
            view_world_to_tile(px - 1000, py + 77, &tx, &ty);
            if (tx == x && ty == y) s->covered[py][px]++;
        }
    }
}

// Every pixel of the screen belongs to exactly one visited tile.
static void test_visible(void)
{
    s_seen = (Seen){ .last_sy = -10000 };
    view_iso_visible(-1000, 77, 320, 240, 16, see, &s_seen);
    int bad = 0;
    for (int y = 0; y < 240; y++) {
        for (int x = 0; x < 320; x++) bad += s_seen.covered[y][x] != 1;
    }
    CHECK(bad == 0, "%d pixels are not covered by exactly one tile", bad);
    CHECK(s_seen.n < 150, "%d tiles for one screen", s_seen.n);
}

int main(void)
{
    for (int v = VIEW_OVERHEAD; v <= VIEW_ISO; v++) {
        g_view = (ViewMode)v;
        test_round_trip();
        test_directions();
    }
    test_visible();
    int v = -1;
    CHECK(view_wrap(&v, 48, true) && v == 47, "-1 wraps to %d", v);
    v = -1;
    CHECK(!view_wrap(&v, 48, false), "-1 is on a map that doesn't wrap");
    printf("%s: %d checks, %d failed\n", s_failures ? "FAILED" : "OK", s_checks, s_failures);
    return s_failures != 0;
}

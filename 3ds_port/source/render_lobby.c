#include "render_lobby.h"

#include <stdio.h>
#include <string.h>

#include "render.h"

static C2D_TextBuf s_textBuf;

static void ensure_textbuf(void)
{
    if (!s_textBuf) {
        s_textBuf = C2D_TextBufNew(4096);
    }
}

static void clear_buf(void)
{
    ensure_textbuf();
    C2D_TextBufClear(s_textBuf);
}

static float slide_x(void)
{
    return render_slide_x();
}

static void b_rect(float x, float y, float w, float h, u32 color)
{
    C2D_DrawRectSolid(x + slide_x(), y, 0.7f, w, h, color);
}

static void t_rect(float x, float y, float w, float h, u32 color)
{
    C2D_DrawRectSolid(x, y, 0.0f, w, h, color);
}

static void draw_text_raw(float x, float y, float z, float scale, float max_w,
                          u32 color, const char *str)
{
    if (!str || !str[0]) {
        return;
    }
    C2D_Text txt;
    float w = 0.0f;
    C2D_TextParse(&txt, s_textBuf, str);
    C2D_TextOptimize(&txt);
    C2D_TextGetDimensions(&txt, scale, scale, &w, NULL);
    if (max_w > 0.0f && w > max_w) {
        scale *= max_w / w;
    }
    C2D_DrawText(&txt, C2D_WithColor, x, y, z, scale, scale, color);
}

static void draw_text_right(float right_x, float y, float z, float scale, float max_w,
                            u32 color, const char *str)
{
    if (!str || !str[0]) {
        return;
    }
    C2D_Text txt;
    float w = 0.0f;
    C2D_TextParse(&txt, s_textBuf, str);
    C2D_TextOptimize(&txt);
    C2D_TextGetDimensions(&txt, scale, scale, &w, NULL);
    if (max_w > 0.0f && w > max_w) {
        scale *= max_w / w;
        w = max_w;
    }
    C2D_DrawText(&txt, C2D_WithColor, right_x - w, y, z, scale, scale, color);
}

static void draw_text_center(float x, float y, float w, float h, float z,
                             float scale, u32 color, const char *str)
{
    if (!str || !str[0]) {
        return;
    }
    C2D_Text txt;
    float tw = 0.0f, th = 0.0f;
    C2D_TextParse(&txt, s_textBuf, str);
    C2D_TextOptimize(&txt);
    C2D_TextGetDimensions(&txt, scale, scale, &tw, &th);
    if (tw > w - 8.0f && w > 8.0f) {
        float k = (w - 8.0f) / tw;
        scale *= k;
        tw *= k;
        th *= k;
    }
    C2D_DrawText(&txt, C2D_WithColor, x + (w - tw) * 0.5f,
                 y + (h - th) * 0.5f, z, scale, scale, color);
}

static void t_text(float x, float y, float scale, float max_w, u32 color, const char *str)
{
    draw_text_raw(x, y, 0.0f, scale, max_w, color, str);
}

static void t_text_right(float right_x, float y, float scale, float max_w, u32 color, const char *str)
{
    draw_text_right(right_x, y, 0.0f, scale, max_w, color, str);
}

static void b_text(float x, float y, float scale, float max_w, u32 color, const char *str)
{
    draw_text_raw(x + slide_x(), y, 0.7f, scale, max_w, color, str);
}

static void b_text_right(float right_x, float y, float scale, float max_w, u32 color, const char *str)
{
    draw_text_right(right_x + slide_x(), y, 0.7f, scale, max_w, color, str);
}

static void b_text_center(float x, float y, float w, float h, float scale, u32 color, const char *str)
{
    draw_text_center(x + slide_x(), y, w, h, 0.7f, scale, color, str);
}

// Word-wraps short sentences across up to max_lines lines without splitting words.
static float draw_wrapped(float x, float y, float z, float scale, float max_w,
                          float line_h, int max_lines, u32 color, const char *text)
{
    if (!text || !text[0]) {
        return y;
    }
    char line[128];
    const char *p = text;
    for (int l = 0; l < max_lines && *p; l++) {
        while (*p == ' ') p++;
        if (!*p) break;

        size_t best_len = 0;
        size_t cur = 0;
        while (p[cur]) {
            if (p[cur] == '\n') {
                best_len = cur;
                break;
            }
            size_t word_end = cur;
            while (p[word_end] && p[word_end] != ' ' && p[word_end] != '\n') word_end++;
            if (word_end >= sizeof(line)) {
                word_end = sizeof(line) - 1;
            }
            memcpy(line, p, word_end);
            line[word_end] = '\0';
            C2D_Text txt;
            float w = 0.0f;
            C2D_TextParse(&txt, s_textBuf, line);
            C2D_TextOptimize(&txt);
            C2D_TextGetDimensions(&txt, scale, scale, &w, NULL);
            if (w <= max_w || best_len == 0) {
                best_len = word_end;
                cur = word_end;
                while (p[cur] == ' ') cur++;
                if (!p[cur]) break;
                if (p[cur] == '\n') break;
            } else {
                break;
            }
        }
        if (best_len == 0) break;
        if (l == max_lines - 1 && p[best_len]) {
            // Last line: fit whatever remains if needed.
            size_t rem = strlen(p);
            if (rem >= sizeof(line)) rem = sizeof(line) - 1;
            memcpy(line, p, rem);
            line[rem] = '\0';
            draw_text_raw(x, y, z, scale, max_w, color, line);
            y += line_h;
            break;
        }
        memcpy(line, p, best_len);
        line[best_len] = '\0';
        draw_text_raw(x, y, z, scale, max_w, color, line);
        y += line_h;
        p += best_len;
        if (*p == '\n') p++;
    }
    return y;
}

static void draw_top_header(const char *title, const char *right_text, u32 right_color)
{
    u32 white  = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    u32 steel  = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);
    u32 border = C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF);
    t_rect(0, 0, 400, 30, steel);
    t_rect(0, 30, 400, 2, border);
    t_text(8, 5, 0.80f, 270.0f, white, title);
    if (right_text && right_text[0]) {
        t_text_right(392, 8, 0.48f, 115.0f, right_color, right_text);
    }
}

static void draw_bottom_shell(const char *title, const char *hint, const char *back_label)
{
    u32 white = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim   = C2D_Color32(0xA0, 0xA8, 0xB4, 0xFF);
    u32 steel = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);

    b_rect(0, 0, 320, 240, C2D_Color32(0x10, 0x16, 0x20, 0xE8));
    b_rect(0, 0, 320, PANEL_HEADER_H, steel);
    b_text(8, 5, 0.60f, 304.0f, white, title);

    b_rect(0, PANEL_FOOTER_Y, 320, 240 - PANEL_FOOTER_Y, C2D_Color32(0x20, 0x20, 0x20, 0xFF));
    if (hint && hint[0]) {
        b_text(8, PANEL_FOOTER_Y + 8, 0.40f, 232.0f, dim, hint);
    }
    if (back_label && back_label[0]) {
        b_text_right(312, PANEL_FOOTER_Y + 6, 0.55f, 80.0f, white, back_label);
    }
}

static void draw_scrollbar(int total, int visible, int scroll, float y, float h)
{
    if (total <= visible || visible <= 0) {
        return;
    }
    float thumb_h = h * visible / total;
    if (thumb_h < 12.0f) thumb_h = 12.0f;
    float max_scroll = (float)(total - visible);
    float thumb_y = y + (h - thumb_h) * (scroll / max_scroll);
    b_rect(312, y, 4, h, C2D_Color32(0x28, 0x28, 0x28, 0xFF));
    b_rect(312, thumb_y, 4, thumb_h, C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF));
}

static int count_taken(const MpLobby *lobby)
{
    int n = 0;
    for (int i = 0; i < MP_MAX_SEATS; i++) {
        if (lobby->seats[i].taken) n++;
    }
    return n;
}

static int count_guests_not_ready(const MpLobby *lobby, int *guests_out)
{
    int guests = 0, waiting = 0;
    for (int i = 1; i < MP_MAX_SEATS; i++) {
        if (lobby->seats[i].taken) {
            guests++;
            if (!lobby->seats[i].ready) waiting++;
        }
    }
    if (guests_out) *guests_out = guests;
    return waiting;
}

static const char *network_label(MpNetwork network)
{
    return network == NET_LOCAL ? "Local wireless (experimental)" : "Wi-Fi";
}

// --- Choose screen -----------------------------------------------------------

void render_lobby_choose_top(MpNetwork network, int selected, const char *err)
{
    clear_buf();
    u32 white  = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    u32 dim    = C2D_Color32(0xC0, 0xCE, 0xDC, 0xFF);
    u32 accent = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    u32 warn   = C2D_Color32(0xFF, 0xA0, 0x70, 0xFF);

    draw_top_header("Multiplayer", network == NET_LOCAL ? "Local (exp.)" : "Wi-Fi",
                    network == NET_LOCAL ? accent : dim);

    const char *heading = "";
    const char *help1 = "";
    const char *help2 = "";
    if (selected == 0) {
        heading = "Host a game";
        help1 = "Open a lobby for up to 3 guests.";
        help2 = "You pick the map, rules, or a saved game.";
    } else if (selected == 1) {
        heading = "Join a game";
        help1 = "Find a host on the same network and join.";
        help2 = network == NET_WLAN ? "If search finds nothing, enter the host address."
                                    : "Wait until your host appears in the list.";
    } else {
        heading = "Network";
        if (network == NET_LOCAL) {
            help1 = "Connects directly between consoles. Needs no router.";
            help2 = "Experimental: not tested on real hardware yet.";
        } else {
            help1 = "Connects through a Wi-Fi router.";
            help2 = "All consoles must be on the same network.";
        }
    }

    t_text(12, 44, 0.65f, 376.0f, accent, heading);
    t_text(12, 70, 0.50f, 376.0f, white, help1);
    t_text(12, 92, 0.50f, 376.0f,
           (selected == 2 && network == NET_LOCAL) ? accent : dim, help2);

    t_rect(12, 128, 376, 1, C2D_Color32(0x40, 0x54, 0x68, 0xFF));
    t_text(12, 140, 0.48f, 100.0f, dim, "Network:");
    t_text(102, 140, 0.48f, 286.0f, network == NET_LOCAL ? accent : white, network_label(network));

    if (err && err[0]) {
        t_text(12, 174, 0.48f, 376.0f, warn, err);
    } else {
        t_text(12, 174, 0.46f, 376.0f, dim, "2 to 4 consoles can play one game.");
        t_text(12, 194, 0.46f, 376.0f, dim, "All consoles need the same game version.");
    }
}

void render_lobby_choose(MpNetwork network, int selected, const char *err)
{
    clear_buf();
    u32 white  = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim    = C2D_Color32(0xA0, 0xA8, 0xB4, 0xFF);
    u32 accent = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    u32 steel  = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);
    u32 bg     = C2D_Color32(0x20, 0x30, 0x44, 0xFF);
    u32 border = C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF);
    u32 warn   = C2D_Color32(0xFF, 0xA0, 0x70, 0xFF);

    draw_bottom_shell("Multiplayer", "D-Pad/tap, A: Choose, B: Back", "Back");

    static const int BTN_Y[2] = { LOBBY_CHOOSE_HOST_Y, LOBBY_CHOOSE_JOIN_Y };
    static const char *const BTN_LABEL[2] = { "Host a game", "Join a game" };
    for (int i = 0; i < 2; i++) {
        bool sel = (selected == i);
        b_rect(LOBBY_CHOOSE_X, BTN_Y[i], LOBBY_CHOOSE_W, LOBBY_CHOOSE_H, sel ? steel : bg);
        b_rect(LOBBY_CHOOSE_X, BTN_Y[i], LOBBY_CHOOSE_W, 2, sel ? accent : border);
        if (sel) {
            b_rect(LOBBY_CHOOSE_X, BTN_Y[i], 3, LOBBY_CHOOSE_H, accent);
        }
        b_text_center(LOBBY_CHOOSE_X, BTN_Y[i], LOBBY_CHOOSE_W, LOBBY_CHOOSE_H,
                      0.60f, sel ? accent : white, BTN_LABEL[i]);
    }

    bool net_sel = (selected == 2);
    b_rect(LOBBY_CHOOSE_X, LOBBY_CHOOSE_NET_Y, LOBBY_CHOOSE_W, LOBBY_CHOOSE_H,
           net_sel ? steel : bg);
    b_rect(LOBBY_CHOOSE_X, LOBBY_CHOOSE_NET_Y, LOBBY_CHOOSE_W, 2, net_sel ? accent : border);
    if (net_sel) {
        b_rect(LOBBY_CHOOSE_X, LOBBY_CHOOSE_NET_Y, 3, LOBBY_CHOOSE_H, accent);
    }
    b_text(LOBBY_CHOOSE_X + 12, LOBBY_CHOOSE_NET_Y + 12, 0.50f, 90.0f,
           net_sel ? accent : white, "Network");
    if (network == NET_LOCAL) {
        b_text_right(LOBBY_CHOOSE_X + LOBBY_CHOOSE_W - 12, LOBBY_CHOOSE_NET_Y + 6,
                     0.50f, 165.0f, net_sel ? accent : white, "Local wireless");
        b_text_right(LOBBY_CHOOSE_X + LOBBY_CHOOSE_W - 12, LOBBY_CHOOSE_NET_Y + 25,
                     0.40f, 165.0f, accent, "experimental");
    } else {
        b_text_right(LOBBY_CHOOSE_X + LOBBY_CHOOSE_W - 12, LOBBY_CHOOSE_NET_Y + 12,
                     0.52f, 165.0f, net_sel ? accent : dim, "Wi-Fi");
    }

    if (err && err[0]) {
        b_text_center(8, 196, 304, 14, 0.38f, warn, err);
    }
}

// --- Join screen -------------------------------------------------------------

void render_lobby_join_top(MpNetwork network, const NetHost *hosts, int count,
                           int selected, bool joining, const char *addr_err)
{
    clear_buf();
    u32 white  = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    u32 dim    = C2D_Color32(0xC0, 0xCE, 0xDC, 0xFF);
    u32 accent = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    u32 green  = C2D_Color32(0x90, 0xE0, 0x90, 0xFF);
    u32 warn   = C2D_Color32(0xFF, 0xA0, 0x70, 0xFF);

    draw_top_header("Join a Game", network == NET_LOCAL ? "Local (exp.)" : "Wi-Fi",
                    network == NET_LOCAL ? accent : dim);

    if (joining) {
        t_text(12, 60, 0.65f, 376.0f, accent, "Joining host...");
        t_text(12, 92, 0.50f, 376.0f, dim, "Press B to cancel.");
        return;
    }

    if (count == 0) {
        t_text(12, 46, 0.60f, 376.0f, accent, "Searching for hosts...");
        t_text(12, 74, 0.48f, 376.0f, dim, "No hosts found yet.");
        t_text(12, 96, 0.46f, 376.0f, dim, "Make sure the host has opened a lobby.");
    } else {
        char head[48];
        snprintf(head, sizeof(head), "%d host%s found", count, count == 1 ? "" : "s");
        t_text(12, 42, 0.56f, 376.0f, accent, head);

        if (selected >= 0 && selected < count) {
            const NetHost *h = &hosts[selected];
            t_text(12, 72, 0.66f, 376.0f, h->same_build ? white : dim,
                   h->name[0] ? h->name : "Host");
            if (h->ip[0]) {
                char ip_line[40];
                snprintf(ip_line, sizeof(ip_line), "Address: %s", h->ip);
                t_text(12, 102, 0.48f, 376.0f, dim, ip_line);
            }
            if (!h->same_build) {
                t_text(12, 128, 0.50f, 376.0f, warn,
                       "Other game version. Cannot join.");
            } else {
                t_text(12, 128, 0.50f, 376.0f, green,
                       "Same version. Press A or tap to join.");
            }
        }
    }

    t_rect(12, 162, 376, 1, C2D_Color32(0x40, 0x54, 0x68, 0xFF));
    if (addr_err && addr_err[0]) {
        t_text(12, 174, 0.48f, 376.0f, warn, addr_err);
    } else if (network == NET_LOCAL) {
        t_text(12, 174, 0.46f, 376.0f, accent,
               "Local wireless: experimental, not tested on real hardware yet.");
    } else {
        t_text(12, 174, 0.46f, 376.0f, dim,
               "If search finds nothing, tap Enter address.");
    }
}

void render_lobby_join(MpNetwork network, const NetHost *hosts, int count,
                       int selected, int scroll, bool joining, const char *addr_err)
{
    clear_buf();
    u32 white  = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim    = C2D_Color32(0xA0, 0xA8, 0xB4, 0xFF);
    u32 gray   = C2D_Color32(0x70, 0x78, 0x84, 0xFF);
    u32 accent = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    u32 steel  = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);
    u32 bg     = C2D_Color32(0x20, 0x30, 0x44, 0xFF);
    u32 bg_dim = C2D_Color32(0x18, 0x20, 0x2C, 0xFF);
    u32 border = C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF);
    u32 warn   = C2D_Color32(0xFF, 0xA0, 0x70, 0xFF);

    draw_bottom_shell("Join a Game", "D-Pad/tap, L/R: page, B: Back", "Back");

    if (joining) {
        b_text_center(12, 82, 296, 40, 0.62f, accent, "Joining host...");
        b_text_center(12, 122, 296, 24, 0.44f, dim, "Please wait, or press B.");
        return;
    }

    b_text(8, 33, 0.42f, 200.0f, network == NET_LOCAL ? accent : dim, network_label(network));
    char found[32];
    snprintf(found, sizeof(found), "%d found", count);
    b_text_right(312, 33, 0.42f, 100.0f, dim, found);

    if (count == 0) {
        b_rect(6, LOBBY_JOIN_LIST_Y, 308, LOBBY_JOIN_ROW_H * LOBBY_JOIN_ROWS, bg_dim);
        b_text_center(12, LOBBY_JOIN_LIST_Y + 24, 296, 26, 0.54f, dim, "Searching for hosts...");
        b_text_center(12, LOBBY_JOIN_LIST_Y + 54, 296, 24, 0.44f, gray, "No hosts found yet.");
    } else {
        bool has_bar = count > LOBBY_JOIN_ROWS;
        float row_w = has_bar ? 302.0f : 308.0f;
        for (int i = 0; i < LOBBY_JOIN_ROWS; i++) {
            int idx = scroll + i;
            if (idx >= count) break;
            const NetHost *h = &hosts[idx];
            float y = LOBBY_JOIN_LIST_Y + i * LOBBY_JOIN_ROW_H;
            bool sel = (idx == selected);
            u32 row_fill = !h->same_build ? bg_dim : (sel ? steel : bg);
            b_rect(6, y, row_w, LOBBY_JOIN_ROW_H - 2, row_fill);
            if (sel) {
                b_rect(6, y, 3, LOBBY_JOIN_ROW_H - 2, h->same_build ? accent : gray);
            }
            float name_max = h->same_build ? (row_w - 20.0f) : (row_w - 108.0f);
            b_text(13, y + 1, 0.46f, name_max,
                   !h->same_build ? gray : (sel ? accent : white),
                   h->name[0] ? h->name : "Host");
            if (!h->same_build) {
                b_text_right(6 + row_w - 6, y + 2, 0.39f, 92.0f, gray, "other version");
            }
            if (h->ip[0]) {
                b_text(13, y + 13, 0.36f, row_w - 20.0f, h->same_build ? dim : gray, h->ip);
            } else {
                b_text(13, y + 13, 0.36f, row_w - 20.0f, h->same_build ? dim : gray, "Local wireless");
            }
        }
        draw_scrollbar(count, LOBBY_JOIN_ROWS, scroll, LOBBY_JOIN_LIST_Y,
                       LOBBY_JOIN_ROW_H * LOBBY_JOIN_ROWS - 2);
    }

    if (addr_err && addr_err[0]) {
        b_text_center(6, 161, 308, 12, 0.36f, warn, addr_err);
    }

    if (network == NET_WLAN) {
        bool addr_sel = (selected == count);
        b_rect(LOBBY_JOIN_ADDR_X, LOBBY_JOIN_ADDR_Y, LOBBY_JOIN_ADDR_W, LOBBY_JOIN_ADDR_H,
               addr_sel ? steel : bg);
        b_rect(LOBBY_JOIN_ADDR_X, LOBBY_JOIN_ADDR_Y, LOBBY_JOIN_ADDR_W, 2,
               addr_sel ? accent : border);
        b_text_center(LOBBY_JOIN_ADDR_X, LOBBY_JOIN_ADDR_Y,
                      LOBBY_JOIN_ADDR_W, LOBBY_JOIN_ADDR_H,
                      0.50f, addr_sel ? accent : white, "Enter address");
    }
}

// --- Lobby screen ------------------------------------------------------------

void render_lobby_top(const MpLobby *lobby, bool can_start)
{
    clear_buf();
    u32 white  = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    u32 dim    = C2D_Color32(0xC0, 0xCE, 0xDC, 0xFF);
    u32 gray   = C2D_Color32(0x70, 0x78, 0x84, 0xFF);
    u32 accent = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    u32 green  = C2D_Color32(0x88, 0xE0, 0x88, 0xFF);
    u32 row_bg = C2D_Color32(0x1C, 0x28, 0x38, 0xFF);
    u32 row_me = C2D_Color32(0x28, 0x42, 0x64, 0xFF);

    draw_top_header("Multiplayer Lobby",
                    lobby->network == NET_LOCAL ? "Local (exp.)" : "Wi-Fi",
                    lobby->network == NET_LOCAL ? accent : dim);

    // Host address or local wireless note
    if (lobby->network == NET_LOCAL) {
        t_text(10, 35, 0.44f, 380.0f, accent, "Local wireless (experimental, untested on hardware)");
    } else if (lobby->address[0]) {
        char addr[48];
        snprintf(addr, sizeof(addr), "Host address: %s", lobby->address);
        t_text(10, 35, 0.46f, 380.0f, accent, addr);
    } else {
        t_text(10, 35, 0.46f, 380.0f, dim, "Network: Wi-Fi");
    }

    bool my_ready = false;
    for (int i = 0; i < MP_MAX_SEATS; i++) {
        const MpSeat *s = &lobby->seats[i];
        float y = 54.0f + i * 26.0f;
        t_rect(8, y, 384, 24, (s->taken && s->me) ? row_me : row_bg);
        if (s->taken && s->me) {
            t_rect(8, y, 3, 24, accent);
            my_ready = s->ready;
        }
        // Seat marker + color square
        t_rect(14, y + 6, 8, 12, s->taken ? owner_color(i) : gray);
        char num[4];
        snprintf(num, sizeof(num), "%d", i + 1);
        t_text(25, y + 5, 0.42f, 12.0f, dim, num);

        if (!s->taken) {
            t_text(40, y + 5, 0.44f, 160.0f, gray, "Open seat");
            continue;
        }

        const char *name = s->name[0] ? s->name : "Player";
        t_text(40, y + 5, 0.45f, 168.0f, s->me ? accent : white, name);
        t_text(214, y + 5, 0.45f, 106.0f, white, newgame_nation_name(s->nation));

        const char *state = (i == 0) ? "Host" : (s->ready ? "Ready" : "Choosing");
        u32 scol = (i == 0) ? accent : (s->ready ? green : dim);
        t_text_right(386, y + 5, 0.44f, 62.0f, scol, state);
    }

    // Settings summary for everyone (especially guests)
    t_rect(8, 162, 384, 1, C2D_Color32(0x40, 0x54, 0x68, 0xFF));
    char line1[128], line2[128];
    if (lobby->save[0]) {
        snprintf(line1, sizeof(line1), "Saved game: %s", lobby->save);
        t_text(10, 168, 0.45f, 380.0f, white, line1);
    } else {
        snprintf(line1, sizeof(line1), "AI: %d   Diff: %s   Map: %s   Land: %s",
                 lobby->game.opponents,
                 newgame_difficulty_name(lobby->game.difficulty),
                 newgame_map_size_name(lobby->game.map_size),
                 newgame_land_name(lobby->game.land));
        t_text(10, 168, 0.44f, 380.0f, dim, line1);
    }

    char ord[32], lim[32], wait[32];
    turn_row_value(&lobby->rules, TURN_ROW_ORDER, ord, sizeof(ord));
    turn_row_value(&lobby->rules, TURN_ROW_LIMIT, lim, sizeof(lim));
    turn_row_value(&lobby->rules, TURN_ROW_WAIT, wait, sizeof(wait));
    snprintf(line2, sizeof(line2), "Turns: %s   Limit: %s   Rest: %s", ord, lim, wait);
    t_text(10, 188, 0.44f, 380.0f, dim, line2);

    // Waiting status bar
    t_rect(0, 212, 400, 28, C2D_Color32(0x14, 0x1C, 0x28, 0xF0));
    char status[96];
    if (lobby->host) {
        int guests = 0;
        int not_ready = count_guests_not_ready(lobby, &guests);
        if (guests == 0) {
            snprintf(status, sizeof(status), "Waiting for at least one guest to join.");
        } else if (not_ready > 0) {
            snprintf(status, sizeof(status), "Waiting for %d guest%s to be ready.",
                     not_ready, not_ready == 1 ? "" : "s");
        } else if (can_start) {
            snprintf(status, sizeof(status), "Everyone is ready. You can start.");
        } else {
            snprintf(status, sizeof(status), "Waiting before start.");
        }
    } else {
        snprintf(status, sizeof(status), "%s",
                 my_ready ? "Ready. Waiting for the host to start."
                          : "Pick a nation and press Ready.");
    }
    t_text(10, 218, 0.46f, 380.0f, can_start && lobby->host ? green : accent, status);
}

static void draw_host_tabs(int active_tab, bool has_save)
{
    u32 white  = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim    = C2D_Color32(0xA0, 0xA8, 0xB4, 0xFF);
    u32 accent = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    u32 steel  = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);
    u32 bg     = C2D_Color32(0x1A, 0x26, 0x36, 0xFF);

    const char *lbl[2] = { "Game", has_save ? "Turns (Saved)" : "Turns & Save" };
    const int xs[2] = { LOBBY_TAB_GAME_X, LOBBY_TAB_RULES_X };
    for (int i = 0; i < 2; i++) {
        bool active = (i == active_tab);
        b_rect(xs[i], LOBBY_TAB_Y, LOBBY_TAB_W, LOBBY_TAB_H, active ? steel : bg);
        if (active) {
            b_rect(xs[i], LOBBY_TAB_Y + LOBBY_TAB_H - 2, LOBBY_TAB_W, 2, accent);
        }
        b_text_center(xs[i], LOBBY_TAB_Y, LOBBY_TAB_W, LOBBY_TAB_H,
                      0.46f, active ? accent : dim, lbl[i]);
    }
    (void)white;
}

static void draw_host_row(float y, float h, bool sel, bool disabled,
                          const char *label, const char *value)
{
    u32 white  = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim    = C2D_Color32(0xA0, 0xA8, 0xB4, 0xFF);
    u32 gray   = C2D_Color32(0x6C, 0x74, 0x80, 0xFF);
    u32 accent = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    u32 steel  = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);
    u32 bg     = C2D_Color32(0x20, 0x30, 0x44, 0xFF);
    u32 bg_dis = C2D_Color32(0x18, 0x20, 0x2C, 0xFF);

    b_rect(6, y, 308, h - 2, disabled ? bg_dis : (sel ? steel : bg));
    if (sel) {
        b_rect(6, y, 3, h - 2, disabled ? gray : accent);
    }
    u32 lcol = disabled ? gray : (sel ? accent : white);
    u32 vcol = disabled ? gray : (sel ? accent : dim);
    float inner_h = h - 2.0f;
    C2D_Text ltxt;
    float lw = 0.0f, lh = 0.0f, lscale = 0.46f;
    C2D_TextParse(&ltxt, s_textBuf, label);
    C2D_TextOptimize(&ltxt);
    C2D_TextGetDimensions(&ltxt, lscale, lscale, &lw, &lh);
    if (lw > 118.0f) {
        float k = 118.0f / lw;
        lscale *= k;
        lh *= k;
    }
    C2D_DrawText(&ltxt, C2D_WithColor, 14.0f + slide_x(), y + (inner_h - lh) * 0.5f,
                 0.7f, lscale, lscale, lcol);

    C2D_Text vtxt;
    float vw = 0.0f, vh = 0.0f, vscale = 0.46f;
    C2D_TextParse(&vtxt, s_textBuf, value);
    C2D_TextOptimize(&vtxt);
    C2D_TextGetDimensions(&vtxt, vscale, vscale, &vw, &vh);
    if (vw > 174.0f) {
        float k = 174.0f / vw;
        vscale *= k;
        vw = 174.0f;
        vh *= k;
    }
    C2D_DrawText(&vtxt, C2D_WithColor, 306.0f - vw + slide_x(), y + (inner_h - vh) * 0.5f,
                 0.7f, vscale, vscale, vcol);
}

void render_lobby_host(const MpLobby *lobby, int tab, int selected, bool can_start)
{
    u32 white  = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 gray   = C2D_Color32(0x70, 0x78, 0x84, 0xFF);
    u32 accent = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    u32 green  = C2D_Color32(0x28, 0x70, 0x38, 0xFF);
    u32 bg_dis = C2D_Color32(0x2A, 0x30, 0x38, 0xFF);
    u32 border = C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF);

    clear_buf();
    if (tab != LOBBY_TAB_RULES) tab = LOBBY_TAB_GAME;
    bool has_save = lobby->save[0] != '\0';

    draw_bottom_shell("Lobby (Host)", "L/R: page  B: Leave", "Leave");
    draw_host_tabs(tab, has_save);

    if (tab == LOBBY_TAB_GAME) {
        NewGameConfig cfg = lobby->game;
        cfg.humans = count_taken(lobby);
        if (cfg.humans < 1) cfg.humans = 1;
        // Show the host's own seat nation on the Nation row.
        for (int i = 0; i < MP_MAX_SEATS; i++) {
            if (lobby->seats[i].taken && lobby->seats[i].me) {
                cfg.nation[0] = lobby->seats[i].nation;
                break;
            }
        }
        static const NewGameRow MAP[LOBBY_GAME_COUNT] = {
            NEWGAME_ROW_NATION,
            NEWGAME_ROW_OPPONENTS,
            NEWGAME_ROW_DIFFICULTY,
            NEWGAME_ROW_MAP_SIZE,
            NEWGAME_ROW_LAND,
        };
        for (int i = 0; i < LOBBY_GAME_COUNT; i++) {
            char val[64];
            if (i == LOBBY_GAME_NATION) {
                snprintf(val, sizeof(val), "%s", newgame_nation_name(cfg.nation[0]));
            } else {
                newgame_row_value(&cfg, MAP[i], val, sizeof(val));
            }
            bool disabled = has_save && i != LOBBY_GAME_NATION;
            draw_host_row(LOBBY_HOST_LIST_Y + i * LOBBY_HOST_GAME_ROW_H,
                          LOBBY_HOST_GAME_ROW_H, i == selected, disabled,
                          newgame_row_label(MAP[i]), val);
        }
    } else {
        for (int i = 0; i < TURN_ROW_COUNT; i++) {
            char val[64];
            turn_row_value(&lobby->rules, (TurnRow)i, val, sizeof(val));
            bool disabled = (i == TURN_ROW_WAIT && lobby->rules.alternate);
            draw_host_row(LOBBY_HOST_LIST_Y + i * LOBBY_HOST_RULE_ROW_H,
                          LOBBY_HOST_RULE_ROW_H, i == selected, disabled,
                          turn_row_label((TurnRow)i), val);
        }
        draw_host_row(LOBBY_HOST_LIST_Y + LOBBY_RULE_SAVE * LOBBY_HOST_RULE_ROW_H,
                      LOBBY_HOST_RULE_ROW_H, selected == LOBBY_RULE_SAVE, false,
                      "Saved game", has_save ? lobby->save : "New game");
    }

    int start_idx = (tab == LOBBY_TAB_GAME) ? LOBBY_GAME_COUNT : LOBBY_RULE_COUNT;
    bool start_sel = (selected == start_idx);
    u32 sbg = can_start ? (start_sel ? C2D_Color32(0x34, 0x8A, 0x48, 0xFF) : green) : bg_dis;
    u32 sbd = start_sel ? (can_start ? accent : border) : (can_start ? C2D_Color32(0x60, 0xC0, 0x70, 0xFF) : gray);
    b_rect(LOBBY_START_X, LOBBY_START_Y, LOBBY_START_W, LOBBY_START_H, sbg);
    b_rect(LOBBY_START_X, LOBBY_START_Y, LOBBY_START_W, 2, sbd);
    if (start_sel) {
        b_rect(LOBBY_START_X, LOBBY_START_Y + LOBBY_START_H - 2, LOBBY_START_W, 2, sbd);
    }
    b_text_center(LOBBY_START_X, LOBBY_START_Y, LOBBY_START_W, LOBBY_START_H,
                  0.62f, can_start ? (start_sel ? accent : white) : gray, "Start");
}

void render_lobby_guest(const MpLobby *lobby, int selected)
{
    clear_buf();
    u32 white  = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim    = C2D_Color32(0xA0, 0xA8, 0xB4, 0xFF);
    u32 accent = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    u32 steel  = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);
    u32 bg     = C2D_Color32(0x20, 0x30, 0x44, 0xFF);
    u32 green  = C2D_Color32(0x28, 0x70, 0x38, 0xFF);
    u32 border = C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF);

    int my_nation = 0;
    bool my_ready = false;
    for (int i = 0; i < MP_MAX_SEATS; i++) {
        if (lobby->seats[i].taken && lobby->seats[i].me) {
            my_nation = lobby->seats[i].nation;
            my_ready = lobby->seats[i].ready;
            break;
        }
    }

    draw_bottom_shell("Lobby (Guest)", "A: Ready, X: Nation, B: Leave", "Leave");

    bool nsel = (selected == 0);
    b_rect(LOBBY_GUEST_X, LOBBY_GUEST_NATION_Y, LOBBY_GUEST_W, LOBBY_GUEST_NATION_H,
           nsel ? steel : bg);
    b_rect(LOBBY_GUEST_X, LOBBY_GUEST_NATION_Y, LOBBY_GUEST_W, 2, nsel ? accent : border);
    if (nsel) b_rect(LOBBY_GUEST_X, LOBBY_GUEST_NATION_Y, 3, LOBBY_GUEST_NATION_H, accent);
    b_text(LOBBY_GUEST_X + 14, LOBBY_GUEST_NATION_Y + 8, 0.50f, 80.0f,
           nsel ? accent : dim, "Nation");
    b_text_right(LOBBY_GUEST_X + LOBBY_GUEST_W - 14, LOBBY_GUEST_NATION_Y + 8,
                 0.58f, 170.0f, nsel ? accent : white, newgame_nation_name(my_nation));
    b_text_center(LOBBY_GUEST_X, LOBBY_GUEST_NATION_Y + 32, LOBBY_GUEST_W, 18,
                  0.40f, dim, "Tap to change");

    bool rsel = (selected == 1);
    u32 rbg = my_ready ? (rsel ? C2D_Color32(0x34, 0x8A, 0x48, 0xFF) : green)
                       : (rsel ? steel : bg);
    u32 rbd = rsel ? accent : (my_ready ? C2D_Color32(0x60, 0xC0, 0x70, 0xFF) : border);
    b_rect(LOBBY_GUEST_X, LOBBY_GUEST_READY_Y, LOBBY_GUEST_W, LOBBY_GUEST_READY_H, rbg);
    b_rect(LOBBY_GUEST_X, LOBBY_GUEST_READY_Y, LOBBY_GUEST_W, 2, rbd);
    if (rsel) b_rect(LOBBY_GUEST_X, LOBBY_GUEST_READY_Y, 3, LOBBY_GUEST_READY_H, rbd);
    b_text_center(LOBBY_GUEST_X, LOBBY_GUEST_READY_Y + 6, LOBBY_GUEST_W, 30,
                  0.78f, rsel ? accent : white, my_ready ? "Ready!" : "Ready");
    b_text_center(LOBBY_GUEST_X, LOBBY_GUEST_READY_Y + 36, LOBBY_GUEST_W, 18,
                  0.40f, my_ready ? white : dim, my_ready ? "Tap to cancel" : "Tap when you are ready");
}

void render_lobby_saves(const SaveFile *files, int n, int scroll, const char *current_save)
{
    clear_buf();
    u32 white  = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim    = C2D_Color32(0xA0, 0xA8, 0xB4, 0xFF);
    u32 accent = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    u32 steel  = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);

    draw_bottom_shell("Saved Game", "D-Pad/tap, B: Back", "Back");
    b_text(8, 42, 0.44f, 304.0f, dim, "Pick a saved game, or New game.");

    int total = 1 + (n > 0 ? n : 0);
    if (n < 0) {
        b_text(8, 68, 0.42f, 304.0f, dim, "Reading the saves...");
    } else if (n == 0) {
        b_text(8, 68, 0.42f, 304.0f, dim, "No saves found.");
    } else if (total > PANEL_ROWS_VISIBLE) {
        int last = scroll + PANEL_ROWS_VISIBLE;
        if (last > total) last = total;
        char range[48];
        snprintf(range, sizeof(range), "Rows %d-%d of %d", scroll + 1, last, total);
        b_text(8, 68, 0.42f, 304.0f, dim, range);
    }

    bool has_bar = total > PANEL_ROWS_VISIBLE;
    float row_w = has_bar ? 302.0f : 312.0f;
    for (int i = 0; i < PANEL_ROWS_VISIBLE; i++) {
        int idx = scroll + i;
        if (idx >= total) break;
        float y = PANEL_LIST_Y + i * PANEL_ROW_H;
        const char *label = (idx == 0) ? "New game" : files[idx - 1].filename;
        bool is_cur = (idx == 0 && (!current_save || !current_save[0]))
                      || (idx > 0 && current_save && !strcmp(current_save, label));
        if (is_cur) {
            b_rect(4, y, row_w, PANEL_ROW_H - 2, steel);
            b_rect(4, y, 3, PANEL_ROW_H - 2, accent);
        }
        b_text(12, y + 2, 0.46f, row_w - 16.0f, is_cur ? accent : white, label);
    }
    draw_scrollbar(total, PANEL_ROWS_VISIBLE, scroll, PANEL_LIST_Y,
                   PANEL_ROW_H * PANEL_ROWS_VISIBLE - 2);
}

void render_lobby_confirm_leave(int guest_count)
{
    clear_buf();
    u32 white = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim   = C2D_Color32(0xA0, 0xA8, 0xB4, 0xFF);
    u32 red   = C2D_Color32(0x90, 0x28, 0x28, 0xFF);
    u32 steel = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);

    draw_bottom_shell("Close Lobby?", "A: Yes, B: No", "No");
    b_text(12, 48, 0.62f, 296.0f, white, "Close the lobby?");
    char detail[64];
    snprintf(detail, sizeof(detail), "%d guest%s will be disconnected.",
             guest_count, guest_count == 1 ? "" : "s");
    b_text(12, 78, 0.50f, 296.0f, dim, detail);

    b_rect(DIPLO_YES_X, DIPLO_YESNO_Y, DIPLO_YESNO_W, DIPLO_YESNO_H, red);
    b_text_center(DIPLO_YES_X, DIPLO_YESNO_Y, DIPLO_YESNO_W, DIPLO_YESNO_H, 0.85f, white, "Yes");
    b_rect(DIPLO_NO_X, DIPLO_YESNO_Y, DIPLO_YESNO_W, DIPLO_YESNO_H, steel);
    b_text_center(DIPLO_NO_X, DIPLO_YESNO_Y, DIPLO_YESNO_W, DIPLO_YESNO_H, 0.85f, white, "No");
}

// --- Starting and Failed screens ---------------------------------------------

void render_lobby_starting_top(const MpLobby *lobby)
{
    clear_buf();
    u32 white  = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    u32 dim    = C2D_Color32(0xC0, 0xCE, 0xDC, 0xFF);
    u32 accent = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);

    draw_top_header("Starting Game", "", dim);
    t_text(20, 82, 0.72f, 360.0f, accent, "The host prepares the game");
    if (lobby && lobby->save[0]) {
        char line[96];
        snprintf(line, sizeof(line), "Saved game: %s", lobby->save);
        t_text(20, 120, 0.48f, 360.0f, white, line);
    }
    t_text(20, 152, 0.48f, 360.0f, dim, "Please wait.");
}

void render_lobby_starting(void)
{
    clear_buf();
    u32 dim    = C2D_Color32(0xA0, 0xA8, 0xB4, 0xFF);
    u32 accent = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);

    draw_bottom_shell("Starting Game", "B: Leave", "Leave");
    b_text_center(12, 86, 296, 32, 0.56f, accent, "The host prepares the game");
    b_text_center(12, 124, 296, 24, 0.46f, dim, "Please wait.");
}

void render_lobby_failed_top(const char *error)
{
    clear_buf();
    u32 white = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    u32 warn  = C2D_Color32(0xFF, 0xA0, 0x70, 0xFF);
    u32 dim   = C2D_Color32(0xC0, 0xCE, 0xDC, 0xFF);

    draw_top_header("Multiplayer Error", "", dim);
    t_text(16, 56, 0.62f, 368.0f, warn, "Connection failed");
    draw_wrapped(16, 90, 0.0f, 0.54f, 368.0f, 22.0f, 4, white,
                 (error && error[0]) ? error : "Unknown error.");
}

void render_lobby_failed(const char *error)
{
    clear_buf();
    u32 white  = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 warn   = C2D_Color32(0xFF, 0xA0, 0x70, 0xFF);
    u32 steel  = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);
    u32 accent = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);

    draw_bottom_shell("Multiplayer Error", "A/B or tap: Back", "");
    draw_wrapped(16, 52, 0.7f, 0.52f, 288.0f, 20.0f, 4, warn,
                 (error && error[0]) ? error : "Unknown error.");

    b_rect(LOBBY_ERR_BTN_X, LOBBY_ERR_BTN_Y, LOBBY_ERR_BTN_W, LOBBY_ERR_BTN_H, steel);
    b_rect(LOBBY_ERR_BTN_X, LOBBY_ERR_BTN_Y, LOBBY_ERR_BTN_W, 2, accent);
    b_text_center(LOBBY_ERR_BTN_X, LOBBY_ERR_BTN_Y, LOBBY_ERR_BTN_W, LOBBY_ERR_BTN_H,
                  0.62f, white, "Back");
}

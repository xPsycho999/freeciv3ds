#include "render_treaty.h"

#include <stdio.h>
#include <string.h>

#include "render.h"

#define DIPLO_STATE_WAR 1

static C2D_TextBuf s_textBuf;

static void ensure_textbuf(void)
{
    if (!s_textBuf) {
        s_textBuf = C2D_TextBufNew(4096);
    }
}

static float slide_x(void)
{
    return render_slide_x();
}

static void rect(float x, float y, float w, float h, u32 color)
{
    C2D_DrawRectSolid(x + slide_x(), y, 0.0f, w, h, color);
}

static void draw_text_fit(float x, float y, float scale, float max_w, u32 color, const char *str)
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
    C2D_DrawText(&txt, C2D_WithColor, x, y, 0.0f, scale, scale, color);
}

static void p_text_fit(float x, float y, float scale, float max_w, u32 color, const char *str)
{
    draw_text_fit(x + slide_x(), y, scale, max_w, color, str);
}

static void p_text_vcenter(float x, float y, float h, float scale, float max_w, u32 color, const char *str)
{
    if (!str || !str[0]) {
        return;
    }
    C2D_Text txt;
    float tw = 0.0f, th = 0.0f;
    C2D_TextParse(&txt, s_textBuf, str);
    C2D_TextOptimize(&txt);
    C2D_TextGetDimensions(&txt, scale, scale, &tw, &th);
    if (max_w > 0.0f && tw > max_w) {
        float k = max_w / tw;
        scale *= k;
        th *= k;
    }
    C2D_DrawText(&txt, C2D_WithColor, x + slide_x(), y + (h - th) * 0.5f, 0.0f, scale, scale, color);
}

static void p_text_center(float x, float y, float w, float h, float scale, u32 color, const char *str)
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
    C2D_DrawText(&txt, C2D_WithColor, x + slide_x() + (w - tw) * 0.5f,
                 y + (h - th) * 0.5f, 0.0f, scale, scale, color);
}

static const char *diplstate_name(int ds)
{
    switch (ds) {
    case 0: return "Armistice";
    case 1: return "War";
    case 2: return "Ceasefire";
    case 3: return "Peace";
    case 4: return "Alliance";
    case 5: return "No Contact";
    case 6: return "Team";
    default: return "?";
    }
}

static u32 diplstate_color(int ds)
{
    switch (ds) {
    case 1:  return C2D_Color32(0xF0, 0x80, 0x80, 0xFF); // War
    case 2:  return C2D_Color32(0xFF, 0xD0, 0x70, 0xFF); // Ceasefire
    case 0:  return C2D_Color32(0xFF, 0xD0, 0x70, 0xFF); // Armistice
    case 3:  return C2D_Color32(0x90, 0xD8, 0x90, 0xFF); // Peace
    case 4:  return C2D_Color32(0x70, 0xC8, 0xFF, 0xFF); // Alliance
    default: return C2D_Color32(0xA0, 0xB0, 0xC0, 0xFF);
    }
}

static void draw_button(float x, float y, float w, float h, u32 bg, u32 border,
                        u32 fg, float scale, const char *label)
{
    rect(x, y, w, h, bg);
    if (border) {
        rect(x, y, w, 1, border);
        rect(x, y + h - 1, w, 1, C2D_Color32(0x10, 0x16, 0x20, 0xFF));
    }
    p_text_center(x, y, w, h, scale, fg, label);
}

void render_treaty_top(const TreatyView *v)
{
    ensure_textbuf();
    C2D_TextBufClear(s_textBuf);

    u32 white  = C2D_Color32(0xFF, 0xFF, 0xFF, 0xFF);
    u32 dim    = C2D_Color32(0xC0, 0xCE, 0xDC, 0xFF);
    u32 label  = C2D_Color32(0x8C, 0xA0, 0xB4, 0xFF);
    u32 green  = C2D_Color32(0x60, 0xE0, 0x60, 0xFF);
    u32 steel  = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);
    u32 border = C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF);
    char line[128];

    C2D_DrawRectSolid(0, 0, 0.0f, 400, 30, steel);
    C2D_DrawRectSolid(0, 30, 0.0f, 400, 2, border);
    draw_text_fit(8, 5, 0.8f, 384.0f, white, "Diplomacy");

    if (v->stage == TREATY_STAGE_PLAYERS) {
        draw_text_fit(8, 46, 0.6f, 384.0f, dim, "Pick a nation to negotiate with.");
        draw_text_fit(8, 218, 0.5f, 384.0f, label, "B: Close");
        return;
    }

    snprintf(line, sizeof(line), "With: %s", v->counterpart_name ? v->counterpart_name : "?");
    draw_text_fit(8, 38, 0.7f, 384.0f, white, line);

    const DiploState *st = v->state;
    if (st->turns_left > 0) {
        snprintf(line, sizeof(line), "State: %s (%d turn%s left)",
                 diplstate_name(st->state), st->turns_left, st->turns_left == 1 ? "" : "s");
    } else {
        snprintf(line, sizeof(line), "State: %s", diplstate_name(st->state));
    }
    draw_text_fit(8, 62, 0.56f, 384.0f, diplstate_color(st->state), line);

    float y = 82.0f;
    if (st->attitude[0]) {
        snprintf(line, sizeof(line), "Attitude: %s", st->attitude);
        draw_text_fit(8, y, 0.5f, 384.0f, dim, line);
        y += 18.0f;
    }

    if (st->cancel_state != st->state) {
        if (st->cancel == CANCEL_ALLOWED) {
            snprintf(line, sizeof(line), "Ending it: %s", diplstate_name(st->cancel_state));
        } else if (st->cancel == CANCEL_SENATE) {
            snprintf(line, sizeof(line), "Senate blocks ending this treaty");
        } else {
            snprintf(line, sizeof(line), "Ending this treaty is not possible");
        }
        draw_text_fit(8, y, 0.48f, 384.0f, dim, line);
        y += 18.0f;
    }

    const DiploInfo *d = v->diplo;
    snprintf(line, sizeof(line), "You: %s   Them: %s   (%d clause%s)",
             d->accept_self ? "Accepted" : "Pending",
             d->accept_other ? "Accepted" : "Pending",
             d->clause_count, d->clause_count == 1 ? "" : "s");
    draw_text_fit(8, y + 2.0f, 0.5f, 384.0f,
                  (d->accept_self && d->accept_other) ? green : white, line);

    if (st->last_reply[0]) {
        float box_y = 146.0f;
        C2D_DrawRectSolid(8, box_y, 0.0f, 384, 62, C2D_Color32(0x18, 0x22, 0x30, 0xFF));
        C2D_DrawRectSolid(8, box_y, 0.0f, 3, 62, C2D_Color32(0xFF, 0xE0, 0x60, 0xFF));
        draw_text_fit(16, box_y + 4, 0.42f, 368.0f, label, "AI reply:");

        // Wrap across up to 3 lines of ~48 chars so wide 3DS text stays readable.
        const char *p = st->last_reply;
        for (int row = 0; row < 3 && *p; row++) {
            int len = (int)strlen(p);
            if (len > 48 && row < 2) {
                len = 48;
                while (len > 20 && p[len] != ' ') len--;
            } else if (len > 56) {
                len = 56;
            }
            char seg[64];
            if (len >= (int)sizeof(seg)) len = (int)sizeof(seg) - 1;
            memcpy(seg, p, (size_t)len);
            seg[len] = '\0';
            draw_text_fit(16, box_y + 18 + row * 14, 0.45f, 368.0f, white, seg);
            p += len;
            while (*p == ' ') p++;
        }
    }

    if (st->human && d->clause_count > 0) {
        draw_text_fit(8, 150, 0.5f, 384.0f, dim,
                      d->accept_self ? "They can answer on their turn. Close keeps the offer."
                      : d->accept_other ? "They offer you this. Cancel refuses it."
                                        : "Accept it, and they can answer on their turn.");
    }
    // dai_treaty_evaluate() refuses this without a message.
    bool pact = false;
    for (int i = 0; i < d->clause_count; i++) {
        pact |= d->clauses[i].giver == CLAUSE_FROM_BOTH;
    }
    if (st->attitude[0] && !st->last_reply[0] && st->state == DIPLO_STATE_WAR
        && d->clause_count > 0 && !pact && !d->accept_other) {
        draw_text_fit(8, 150, 0.5f, 384.0f, dim,
                      "No answer. At war they want a ceasefire or peace first.");
    }

    const char *hint = "B: Close";
    if (v->stage == TREATY_STAGE_QUESTION) hint = "B: No";
    else if (v->stage == TREATY_STAGE_ADD || v->stage == TREATY_STAGE_GOLD) hint = "B: Back";
    draw_text_fit(8, 218, 0.5f, 384.0f, label, hint);
}

static void draw_players_panel(const TreatyView *v)
{
    u32 white  = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim    = C2D_Color32(0xA0, 0xA0, 0xA0, 0xFF);
    u32 steel  = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);
    u32 row_bg = C2D_Color32(0x20, 0x2C, 0x3C, 0xFF);
    u32 footer = C2D_Color32(0x20, 0x20, 0x20, 0xFF);

    p_text_fit(8, 5, 0.6f, 304.0f, white, "Choose a nation");

    for (int i = 0; i < TREATY_PLAYER_ROWS; i++) {
        int idx = v->player_scroll + i;
        if (idx >= v->player_count) break;
        float y = TREATY_PLAYER_LIST_Y + i * TREATY_ROW_H;
        const PlayerOption *p = &v->players[idx];
        rect(4, y, 312, TREATY_ROW_H - 2, row_bg);
        rect(4, y, 3, TREATY_ROW_H - 2, diplstate_color(p->diplstate));
        p_text_fit(14, y + 4, 0.5f, 200.0f, white, p->name);
        p_text_fit(222, y + 5, 0.45f, 88.0f,
                   p->offer ? C2D_Color32(0xFF, 0xE0, 0x60, 0xFF) : diplstate_color(p->diplstate),
                   p->offer ? "Offer" : diplstate_name(p->diplstate));
    }
    if (v->player_count == 0) {
        p_text_fit(8, TREATY_PLAYER_LIST_Y + 4, 0.5f, 304.0f, dim, "No other nations to meet.");
    }

    rect(0, PANEL_FOOTER_Y, 320, 240 - PANEL_FOOTER_Y, footer);
    if (v->player_count > TREATY_PLAYER_ROWS) {
        draw_button(6, PANEL_FOOTER_Y + 3, 60, 24, steel, 0, white, 0.48f, "Up");
        draw_button(72, PANEL_FOOTER_Y + 3, 60, 24, steel, 0, white, 0.48f, "Down");
    }
    draw_button(226, PANEL_FOOTER_Y + 3, 88, 24, steel, 0, white, 0.5f, "Close");
}

static void draw_question_panel(const TreatyView *v)
{
    u32 white = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim   = C2D_Color32(0xA0, 0xA0, 0xA0, 0xFF);
    u32 red   = C2D_Color32(0xA8, 0x28, 0x28, 0xFF);
    u32 steel = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);
    char question[96], detail[64];

    if (v->state->cancel_state == DIPLO_STATE_WAR) {
        snprintf(question, sizeof(question), "Declare war on %s?", v->counterpart_name);
    } else {
        snprintf(question, sizeof(question), "End alliance with %s?", v->counterpart_name);
    }
    snprintf(detail, sizeof(detail), "Result: %s", diplstate_name(v->state->cancel_state));

    p_text_fit(8, 5, 0.6f, 304.0f, white, question);
    p_text_fit(8, 60, 0.6f, 304.0f, dim, detail);

    draw_button(DIPLO_YES_X, DIPLO_YESNO_Y, DIPLO_YESNO_W, DIPLO_YESNO_H,
                red, 0, white, 0.85f, "Yes");
    draw_button(DIPLO_NO_X, DIPLO_YESNO_Y, DIPLO_YESNO_W, DIPLO_YESNO_H,
                steel, 0, white, 0.85f, "No");

    rect(0, PANEL_FOOTER_Y, 320, 240 - PANEL_FOOTER_Y, C2D_Color32(0x20, 0x20, 0x20, 0xFF));
    p_text_fit(8, PANEL_FOOTER_Y + 6, 0.5f, 304.0f, dim, "B: No");
}

static void draw_treaty_editor(const TreatyView *v)
{
    u32 white  = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim    = C2D_Color32(0xA0, 0xA0, 0xA0, 0xFF);
    u32 gold   = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    u32 green  = C2D_Color32(0x60, 0xE0, 0x60, 0xFF);
    u32 blue   = C2D_Color32(0x70, 0xB8, 0xFF, 0xFF);
    u32 red    = C2D_Color32(0xA8, 0x28, 0x28, 0xFF);
    u32 red_tx = C2D_Color32(0xF0, 0x80, 0x80, 0xFF);
    u32 steel  = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);
    u32 border = C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF);
    u32 row_bg = C2D_Color32(0x20, 0x2C, 0x3C, 0xFF);
    u32 footer = C2D_Color32(0x20, 0x20, 0x20, 0xFF);

    p_text_fit(8, 5, 0.6f, DIPLO_CANCEL_BTN_X - 16.0f, white, v->counterpart_name);

    if (v->state->cancel_state != v->state->state) {
        bool ok = v->state->cancel == CANCEL_ALLOWED;
        draw_button(DIPLO_CANCEL_BTN_X, DIPLO_CANCEL_BTN_Y, DIPLO_CANCEL_BTN_W, DIPLO_CANCEL_BTN_H,
                    ok ? red : C2D_Color32(0x50, 0x50, 0x50, 0xFF), 0, ok ? white : dim, 0.48f,
                    v->state->cancel_state == DIPLO_STATE_WAR ? "Declare war" : "End alliance");
    }

    // Pact row: only currently legal pacts as direct buttons.
    if (v->pact_count > 0) {
        int gap = 4;
        int btn_w = (312 - gap * (v->pact_count - 1)) / v->pact_count;
        for (int i = 0; i < v->pact_count; i++) {
            int bx = 4 + i * (btn_w + gap);
            draw_button(bx, TREATY_PACT_Y, btn_w, TREATY_PACT_H,
                        C2D_Color32(0x30, 0x4A, 0x62, 0xFF), gold, white, 0.48f,
                        v->pacts[i].text);
        }
    } else {
        char st_line[64];
        snprintf(st_line, sizeof(st_line), "Pact status: %s", diplstate_name(v->state->state));
        rect(4, TREATY_PACT_Y, 312, TREATY_PACT_H, C2D_Color32(0x1C, 0x24, 0x30, 0xFF));
        p_text_fit(10, TREATY_PACT_Y + 5, 0.46f, 296.0f, dim, st_line);
    }

    // Add clause buttons for both givers.
    draw_button(TREATY_ADD_SELF_X, TREATY_ADD_BTN_Y, TREATY_ADD_BTN_W, TREATY_ADD_BTN_H,
                steel, border, white, 0.48f, "+ You give...");
    draw_button(TREATY_ADD_OTHER_X, TREATY_ADD_BTN_Y, TREATY_ADD_BTN_W, TREATY_ADD_BTN_H,
                steel, border, white, 0.48f, "+ They give...");

    // Grouped clause list (5 visible x 24 px).
    const DiploInfo *d = v->diplo;
    bool scrollable = d->clause_count > TREATY_CLAUSE_ROWS;
    float row_w = scrollable ? 284.0f : 312.0f;
    for (int i = 0; i < TREATY_CLAUSE_ROWS; i++) {
        int r = v->clause_scroll + i;
        if (r >= d->clause_count) break;
        const ClauseInfo *c = &d->clauses[v->clause_order[r]];
        float y = TREATY_CLAUSE_Y + i * TREATY_ROW_H;

        u32 tag_col = gold;
        const char *tag = "PACT";
        if (c->giver == CLAUSE_FROM_SELF) { tag_col = green; tag = "YOU"; }
        else if (c->giver == CLAUSE_FROM_OTHER) { tag_col = blue; tag = "THEM"; }

        rect(4, y, row_w, TREATY_ROW_H - 2, row_bg);
        rect(4, y, 3, TREATY_ROW_H - 2, tag_col);
        p_text_vcenter(11, y, TREATY_ROW_H - 2, 0.43f, 36.0f, tag_col, tag);
        p_text_vcenter(50, y, TREATY_ROW_H - 2, 0.47f, row_w - 72.0f, white, c->desc);
        p_text_center(4 + row_w - 20.0f, y, 18.0f, TREATY_ROW_H - 2, 0.48f, red_tx, "x");
    }
    if (d->clause_count == 0) {
        p_text_fit(8, TREATY_CLAUSE_Y + 6, 0.46f, 304.0f, dim,
                   "No clauses yet. Tap + You give or + They give.");
    }
    if (scrollable) {
        float half_h = (TREATY_CLAUSE_ROWS * TREATY_ROW_H) * 0.5f - 1.0f;
        draw_button(TREATY_SCROLL_BTN_X, TREATY_CLAUSE_Y, TREATY_SCROLL_BTN_W, half_h,
                    C2D_Color32(0x28, 0x38, 0x4C, 0xFF), 0, white, 0.5f, "^");
        draw_button(TREATY_SCROLL_BTN_X, TREATY_CLAUSE_Y + half_h + 2.0f,
                    TREATY_SCROLL_BTN_W, half_h,
                    C2D_Color32(0x28, 0x38, 0x4C, 0xFF), 0, white, 0.5f, "v");
    }

    // 3-way footer: Accept/Unaccept | Cancel | Close.
    rect(0, PANEL_FOOTER_Y, 320, 240 - PANEL_FOOTER_Y, footer);
    u32 acc_col = d->accept_self ? gold : green;
    p_text_center(0, PANEL_FOOTER_Y, DIPLO_FOOTER_SPLIT1, 30, 0.5f, acc_col,
                  d->accept_self ? "Unaccept" : "Accept");
    rect(DIPLO_FOOTER_SPLIT1, PANEL_FOOTER_Y + 4, 1, 22, C2D_Color32(0x40, 0x48, 0x52, 0xFF));
    p_text_center(DIPLO_FOOTER_SPLIT1, PANEL_FOOTER_Y,
                  DIPLO_FOOTER_SPLIT2 - DIPLO_FOOTER_SPLIT1, 30, 0.5f, white, "Cancel");
    rect(DIPLO_FOOTER_SPLIT2, PANEL_FOOTER_Y + 4, 1, 22, C2D_Color32(0x40, 0x48, 0x52, 0xFF));
    p_text_center(DIPLO_FOOTER_SPLIT2, PANEL_FOOTER_Y,
                  320 - DIPLO_FOOTER_SPLIT2, 30, 0.5f, white, "Close");
}

static void draw_add_list(const TreatyView *v)
{
    u32 white  = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim    = C2D_Color32(0x90, 0x9C, 0xA8, 0xFF);
    u32 grey   = C2D_Color32(0x70, 0x78, 0x84, 0xFF);
    u32 accent = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    u32 green  = C2D_Color32(0x60, 0xE0, 0x60, 0xFF);
    u32 steel  = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);
    u32 row_bg = C2D_Color32(0x20, 0x2C, 0x3C, 0xFF);
    u32 sel_bg = C2D_Color32(0x2A, 0x40, 0x5C, 0xFF);
    u32 info_bg = C2D_Color32(0x18, 0x1E, 0x28, 0xFF);
    u32 footer = C2D_Color32(0x20, 0x20, 0x20, 0xFF);

    const char *hdr = (v->add_giver == CLAUSE_FROM_OTHER) ? "They give..." : "You give...";
    p_text_fit(8, 5, 0.6f, 304.0f, white, hdr);

    p_text_fit(8, 32, 0.42f, 200.0f, C2D_Color32(0xA8, 0xB6, 0xC4, 0xFF), "Tap or D-Pad + A");
    if (v->option_count > TREATY_OPT_ROWS) {
        int last = v->option_scroll + TREATY_OPT_ROWS;
        if (last > v->option_count) last = v->option_count;
        char range[48];
        snprintf(range, sizeof(range), "%d-%d of %d", v->option_scroll + 1, last, v->option_count);
        p_text_fit(228, 32, 0.42f, 84.0f, C2D_Color32(0xA8, 0xB6, 0xC4, 0xFF), range);
    }

    for (int i = 0; i < TREATY_OPT_ROWS; i++) {
        int idx = v->option_scroll + i;
        if (idx >= v->option_count) break;
        const TreatyOption *opt = &v->options[idx];
        float y = TREATY_OPT_Y + i * TREATY_ROW_H;
        bool is_sel = (idx == v->option_sel);
        u32 bg = !opt->selectable ? info_bg : (is_sel ? sel_bg : row_bg);

        rect(4, y, 312, TREATY_ROW_H - 2, bg);
        if (is_sel && opt->selectable) {
            rect(4, y, 3, TREATY_ROW_H - 2, accent);
        }
        if (opt->note[0]) {
            p_text_vcenter(12, y, TREATY_ROW_H - 2, 0.48f, 218.0f, opt->selectable ? white : grey, opt->text);
            p_text_vcenter(236, y, TREATY_ROW_H - 2, 0.42f, 74.0f, dim, opt->note);
        } else {
            p_text_vcenter(12, y, TREATY_ROW_H - 2, 0.48f, 296.0f, opt->selectable ? white : grey, opt->text);
        }
    }
    if (v->option_count == 0) {
        p_text_fit(8, TREATY_OPT_Y + 6, 0.48f, 304.0f, dim, "Nothing can be added right now.");
    }

    rect(0, PANEL_FOOTER_Y, 320, 240 - PANEL_FOOTER_Y, footer);
    bool can_add = (v->option_sel >= 0 && v->option_sel < v->option_count
                    && v->options[v->option_sel].selectable);
    draw_button(TREATY_OPT_ADD_X, PANEL_FOOTER_Y + 3, TREATY_OPT_ADD_W, 24,
                can_add ? C2D_Color32(0x28, 0x62, 0x38, 0xFF) : C2D_Color32(0x38, 0x40, 0x4A, 0xFF),
                0, can_add ? green : grey, 0.5f, "Add");
    if (v->option_count > TREATY_OPT_ROWS) {
        draw_button(TREATY_OPT_UP_X, PANEL_FOOTER_Y + 3, TREATY_OPT_NAV_W, 24, steel, 0, white, 0.48f, "Up");
        draw_button(TREATY_OPT_DOWN_X, PANEL_FOOTER_Y + 3, TREATY_OPT_NAV_W, 24, steel, 0, white, 0.48f, "Down");
    }
    draw_button(TREATY_OPT_BACK_X, PANEL_FOOTER_Y + 3, TREATY_OPT_BACK_W, 24, steel, 0, white, 0.5f, "Back");
}

static void draw_gold_picker(const TreatyView *v)
{
    u32 white  = C2D_Color32(0xE8, 0xE8, 0xE8, 0xFF);
    u32 dim    = C2D_Color32(0xA0, 0xAE, 0xBC, 0xFF);
    u32 grey   = C2D_Color32(0x70, 0x78, 0x84, 0xFF);
    u32 gold   = C2D_Color32(0xFF, 0xE0, 0x60, 0xFF);
    u32 green  = C2D_Color32(0x60, 0xE0, 0x60, 0xFF);
    u32 steel  = C2D_Color32(0x2C, 0x50, 0x80, 0xFF);
    u32 border = C2D_Color32(0x6C, 0xA8, 0xE0, 0xFF);
    u32 footer = C2D_Color32(0x20, 0x20, 0x20, 0xFF);
    char line[64];

    const char *hdr = (v->add_giver == CLAUSE_FROM_OTHER) ? "Ask for gold" : "Give gold";
    p_text_fit(8, 5, 0.6f, 304.0f, white, hdr);

    rect(8, 38, 304, 46, C2D_Color32(0x18, 0x22, 0x30, 0xFF));
    rect(8, 38, 304, 2, gold);
    snprintf(line, sizeof(line), "%d Gold", v->gold_amount);
    p_text_center(8, 41, 304, 26, 0.85f, gold, line);
    snprintf(line, sizeof(line), "Available: %d gold", v->gold_max);
    p_text_center(8, 66, 304, 16, 0.44f, dim, line);

    static const char *const R1[4] = { "-100", "-10", "+10", "+100" };
    for (int i = 0; i < 4; i++) {
        int bx = TREATY_GOLD_R1_X0 + i * (TREATY_GOLD_R1_W + TREATY_GOLD_R1_GAP);
        draw_button(bx, TREATY_GOLD_ROW1_Y, TREATY_GOLD_R1_W, TREATY_GOLD_BTN_H,
                    steel, border, white, 0.58f, R1[i]);
    }

    static const char *const R2[3] = { "0", "Half", "All" };
    for (int i = 0; i < 3; i++) {
        int bx = TREATY_GOLD_R2_X0 + i * (TREATY_GOLD_R2_W + TREATY_GOLD_R2_GAP);
        draw_button(bx, TREATY_GOLD_ROW2_Y, TREATY_GOLD_R2_W, TREATY_GOLD_BTN_H,
                    C2D_Color32(0x24, 0x3C, 0x5A, 0xFF), border, white, 0.55f, R2[i]);
    }

    p_text_fit(8, 184, 0.42f, 304.0f, dim, "D-Pad: adjust   L/R: 0/All   A: Add");

    rect(0, PANEL_FOOTER_Y, 320, 240 - PANEL_FOOTER_Y, footer);
    bool can_add = v->gold_amount > 0 && v->gold_max > 0;
    snprintf(line, sizeof(line), "Add %d Gold", v->gold_amount);
    draw_button(TREATY_GOLD_ADD_X, PANEL_FOOTER_Y + 3, TREATY_GOLD_ADD_W, 24,
                can_add ? C2D_Color32(0x28, 0x62, 0x38, 0xFF) : C2D_Color32(0x38, 0x40, 0x4A, 0xFF),
                0, can_add ? green : grey, 0.5f, line);
    draw_button(TREATY_GOLD_BACK_X, PANEL_FOOTER_Y + 3, TREATY_GOLD_BACK_W, 24,
                steel, 0, white, 0.5f, "Back");
}

void render_treaty_panel(const TreatyView *v)
{
    ensure_textbuf();
    C2D_TextBufClear(s_textBuf);

    rect(0, 0, 320, PANEL_HEADER_H, C2D_Color32(0x2C, 0x50, 0x80, 0xFF));
    switch (v->stage) {
    case TREATY_STAGE_PLAYERS:  draw_players_panel(v);  break;
    case TREATY_STAGE_QUESTION: draw_question_panel(v); break;
    case TREATY_STAGE_ADD:      draw_add_list(v);       break;
    case TREATY_STAGE_GOLD:     draw_gold_picker(v);    break;
    default:                    draw_treaty_editor(v);  break;
    }
}

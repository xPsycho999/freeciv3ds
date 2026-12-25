#include "turns.h"

#include <stdio.h>

// 30 is also the shortest limit that Freeciv lets a player set.
static const int LIMITS[] = { 0, 30, 60, 120, 300, 600 };
static const int WAITS[] = { 0, 5, 10, 20, 30 };
#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

static int index_of(const int *list, int n, int value)
{
    for (int i = 0; i < n; i++) {
        if (list[i] == value) return i;
    }
    return 0;
}

static int wrap(int index, int n)
{
    return ((index % n) + n) % n;
}

// The rule of Freeciv: at most two thirds of the limit.
static bool wait_fits(const TurnRules *r)
{
    return r->limit_s == 0 || r->wait_s <= r->limit_s * 2 / 3;
}

void turn_rules_check(TurnRules *r)
{
    r->limit_s = LIMITS[index_of(LIMITS, COUNT(LIMITS), r->limit_s)];
    r->wait_s = WAITS[index_of(WAITS, COUNT(WAITS), r->wait_s)];
    for (int i = COUNT(WAITS) - 1; !wait_fits(r); i--) {
        r->wait_s = WAITS[i];
    }
}

int turn_unit_wait(const TurnRules *r)
{
    return r->alternate ? 0 : r->wait_s;
}

const char *turn_row_label(TurnRow row)
{
    static const char *const LABELS[TURN_ROW_COUNT] = { "Turns", "Time limit", "Unit rest" };
    return row >= 0 && row < TURN_ROW_COUNT ? LABELS[row] : "";
}

static void seconds_text(char *buf, size_t n, int seconds)
{
    if (seconds == 0) {
        snprintf(buf, n, "Off");
    } else if (seconds < 60) {
        snprintf(buf, n, "%d seconds", seconds);
    } else {
        snprintf(buf, n, "%d minute%s", seconds / 60, seconds == 60 ? "" : "s");
    }
}

void turn_row_value(const TurnRules *r, TurnRow row, char *buf, size_t n)
{
    switch (row) {
    case TURN_ROW_ORDER: snprintf(buf, n, r->alternate ? "One by one" : "Together"); break;
    case TURN_ROW_LIMIT: seconds_text(buf, n, r->limit_s); break;
    case TURN_ROW_WAIT:
        if (r->alternate) {
            snprintf(buf, n, "Not needed");
        } else {
            seconds_text(buf, n, r->wait_s);
        }
        break;
    default: if (n > 0) buf[0] = '\0'; break;
    }
}

void turn_row_help(const TurnRules *r, TurnRow row, char *buf, size_t n)
{
    const char *text = "";
    switch (row) {
    case TURN_ROW_ORDER:
        text = r->alternate ? "One person moves, the others watch and wait."
                            : "Everyone moves at once. The turn ends when all are ready.";
        break;
    case TURN_ROW_LIMIT:
        text = r->limit_s == 0 ? "Nobody has to hurry."
             : r->alternate    ? "Then the next person moves."
                               : "Then the turn ends, ready or not.";
        break;
    case TURN_ROW_WAIT:
        text = r->alternate ? "Only for turns that everyone plays together."
             : r->wait_s == 0 ? "A unit can move last in a turn and first in the next."
                              : "A unit that has just moved rests, also in the next turn.";
        break;
    default: break;
    }
    snprintf(buf, n, "%s", text);
}

void turn_step_row(TurnRules *r, TurnRow row, int delta)
{
    switch (row) {
    case TURN_ROW_ORDER:
        r->alternate = !r->alternate;
        break;
    case TURN_ROW_LIMIT:
        r->limit_s = LIMITS[wrap(index_of(LIMITS, COUNT(LIMITS), r->limit_s) + delta, COUNT(LIMITS))];
        turn_rules_check(r);
        break;
    case TURN_ROW_WAIT:
        if (r->alternate) break;
        do {
            r->wait_s = WAITS[wrap(index_of(WAITS, COUNT(WAITS), r->wait_s) + delta, COUNT(WAITS))];
        } while (!wait_fits(r));
        break;
    default: break;
    }
}

// --- The turn -----------------------------------------------------------------

static TurnPerson *person(const Turns *t, int player_id)
{
    for (int i = 0; i < t->count; i++) {
        if (t->who[i].player_id == player_id) return (TurnPerson *)&t->who[i];
    }
    return NULL;
}

static bool is_done(const TurnPerson *p)
{
    return p->ready || p->away;
}

// If people alternate: goes on to the next one who still has to move. The clock starts
// again for each person.
static void find_current(Turns *t, uint32_t now_ms)
{
    int next = 0;
    while (next < t->count && is_done(&t->who[next])) next++;
    if (next != t->current) {
        t->current = next;
        if (t->rules.alternate) t->start_ms = now_ms;
    }
}

void turns_begin(Turns *t, const TurnRules *rules, const int *player_ids, int count, uint32_t now_ms)
{
    Turns old = *t;
    *t = (Turns){ .rules = *rules, .start_ms = now_ms };
    for (int i = 0; i < count && i < TURNS_MAX_PEOPLE; i++) {
        const TurnPerson *before = person(&old, player_ids[i]);
        t->who[t->count++] = (TurnPerson){ .player_id = player_ids[i], .away = before && before->away };
    }
    find_current(t, now_ms);
}

void turns_set_ready(Turns *t, int player_id, uint32_t now_ms)
{
    TurnPerson *p = person(t, player_id);
    if (p && turns_may_order(t, player_id)) { // not before it is their turn
        p->ready = true;
        find_current(t, now_ms);
    }
}

void turns_set_away(Turns *t, int player_id, bool away, uint32_t now_ms)
{
    TurnPerson *p = person(t, player_id);
    if (p && p->away != away) {
        p->away = away;
        // Who comes back moves after the present person, not in the middle of their turn.
        if (away || t->current >= t->count) find_current(t, now_ms);
    }
}

bool turns_is_ready(const Turns *t, int player_id)
{
    const TurnPerson *p = person(t, player_id);
    return p && p->ready;
}

int turns_current(const Turns *t)
{
    return t->rules.alternate && t->current < t->count ? t->who[t->current].player_id : -1;
}

// As in Freeciv, who is ready can still give orders until the turn ends. Not if people
// alternate, because then another one moves.
bool turns_may_order(const Turns *t, int player_id)
{
    return !t->ended && person(t, player_id) && (!t->rules.alternate || turns_current(t) == player_id);
}

int turns_seconds_left(const Turns *t, uint32_t now_ms)
{
    if (t->rules.limit_s == 0) {
        return -1;
    }
    uint32_t limit = (uint32_t)t->rules.limit_s * 1000, gone = now_ms - t->start_ms;
    return gone >= limit ? 0 : (int)((limit - gone + 999) / 1000);
}

bool turns_poll(Turns *t, uint32_t now_ms)
{
    if (t->ended || t->count == 0) {
        return false;
    }
    if (turns_seconds_left(t, now_ms) == 0) {
        for (int i = 0; i < t->count; i++) {
            if (!t->rules.alternate || i == t->current) t->who[i].ready = true;
        }
        find_current(t, now_ms);
    }
    for (int i = 0; i < t->count; i++) {
        if (!is_done(&t->who[i])) return false;
    }
    t->ended = true;
    return true;
}

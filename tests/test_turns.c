// Tests who may move and when a turn ends (turns.c). scripts/check.sh builds and runs it.

#include <stdio.h>
#include <string.h>

#include "turns.h"

static int s_checks, s_failures;
#define CHECK(cond, ...) do { \
    s_checks++; \
    if (!(cond)) { s_failures++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } \
} while (0)

static const int IDS[] = { 5, 2, 9 };
#define T0 0xFFFFF000u // the clock runs over during the test

static void test_together(void)
{
    Turns t = { 0 };
    TurnRules r = { 0 };
    CHECK(!turns_poll(&t, 0), "a turn ends before the game");
    turns_begin(&t, &r, IDS, 3, T0);
    CHECK(turns_may_order(&t, 5) && turns_may_order(&t, 9) && !turns_may_order(&t, 4), "wrong people may move");
    CHECK(turns_current(&t) == -1 && turns_seconds_left(&t, T0) == -1, "one at a time, or a limit");
    turns_set_ready(&t, 5, T0);
    turns_set_ready(&t, 9, T0);
    turns_set_ready(&t, 4, T0);
    CHECK(!turns_poll(&t, T0 + 99999999u) && turns_may_order(&t, 5), "the turn does not wait for player 2");
    turns_set_ready(&t, 2, T0);
    CHECK(turns_poll(&t, T0) && !turns_poll(&t, T0), "the turn does not end exactly once");
    CHECK(!turns_may_order(&t, 2), "an order after the end of the turn");

    // A console that is gone holds nobody up, also in the next turns, until it is back.
    turns_begin(&t, &r, IDS, 3, T0);
    turns_set_ready(&t, 5, T0);
    turns_set_ready(&t, 2, T0);
    CHECK(!turns_poll(&t, T0), "ended without 9");
    turns_set_away(&t, 9, true, T0);
    CHECK(turns_poll(&t, T0), "waits for a console that is gone");
    turns_begin(&t, &r, IDS, 3, T0);
    turns_set_ready(&t, 5, T0);
    turns_set_ready(&t, 2, T0);
    turns_set_away(&t, 9, false, T0);
    CHECK(!turns_poll(&t, T0) && turns_may_order(&t, 9), "9 is back and can't move");

    // With a limit.
    r.limit_s = 30;
    turns_begin(&t, &r, IDS, 3, T0);
    CHECK(turns_seconds_left(&t, T0) == 30 && turns_seconds_left(&t, T0 + 29001) == 1, "wrong clock");
    CHECK(!turns_poll(&t, T0 + 29999) && turns_poll(&t, T0 + 30000), "the limit does not end the turn");
}

static void test_alternate(void)
{
    Turns t = { 0 };
    TurnRules r = { .alternate = true, .limit_s = 60 };
    turns_begin(&t, &r, IDS, 3, T0);
    CHECK(turns_current(&t) == 5 && turns_may_order(&t, 5) && !turns_may_order(&t, 2), "wrong first person");
    turns_set_ready(&t, 9, T0); // too early: does not count
    turns_set_ready(&t, 5, T0 + 10000);
    CHECK(turns_current(&t) == 2 && !turns_may_order(&t, 5), "5 is ready and still moves");
    CHECK(turns_seconds_left(&t, T0 + 10000) == 60, "the clock does not start again");
    CHECK(!turns_poll(&t, T0 + 69999) && turns_current(&t) == 2, "too early");
    CHECK(!turns_poll(&t, T0 + 70000) && turns_current(&t) == 9, "the limit does not pass on");
    turns_set_ready(&t, 9, T0 + 71000);
    CHECK(turns_current(&t) == -1 && turns_poll(&t, T0 + 71000) && !turns_poll(&t, T0 + 71000), "no end");

    // The person who moves goes away, and comes back.
    turns_begin(&t, &r, IDS, 3, T0);
    turns_set_away(&t, 5, true, T0 + 1000);
    CHECK(turns_current(&t) == 2, "waits for a console that is gone");
    turns_set_away(&t, 5, false, T0 + 2000);
    CHECK(turns_current(&t) == 2 && turns_seconds_left(&t, T0 + 2000) == 59, "5 takes the turn from 2");
    turns_set_ready(&t, 2, T0 + 3000);
    CHECK(turns_current(&t) == 5 && !turns_poll(&t, T0 + 3000), "5 can't move after the return");
    turns_set_ready(&t, 5, T0);
    turns_set_ready(&t, 9, T0);
    CHECK(turns_poll(&t, T0), "no end");
}

static void test_rules(void)
{
    char a[32], b[80];
    TurnRules r = { 0 };
    for (int row = 0; row < TURN_ROW_COUNT; row++) {
        TurnRules before = r;
        int steps = 0;
        do {
            turn_step_row(&r, row, 1);
            turn_row_value(&r, row, a, sizeof(a));
            turn_row_help(&r, row, b, sizeof(b));
            CHECK(a[0] && b[0] && turn_row_label(row)[0], "row %d has no text", row);
        } while (++steps < 20 && memcmp(&before, &r, sizeof(r)) != 0);
        static const int VALUES[] = { 2, 6, 5 };
        CHECK(steps == VALUES[row], "row %d has %d values", row, steps);
    }
    // A rest of at most two thirds of the limit, as Freeciv wants it.
    r = (TurnRules){ .wait_s = 30 };
    turn_step_row(&r, TURN_ROW_LIMIT, 1);
    CHECK(r.limit_s == 30 && r.wait_s == 20, "limit %d, rest %d", r.limit_s, r.wait_s);
    turn_step_row(&r, TURN_ROW_WAIT, 1);
    CHECK(r.wait_s == 0, "rest %d with a limit of 30", r.wait_s);
    r = (TurnRules){ .alternate = true, .limit_s = 77, .wait_s = -3 };
    turn_rules_check(&r);
    CHECK(r.limit_s == 0 && r.wait_s == 0, "nonsense from a file stays");
    r.wait_s = 10;
    CHECK(turn_unit_wait(&r) == 0, "units rest although people alternate");
    r.alternate = false;
    CHECK(turn_unit_wait(&r) == 10, "no rest");
}

int main(void)
{
    test_together();
    test_alternate();
    test_rules();
    printf("%s: %d checks, %d failed\n", s_failures ? "FAILED" : "OK", s_checks, s_failures);
    return s_failures != 0;
}

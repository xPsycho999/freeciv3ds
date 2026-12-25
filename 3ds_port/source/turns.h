#ifndef TURNS_H
#define TURNS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Who may move, and when a turn ends, in a game on several consoles. Only the host uses
// it. It knows people by their player numbers and nothing else about the game.

#define TURNS_MAX_PEOPLE 4

// As in Freeciv ("phasemode", "timeout" and "unitwaittime"), everyone moves at the same
// time by default, without a limit.
typedef struct {
    bool alternate; // one after the other
    int  limit_s;   // for a turn, or for each person if alternate. 0: none
    int  wait_s;    // a unit that moved late in a turn rests this long. 0: none
} TurnRules;

typedef enum { TURN_ROW_ORDER, TURN_ROW_LIMIT, TURN_ROW_WAIT, TURN_ROW_COUNT } TurnRow;

const char *turn_row_label(TurnRow row);
void turn_row_value(const TurnRules *rules, TurnRow row, char *buf, size_t n);
void turn_row_help(const TurnRules *rules, TurnRow row, char *buf, size_t n);
void turn_step_row(TurnRules *rules, TurnRow row, int delta);
void turn_rules_check(TurnRules *rules); // after reading them from a file
int  turn_unit_wait(const TurnRules *rules); // 0 if people alternate

typedef struct {
    int  player_id;
    bool ready;
    bool away; // the console is gone, or the person is out of the game: nobody waits
} TurnPerson;

typedef struct {
    TurnRules  rules;
    int        count;
    TurnPerson who[TURNS_MAX_PEOPLE];
    int        current; // index into who, if alternate
    uint32_t   start_ms;
    bool       ended;
} Turns;

// A new turn, for the people that are alive, in the order in which they move. Who was
// away stays away.
void turns_begin(Turns *t, const TurnRules *rules, const int *player_ids, int count, uint32_t now_ms);
void turns_set_ready(Turns *t, int player_id, uint32_t now_ms);
void turns_set_away(Turns *t, int player_id, bool away, uint32_t now_ms);

bool turns_is_ready(const Turns *t, int player_id);
bool turns_may_order(const Turns *t, int player_id);
int  turns_current(const Turns *t); // the only player who may move, or -1
int  turns_seconds_left(const Turns *t, uint32_t now_ms); // -1 without a limit

// Every frame while the engine is parked. True once a turn: end it now.
bool turns_poll(Turns *t, uint32_t now_ms);

#endif // TURNS_H

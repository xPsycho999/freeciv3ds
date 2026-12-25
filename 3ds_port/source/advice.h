#ifndef ADVICE_H
#define ADVICE_H

#include <stdbool.h>

// Urgency order: the badge turns red if any entry has kind <= ADVICE_STARVING.
typedef enum {
    ADVICE_RIOTS = 1,
    ADVICE_ENEMY_NEAR,
    ADVICE_STARVING,
    ADVICE_UNDEFENDED,
    ADVICE_TREASURY,
    ADVICE_NO_RESEARCH,
    ADVICE_NO_PRODUCTION,
    ADVICE_SIZE_LIMIT,
    ADVICE_GOVERNMENT,
    ADVICE_IDLE_UNITS
} AdviceKind;

typedef enum {
    ADVICE_GO_CITY,
    ADVICE_GO_UNIT,
    ADVICE_GO_RATES,
    ADVICE_GO_RESEARCH,
    ADVICE_GO_GOVERNMENT
} AdviceTarget;

typedef struct {
    AdviceKind   kind;
    AdviceTarget target;
    int          id;   // city id, or unit id
    int          x, y; // native tile for ADVICE_GO_UNIT
    char         text[64];
    char         hint[96];
} Advice;

// Fill out[0..return) with advice for get_pov_player(), sorted by urgency
// (AdviceKind) and stable within each kind. !busy only.
int get_advice(Advice *out, int max);

#endif // ADVICE_H

// tests/3ds.h plus what drawing and the UI files need. The preview puts this
// directory first on the include path, so <3ds.h> finds this one.
#pragma once
#include "../3ds.h"

typedef int16_t s16;

typedef enum { GFX_TOP, GFX_BOTTOM } gfxScreen_t;
typedef enum { GFX_LEFT, GFX_RIGHT } gfx3dSide_t;

#define KEY_A      (1u << 0)
#define KEY_B      (1u << 1)
#define KEY_SELECT (1u << 2)
#define KEY_START  (1u << 3)
#define KEY_DRIGHT (1u << 4)
#define KEY_DLEFT  (1u << 5)
#define KEY_DUP    (1u << 6)
#define KEY_DDOWN  (1u << 7)
#define KEY_R      (1u << 8)
#define KEY_L      (1u << 9)
#define KEY_X      (1u << 10)
#define KEY_Y      (1u << 11)
#define KEY_TOUCH  (1u << 20)

typedef struct { u16 px, py; } touchPosition;
typedef struct { s16 dx, dy; } circlePosition;
void hidTouchRead(touchPosition *pos);
void hidCircleRead(circlePosition *pos);
u32 hidKeysDownRepeat(void);

typedef struct { int unused; } SwkbdState;
typedef enum { SWKBD_TYPE_NORMAL } SwkbdType;
typedef enum { SWKBD_BUTTON_LEFT, SWKBD_BUTTON_MIDDLE, SWKBD_BUTTON_RIGHT } SwkbdButton;
#define SWKBD_NOTEMPTY_NOTBLANK 0
static inline void swkbdInit(SwkbdState *kb, SwkbdType type, int buttons, int len) {}
static inline void swkbdSetValidation(SwkbdState *kb, int accept, u32 filter, int digits) {}
static inline void swkbdSetInitialText(SwkbdState *kb, const char *text) {}
static inline void swkbdSetHintText(SwkbdState *kb, const char *text) {}
static inline void swkbdSetButton(SwkbdState *kb, SwkbdButton b, const char *text, bool submit) {}
static inline SwkbdButton swkbdInputText(SwkbdState *kb, char *out, size_t size)
{
    return SWKBD_BUTTON_LEFT;
}

#ifndef UI_ANIM_H
#define UI_ANIM_H

#include <stdbool.h>
#include <stdint.h>

// Frame-based clock and easing for calm, short UI motion at 60 fps.
// Zero allocation and no 3DS headers so PC tests can link this directly.

#define UI_ANIM_FPS              60
#define UI_ANIM_PANEL_FRAMES     10  // ~167 ms
#define UI_ANIM_PANEL_SLIDE_PX   180
#define UI_ANIM_MENU_BTN_FRAMES  14  // ~233 ms
#define UI_ANIM_MENU_STAGGER     4   // ~67 ms between buttons
#define UI_ANIM_MENU_SLIDE_PX    140
#define UI_ANIM_STRIP_DELAY      12  // 200 ms before showing busy strip
#define UI_ANIM_STRIP_SLIDE      10  // ~167 ms slide-in
#define UI_ANIM_BANNER_IN        12  // 200 ms slide down
#define UI_ANIM_BANNER_HOLD      48  // 800 ms hold
#define UI_ANIM_BANNER_OUT       12  // 200 ms slide up
#define UI_ANIM_BANNER_TOTAL     (UI_ANIM_BANNER_IN + UI_ANIM_BANNER_HOLD + UI_ANIM_BANNER_OUT)
#define UI_ANIM_TOAST_IN         9   // 150 ms
#define UI_ANIM_TOAST_OUT        10  // ~167 ms

void     ui_anim_tick(void);
void     ui_anim_set_frame(uint32_t frame);
uint32_t ui_anim_frame(void);

// Linear progress in [0, 1] for an animation started at `start` lasting `duration` frames.
// Handles uint32_t wrap-around. duration == 0 returns 1.0f.
float ui_anim_progress(uint32_t start, uint32_t duration);

// Easing curves, clamped to [0, 1].
float ui_anim_ease_out(float t);
float ui_anim_ease_in(float t);
float ui_anim_ease_in_out(float t);

// Convenience: cubic ease-out progress for (start, duration).
float ui_anim_eased(uint32_t start, uint32_t duration);

// Linear interpolation.
float ui_anim_lerp(float a, float b, float t);

// Returns horizontal slide offset in pixels for a panel/screen starting at `start`.
// Returns 0.0f when `enabled` is false or the animation has finished.
float ui_anim_slide_offset(uint32_t start, uint32_t duration, float from_px, bool enabled);

#endif // UI_ANIM_H

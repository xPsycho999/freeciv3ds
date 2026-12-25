#include "ui_anim.h"

static uint32_t s_frame = 0;

void ui_anim_tick(void)
{
    s_frame++;
}

void ui_anim_set_frame(uint32_t frame)
{
    s_frame = frame;
}

uint32_t ui_anim_frame(void)
{
    return s_frame;
}

static float clamp01(float t)
{
    if (t < 0.0f) return 0.0f;
    if (t > 1.0f) return 1.0f;
    return t;
}

float ui_anim_progress(uint32_t start, uint32_t duration)
{
    if (duration == 0) {
        return 1.0f;
    }
    int32_t elapsed = (int32_t)(s_frame - start);
    if (elapsed <= 0) {
        return 0.0f;
    }
    if ((uint32_t)elapsed >= duration) {
        return 1.0f;
    }
    return (float)elapsed / (float)duration;
}

float ui_anim_ease_out(float t)
{
    t = clamp01(t);
    float inv = 1.0f - t;
    return 1.0f - inv * inv * inv;
}

float ui_anim_ease_in(float t)
{
    t = clamp01(t);
    return t * t * t;
}

float ui_anim_ease_in_out(float t)
{
    t = clamp01(t);
    return t * t * (3.0f - 2.0f * t);
}

float ui_anim_eased(uint32_t start, uint32_t duration)
{
    return ui_anim_ease_out(ui_anim_progress(start, duration));
}

float ui_anim_lerp(float a, float b, float t)
{
    return a + (b - a) * t;
}

float ui_anim_slide_offset(uint32_t start, uint32_t duration, float from_px, bool enabled)
{
    if (!enabled) {
        return 0.0f;
    }
    float e = ui_anim_eased(start, duration);
    return from_px * (1.0f - e);
}

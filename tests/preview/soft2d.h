// What preview.c needs from soft2d.c besides citro2d itself.
#pragma once
#include <citro2d.h>

typedef struct { int images, rects, glyphs, lost; } DrawCount;

// What was drawn into this target since its last clear.
DrawCount soft2d_count(const C3D_RenderTarget *target);
// Returns false if the file can't be written.
bool soft2d_write_png(const C3D_RenderTarget *target, const char *path, int scale);

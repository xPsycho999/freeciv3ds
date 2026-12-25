// The software citro2d, see citro2d.h.
#include "soft2d.h"

#include <math.h>
#include <png.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "font.h" // made by gen.py

#define MAX_W 400
#define H     240

struct C3D_RenderTarget_tag {
    int w;
    u32 color[H][MAX_W];
    u16 depth[H][MAX_W];
    DrawCount count;
};

struct C2D_SpriteSheet_s {
    size_t n;
    C3D_Tex *tex;
    Tex3DS_SubTexture *sub;
};

struct C2D_TextBuf_s {
    size_t cap, used; // cap counts visible glyphs, as on the console
    size_t len, size;
    u8 *chars;        // Latin-1, with '?' for anything else
};

static C3D_RenderTarget *s_target;
static int s_frame_objects; // both screens share the console's vertex buffer

static void *must(void *p)
{
    if (!p) {
        fprintf(stderr, "preview: out of memory\n");
        exit(1);
    }
    return p;
}

bool C3D_FrameBegin(u8 flags)
{
    s_frame_objects = 0;
    return true;
}

C3D_RenderTarget *C2D_CreateScreenTarget(gfxScreen_t screen, gfx3dSide_t side)
{
    C3D_RenderTarget *t = must(calloc(1, sizeof(*t)));
    t->w = screen == GFX_TOP ? 400 : 320;
    return t;
}

void C2D_TargetClear(C3D_RenderTarget *target, u32 color)
{
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < target->w; x++) {
            target->color[y][x] = color;
        }
    }
    memset(target->depth, 0, sizeof(target->depth));
    memset(&target->count, 0, sizeof(target->count));
}

void C2D_SceneBegin(C3D_RenderTarget *target)
{
    s_target = target;
}

DrawCount soft2d_count(const C3D_RenderTarget *target)
{
    return target->count;
}

static bool new_object(int *counter)
{
    if (!s_target) {
        return false;
    }
    if (s_frame_objects >= C2D_DEFAULT_MAX_OBJECTS) {
        s_target->count.lost++;
        return false;
    }
    s_frame_objects++;
    (*counter)++;
    return true;
}

// One fragment: depth test (greater or equal), depth write, alpha blend. A
// fragment with alpha 0 still writes its depth.
static void fragment(int x, int y, float z, u32 src)
{
    u16 d = (u16)lroundf((z < 0 ? 0 : z > 1 ? 1 : z) * 65535);
    if (d < s_target->depth[y][x]) {
        return;
    }
    s_target->depth[y][x] = d;

    u32 a = src >> 24, dst = s_target->color[y][x], out = 0xFF000000u;
    for (int shift = 0; shift < 24; shift += 8) {
        u32 s = (src >> shift) & 0xFF, b = (dst >> shift) & 0xFF;
        out |= ((s * a + b * (255 - a) + 127) / 255) << shift;
    }
    s_target->color[y][x] = out;
}

// The pixels whose centres are in [from, from + size), cut to the screen.
static void span(float from, float size, int limit, int *first, int *end)
{
    *first = (int)ceilf(from - 0.5f);
    *end = (int)ceilf(from + size - 0.5f);
    if (*first < 0) *first = 0;
    if (*end > limit) *end = limit;
}

bool C2D_DrawRectSolid(float x, float y, float z, float w, float h, u32 color)
{
    if (!new_object(&s_target->count.rects)) {
        return false;
    }
    int x0, x1, y0, y1;
    span(x, w, s_target->w, &x0, &x1);
    span(y, h, H, &y0, &y1);
    for (int py = y0; py < y1; py++) {
        for (int px = x0; px < x1; px++) {
            fragment(px, py, z, color);
        }
    }
    return true;
}

static u32 tinted(u32 texel, const C2D_ImageTint *tint, float fx, float fy)
{
    float w[4] = { (1 - fx) * (1 - fy), fx * (1 - fy), (1 - fx) * fy, fx * fy };
    float blend = 0, c[4] = { 0 };
    for (int i = 0; i < 4; i++) {
        blend += w[i] * tint->corners[i].blend;
        for (int k = 0; k < 4; k++) {
            c[k] += w[i] * ((tint->corners[i].color >> (8 * k)) & 0xFF);
        }
    }
    u32 out = 0;
    for (int k = 0; k < 3; k++) {
        float t = (texel >> (8 * k)) & 0xFF;
        out |= (u32)lroundf(t + (c[k] - t) * blend) << (8 * k);
    }
    return out | (u32)lroundf((texel >> 24) * c[3] / 255) << 24;
}

bool C2D_DrawImageAt(C2D_Image img, float x, float y, float depth,
                     const C2D_ImageTint *tint, float scaleX, float scaleY)
{
    if (!img.tex || !new_object(&s_target->count.images)) {
        return false;
    }
    // A negative scale mirrors the image; (x, y) stays the top left corner.
    float w = img.tex->width * fabsf(scaleX), h = img.tex->height * fabsf(scaleY);
    int x0, x1, y0, y1;
    span(x, w, s_target->w, &x0, &x1);
    span(y, h, H, &y0, &y1);
    for (int py = y0; py < y1; py++) {
        float fy = (py + 0.5f - y) / h;
        int v = (int)(fy * img.tex->height);
        if (scaleY < 0) v = img.tex->height - 1 - v;
        for (int px = x0; px < x1; px++) {
            float fx = (px + 0.5f - x) / w;
            int u = (int)(fx * img.tex->width);
            if (scaleX < 0) u = img.tex->width - 1 - u;
            u32 texel = img.tex->pixels[v * img.tex->width + u];
            fragment(px, py, depth, tint ? tinted(texel, tint, fx, fy) : texel);
        }
    }
    return true;
}

static float edge(float ax, float ay, float bx, float by, float px, float py)
{
    return (bx - ax) * (py - ay) - (by - ay) * (px - ax);
}

static void triangle(const float *x, const float *y, const u32 *color, float z)
{
    float area = edge(x[0], y[0], x[1], y[1], x[2], y[2]);
    if (area == 0) {
        return;
    }
    for (int py = 0; py < H; py++) {
        for (int px = 0; px < s_target->w; px++) {
            float w[3];
            bool inside = true;
            for (int i = 0; i < 3; i++) {
                int a = (i + 1) % 3, b = (i + 2) % 3;
                w[i] = edge(x[a], y[a], x[b], y[b], px + 0.5f, py + 0.5f) / area;
                inside = inside && w[i] >= 0;
            }
            if (!inside) {
                continue;
            }
            u32 out = 0;
            for (int k = 0; k < 32; k += 8) {
                float c = 0;
                for (int i = 0; i < 3; i++) c += w[i] * ((color[i] >> k) & 0xFF);
                out |= (u32)(c + 0.5f) << k;
            }
            fragment(px, py, z, out);
        }
    }
}

bool C2D_DrawTriangle(float x0, float y0, u32 clr0, float x1, float y1, u32 clr1,
                      float x2, float y2, u32 clr2, float depth)
{
    if (!new_object(&s_target->count.rects)) {
        return false;
    }
    float x[3] = { x0, x1, x2 }, y[3] = { y0, y1, y2 };
    u32 c[3] = { clr0, clr1, clr2 };
    triangle(x, y, c, depth);
    return true;
}

bool C2D_DrawLine(float x0, float y0, u32 clr0, float x1, float y1, u32 clr1,
                  float thickness, float depth)
{
    float dx = x1 - x0, dy = y1 - y0, len = hypotf(dx, dy);
    if (len == 0 || !new_object(&s_target->count.rects)) {
        return false;
    }
    float ox = -dy / len * thickness / 2, oy = dx / len * thickness / 2;
    float ax[3] = { x0 + ox, x0 - ox, x1 - ox }, ay[3] = { y0 + oy, y0 - oy, y1 - oy };
    float bx[3] = { x0 + ox, x1 - ox, x1 + ox }, by[3] = { y0 + oy, y1 - oy, y1 + oy };
    u32 ac[3] = { clr0, clr0, clr1 }, bc[3] = { clr0, clr1, clr1 };
    triangle(ax, ay, ac, depth);
    triangle(bx, by, bc, depth);
    return true;
}

// --- Sprite sheets ----------------------------------------------------------

static bool load_png(const char *path, C3D_Tex *tex)
{
    png_image img = { .version = PNG_IMAGE_VERSION };
    if (!png_image_begin_read_from_file(&img, path)) {
        fprintf(stderr, "preview: %s: %s\n", path, img.message);
        return false;
    }
    img.format = PNG_FORMAT_RGBA; // the bytes of a C2D_Color32
    tex->width = img.width;
    tex->height = img.height;
    tex->pixels = must(malloc(PNG_IMAGE_SIZE(img)));
    return png_image_finish_read(&img, NULL, tex->pixels, 0, NULL);
}

// Takes the name the client asks for, such as "romfs:/gfx/sprites.t3x", and
// reads GFX_DIR/sprites.t3s the way tex3ds does: one image per line, in order,
// relative to the .t3s. NULL if it or one of its images is missing.
C2D_SpriteSheet C2D_SpriteSheetLoad(const char *filename)
{
    const char *base = strrchr(filename, '/');
    base = base ? base + 1 : filename;
    char path[1024], line[512];
    snprintf(path, sizeof(path), "%s/%.*s.t3s", GFX_DIR, (int)strcspn(base, "."), base);
    FILE *f = fopen(path, "r");
    if (!f) {
        return NULL;
    }

    C2D_SpriteSheet sheet = must(calloc(1, sizeof(*sheet)));
    char dir[1024];
    snprintf(dir, sizeof(dir), "%.*s", (int)(strrchr(path, '/') - path), path);
    bool ok = true;
    while (ok && fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (!line[0] || line[0] == '-' || line[0] == '#') {
            continue; // options and comments
        }
        sheet->tex = must(realloc(sheet->tex, (sheet->n + 1) * sizeof(*sheet->tex)));
        snprintf(path, sizeof(path), "%s/%s", dir, line);
        ok = load_png(path, &sheet->tex[sheet->n]);
        sheet->n += ok;
    }
    fclose(f);
    if (!ok || !sheet->n) {
        C2D_SpriteSheetFree(sheet);
        return NULL;
    }
    sheet->sub = must(calloc(sheet->n, sizeof(*sheet->sub)));
    for (size_t i = 0; i < sheet->n; i++) {
        sheet->sub[i] = (Tex3DS_SubTexture){ sheet->tex[i].width, sheet->tex[i].height };
    }
    return sheet;
}

void C2D_SpriteSheetFree(C2D_SpriteSheet sheet)
{
    for (size_t i = 0; i < sheet->n; i++) {
        free(sheet->tex[i].pixels);
    }
    free(sheet->tex);
    free(sheet->sub);
    free(sheet);
}

size_t C2D_SpriteSheetCount(C2D_SpriteSheet sheet)
{
    return sheet->n;
}

C2D_Image C2D_SpriteSheetGetImage(C2D_SpriteSheet sheet, size_t index)
{
    if (!sheet || index >= sheet->n) {
        fprintf(stderr, "preview: no sprite %zu in the sheet\n", index);
        return (C2D_Image){ NULL, NULL };
    }
    return (C2D_Image){ &sheet->tex[index], &sheet->sub[index] };
}

// --- Text -------------------------------------------------------------------
// A bitmap font stretched to about the size of the console's system font: 30 px
// line height at scale 1. The factors are fitted to docs/screenshots/map.png.

#define LINE_H   30.0f
#define FONT_SX  0.53f // screen px per font px at scale 1
#define FONT_SY  0.50f
#define CAP_TOP  7.0f  // from y to the top of the capitals at scale 1

static float advance(u8 c)
{
    return FONT_W[c - 32] * FONT_SX;
}

C2D_TextBuf C2D_TextBufNew(size_t maxGlyphs)
{
    C2D_TextBuf buf = must(calloc(1, sizeof(*buf)));
    buf->cap = maxGlyphs;
    return buf;
}

void C2D_TextBufDelete(C2D_TextBuf buf)
{
    free(buf->chars);
    free(buf);
}

void C2D_TextBufClear(C2D_TextBuf buf)
{
    buf->used = buf->len = 0;
}

const char *C2D_TextParse(C2D_Text *text, C2D_TextBuf buf, const char *str)
{
    text->buf = buf;
    text->begin = buf->len;
    for (; *str; str++) {
        u8 c = *str;
        if ((c & 0xC0) == 0x80) {
            continue; // the rest of a UTF-8 character
        }
        if ((c == 0xC2 || c == 0xC3) && (str[1] & 0xC0) == 0x80) {
            c = (c & 3) << 6 | (str[1] & 0x3F);
        } else if (c >= 0x80) {
            c = '?';
        }
        if (c != '\n' && (c < 32 || (c >= 127 && c < 160))) {
            c = '?';
        }
        if (c != ' ' && c != '\n') {
            if (buf->used >= buf->cap) {
                break;
            }
            buf->used++;
        }
        if (buf->len == buf->size) {
            buf->size = buf->size * 2 + 256;
            buf->chars = must(realloc(buf->chars, buf->size));
        }
        buf->chars[buf->len++] = c;
    }
    text->end = buf->len;
    return str;
}

void C2D_TextGetDimensions(const C2D_Text *text, float scaleX, float scaleY,
                           float *outWidth, float *outHeight)
{
    float w = 0, line = 0;
    int lines = 1;
    for (size_t i = text->begin; i < text->end; i++) {
        u8 c = text->buf->chars[i];
        if (c == '\n') {
            lines++;
            line = 0;
            continue;
        }
        line += advance(c);
        if (line > w) w = line;
    }
    if (outWidth) *outWidth = w * scaleX;
    if (outHeight) *outHeight = lines * LINE_H * scaleY;
}

// Each pixel averages 4x4 samples of the stretched glyph.
static void glyph(u8 c, float x, float y, float z, float sx, float sy, u32 color)
{
    int width = FONT_W[c - 32];
    const u8 *bitmap = FONT_PIXELS + FONT_AT[c - 32];
    int x0, x1, y0, y1;
    span(x, width * sx, s_target->w, &x0, &x1);
    span(y, FONT_H * sy, H, &y0, &y1);
    for (int py = y0; py < y1; py++) {
        for (int px = x0; px < x1; px++) {
            int sum = 0;
            for (int j = 0; j < 4; j++) {
                for (int i = 0; i < 4; i++) {
                    float u = (px + (i + 0.5f) / 4 - x) / sx;
                    float v = (py + (j + 0.5f) / 4 - y) / sy;
                    if (u >= 0 && v >= 0 && u < width && v < FONT_H) {
                        sum += bitmap[(int)v * width + (int)u];
                    }
                }
            }
            u32 a = (color >> 24) * sum / (16 * 255);
            fragment(px, py, z, (color & 0xFFFFFFu) | a << 24);
        }
    }
}

void C2D_DrawText(const C2D_Text *text, u32 flags, float x, float y, float z,
                  float scaleX, float scaleY, ...)
{
    u32 color = 0xFF000000u;
    if (flags & C2D_WithColor) {
        va_list args;
        va_start(args, scaleY);
        color = va_arg(args, u32);
        va_end(args);
    }
    float pen = x;
    for (size_t i = text->begin; i < text->end; i++) {
        u8 c = text->buf->chars[i];
        if (c == '\n') {
            pen = x;
            y += LINE_H * scaleY;
            continue;
        }
        if (c != ' ' && new_object(&s_target->count.glyphs)) {
            float top = y + (CAP_TOP - FONT_CAP_TOP * FONT_SY) * scaleY;
            glyph(c, pen, top, z, FONT_SX * scaleX, FONT_SY * scaleY, color);
        }
        pen += advance(c) * scaleX;
    }
}

// --- Output -----------------------------------------------------------------

bool soft2d_write_png(const C3D_RenderTarget *target, const char *path, int scale)
{
    int w = target->w * scale, h = H * scale;
    u32 *out = must(malloc((size_t)w * h * sizeof(*out)));
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            out[y * w + x] = target->color[y / scale][x / scale] | 0xFF000000u;
        }
    }
    png_image img = { .version = PNG_IMAGE_VERSION, .width = w, .height = h,
                      .format = PNG_FORMAT_RGBA };
    bool ok = png_image_write_to_file(&img, path, 0, out, 0, NULL);
    if (!ok) {
        fprintf(stderr, "preview: %s: %s\n", path, img.message);
    }
    free(out);
    return ok;
}

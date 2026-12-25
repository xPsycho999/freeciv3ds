// The citro2d calls the client uses, drawn in software into a buffer in memory
// (soft2d.c). Where it matters it behaves like the console:
//  - a pixel is drawn if its z is greater than or equal to the depth buffer,
//    which C2D_TargetClear() resets to 0
//  - citro2d 1.7.0 never turns on the alpha test and C3D_Init() leaves it off,
//    so fully transparent pixels write depth too
//  - nearest-neighbour sampling and normal alpha blending
//  - draws past C2D_DEFAULT_MAX_OBJECTS in one frame are lost
#pragma once
#include <3ds.h>

typedef struct { u16 width, height; u32 *pixels; } C3D_Tex;
typedef struct { u16 width, height; } Tex3DS_SubTexture;
typedef struct { C3D_Tex *tex; const Tex3DS_SubTexture *subtex; } C2D_Image;
typedef struct C2D_SpriteSheet_s *C2D_SpriteSheet;
typedef struct C3D_RenderTarget_tag C3D_RenderTarget;

typedef struct { u32 color; float blend; } C2D_Tint;
typedef enum { C2D_TopLeft, C2D_TopRight, C2D_BotLeft, C2D_BotRight } C2D_Corner;
typedef struct { C2D_Tint corners[4]; } C2D_ImageTint;

typedef struct C2D_TextBuf_s *C2D_TextBuf;
typedef struct { C2D_TextBuf buf; size_t begin, end; } C2D_Text;

#define C2D_WithColor (1u << 1)
#define C2D_DEFAULT_MAX_OBJECTS 4096
#define C3D_DEFAULT_CMDBUF_SIZE 0x40000
#define C3D_FRAME_SYNCDRAW 1
typedef enum { GPU_NEAREST, GPU_LINEAR } GPU_TEXTURE_FILTER_PARAM;

static inline u32 C2D_Color32(u8 r, u8 g, u8 b, u8 a)
{
    return r | ((u32)g << 8) | ((u32)b << 16) | ((u32)a << 24);
}

static inline void C2D_SetImageTint(C2D_ImageTint *tint, C2D_Corner corner, u32 color, float blend)
{
    tint->corners[corner].color = color;
    tint->corners[corner].blend = blend;
}

static inline void C2D_PlainImageTint(C2D_ImageTint *tint, u32 color, float blend)
{
    for (int i = 0; i < 4; i++) C2D_SetImageTint(tint, (C2D_Corner)i, color, blend);
}

static inline void C2D_AlphaImageTint(C2D_ImageTint *tint, float alpha)
{
    C2D_PlainImageTint(tint, C2D_Color32(0, 0, 0, (u8)(alpha * 255)), 0.0f);
}

static inline bool C3D_Init(size_t size) { return true; }
static inline void C3D_Fini(void) {}
static inline bool C2D_Init(size_t objects) { return true; }
static inline void C2D_Fini(void) {}
static inline void C2D_Prepare(void) {}
static inline void C3D_TexSetFilter(C3D_Tex *tex, GPU_TEXTURE_FILTER_PARAM mag,
                                    GPU_TEXTURE_FILTER_PARAM min) {}
bool C3D_FrameBegin(u8 flags);
static inline void C3D_FrameEnd(u8 flags) {}

C3D_RenderTarget *C2D_CreateScreenTarget(gfxScreen_t screen, gfx3dSide_t side);
void C2D_TargetClear(C3D_RenderTarget *target, u32 color);
void C2D_SceneBegin(C3D_RenderTarget *target);
static inline void C2D_SceneSize(u32 width, u32 height, bool tilt) {}

C2D_SpriteSheet C2D_SpriteSheetLoad(const char *filename);
void C2D_SpriteSheetFree(C2D_SpriteSheet sheet);
size_t C2D_SpriteSheetCount(C2D_SpriteSheet sheet);
C2D_Image C2D_SpriteSheetGetImage(C2D_SpriteSheet sheet, size_t index);

bool C2D_DrawImageAt(C2D_Image img, float x, float y, float depth,
                     const C2D_ImageTint *tint, float scaleX, float scaleY);
bool C2D_DrawRectSolid(float x, float y, float z, float w, float h, u32 color);
bool C2D_DrawTriangle(float x0, float y0, u32 clr0, float x1, float y1, u32 clr1,
                      float x2, float y2, u32 clr2, float depth);
bool C2D_DrawLine(float x0, float y0, u32 clr0, float x1, float y1, u32 clr1,
                  float thickness, float depth);

C2D_TextBuf C2D_TextBufNew(size_t maxGlyphs);
void C2D_TextBufDelete(C2D_TextBuf buf);
void C2D_TextBufClear(C2D_TextBuf buf);
const char *C2D_TextParse(C2D_Text *text, C2D_TextBuf buf, const char *str);
static inline void C2D_TextOptimize(const C2D_Text *text) {}
void C2D_TextGetDimensions(const C2D_Text *text, float scaleX, float scaleY,
                           float *outWidth, float *outHeight);
void C2D_DrawText(const C2D_Text *text, u32 flags, float x, float y, float z,
                  float scaleX, float scaleY, ...);

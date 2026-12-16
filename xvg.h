#ifndef XVG_H
#define XVG_H

// NOTE: depends on sokol_gfx (commit) 96691ad0505d0e136552d0a11e239ae5a78d9fbd
#include "sokol_gfx.h"
#include "xvg_shaders.glsl.h"
#include <linked_arena.h>
#include <stb_rect_pack.h>
#include <xhl/font.h>
#include <xhl/vector.h>

/*
// TODO: clean up the line plots API
// TODO: increase max stroke width for line plots
// TODO: support fallback fonts for missing glyphs
// TODO: support colour gradients for text
// TODO: provide a simple atlas abstraction so users can render icons with something like nanosvg into the atlas
// TODO: Try using a "scissor buffer" in the vertex shader to clip rectangles there, instead of through DX11/Metal. This
         will improve batch sizes
// TODO: sometimes horizontally centred text looks "off by one". This may have something to do with the "bearing"
         property of glyphs
         Factor in bearing with an "xmin" property in rows, and use xmax-xmin to calculate the horizontal offsets
         when placing glyphs
*/

// #ifdef __cplusplus
// extern "C" {
// #endif

#define XVG_ARRLEN(a) (sizeof(a) / sizeof(a[0]))

#ifndef NDEBUG
#define XVG_LABEL(txt) txt
#else
#define XVG_LABEL(...) NULL
#endif

#ifndef XVG_ASSERT
#include <assert.h>
#define XVG_ASSERT(cond) assert(cond)
#endif

typedef enum XVGShapeType
{
    XVG_SHAPE_RECTANGLE, // With sharp corners
    XVG_SHAPE_ROUNDED_RECTANGLE_FILL,
    XVG_SHAPE_ROUNDED_RECTANGLE_STROKE,
    XVG_SHAPE_CIRCLE_FILL,
    XVG_SHAPE_CIRCLE_STROKE,
    XVG_SHAPE_TRIANGLE_FILL,
    XVG_SHAPE_TRIANGLE_STROKE,
    XVG_SHAPE_PIE_FILL,
    XVG_SHAPE_PIE_STROKE,
    XVG_SHAPE_ARC_ROUND_STROKE,
    XVG_SHAPE_ARC_BUTT_STROKE,
    XVG_SHAPE_LINE_ROUND, // TODO: butt?
    XVG_SHAPE_LINE_PLOT,
    XVG_SHAPE_LINE_PLOT_FILL_TOP,
    XVG_SHAPE_LINE_PLOT_FILL_BOTTOM,
} XVGShapeType;

typedef enum XVGColourType
{
    XVG_COLOUR_SOLID,
    XVG_COLOUR_LINEAR_GRADIENT,
    XVG_COLOUR_RADIAL_GRADIENT,
    XVG_COLOUR_CONIC_GRADIENT,
    XVG_COLOUR_DROP_SHADOW,
    XVG_COLOUR_INNER_SHADOW,
} XVGColourType;

// Text alignment flags
typedef enum XVGAlign
{
    // Horizontal align
    XVG_ALIGN_LEFT     = 0,      // Default, align text horizontally to left.
    XVG_ALIGN_CENTRE_X = 1 << 0, // Align text horizontally to centre.
    XVG_ALIGN_RIGHT    = 1 << 1, // Align text horizontally to right.
                                 // Vertical align

    XVG_ALIGN_BASELINE = 0,      // Default, align text vertically to baseline.
    XVG_ALIGN_TOP      = 1 << 2, // Align text vertically to top.
    XVG_ALIGN_CENTRE_Y = 1 << 3, // Align text vertically to middle.
    XVG_ALIGN_BOTTOM   = 1 << 4, // Align text vertically to bottom.

    // "Tight" alignment removes any vertical padding recommended by the fonts ascender/descender info
    // eg. if the text "yes" (note the lower case) is tight alligned to the top, the top pixels of y, e & s will hug the
    // top. Adding an upper case letter to that sequence (eg. yesterday) will push the other characters down
    // This is meant to be useful when you want text properly centre aligned
    XVG_ALIGN_TOP_TIGHT      = 1 << 5,
    XVG_ALIGN_CENTRE_Y_TIGHT = 1 << 6,
    XVG_ALIGN_BOTTOM_TIGHT   = 1 << 7,

    XVG_ALIGN_TL = (XVG_ALIGN_TOP | XVG_ALIGN_LEFT),
    XVG_ALIGN_TC = (XVG_ALIGN_TOP | XVG_ALIGN_CENTRE_X),
    XVG_ALIGN_TR = (XVG_ALIGN_TOP | XVG_ALIGN_RIGHT),

    XVG_ALIGN_CL = (XVG_ALIGN_CENTRE_Y | XVG_ALIGN_LEFT),
    XVG_ALIGN_CC = (XVG_ALIGN_CENTRE_Y | XVG_ALIGN_CENTRE_X),
    XVG_ALIGN_CR = (XVG_ALIGN_CENTRE_Y | XVG_ALIGN_RIGHT),

    XVG_ALIGN_BL = (XVG_ALIGN_BOTTOM | XVG_ALIGN_LEFT),
    XVG_ALIGN_BC = (XVG_ALIGN_BOTTOM | XVG_ALIGN_CENTRE_X),
    XVG_ALIGN_BR = (XVG_ALIGN_BOTTOM | XVG_ALIGN_RIGHT),

    XVG_ALIGN_TL_TIGHT = (XVG_ALIGN_TOP_TIGHT | XVG_ALIGN_LEFT),
    XVG_ALIGN_TC_TIGHT = (XVG_ALIGN_TOP_TIGHT | XVG_ALIGN_CENTRE_X),
    XVG_ALIGN_TR_TIGHT = (XVG_ALIGN_TOP_TIGHT | XVG_ALIGN_RIGHT),

    XVG_ALIGN_CL_TIGHT = (XVG_ALIGN_CENTRE_Y_TIGHT | XVG_ALIGN_LEFT),
    XVG_ALIGN_CC_TIGHT = (XVG_ALIGN_CENTRE_Y_TIGHT | XVG_ALIGN_CENTRE_X),
    XVG_ALIGN_CR_TIGHT = (XVG_ALIGN_CENTRE_Y_TIGHT | XVG_ALIGN_RIGHT),

    XVG_ALIGN_BL_TIGHT = (XVG_ALIGN_BOTTOM_TIGHT | XVG_ALIGN_LEFT),
    XVG_ALIGN_BC_TIGHT = (XVG_ALIGN_BOTTOM_TIGHT | XVG_ALIGN_CENTRE_X),
    XVG_ALIGN_BR_TIGHT = (XVG_ALIGN_BOTTOM_TIGHT | XVG_ALIGN_RIGHT),
} XVGAlign;

typedef enum XVGDecoration
{
    XVG_DECORATION_NONE          = 0,
    XVG_DECORATION_UNDERLINE     = 1 << 0,
    XVG_DECORATION_STRIKETHROUGH = 1 << 1,
} XVGDecoration;

typedef struct XVGFontSlot
{
    void* kbts_font_ptr;

    void*  data;
    size_t data_size;

    int owned;

    // Design 'wght' of 'xfont_inst'. 0 when the font has no wght axis
    int weight;

    // A slot is in use when 'data' is set. Fonts xfont rejects (eg. CFF, .ttc) aren't added
    XFont         xfont;
    XFontInstance xfont_inst;

    // Blue zones of 'xfont_inst', for hinting. Measured on the first hinted glyph after a weight change, not on every
    // weight switch: those happen many times a frame. Valid while xfont_hints_weight == weight (-1: not measured)
    XFontHints xfont_hints;
    int        xfont_hints_weight;
} XVGFontSlot;

typedef enum XVGTextRasterType
{
    XVG_TEXT_RASTER_GREY = 0,
    XVG_TEXT_RASTER_RGB  = 1, // For RGB layout LCD screens
    XVG_TEXT_RASTER_BGR  = 2, // For BGR layout LCD screens
} XVGTextRasterType;

// Used to identify a unique glyph.
typedef union XVGAtlasRectHeader
{
    struct
    {
        uint32_t codepoint : 32;
        unsigned font_size : 10; // Glyphs are at most 255 px (XVGAtlasRect's w, h)
        unsigned subpixel : 2;   // Horizontal phase, in steps of 1/XVG::subpixel_steps px. 0 for icons
        unsigned font_weight : 10;
        unsigned atlas_idx : 5;
        unsigned font_idx : 5;
    };
    uint64_t data;
} XVGAtlasRectHeader;

typedef struct XVGAtlasRect
{
    XVGAtlasRectHeader header;

    uint8_t x, y, w, h;

    int16_t advance_x;
    int16_t advance_y;

    int8_t bearing_x;
    int8_t bearing_y;
} XVGAtlasRect;

typedef struct XVGAtlas
{
    unsigned char* img_data;
    sg_view        img_view;
    sg_buffer      staging; // img_data goes through this into the image, see xvg_end_frame()
    // Rows written since the last upload, [dirty_y0, dirty_y1). Empty when dirty_y1 <= dirty_y0
    int  dirty_y0;
    int  dirty_y1;
    bool full;
} XVGAtlas;

typedef union XVGFont
{
    struct
    {
        uint8_t  _slot_num; // idx + 1
        uint8_t  _italic;
        uint16_t _weight;
    };
    int id;
} XVGFont;

typedef struct XVGGlyphLayout
{
    XVGAtlasRect rect;
    int          x, y;
} XVGGlyphLayout;

typedef struct XVGTextLayoutRow
{
    // Indexes into glyphs array in struct XVGTextLayout below
    short begin_idx, end_idx;
    short ymin, ymax;
    short xmin, xmax;
    int   cursor_y_px;
} XVGTextLayoutRow;

// Glyphs are shaped and aligned from left > right along the baseline of row one
// Alignment and translation on a screen should be applied at draw time
// This design is to help reduce the amount of work kbts has do to, and avoid doing multiple runs across the text
// Hopefully there is enough data here to make this possible.
// Handling multiple languages is an aftertought here and this design may prove to be bad.
typedef struct XVGTextLayout
{
    // WARNING: these values are scaled accorting to xcl->backingScaleFactor
    // You are free to use them, however you may need to remember to divide by backingScaleFactor to your work in your
    // own pixel space
    short ascender, descender;
    short line_height;
    short xmax; // The right edge of the longest (in pixels) row

    int total_height;
    int total_height_tight;

    int num_rows, cap_rows;
    int num_glyphs, cap_glyphs;
    // Offset in bytes of the rows and glyphs, relative to the XVGTextLayout pointer
    // Designed to be easily cachable in an arena allocator
    int offset_rows;
    int offset_glyphs;

    bool was_clipped;
} XVGTextLayout;

static XVGTextLayoutRow* xvg_layout_get_rows(const XVGTextLayout* l)
{
    return (XVGTextLayoutRow*)((char*)l + l->offset_rows);
}
static void xvg_layout_set_rows(XVGTextLayout* l, XVGTextLayoutRow* r) { l->offset_rows = ((char*)r - (char*)l); }
static XVGGlyphLayout* xvg_layout_get_glyphs(const XVGTextLayout* l)
{
    return (XVGGlyphLayout*)((char*)l + l->offset_glyphs);
}
static void xvg_layout_set_glyphs(XVGTextLayout* l, XVGGlyphLayout* g) { l->offset_glyphs = ((char*)g - (char*)l); }

// Get total size in bytes actually used by XVGTextLayout
size_t xvg_get_text_layout_size(const XVGTextLayout* layout);
// Copy a text layout into a tightly packed contiguous block. Does not bounds check
void xvg_copy_text_layout(const XVGTextLayout* layout, void*);
// The safe way to duplicate a text layout. Combines xvg_get_text_layout_size & xvg_copy_text_layout
XVGTextLayout* xvg_copy_text_layout_with_arena(const XVGTextLayout* layout, LinkedArena* arena);

typedef struct XVG
{
    LinkedArena* arena;
    void*        arena_top;
    LinkedArena* frame_arena;

    float backingScaleFactor;

    XVGAtlasRect* atlas_rects;

    struct
    {
        int           idx;
        stbrp_context rectpack_ctx;
        stbrp_node*   nodes;
    } current_atlas;

#ifndef XVG_MAX_FONT_SLOTS
#define XVG_MAX_FONT_SLOTS 8
#endif // XVG_MAX_FONT_SLOTS

    // Will default to the first font a user passes the library
    XVGFont     current_font;
    int         current_font_idx;
    XVGFontSlot fonts[XVG_MAX_FONT_SLOTS];

    // Currently 8 is a required maximum, due to how the shader is written
    // In theory we could support 16 (a typical hardware limit), but I've arbitrarily chosen 8
    XVGAtlas atlases[8];

    XVGTextRasterType _text_raster_type; // Set using xvg_set_text_raster_type()
    // Number of pixels to place glyphs on. 1 = 1 pixel.
    // Defaults to 4, as it looks better and mostly eliminates the need for horizontal hinting
    int subpixel_steps;
    // Vertical hinting. Generally doesn't look great. defaults to off
    bool v_hinting;
    // The text shader's gammas for reshaping coverage
    float text_gamma_light;
    float text_gamma_dark;

    int text_zoom; // Used to zoom text in test programs. Please ignore

    bool               record_glyph_misses;
    int                num_glyph_misses;
    XVGAtlasRectHeader glyph_misses[1024];

    sg_sampler smp_linear;
    sg_sampler smp_nearest_neighbour;
    sg_image   fallback_img;
    sg_view    fallback_img_view;

#ifndef XVG_TEXTURE_GENERATIONS_CAPACITY
#define XVG_TEXTURE_GENERATIONS_CAPACITY 512
#endif
    // See xvg_texture_bump(). Indexed by xvg_texture_slot(). Flat so it can be uploaded as a buffer as is
    uint32_t texture_generations[XVG_TEXTURE_GENERATIONS_CAPACITY];

    sg_pipeline pip_shapes;
    sg_pipeline pip_text_grey; // R8 atlases, normal alpha blending
    sg_pipeline pip_text_lcd;  // RGBA8 atlases, dual-source blending. id 0 when the backend doesn't support it
} XVG;

// Commands
typedef struct XVGCommandBeginPass
{
    int   pass_idx;
    float width, height;
} XVGCommandBeginPass;

typedef struct XVGCommandSetScissor
{
    int x, y, w, h;
} XVGCommandSetScissor;
typedef struct XVGCommandSetScissor XVGCommandSetViewport;

typedef struct XVGCommandDraw
{
    int        shape_buffer_start;
    int        shape_buffer_end;
    sg_view    shape_texture[4];
    sg_sampler shape_sampler;

    int text_buffer_start;
    int text_buffer_end;
} XVGCommandDraw;

typedef void (*XVGCustomFunc)(void* uptr);

typedef struct XVGCommandCustom
{
    void*         uptr;
    XVGCustomFunc func;
} XVGCommandCustom;

typedef struct XVGCommandCustomPass
{
    uint64_t      inputs_hash; // Changes whenever anything func reads changes
    void*         uptr;
    XVGCustomFunc func;
} XVGCommandCustomPass;

// A custom shader draw recorded as data. Everything the draw depends on is in here, and replay reads nothing else
typedef struct XVGCustomUniforms { int slot; const void* ptr; size_t size; } XVGCustomUniforms;
typedef struct XVGCustomUpload   { sg_buffer buffer; const void* ptr; size_t size; } XVGCustomUpload;

typedef struct XVGCustomDraw
{
    sg_pipeline       pipeline;
    sg_bindings       bindings;
    XVGCustomUniforms uniforms[4];  // slot/size 0 = unused
    XVGCustomUpload   uploads[4];   // buffer.id 0 = unused
    int               base_element, num_elements, num_instances;
    xvec4f            bounds;       // logical pixels of the pass; everything the shader draws
} XVGCustomDraw;

typedef enum XVGCommandType
{
    XVG_CMD_NONE,
    XVG_CMD_BEGIN_PASS,
    XVG_CMD_END_PASS,
    XVG_CMD_SET_SCISSOR,
    XVG_CMD_SET_VIEWPORT,
    XVG_CMD_DRAW,
    XVG_CMD_CUSTOM,
    XVG_CMD_CUSTOM_DRAW,
    XVG_CMD_CUSTOM_PASS,
} XVGCommandType;

typedef struct XVGCommand
{
    XVGCommandType type;
    const char*    label;

    union
    {
        void* data;

        XVGCommandBeginPass   beginPass;
        XVGCommandDraw        draw;
        XVGCommandSetScissor  scissor;
        XVGCommandSetViewport viewport;
        XVGCommandCustom      custom;
        const XVGCustomDraw*  custom_draw; // Copy in xvg->frame_arena
        XVGCommandCustomPass  custom_pass;
    };

    // "Link" to next item, using an index rather than a pointer
    int next_idx;
} XVGCommand;

typedef struct XVGCommandList
{
    XVG*         xvg;   // not owned
    LinkedArena* arena; // not owned

    sg_buffer shapes_sbo;
    sg_view   shapes_sbv;

    sg_view   lines_sbv;
    sg_buffer lines_sbo; // normalised y values

    sg_buffer text_sbo;
    sg_view   text_sbv;

    struct
    {
        int first_command_idx;
        int last_command_idx;

        XVGCommandDraw draw;

        unsigned num_commands;
        unsigned num_passes;
        unsigned num_shapes;
        unsigned num_line_segments;
        unsigned num_text;
    } frame;

#ifndef XVG_COMMANDS_CAPACITY
#define XVG_COMMANDS_CAPACITY 128
#endif
#ifndef XVG_PASS_CAPACITY
#define XVG_PASS_CAPACITY 16
#endif
#ifndef XVG_SHAPES_CAPACITY
#define XVG_SHAPES_CAPACITY 1024
#endif
#ifndef XVG_LINE_SEGMENTS_CAPACITY
#define XVG_LINE_SEGMENTS_CAPACITY 8192
#endif
#ifndef XVG_TEXT_CAPACITY
#define XVG_TEXT_CAPACITY 1024
#endif

    // Intrusive linked list of commands. Items use indexes rather than pointers
    XVGCommand commands[XVG_COMMANDS_CAPACITY];
    sg_pass    passes[XVG_PASS_CAPACITY];

    xvg_shape_t        shapes[XVG_SHAPES_CAPACITY];
    xvg_line_segment_t line_segments[XVG_LINE_SEGMENTS_CAPACITY];
    xvg_text_t         text[XVG_TEXT_CAPACITY];
} XVGCommandList;

// clang-format off

// Line indexes max out at UIN16_MAX. It's required by the shader
// If you need more, consider using a custom shader
_Static_assert(XVG_LINE_SEGMENTS_CAPACITY <= (1 << 16) - 1, "It's not going to fit!");

void xvg_init(XVG*, XVGTextRasterType raster_type);
void xvg_deinit(XVG*);
// Sets the raster mode. XVG currently doesn't support using mixed LCD + greyscale text. Pick one, and switch at the
// beginning of the next frame
// [WARNING] This wipes all text atlases!
void xvg_set_text_raster_type(XVG*, XVGTextRasterType);

// num_xxx sets the max length of the respective buffers
// Pass num_xxx = 0 to set defaults
XVGCommandList* xvg_command_list_create(XVG*);

// width & height are the logical size of the pass's render target
void xvg_command_begin_pass(XVGCommandList*, const sg_pass*, float width, float height, const char* label);
void xvg_command_end_pass(XVGCommandList*, const char* label);
void xvg_command_set_scissor(XVGCommandList*, int x, int y, int w, int h, const char* label);
void xvg_command_set_viewport(XVGCommandList*, int x, int y, int w, int h, const char* label);
void xvg_command_batch_draw(XVGCommandList*, const char* label);
void xvg_command_custom(XVGCommandList*, void* uptr, XVGCustomFunc func, const char* label);
// Copies the draw, its uniform bytes and its upload bytes, so your memory can change or go away after the call.
// Each uploads[] buffer is written once per frame before any pass: a buffer can only appear once per frame.
// Every storage buffer you bind must be in uploads[] this frame, or be immutable.
// bounds must cover everything the shader draws. Nothing clips to it
void xvg_command_custom_draw(XVGCommandList*, const XVGCustomDraw*, const char* label);
// Calls func once at replay, outside any pass. func may begin and end its own passes.
// inputs_hash must change whenever anything func reads changes
void xvg_command_custom_pass(XVGCommandList*, uint64_t inputs_hash, void* uptr, XVGCustomFunc func, const char* label);

// You use this can reorder items in the list
typedef struct XVGCommandListRange
{
    uint16_t begin_idx;
    uint16_t end_idx;
    uint16_t begin_num_commands;
} XVGCommandListRange;
_Static_assert(
    XVG_COMMANDS_CAPACITY < 0xffff,
    "Your capacity exceeds the range of U16, which is required by XVGCommandListRange. First consider better "
    "optimising your program. If that's not possible, change the above U16s to U32s");
XVGCommandListRange xvg_command_list_pop_begin(XVGCommandList* xcl);
XVGCommandListRange xvg_command_list_pop_end(XVGCommandList* xcl, XVGCommandListRange* range);
void                xvg_command_list_join(XVGCommandList* xcl, XVGCommandListRange* range);
// Similar to xvg_command_list_join, except adds the range to the front
void xvg_command_list_join_front(XVGCommandList* xcl, XVGCommandListRange* range);
void xvg_command_list_range_scale_opacity(XVGCommandList* xcl, const XVGCommandListRange* range, float opacity);

void xvg_begin_frame(XVG*);
void xvg_end_frame(XVG*);
// Empties every glyph & icon atlas immediately, so text and icons are rasterised again as they're drawn.
// It's recommended to call this at the beginning of a frame eg. after display scaling
// Text layouts kept across frames (eg. xvg_copy_text_layout_with_arena) point at emptied atlas rects
// Might need a generation counter to auto-detect this problem. Or just write software so fast fast we're not tempted
// to cache anything?
void xvg_clear_atlases(XVG*);
void xvg_command_list_begin_frame(XVGCommandList* xcl);
void xvg_command_list_end_frame(XVGCommandList* xcl);

// Texture generations. Some textures change their pixels while keeping the same id (glyph atlases, render targets), so
// anything hashing a texture's id should hash its generation too. Keyed by the sokol slot index of the texture view
// that gets sampled, so call xvg_texture_bump() with that view whenever you record or copy a write to its image.
// Textures that are never written after creation don't need bumping: recreating them gives them a new id
static uint32_t xvg_texture_slot(sg_view texture) { return texture.id & 0xffff; }
static void     xvg_texture_bump(XVG* xvg, sg_view texture)
{
    const uint32_t slot = xvg_texture_slot(texture);
    XVG_ASSERT(slot < XVG_TEXTURE_GENERATIONS_CAPACITY); // Raise XVG_TEXTURE_GENERATIONS_CAPACITY to your view pool size
    if (slot < XVG_TEXTURE_GENERATIONS_CAPACITY)
        xvg->texture_generations[slot]++;
}
static uint32_t xvg_texture_generation(const XVG* xvg, sg_view texture)
{
    const uint32_t slot = xvg_texture_slot(texture);
    XVG_ASSERT(slot < XVG_TEXTURE_GENERATIONS_CAPACITY);
    return slot < XVG_TEXTURE_GENERATIONS_CAPACITY ? xvg->texture_generations[slot] : 0;
}

// Shapes
// Unlike canvas style APIs, there are no 'fill' and 'stroke' commands. If 'stroke_width' is 0 the shape is implicitly
// filled. Values are in pixels. Stroking is done on the INSIDE of the shape, so you always get accurate widths
// Strokes have a maximum width of 15 with 2 exceptions: line plots (2px max), arcs & rounded line_segments (31px max)
// 'radius' is in pixels
// 'angle' and 'rotate' are in the less convential but greatly superior 'turns', which is normalised 2pi.
// 0 turns == 0 degrees/0pi. 1 turn == 360 degrees/2pi, 0.25 turn = halfpi/90deg etc.
// Colours are in the highly unintuitive but highly readable ABGR format (0xffff007f is yellow, 50% opacity). This makes
// it easy to copy paste hex codes from apps like Figma, Photoshop, or web browsers. This library swizzles to RGBA

typedef struct XVGGradient
{
    XVGColourType type;
    uint32_t      colour1;
    uint32_t      colour2;
    float         gradient_a[2];
    float         gradient_b[2];

    uint32_t   xy, wh;
    sg_view    texture;
    sg_sampler sampler;
} XVGGradient;

XVGGradient xvg_make_linear_gradient(uint32_t col_1, uint32_t col_2, float x_1, float y_1, float x_2, float y_2);
XVGGradient xvg_make_radial_gradient(uint32_t col_inner, uint32_t col_outer, float cx, float cy, float x_radius, float y_radius);
XVGGradient xvg_make_conic_gradient(uint32_t col_1, uint32_t col_2, float angle_1, float angle_2);
// Shadows blur radius is on the inside of the shape.
// Be sure to expand the area (w/h) by the radius value when drawing drop shadows
// Be sure to expand the spread by (radius * -1) when drawing inner shadows
// This will help you to maintain the correct shape proportions
// If 'is_inner_shadow' is false, shadow is drop shadow
XVGGradient xvg_make_shadow(uint32_t col_outer, uint32_t col_inner, float x_translate, float y_translate, float radius, float spread, bool is_inner_shadow);
// x/y/w/h are the coords from the image getting sampled, NOT the location you are drawing to
// Saturation can be applied to change the colour of the image, inluding the opacity ie. ffffff7f (50% opacity)
XVGGradient xvg_make_image_fill(sg_view texture, sg_sampler sampler, int x, int y, int w, int h, uint32_t sat);

void xvg_gradient_apply_image(XVGGradient* grad, sg_view texture, sg_sampler sampler, int x, int y, int w, int h);

// Hard corners, edges snapped to pixels. Horizontal and vertical only
void xvg_draw_solid_rectangle_with_gradient(XVGCommandList*, int x, int y, int width, int height, XVGGradient grad);
static void xvg_draw_solid_rectangle(XVGCommandList* xcl, int x, int y, int width, int height, unsigned col) { xvg_draw_solid_rectangle_with_gradient(xcl, x, y, width, height, (XVGGradient){.colour1 = col}); }

// Soft corners & edges
void xvg_draw_rectangle_with_gradient_ex(XVGCommandList*, float x, float y, float w, float h, float br_tr, float br_br, float br_tl, float br_bl, float stroke, XVGGradient grad);
static void xvg_draw_rectangle_with_gradient(XVGCommandList* xcl, float x, float y, float w, float h, float br, float stroke_px, XVGGradient grad) { xvg_draw_rectangle_with_gradient_ex(xcl, x, y, w, h, br, br, br, br, stroke_px, grad); }
static void xvg_draw_rectangle(XVGCommandList* xcl, float x, float y, float w, float h, float br, float stroke_px, uint32_t col) { xvg_draw_rectangle_with_gradient_ex(xcl, x, y, w, h, br, br, br, br, stroke_px, (XVGGradient){.colour1 = col}); }

// Circle
void xvg_draw_circle_with_gradient(XVGCommandList*, float cx, float cy, float radius_px, float sw, XVGGradient grad);
static void xvg_draw_circle(XVGCommandList* xcl, float cx, float cy, float radius_px, float stroke_width, uint32_t col) { xvg_draw_circle_with_gradient(xcl, cx, cy, radius_px, stroke_width, (XVGGradient){.colour1 = col}); }

// Equilateral triangle
void xvg_draw_triangle_with_gradient(XVGCommandList*, float x, float y, float w, float h, float rotate, float stroke, XVGGradient grad);
void xvg_draw_triangle(XVGCommandList*, float x, float y, float w, float h, float rotate, float stroke_px, uint32_t col);

// Pie
void xvg_draw_pie_with_gradient(XVGCommandList* xcl, float cx, float cy, float radius_px, float angle_start, float angle_end, float stroke_px, XVGGradient grad);
static void xvg_draw_pie(XVGCommandList* xcl, float cx, float cy, float radius_px, float start_turn, float end_turn, float stroke_px, uint32_t col) { xvg_draw_pie_with_gradient(xcl, cx, cy, radius_px, start_turn, end_turn, stroke_px, (XVGGradient){.colour1 = col}); }

// Arc (stroked). Round & sharp (butt) edges are available
void xvg_draw_arc_with_gradient(XVGCommandList*, float cx, float cy, float radius_px, float start_turn, float end_turn, float stroke_px, bool butt, XVGGradient grad);
static void xvg_draw_arc(XVGCommandList* xcl, float cx, float cy, float radius_px, float start_turn, float end_turn, float stroke_px, bool butt, uint32_t col) { xvg_draw_arc_with_gradient(xcl, cx, cy, radius_px, start_turn, end_turn, stroke_px, butt, (XVGGradient){.colour1 = col}); }

// Line with round edges
void xvg_draw_line_round_with_gradient(XVGCommandList*, float x0, float y0, float x1, float y1, float stroke, XVGGradient grad);
static void xvg_draw_line_round(XVGCommandList* xcl, float x0, float y0, float x1, float y1, float stroke_px, unsigned col) { xvg_draw_line_round_with_gradient(xcl, x0, y0, x1, y1, stroke_px, (XVGGradient){.colour1 = col}); }

// Useful for reusing line data used by other plots
typedef union XVGBufferRange
{
    uint32_t u32;
    struct
    {
        uint16_t begin_idx;
        uint16_t end_idx;
    };
} XVGBufferRange;

// 'data' is expected to be an array of 'width' length
// 'data' is expected to contain normalised values where 0 == (y + height), and 1 == y
// 'data' is allowed to go beyond [0-1], it will just get cropped
// 'stroke_px' is limited to the range [1-2]
// 'br' crops the line at the corners of the rectangle you're drawing
XVGBufferRange xvg_draw_line_plot(XVGCommandList*, int x, int y, int w, int h, const float* data, float br, float stroke_px, uint32_t col);
XVGBufferRange xvg_draw_line_plot_with_gradient(XVGCommandList*, int x, int y, int w, int h, const float* data, float br, float stroke_px, XVGGradient grad);
XVGBufferRange xvg_draw_line_plot_background(XVGCommandList*, int x, int y, int w, int h, const float* data, float br, uint32_t col);
XVGBufferRange xvg_draw_line_plot_background_with_gradient(XVGCommandList*, int x, int y, int w, int h, const float* data, float br, XVGGradient grad);

// Lower level API used for reusing existing parts of the line buffer
void _xvg_draw_line_plot_ex(XVGCommandList*, int x, int y, int width, int height, float crop_br, float stroke_width, XVGGradient grad, XVGShapeType shape_type, XVGBufferRange range);
XVGBufferRange _xvg_draw_line_plot_with_gradient_impl(XVGCommandList*, int x, int y, int width, int height, const float* data, float crop_br, float stroke_width, XVGGradient grad, XVGShapeType shape_type);

// FONTS
// These functions return font IDs. 0 is considered to be invalid
// By default the first font you add will be used

// 'font_filepath' is expected to be UTF8
// Windows paths are expected to use backlashes ('\'), but forward probably wortk fine
// This library takes ownership of the memory and frees it
XVGFont xvg_add_font_from_path(XVG*, const char* font_filepath);
// Same as above, except takes a file buffer, and now you're responsible for freeing the memory
// Note this memory must remain valid until you call xvg_deinit()
XVGFont xvg_add_font_from_memory(XVG*, const void* font_data, size_t font_datalen);

// Sets active font to draw and create layouts with
void xvg_set_font(XVG*, XVGFont);

// If the active font is a variable type font, sets the weight ('wght')
// 'weight': A range between 100-900. eg. 400 (regular)
// TODO: support italics ('ital')
bool xvg_set_font_ex(XVG*, XVGFont font, int weight);

void xvg_draw_text(XVGCommandList*, float x, float y, const char* text_begin, const char* text_end, unsigned font_size, XVGAlign align, uint32_t col);
void xvg_draw_text_ex(XVGCommandList*, float x, float y, const char* text_start, const char* text_end, unsigned font_size, XVGAlign alignment, XVGDecoration decoration, uint32_t colour, float break_width, float line_height_scale);

// 'start_x' is the x position (in the same coordinate space as 'break_width') that the first row's
// cursor begins at. This lets a run of text that continues mid-line (eg. after a differently-styled
// run on the same visual line) know how much room is left before it must wrap. Rows after the first
// always begin at x=0, ie. the left edge of the wrapping column. Pass 0 if the run always begins a
// fresh row/column.
// 'line_height_scale' scales the font size. Passing 0 defaults the scale to 1.0f (100%)
// 'should_clip_ellipsis' truncates the current row instead of wrapping it once it would exceed
// 'break_width': trailing glyphs are removed and replaced with three '.' glyphs, and no further
// text is laid out after that point (even text after an explicit '\n').
const XVGTextLayout* xvg_create_text_layout(XVGCommandList* xcl, const char* text_start, const char* text_end, unsigned font_size, float start_x, float break_width, float line_height_scale, bool should_clip_ellipsis);
static void xvg_release_text_layout(XVGCommandList* xcl, const XVGTextLayout* layout)
{
    linked_arena_release(xcl->arena, layout);
};
void xvg_draw_text_layout(XVGCommandList*, const XVGTextLayout* layout, int x, int y, int align, XVGDecoration dec, uint32_t col);

// clang-format on

// ICONS
// Still a draft API. Reuses the text pipeline. Render directly into the atlas used by text.
XVGAtlasRect xvg_get_icon_rect(XVG* xcl, unsigned icon_id, unsigned pixel_size, bool* needs_raster);
// Pixels per logical unit that text layouts use: backingScaleFactor / XVG::text_zoom, at least 1
int xvg_text_scale(const XVG* xvg);
// LCD (RGB/BGR) text: RGBA8 atlases and dual-source blending. Otherwise greyscale: R8 atlases
static bool xvg_is_text_lcd(const XVG* xvg) { return xvg->_text_raster_type != XVG_TEXT_RASTER_GREY; }
// The backend has dual-source blending, so XVG_TEXT_RASTER_RGB and XVG_TEXT_RASTER_BGR are available
static bool xvg_is_text_lcd_supported(const XVG* xvg) { return xvg->pip_text_lcd.id != 0; }
// Bytes per atlas pixel: 4 (RGBA8) for LCD text, 1 (R8) for greyscale
static int xvg_atlas_channels(const XVG* xvg) { return xvg_is_text_lcd(xvg) ? 4 : 1; }
// Test benches only, see XVG::record_glyph_misses. Caches a glyph rasterised elsewhere under 'key' (as logged in
// glyph_misses; atlas_idx is ignored), with its bitmap's size and bearings in pixels and its advance in 26.6 px. Write
// its pixels through _xvg_get_atlas_write_ptr() (xvg_atlas_channels() bytes per pixel, linear coverage) when the
// returned rect's header.atlas_idx != 0. Glyphs without ink (w or h 0) are cached without pixels. All atlases full:
// returns a zeroed rect
XVGAtlasRect xvg_add_glyph(XVG* xvg, XVGAtlasRectHeader key, int w, int h, int bearing_x, int bearing_y, int advance_x);
bool         _xvg_push_glyph(XVGCommandList* xcl, int pen_x, int pen_y, const XVGAtlasRect* rect, uint32_t colour);
void _xvg_get_atlas_write_ptr(XVG* xvg, const XVGAtlasRect* in_rect, unsigned char** out_pixels, unsigned* out_stride);

static unsigned xvg_colour_set_alpha_u8(unsigned col, unsigned char alpha) { return (col & 0xffffff00) | alpha; }
static unsigned xvg_colour_set_alpha_f32(unsigned col, float alpha)
{
    int alphai32 = alpha * 255;
    if (alphai32 < 0)
        alphai32 = 0;
    if (alphai32 > 255)
        alphai32 = 255;
    return xvg_colour_set_alpha_u8(col, (unsigned char)alphai32);
}

// #ifdef __cplusplus
// }
// #endif

#endif // XVG_H

#ifdef XVG_IMPL
#undef XVG_IMPL

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <utf8.h>
#include <xhl/array2.h>
#include <xhl/debug.h>
#include <xhl/files.h>
#include <xhl/maths.h>
#include <xhl/vector.h>

#if !defined(XVG_MALLOC) || !defined(XVG_REALLOC) || !defined(XVG_FREE)
#include <stdlib.h>
#define XVG_MALLOC(sz)       malloc(sz)
#define XVG_REALLOC(ptr, sz) realloc(ptr, sz)
#define XVG_FREE(ptr)        free(ptr)
#endif

uint32_t _xvg_compress_sdf_data(unsigned tex_idx, XVGShapeType shape_type, XVGColourType col_type, float stroke_width)
{
    XVG_ASSERT(stroke_width >= 0 && stroke_width < 16);
    xvecu compressed = {
        .r = tex_idx,
        .g = shape_type | (col_type << 4),
        .b = 0, // TODO: this slot is now free. The stroke width could use it to increase its maximum range
        .a = (uint8_t)(xm_minf(255, stroke_width * 16)),
    };
    return compressed.u32;
}

uint32_t _xvg_compress_border_radius(float tr, float br, float tl, float bl)
{
    xvecu compressed = {
        .r = tr,
        .g = br,
        .b = tl,
        .a = bl,
    };
    return compressed.u32;
}

uint32_t _xvg_packUnorm2x16(float low_f, float high_f)
{
    uint16_t low_u16  = (uint16_t)(xm_clampf(low_f, 0.0f, 1.0f) * 65535.0f);
    uint16_t high_u16 = (uint16_t)(xm_clampf(high_f, 0.0f, 1.0f) * 65535.0f);
    return low_u16 | (high_u16 << 16);
}

uint32_t _xvg_packUnorm4x8(float x_f, float y_f, float z_f, float w_f)
{
    xvecu compressed = {
        .r = (uint8_t)(xm_clampf(x_f, 0.0f, 1.0f) * 255.0f),
        .g = (uint8_t)(xm_clampf(y_f, 0.0f, 1.0f) * 255.0f),
        .b = (uint8_t)(xm_clampf(z_f, 0.0f, 1.0f) * 255.0f),
        .a = (uint8_t)(xm_clampf(w_f, 0.0f, 1.0f) * 255.0f),
    };
    return compressed.u32;
}

uint32_t _xvg_compress_arc_rotate_and_range(float rotate_turns, float range_turns)
{
    float rotate_norm = rotate_turns - floorf(rotate_turns);
    float range_norm  = range_turns - floorf(range_turns);
    XVG_ASSERT(rotate_norm >= 0 && rotate_norm <= 1);
    XVG_ASSERT(range_norm >= 0 && range_norm <= 1);
    return _xvg_packUnorm2x16(rotate_norm, range_norm);
}

uint32_t _xvg_pack_xy_coord(int x, int y)
{
    union
    {
        struct
        {
            int16_t low;
            int16_t high;
        };
        uint32_t u32;
    } v;
    v.low   = x;
    v.high  = y;
    v.low  += 32767;
    v.high += 32767;
    return v.u32;
}

XVGCommand* _xvg_get_command(XVGCommandList* xcl, XVGCommandType type, const char* label)
{
    int         idx = ++xcl->frame.num_commands < XVG_ARRLEN(xcl->commands) ? xcl->frame.num_commands : 0;
    XVGCommand* cmd = xcl->commands + idx;
    memset(cmd, 0, sizeof(*cmd));

    cmd->type  = type;
    cmd->label = label;

    if (xcl->frame.first_command_idx == 0)
        xcl->frame.first_command_idx = idx;

    if (xcl->frame.last_command_idx)
    {
        XVG_ASSERT(xcl->commands[xcl->frame.last_command_idx].next_idx == 0);
        xcl->commands[xcl->frame.last_command_idx].next_idx = idx;
    }

    xcl->frame.last_command_idx = idx;

    return cmd;
}

void xvg_command_begin_pass(XVGCommandList* xcl, const sg_pass* pass, float width, float height, const char* label)
{
    XVG_ASSERT(width > 0 && height > 0);
    xvg_command_batch_draw(xcl, XVG_LABEL("xvg_command_begin_pass()"));

    XVGCommand* cmd = _xvg_get_command(xcl, XVG_CMD_BEGIN_PASS, label);
    int         idx = ++xcl->frame.num_passes < XVG_ARRLEN(xcl->passes) ? xcl->frame.num_passes : 0;
    if (idx != 0)
    {
        xcl->passes[idx] = *pass;
    }
    cmd->beginPass.pass_idx = idx;
    cmd->beginPass.width    = width;
    cmd->beginPass.height   = height;
}

void xvg_command_end_pass(XVGCommandList* xcl, const char* label)
{
    xvg_command_batch_draw(xcl, XVG_LABEL("xvg_command_end_pass()"));

    _xvg_get_command(xcl, XVG_CMD_END_PASS, label);
}

void xvg_command_set_scissor(XVGCommandList* xcl, int x, int y, int w, int h, const char* label)
{
    xvg_command_batch_draw(xcl, XVG_LABEL("xvg_command_set_scissor()"));

    XVGCommand*           cmd = _xvg_get_command(xcl, XVG_CMD_SET_SCISSOR, label);
    XVGCommandSetScissor* ss  = &cmd->scissor;

    float scale = xcl->xvg->backingScaleFactor;
    ss->x       = x * scale;
    ss->y       = y * scale;
    ss->w       = w * scale;
    ss->h       = h * scale;
}

void xvg_command_set_viewport(XVGCommandList* xcl, int x, int y, int w, int h, const char* label)
{
    xvg_command_batch_draw(xcl, XVG_LABEL("xvg_command_set_viewport()"));

    XVGCommand*            cmd = _xvg_get_command(xcl, XVG_CMD_SET_VIEWPORT, label);
    XVGCommandSetViewport* sv  = &cmd->viewport;

    sv->x = x;
    sv->y = y;
    sv->w = w;
    sv->h = h;
}

void xvg_command_batch_draw(XVGCommandList* xcl, const char* label)
{
    if (xcl->frame.draw.shape_buffer_start == xcl->frame.num_shapes &&
        xcl->frame.draw.text_buffer_start == xcl->frame.num_text)
    {
        return; // nothing to draw
    }

    XVGCommand*     cmd  = _xvg_get_command(xcl, XVG_CMD_DRAW, label);
    XVGCommandDraw* draw = &cmd->draw;

    *draw = xcl->frame.draw;
    memset(&xcl->frame.draw, 0, sizeof(xcl->frame.draw));

    draw->shape_buffer_end = xcl->frame.num_shapes;
    draw->text_buffer_end  = xcl->frame.num_text;

    xcl->frame.draw.shape_buffer_start = xcl->frame.num_shapes;
    xcl->frame.draw.text_buffer_start  = xcl->frame.num_text;
}

void xvg_command_custom(XVGCommandList* xcl, void* uptr, XVGCustomFunc func, const char* label)
{
    xvg_command_batch_draw(xcl, XVG_LABEL("xvg_command_custom()"));

    XVGCommand*       cmd    = _xvg_get_command(xcl, XVG_CMD_CUSTOM, label);
    XVGCommandCustom* custom = &cmd->custom;

    custom->uptr = uptr;
    custom->func = func;
}

void xvg_command_custom_draw(XVGCommandList* xcl, const XVGCustomDraw* draw, const char* label)
{
    XVG* xvg = xcl->xvg;
    // Record between xvg_begin_frame() and xvg_end_frame(). The copies live in xvg->frame_arena, which is cleared by
    // the next xvg_begin_frame(), so they're still there when the list is replayed after xvg_end_frame()
    XVG_ASSERT(xvg->arena_top != NULL);
    XVG_ASSERT(draw->pipeline.id);
    XVG_ASSERT(draw->bounds.w >= 0 && draw->bounds.h >= 0);

    xvg_command_batch_draw(xcl, XVG_LABEL("xvg_command_custom_draw()"));

    XVGCustomDraw* copy = linked_arena_alloc(xvg->frame_arena, sizeof(*copy));
    *copy               = *draw;
    for (int i = 0; i < XVG_ARRLEN(copy->uniforms); i++)
    {
        XVGCustomUniforms* u = &copy->uniforms[i];
        if (u->size == 0)
            continue;
        XVG_ASSERT(u->ptr);
        void* bytes = linked_arena_alloc(xvg->frame_arena, u->size);
        memcpy(bytes, u->ptr, u->size);
        u->ptr = bytes;
    }
    for (int i = 0; i < XVG_ARRLEN(copy->uploads); i++)
    {
        XVGCustomUpload* up = &copy->uploads[i];
        if (up->buffer.id == 0 || up->size == 0)
            continue;
        XVG_ASSERT(up->ptr);
        XVG_ASSERT(up->size <= sg_query_buffer_size(up->buffer));
        void* bytes = linked_arena_alloc(xvg->frame_arena, up->size);
        memcpy(bytes, up->ptr, up->size);
        up->ptr = bytes;
    }

    XVGCommand* cmd  = _xvg_get_command(xcl, XVG_CMD_CUSTOM_DRAW, label);
    cmd->custom_draw = copy;
}

void xvg_command_custom_pass(
    XVGCommandList* xcl,
    uint64_t        inputs_hash,
    void*           uptr,
    XVGCustomFunc   func,
    const char*     label)
{
    XVG_ASSERT(func);
    xvg_command_batch_draw(xcl, XVG_LABEL("xvg_command_custom_pass()"));

    XVGCommand*           cmd    = _xvg_get_command(xcl, XVG_CMD_CUSTOM_PASS, label);
    XVGCommandCustomPass* custom = &cmd->custom_pass;

    custom->inputs_hash = inputs_hash;
    custom->uptr        = uptr;
    custom->func        = func;
}

struct XVGCommandListRange xvg_command_list_pop_begin(XVGCommandList* xcl)
{
    xvg_command_batch_draw(xcl, XVG_LABEL("xvg_command_list_pop_begin"));
    struct XVGCommandListRange range = {0};

    range.begin_idx          = xcl->frame.last_command_idx;
    range.begin_num_commands = xcl->frame.num_commands; // num_commands + 1 will be where the next command is

    XVG_ASSERT(range.begin_idx != 0);
    return range;
}
XVGCommandListRange xvg_command_list_pop_end(XVGCommandList* xcl, XVGCommandListRange* range)
{
    xvg_command_batch_draw(xcl, XVG_LABEL("xvg_command_list_pop_end"));

    range->end_idx = xcl->frame.last_command_idx;

    xcl->commands[range->begin_idx].next_idx = 0;

    xcl->frame.last_command_idx = range->begin_idx;
    XVG_ASSERT(range->begin_idx != 0);
    XVG_ASSERT(range->begin_idx != range->end_idx);
    return *range;
}

void xvg_command_list_join(XVGCommandList* xcl, XVGCommandListRange* range)
{
    xvg_command_batch_draw(xcl, XVG_LABEL("xvg_command_list_join"));

    if (range->end_idx == 0)
        return;

    XVG_ASSERT(range->begin_idx != 0);

    xcl->commands[xcl->frame.last_command_idx].next_idx = range->begin_num_commands + 1;

    xcl->frame.last_command_idx = range->end_idx;
}

void xvg_command_list_join_front(XVGCommandList* xcl, XVGCommandListRange* range)
{
    if (range->end_idx == 0)
        return;

    XVG_ASSERT(range->begin_idx != 0);
    XVG_ASSERT(xcl->commands[range->end_idx].next_idx == 0);

    xcl->commands[range->end_idx].next_idx = xcl->frame.first_command_idx;

    xcl->frame.first_command_idx = range->begin_num_commands + 1;
}

void xvg_command_list_range_scale_opacity(XVGCommandList* xcl, const XVGCommandListRange* range, float opacity)
{
    if (opacity >= 1)
        return;

    int cmd_idx        = (int)(range->begin_num_commands + 1);
    int inf_protection = 0;
    while (cmd_idx > 0 && cmd_idx < XVG_ARRLEN(xcl->commands) && inf_protection++ < XVG_ARRLEN(xcl->commands))
    {
        XVGCommand* cmd = xcl->commands + cmd_idx;
        if (cmd->type == XVG_CMD_DRAW)
        {
            XVGCommandDraw* draw = &cmd->draw;
            for (int i = draw->shape_buffer_start; i < draw->shape_buffer_end; i++)
            {
                xvg_shape_t*  shape = &xcl->shapes[i];
                unsigned char a1    = (unsigned char)((float)(shape->colour1 & 0xFF) * opacity);
                unsigned char a2    = (unsigned char)((float)(shape->colour2 & 0xFF) * opacity);
                shape->colour1      = xvg_colour_set_alpha_u8(shape->colour1, a1);
                shape->colour2      = xvg_colour_set_alpha_u8(shape->colour2, a2);
            }
            for (int i = draw->text_buffer_start; i < draw->text_buffer_end; i++)
            {
                xvg_text_t*   t = &xcl->text[i];
                unsigned char a = (unsigned char)((float)(t->colour & 0xFF) * opacity);
                t->colour       = xvg_colour_set_alpha_u8(t->colour, a);
            }
        }
        if (cmd_idx == (int)range->end_idx)
            break;
        cmd_idx = cmd->next_idx;
    }
}

// ███████╗██╗  ██╗ █████╗ ██████╗ ███████╗███████╗
// ██╔════╝██║  ██║██╔══██╗██╔══██╗██╔════╝██╔════╝
// ███████╗███████║███████║██████╔╝█████╗  ███████╗
// ╚════██║██╔══██║██╔══██║██╔═══╝ ██╔══╝  ╚════██║
// ███████║██║  ██║██║  ██║██║     ███████╗███████║
// ╚══════╝╚═╝  ╚═╝╚═╝  ╚═╝╚═╝     ╚══════╝╚══════╝

xvg_shape_t* _xvg_get_shape(XVGCommandList* xcl)
{
    // Branchless
    static xvg_shape_t stub;

    XVG_ASSERT(xcl->frame.num_shapes < XVG_ARRLEN(xcl->shapes));
    xvg_shape_t* ret = xcl->frame.num_shapes < XVG_ARRLEN(xcl->shapes) ? &xcl->shapes[xcl->frame.num_shapes] : &stub;

    xcl->frame.num_shapes++;
    return ret;
}

XVGGradient xvg_make_linear_gradient(
    uint32_t col_stop_1,
    uint32_t col_stop_2,
    float    x_stop_1,
    float    y_stop_1,
    float    x_stop_2,
    float    y_stop_2)
{
    return (XVGGradient){
        .type       = XVG_COLOUR_LINEAR_GRADIENT,
        .colour1    = col_stop_1,
        .colour2    = col_stop_2,
        .gradient_a = {x_stop_1, y_stop_1},
        .gradient_b = {x_stop_2, y_stop_2},
    };
}

XVGGradient xvg_make_radial_gradient(
    uint32_t col_stop_1,
    uint32_t col_stop_2,
    float    cx_stop_1,
    float    cy_stop_1,
    float    x_radius_stop_2,
    float    y_radius_stop_2)
{
    return (XVGGradient){
        .type       = XVG_COLOUR_RADIAL_GRADIENT,
        .colour1    = col_stop_1,
        .colour2    = col_stop_2,
        .gradient_a = {cx_stop_1, cy_stop_1},
        .gradient_b = {x_radius_stop_2, y_radius_stop_2},
    };
}

XVGGradient xvg_make_conic_gradient(uint32_t col_stop_1, uint32_t col_stop_2, float turn_stop_1, float turn_stop_2)
{
    float angle = 0.5f + turn_stop_1;
    float range = turn_stop_2 - turn_stop_1;
    return (XVGGradient){
        .type       = XVG_COLOUR_CONIC_GRADIENT,
        .colour1    = col_stop_1,
        .colour2    = col_stop_2,
        .gradient_a = {angle, angle},
        .gradient_b = {range, range},
    };
}

XVGGradient xvg_make_shadow(
    uint32_t col_stop_outer,
    uint32_t col_stop_inner,
    float    x_translate,
    float    y_translate,
    float    radius,
    float    spread,
    bool     is_inner_shadow)
{
    return (XVGGradient){
        .type       = is_inner_shadow ? XVG_COLOUR_INNER_SHADOW : XVG_COLOUR_DROP_SHADOW,
        .colour1    = col_stop_outer,
        .colour2    = col_stop_inner,
        .gradient_a = {x_translate, y_translate},
        .gradient_b = {radius, spread},
    };
}

void xvg_gradient_apply_image(XVGGradient* grad, sg_view texture, sg_sampler sampler, int x, int y, int w, int h)
{
    XVG_ASSERT(texture.id);
    XVG_ASSERT(sampler.id);
    XVG_ASSERT(w > 0);
    XVG_ASSERT(h > 0);
    grad->xy      = _xvg_pack_xy_coord(x, y);
    grad->wh      = w | (h << 16);
    grad->texture = texture;
    grad->sampler = sampler;
}

// x/y/w/h are the coords of the image getting sampled
XVGGradient xvg_make_image_fill(sg_view texture, sg_sampler sampler, int x, int y, int w, int h, uint32_t sat)
{
    XVG_ASSERT(texture.id);
    XVG_ASSERT(sampler.id);
    XVG_ASSERT(w > 0);
    XVG_ASSERT(h > 0);
    return (XVGGradient){
        .xy      = _xvg_pack_xy_coord(x, y),
        .wh      = w | (h << 16),
        .texture = texture,
        .sampler = sampler,
        .colour1 = sat,
    };
}

// Returns tex_idx
unsigned _xvg_set_bound_texture(XVGCommandList* xcl, const XVGGradient* grad)
{
    if (grad->texture.id == 0)
        return 0;

    unsigned i = 0;
    for (; i < XVG_ARRLEN(xcl->frame.draw.shape_texture); i++)
    {
        if (xcl->frame.draw.shape_texture[i].id == grad->texture.id)
            break;
        if (xcl->frame.draw.shape_texture[i].id == 0)
        {
            xcl->frame.draw.shape_texture[i] = grad->texture;
            break;
        }
    }

    bool tex_full = i == XVG_ARRLEN(xcl->frame.draw.shape_texture);
    // bool replace_texture = xcl->frame.draw.shape_texture.id != grad->texture.id;
    bool replace_sampler =
        xcl->frame.draw.shape_sampler.id != 0 && xcl->frame.draw.shape_sampler.id != grad->sampler.id;
    if (tex_full || replace_sampler)
    {
        xvg_command_batch_draw(xcl, XVG_LABEL("_xvg_set_bound_texture"));

        i                                = 0;
        xcl->frame.draw.shape_texture[i] = grad->texture;
    }

    xcl->frame.draw.shape_sampler = grad->sampler;

    XVG_ASSERT(i < XVG_ARRLEN(xcl->frame.draw.shape_texture));
    return i + 1;
}

void xvg_draw_circle_with_gradient(
    XVGCommandList* xcl,
    float           cx,
    float           cy,
    float           radius_px,
    float           stroke_width,
    XVGGradient     grad)
{
    unsigned tex_idx = _xvg_set_bound_texture(xcl, &grad);

    XVGShapeType shape_type = stroke_width > 0 ? XVG_SHAPE_CIRCLE_STROKE : XVG_SHAPE_CIRCLE_FILL;

    xvg_shape_t* shape = _xvg_get_shape(xcl);
    *shape             = (xvg_shape_t){
                    .topleft      = {cx - radius_px, cy - radius_px},
                    .bottomright  = {cx + radius_px, cy + radius_px},
                    .sdf_data     = _xvg_compress_sdf_data(tex_idx, shape_type, grad.type, stroke_width),
                    .colour1      = grad.colour1,
                    .colour2      = grad.colour2,
                    .gradient_a   = {grad.gradient_a[0], grad.gradient_a[1]},
                    .gradient_b   = {grad.gradient_b[0], grad.gradient_b[1]},
                    .texcoords_xy = grad.xy,
                    .texcoords_wh = grad.wh,
    };
}

void xvg_draw_solid_rectangle_with_gradient(XVGCommandList* xcl, int x, int y, int width, int height, XVGGradient grad)
{
    unsigned tex_idx = _xvg_set_bound_texture(xcl, &grad);

    xvg_shape_t* shape = _xvg_get_shape(xcl);
    *shape             = (xvg_shape_t){
                    .topleft             = {x, y},
                    .bottomright         = {x + width, y + height},
                    .sdf_data            = _xvg_compress_sdf_data(tex_idx, XVG_SHAPE_RECTANGLE, grad.type, 0),
                    .borderradius_arcpie = 0,
                    .colour1             = grad.colour1,
                    .colour2             = grad.colour2,
                    .gradient_a          = {grad.gradient_a[0], grad.gradient_a[1]},
                    .gradient_b          = {grad.gradient_b[0], grad.gradient_b[1]},
                    .texcoords_xy        = grad.xy,
                    .texcoords_wh        = grad.wh,
    };
}

void xvg_draw_rectangle_with_gradient_ex(
    XVGCommandList* xcl,
    float           x,
    float           y,
    float           w,
    float           h,
    float           br_tr,
    float           br_br,
    float           br_tl,
    float           br_bl,
    float           stroke,
    XVGGradient     grad)
{
    unsigned     tex_idx    = _xvg_set_bound_texture(xcl, &grad);
    XVGShapeType shape_type = stroke > 0 ? XVG_SHAPE_ROUNDED_RECTANGLE_STROKE : XVG_SHAPE_ROUNDED_RECTANGLE_FILL;

    xvg_shape_t* shape = _xvg_get_shape(xcl);
    *shape             = (xvg_shape_t){
                    .topleft             = {x, y},
                    .bottomright         = {x + w, y + h},
                    .sdf_data            = _xvg_compress_sdf_data(tex_idx, shape_type, grad.type, stroke),
                    .borderradius_arcpie = _xvg_compress_border_radius(br_tr, br_br, br_tl, br_bl),

                    .colour1      = grad.colour1,
                    .colour2      = grad.colour2,
                    .gradient_a   = {grad.gradient_a[0], grad.gradient_a[1]},
                    .gradient_b   = {grad.gradient_b[0], grad.gradient_b[1]},
                    .texcoords_xy = grad.xy,
                    .texcoords_wh = grad.wh,
    };
}

void xvg_draw_triangle_with_gradient(
    XVGCommandList* xcl,
    float           x,
    float           y,
    float           w,
    float           h,
    float           rotate,
    float           stroke,
    XVGGradient     grad)
{
    unsigned     tex_idx    = _xvg_set_bound_texture(xcl, &grad);
    XVGShapeType shape_type = stroke > 0 ? XVG_SHAPE_TRIANGLE_STROKE : XVG_SHAPE_TRIANGLE_FILL;

    xvg_shape_t* shape = _xvg_get_shape(xcl);
    *shape             = (xvg_shape_t){
                    .topleft             = {x, y},
                    .bottomright         = {x + w, y + h},
                    .sdf_data            = _xvg_compress_sdf_data(tex_idx, shape_type, grad.type, stroke),
                    .borderradius_arcpie = _xvg_compress_arc_rotate_and_range(rotate, 0),
                    .colour1             = grad.colour1,
                    .colour2             = grad.colour2,
                    .gradient_a          = {grad.gradient_a[0], grad.gradient_a[1]},
                    .gradient_b          = {grad.gradient_b[0], grad.gradient_b[1]},
                    .texcoords_xy        = grad.xy,
                    .texcoords_wh        = grad.wh,
    };
}

void xvg_draw_triangle(
    XVGCommandList* xcl,
    float           x,
    float           y,
    float           w,
    float           h,
    float           rotate,
    float           stroke_width,
    uint32_t        colour)
{
    XVGGradient grad = {.colour1 = colour};
    xvg_draw_triangle_with_gradient(xcl, x, y, w, h, rotate, stroke_width, grad);
}

void xvg_draw_pie_with_gradient(
    XVGCommandList* xcl,
    float           cx,
    float           cy,
    float           radius_px,
    float           start_turn,
    float           end_turn,
    float           stroke_width,
    XVGGradient     grad)
{
    unsigned     tex_idx      = _xvg_set_bound_texture(xcl, &grad);
    XVGShapeType shape_type   = stroke_width > 0 ? XVG_SHAPE_PIE_STROKE : XVG_SHAPE_PIE_FILL;
    float        angle_range  = end_turn - start_turn;
    float        angle_rotate = (end_turn + start_turn);

    xvg_shape_t* shape = _xvg_get_shape(xcl);
    *shape             = (xvg_shape_t){
                    .topleft             = {cx - radius_px, cy - radius_px},
                    .bottomright         = {cx + radius_px, cy + radius_px},
                    .sdf_data            = _xvg_compress_sdf_data(tex_idx, shape_type, grad.type, stroke_width),
                    .borderradius_arcpie = _xvg_compress_arc_rotate_and_range(angle_rotate * 0.5f, angle_range * 0.5f),
                    .colour1             = grad.colour1,
                    .colour2             = grad.colour2,
                    .gradient_a          = {grad.gradient_a[0], grad.gradient_a[1]},
                    .gradient_b          = {grad.gradient_b[0], grad.gradient_b[1]},
                    .texcoords_xy        = grad.xy,
                    .texcoords_wh        = grad.wh,
    };
}

void xvg_draw_arc_with_gradient(
    XVGCommandList* xcl,
    float           cx,
    float           cy,
    float           radius_px,
    float           start_turn,
    float           end_turn,
    float           stroke_width,
    bool            butt,
    XVGGradient     grad)
{
    if (start_turn == end_turn)
        return;

    unsigned tex_idx = _xvg_set_bound_texture(xcl, &grad);

    XVGShapeType shape_type = butt ? XVG_SHAPE_ARC_BUTT_STROKE : XVG_SHAPE_ARC_ROUND_STROKE;

    float turn_low  = xm_minf(start_turn, end_turn);
    float turn_high = xm_maxf(start_turn, end_turn);

    float rotate_turns = turn_low;
    float range_turns  = turn_high - turn_low;

    rotate_turns = range_turns * 0.5f + rotate_turns;
    range_turns  = range_turns * 0.5f;
    if (butt)
    {
        range_turns  -= 0.25f;
        rotate_turns += 0.5f;
    }

    xvg_shape_t* shape = _xvg_get_shape(xcl);
    *shape             = (xvg_shape_t){
                    .topleft             = {cx - radius_px, cy - radius_px},
                    .bottomright         = {cx + radius_px, cy + radius_px},
                    .sdf_data            = _xvg_compress_sdf_data(tex_idx, shape_type, grad.type, stroke_width * 0.5f),
                    .borderradius_arcpie = _xvg_compress_arc_rotate_and_range(rotate_turns, range_turns),
                    .colour1             = grad.colour1,
                    .colour2             = grad.colour2,
                    .gradient_a          = {grad.gradient_a[0], grad.gradient_a[1]},
                    .gradient_b          = {grad.gradient_b[0], grad.gradient_b[1]},
                    .texcoords_xy        = grad.xy,
                    .texcoords_wh        = grad.wh,
    };
}

void xvg_draw_line_round_with_gradient(
    XVGCommandList* xcl,
    float           x0,
    float           y0,
    float           x1,
    float           y1,
    float           stroke,
    XVGGradient     grad)
{
    float xl = xm_minf(x0, x1) - stroke;
    float xr = xm_maxf(x0, x1) + stroke;
    float yt = xm_minf(y0, y1) - stroke;
    float yb = xm_maxf(y0, y1) + stroke;

    xvecu stroke_offsets = {
        .r = x0 > x1 ? 255 : 0,
        .g = y0 > y1 ? 255 : 0,
        .b = x0 > x1 ? 0 : 255,
        .a = y0 > y1 ? 0 : 255,
    };

    bool line_is_descending = y0 > y1;
    if (x0 > x1)
        line_is_descending = !line_is_descending;

    xvg_shape_t* shape = _xvg_get_shape(xcl);
    *shape             = (xvg_shape_t){
                    .topleft             = {xl, yt},
                    .bottomright         = {xr, yb},
                    .sdf_data            = _xvg_compress_sdf_data(0, XVG_SHAPE_LINE_ROUND, grad.type, stroke * 0.5f),
                    .borderradius_arcpie = stroke_offsets.u32,
                    .colour1             = grad.colour1,
                    .colour2             = grad.colour2,
                    .gradient_a          = {grad.gradient_a[0], grad.gradient_a[1]},
                    .gradient_b          = {grad.gradient_b[0], grad.gradient_b[1]},
                    .texcoords_xy        = grad.xy,
                    .texcoords_wh        = grad.wh,
                    .buffer_idx_range    = line_is_descending ? 1 : 0,
    };
}

XVGBufferRange _xvg_add_line(XVGCommandList* xcl, const float* data, int len)
{
    XVGBufferRange range;
    range.begin_idx = range.end_idx = xcl->frame.num_line_segments;

    size_t    remaining_capacity = XVG_ARRLEN(xcl->line_segments) - xcl->frame.num_line_segments;
    const int backingScaleFactor = xcl->xvg->backingScaleFactor;

    int N = len * backingScaleFactor;

    if (N > remaining_capacity)
        N = 0;

    XVG_ASSERT(N > 0);
    if (N <= 0)
        return range;

    range.end_idx += N;

    if (backingScaleFactor == 2)
    {
        // Plain old linear interpolation
        xvg_line_segment_t* dst      = xcl->line_segments + range.begin_idx;
        int                 work_len = N - 2;
        int                 i, j;

        for (i = 0, j = 0; i < work_len; i += 2, j++)
        {
            float a      = data[j];
            float b      = data[j + 1];
            dst[i].y     = a;
            dst[i + 1].y = (a + b) * 0.5;
        }
        XVG_ASSERT(range.begin_idx + i == range.end_idx - 2);
        XVG_ASSERT(j == len - 1);
        dst[i].y     = data[j];
        dst[i + 1].y = data[j];
    }
    else
    {
        XVG_ASSERT(backingScaleFactor == 1);
        xstatic_assert(sizeof(xcl->line_segments[0]) == sizeof(data[0]), "Must match");
        memcpy(xcl->line_segments + range.begin_idx, data, N * sizeof(xcl->line_segments[0]));
    }

    xcl->frame.num_line_segments += N;

    XVG_ASSERT(xcl->frame.num_line_segments <= XVG_ARRLEN(xcl->line_segments));

    return range;
}

void _xvg_draw_line_plot_ex(
    XVGCommandList* xcl,
    int             x,
    int             y,
    int             width,
    int             height,
    float           crop_br,
    float           stroke_width,
    XVGGradient     grad,
    XVGShapeType    shape_type,
    XVGBufferRange  range)
{
    unsigned tex_idx = _xvg_set_bound_texture(xcl, &grad);

    xvg_shape_t* shape = _xvg_get_shape(xcl);
    *shape             = (xvg_shape_t){
                    .topleft             = {x, y - stroke_width * 0.5f},
                    .bottomright         = {x + width, y + height + stroke_width},
                    .sdf_data            = _xvg_compress_sdf_data(tex_idx, shape_type, grad.type, stroke_width),
                    .borderradius_arcpie = _xvg_compress_border_radius(crop_br, crop_br, crop_br, crop_br),
                    .buffer_idx_range    = range.u32,

                    .colour1      = grad.colour1,
                    .colour2      = grad.colour2,
                    .gradient_a   = {grad.gradient_a[0], grad.gradient_a[1]},
                    .gradient_b   = {grad.gradient_b[0], grad.gradient_b[1]},
                    .texcoords_xy = grad.xy,
                    .texcoords_wh = grad.wh,
    };
}

XVGBufferRange _xvg_draw_line_plot_with_gradient_impl(
    XVGCommandList* xcl,
    int             x,
    int             y,
    int             width,
    int             height,
    const float*    data,
    float           crop_br,
    float           stroke_width,
    XVGGradient     grad,
    XVGShapeType    shape_type)
{
    XVGBufferRange range = _xvg_add_line(xcl, data, width);
    _xvg_draw_line_plot_ex(xcl, x, y, width, height, crop_br, stroke_width, grad, shape_type, range);
    return range;
}

XVGBufferRange xvg_draw_line_plot_with_gradient(
    XVGCommandList* xcl,
    int             x,
    int             y,
    int             w,
    int             h,
    const float*    data,
    float           br,
    float           sw,
    XVGGradient     g)
{
    return _xvg_draw_line_plot_with_gradient_impl(xcl, x, y, w, h, data, br, sw, g, XVG_SHAPE_LINE_PLOT);
}

XVGBufferRange
xvg_draw_line_plot(XVGCommandList* xcl, int x, int y, int w, int h, const float* data, float br, float sw, uint32_t col)
{
    XVGGradient grad = {.colour1 = col};
    return _xvg_draw_line_plot_with_gradient_impl(xcl, x, y, w, h, data, br, sw, grad, XVG_SHAPE_LINE_PLOT);
}

XVGBufferRange xvg_draw_line_plot_background_with_gradient(
    XVGCommandList* xcl,
    int             x,
    int             y,
    int             w,
    int             h,
    const float*    data,
    float           crop_br,
    XVGGradient     grad)
{
    return _xvg_draw_line_plot_with_gradient_impl(
        xcl,
        x,
        y,
        w,
        h,
        data,
        crop_br,
        0,
        grad,
        XVG_SHAPE_LINE_PLOT_FILL_TOP);
}

XVGBufferRange xvg_draw_line_plot_background(
    XVGCommandList* xcl,
    int             x,
    int             y,
    int             w,
    int             h,
    const float*    data,
    float           crop_br,
    uint32_t        colour)
{
    XVGGradient grad = {.colour1 = colour};
    return _xvg_draw_line_plot_with_gradient_impl(
        xcl,
        x,
        y,
        w,
        h,
        data,
        crop_br,
        0,
        grad,
        XVG_SHAPE_LINE_PLOT_FILL_TOP);
}

XVGFontSlot* _xvg_get_current_font_slot(XVG* xcl) { return &xcl->fonts[xcl->current_font_idx]; }

int _xvg_get_current_font_weight(XVG* xcl) { return _xvg_get_current_font_slot(xcl)->weight; }

// Index of xfont's wght axis, -1 when there isn't one. xfont's axes are fvar's, in fvar's order, as FreeType's are
int _xvg_wght_axis(const XFont* font)
{
    for (int i = 0; i < font->num_axes; i++)
        if (font->axes[i].tag == XFONT_TAG('w', 'g', 'h', 't'))
            return i;
    return -1;
}

// Moves the slot to 'weight' (design units). Returns false when the font has no wght axis xfont knows about
bool _xvg_set_slot_weight(XVGFontSlot* sl, int weight)
{
    const int wght_axis = _xvg_wght_axis(&sl->xfont);
    if (wght_axis < 0)
        return false;

    sl->weight = weight;

    XFontAxisValue value  = {XFONT_TAG('w', 'g', 'h', 't'), (float)weight};
    XFontStatus    status = xfont_instance_init(&sl->xfont, &sl->xfont_inst, &value, 1);
    XVG_ASSERT(status >= 0);
    return true;
}

XVGFont _xvg_add_font_from_memory_impl(XVG* xcl, const void* data, size_t datalen, bool owned)
{
    for (int i = 0; i < XVG_ARRLEN(xcl->fonts); i++)
    {
        XVGFontSlot* sl = xcl->fonts + i;
        if (sl->data == NULL)
        {
            // TODO: pass data to kbts
            XFontStatus status = xfont_init(&sl->xfont, data, datalen, XFONT_SCRIPT_LATIN);
            if (status < 0)
            {
                fprintf(stderr, "[xvg] xfont rejected font slot %d: %s\n", i, xfont_status_string(status));
                memset(&sl->xfont, 0, sizeof(sl->xfont));
                if (owned)
                    XFILES_FREE((void*)data);
                break;
            }
            status = xfont_instance_init(&sl->xfont, &sl->xfont_inst, NULL, 0);
            XVG_ASSERT(status >= 0);

            sl->data               = (void*)data;
            sl->data_size          = datalen;
            sl->owned              = owned;
            sl->weight             = 0;
            sl->xfont_hints_weight = -1;

            const int wght_axis = _xvg_wght_axis(&sl->xfont);
            if (wght_axis >= 0)
                _xvg_set_slot_weight(sl, (int)sl->xfont.axes[wght_axis].def);

            XVGFont font   = {0};
            font._slot_num = i + 1;
            font._weight   = sl->weight;
            return font;
        }
    }
    return (XVGFont){0};
}

XVGFont xvg_add_font_from_path(XVG* xvg, const char* path)
{
    void*  data    = NULL;
    size_t datalen = 0;
    bool   owned   = true;
    bool   ok      = xfiles_read(path, &data, &datalen);
    XVG_ASSERT(ok);
    if (!ok)
        return (XVGFont){0};
    return _xvg_add_font_from_memory_impl(xvg, data, datalen, owned);
}

XVGFont xvg_add_font_from_memory(XVG* xvg, const void* data, size_t datalen)
{
    bool owned = false;
    return _xvg_add_font_from_memory_impl(xvg, data, datalen, owned);
}

void xvg_set_font(XVG* xvg, XVGFont font) { xvg_set_font_ex(xvg, font, font._weight); }

bool xvg_set_font_ex(XVG* xvg, XVGFont font, int weight)
{
    if (weight == 0)
        weight = 500;

    int next_font_idx = font._slot_num - 1;
    if (next_font_idx < 0)
        next_font_idx = 0;
    if (next_font_idx >= XVG_ARRLEN(xvg->fonts))
        next_font_idx = XVG_ARRLEN(xvg->fonts) - 1;
    xvg->current_font_idx = next_font_idx;

    xvg->current_font = font;

    XVGFontSlot* sl = &xvg->fonts[xvg->current_font_idx];
    if (sl->weight != 0 && sl->weight == weight)
        return true;
    bool ok = _xvg_set_slot_weight(sl, weight);
    return ok;
}

// ████████╗███████╗██╗  ██╗████████╗
// ╚══██╔══╝██╔════╝╚██╗██╔╝╚══██╔══╝
//    ██║   █████╗   ╚███╔╝    ██║
//    ██║   ██╔══╝   ██╔██╗    ██║
//    ██║   ███████╗██╔╝ ██╗   ██║
//    ╚═╝   ╚══════╝╚═╝  ╚═╝   ╚═╝
enum
{
    // Atlases are packed in 2x2 px cells so a rect's x and y fit in 8 bits (XVGAtlasRect, the text shader's
    // atlas_coords) while the atlas is 512 px. w and h stay in pixels. A rect spans ceil((w + 1) / 2) cells, leaving at
    // least 1 px of padding right and below. The vertex shader multiplies x and y by XVG_ATLAS_CELL
    XVG_ATLAS_CELL   = 2,
    XVG_ATLAS_CELLS  = 256,
    XVG_ATLAS_WIDTH  = XVG_ATLAS_CELLS * XVG_ATLAS_CELL,
    XVG_ATLAS_HEIGHT = XVG_ATLAS_WIDTH,
    // Largest font size in pixels: XVGAtlasRect's w and h are 8 bit
    XVG_MAX_FONT_SIZE = 127,
};

// Cells covering w pixels plus 1 px padding
int _xvg_atlas_cells(int px) { return (px + 1 + XVG_ATLAS_CELL - 1) / XVG_ATLAS_CELL; }

// Grows the atlas's dirty row range to include the rect's rows
void _xvg_atlas_mark_dirty(XVGAtlas* atlas, const XVGAtlasRect* rect)
{
    const int y0 = rect->y * XVG_ATLAS_CELL;
    const int y1 = y0 + rect->h;
    if (atlas->dirty_y1 <= atlas->dirty_y0)
    {
        atlas->dirty_y0 = y0;
        atlas->dirty_y1 = y1;
    }
    else
    {
        atlas->dirty_y0 = y0 < atlas->dirty_y0 ? y0 : atlas->dirty_y0;
        atlas->dirty_y1 = y1 > atlas->dirty_y1 ? y1 : atlas->dirty_y1;
    }
}

XVGAtlas _xvg_create_new_atlas(XVG* xvg)
{
    sg_image img = sg_make_image(&(sg_image_desc){
        .width          = XVG_ATLAS_WIDTH,
        .height         = XVG_ATLAS_HEIGHT,
        .pixel_format   = xvg_is_text_lcd(xvg) ? SG_PIXELFORMAT_RGBA8 : SG_PIXELFORMAT_R8,
        .usage.copy_dst = true,
    });
    XVG_ASSERT(img.id);

    const size_t img_size = (size_t)XVG_ATLAS_HEIGHT * XVG_ATLAS_WIDTH * xvg_atlas_channels(xvg);

    XVGAtlas atlas = {
        .img_view = sg_make_view(&(sg_view_desc){.texture.image = img}),
        .staging  = sg_make_buffer(&(sg_buffer_desc){
             .usage = {.staging_buffer = true, .write_transient = true, .copy_src = true},
             .size  = img_size,
        }),
    };
    XVG_ASSERT(atlas.img_view.id);
    XVG_ASSERT(atlas.staging.id);

    atlas.img_data = XVG_MALLOC(img_size);
    memset(atlas.img_data, 0, img_size);

    return atlas;
}

XVGAtlas* _xvg_get_current_font_atlas(XVG* xcl)
{
    XVG_ASSERT(xcl->current_atlas.idx < XVG_ARRLEN(xcl->atlases));
    return xcl->atlases + xcl->current_atlas.idx;
}

int _xvg_try_pack(XVG* xcl, stbrp_rect* rect)
{
    XVGAtlas* atlas = _xvg_get_current_font_atlas(xcl);

    int num_packed = stbrp_pack_rects(&xcl->current_atlas.rectpack_ctx, rect, 1);

    bool failed_to_pack = num_packed == 0;
    if (failed_to_pack)
    {
        atlas->full = true;

        bool can_create_new_atlas = (xcl->current_atlas.idx + 1) < XVG_ARRLEN(xcl->atlases);
        // XVG_ASSERT(can_create_new_atlas);
        if (can_create_new_atlas) // atlas is full
        {
            // Move to the next atlas. After xvg_clear_atlases() it may already exist (emptied), so reuse it
            xcl->current_atlas.idx++;
            atlas = xcl->atlases + xcl->current_atlas.idx;
            if (atlas->img_data == NULL)
                *atlas = _xvg_create_new_atlas(xcl);

            // Clear rectpack
            memset(&xcl->current_atlas.rectpack_ctx, 0, sizeof(xcl->current_atlas.rectpack_ctx));
            stbrp_init_target(
                &xcl->current_atlas.rectpack_ctx,
                XVG_ATLAS_CELLS,
                XVG_ATLAS_CELLS,
                xcl->current_atlas.nodes,
                xarr_len(xcl->current_atlas.nodes));

            rect->was_packed = 0;
            num_packed       = stbrp_pack_rects(&xcl->current_atlas.rectpack_ctx, rect, 1);
            XVG_ASSERT(num_packed == 1);
        }
    }
    return num_packed;
}

void _xvg_get_atlas_write_ptr(XVG* xvg, const XVGAtlasRect* in_rect, unsigned char** out_pixels, unsigned* out_stride)
{
    unsigned idx = in_rect->header.atlas_idx;
    idx          = xm_clampf(idx, 1, XVG_ARRLEN(xvg->atlases) + 1);

    const int      channels = xvg_atlas_channels(xvg);
    const unsigned stride   = XVG_ATLAS_WIDTH * channels;
    XVGAtlas*      atlas    = xvg->atlases + idx - 1;
    unsigned char* dst =
        atlas->img_data + in_rect->y * XVG_ATLAS_CELL * stride + in_rect->x * XVG_ATLAS_CELL * channels;
    // Fires when XVG::_text_raster_type was written directly instead of through xvg_set_text_raster_type(), so the
    // atlas is the other format and these writes would overrun it
    XVG_ASSERT(
        sg_query_image_pixelformat(sg_query_view_desc(atlas->img_view).texture.image) ==
        (channels == 4 ? SG_PIXELFORMAT_RGBA8 : SG_PIXELFORMAT_R8));
    if (out_pixels != NULL)
        *out_pixels = dst;
    if (out_stride != NULL)
        *out_stride = stride;
}

// 'subpixel': the glyph is moved right by subpixel / XVG::subpixel_steps px before rasterising
int _xvg_raster_glyph(
    XVG*     xvg,
    int      codepoint,
    uint32_t glyph_index,
    unsigned font_size,
    unsigned font_weight,
    unsigned subpixel)
{
    int num_packed = 0;

    XVGAtlas*    atlas = _xvg_get_current_font_atlas(xvg);
    XVGFontSlot* sl    = _xvg_get_current_font_slot(xvg);

    if (sl->xfont.units_per_em == 0 || atlas->full)
        return num_packed;

    const float x_offset = subpixel ? (float)subpixel / xvg->subpixel_steps : 0;
    const bool  is_lcd   = xvg_is_text_lcd(xvg);
    const bool  is_bgr   = xvg->_text_raster_type == XVG_TEXT_RASTER_BGR;

    {
        // Outline and raster working memory are scratch, released before returning. A 127 px LCD glyph needs ~4 MB
        void* const frame_top = linked_arena_get_top(xvg->frame_arena);

        const XFontRasterMode mode  = !is_lcd ? XFONT_RASTER_GREY : is_bgr ? XFONT_RASTER_LCD_BGR : XFONT_RASTER_LCD;
        const float           scale = (float)font_size / sl->xfont.units_per_em;

        const size_t outline_mem_len = xfont_outline_mem_size(&sl->xfont);
        void*        outline_mem     = linked_arena_alloc(xvg->frame_arena, outline_mem_len);
        XFontStatus  status          = XFONT_OK;

        if (xvg->v_hinting && sl->xfont_hints_weight != sl->weight)
        {
            status = xfont_hints_init(&sl->xfont, &sl->xfont_inst, outline_mem, outline_mem_len, &sl->xfont_hints);
            XVG_ASSERT(status >= 0);
            sl->xfont_hints_weight = sl->weight;
        }

        XFontGlyphOutline outline = {0};
        status =
            xfont_outline(&sl->xfont, &sl->xfont_inst, (uint16_t)glyph_index, outline_mem, outline_mem_len, &outline);
        XVG_ASSERT(status >= 0);

        if (xvg->v_hinting && status >= 0 && outline.num_points > 0)
        {
            XFontPoint* hinted = linked_arena_alloc(xvg->frame_arena, sizeof(XFontPoint) * outline.num_points);
            xfont_hint(&sl->xfont_hints, scale, &outline, hinted, &outline);
        }

        float       advance = 0;
        uint16_t    glyph16 = (uint16_t)glyph_index;
        XFontResult res     = xfont_advances(&sl->xfont, &sl->xfont_inst, &glyph16, 1, &advance, 1);
        XVG_ASSERT(res.status >= 0);

        const XFontBitmapBox box = xfont_raster_box(&outline, scale, x_offset, mode);

        // Like FreeType's path: glyphs with no pixels (spaces) aren't cached
        if (status >= 0 && box.width > 0 && box.height > 0)
        {
            stbrp_rect rect = {.w = _xvg_atlas_cells(box.width), .h = _xvg_atlas_cells(box.height)};
            num_packed      = _xvg_try_pack(xvg, &rect);
            if (num_packed)
            {
                // XVG_ASSERT(box.left >= -128 && box.left < 127);
                // XVG_ASSERT(box.top >= -128 && box.top < 127);
                const float advance_26_6 = advance * scale * 64;
                XVG_ASSERT(advance_26_6 < (1 << 15));

                XVGAtlasRect arect       = {0};
                arect.header.codepoint   = codepoint;
                arect.header.font_size   = font_size;
                arect.header.font_weight = font_weight;
                arect.header.subpixel    = subpixel;
                arect.header.font_idx    = (uint8_t)xvg->current_font_idx;
                arect.header.atlas_idx   = (uint8_t)xvg->current_atlas.idx + 1;
                arect.bearing_x          = box.left;
                arect.bearing_y          = box.top;
                arect.x                  = rect.x;
                arect.y                  = rect.y;
                arect.w                  = box.width;
                arect.h                  = box.height;
                arect.advance_x          = (int16_t)floorf(advance_26_6 + 0.5f);
                XVG_ASSERT(arect.x * XVG_ATLAS_CELL + arect.w < XVG_ATLAS_WIDTH);
                XVG_ASSERT(arect.y * XVG_ATLAS_CELL + arect.h < XVG_ATLAS_HEIGHT);

                xarr_push(xvg->atlas_rects, arect);
                atlas = _xvg_get_current_font_atlas(xvg);

                // Straight into the atlas: grey into R8, LCD into RGBA8, both laid out as xfont writes them
                unsigned char* dst    = NULL;
                unsigned       stride = 0;
                _xvg_get_atlas_write_ptr(xvg, &arect, &dst, &stride);

                const size_t raster_working_memory_len = xfont_raster_working_memory_size(box, mode);
                void*        raster_working_memory = linked_arena_alloc(xvg->frame_arena, raster_working_memory_len);
                status                             = xfont_raster(
                    &outline,
                    scale,
                    x_offset,
                    mode,
                    box,
                    dst,
                    (int)stride,
                    raster_working_memory,
                    raster_working_memory_len);
                XVG_ASSERT(status >= 0);

                _xvg_atlas_mark_dirty(atlas, &arect);
            }
        }

        linked_arena_release(xvg->frame_arena, frame_top);
    }
    return num_packed;
}

enum
{
    XVG_ICON_FONT_IDX_TAG = (1 << 5) - 1, // max value representable in XVGAtlasRectHeader::font_idx (5 bits)
};

XVGAtlasRect _xvg_reserve_icon_rect(XVG* xvg, unsigned icon_id, unsigned pixel_size)
{
    XVGAtlasRect stub  = {0};
    XVGAtlas*    atlas = _xvg_get_current_font_atlas(xvg);
    if (atlas->full || pixel_size == 0 || pixel_size > 255)
        return stub;

    stbrp_rect rect       = {.w = _xvg_atlas_cells(pixel_size), .h = _xvg_atlas_cells(pixel_size)};
    int        num_packed = _xvg_try_pack(xvg, &rect);

    if (!num_packed)
        return stub;

    XVGAtlasRect arect     = {0};
    arect.header.codepoint = icon_id;
    arect.header.font_size = pixel_size;
    arect.header.font_idx  = XVG_ICON_FONT_IDX_TAG;
    arect.header.atlas_idx = (uint8_t)xvg->current_atlas.idx + 1;
    arect.x                = rect.x;
    arect.y                = rect.y;
    arect.w                = (uint8_t)pixel_size;
    arect.h                = (uint8_t)pixel_size;
    XVG_ASSERT(arect.x * XVG_ATLAS_CELL + arect.w < XVG_ATLAS_WIDTH);
    XVG_ASSERT(arect.y * XVG_ATLAS_CELL + arect.h < XVG_ATLAS_HEIGHT);

    xarr_push(xvg->atlas_rects, arect);

    _xvg_atlas_mark_dirty(atlas, &arect);

    return arect;
}

// Get cached rect. Rasters the rect to an atlas if not already cached
// TODO: use fallback fonts. This may require accepting utf32 codepoints to detect language
// 'subpixel': horizontal phase, see XVGAtlasRectHeader
XVGAtlasRect _xvg_get_atlas_rect(
    XVG*     xcl,
    int      codepoint,
    uint32_t glyph_index,
    unsigned font_size,
    unsigned font_weight,
    unsigned subpixel)
{
    const int num_rects = xarr_len(xcl->atlas_rects);
    XVG_ASSERT(font_size < (1 << 10));
    XVG_ASSERT(subpixel < 4);

    XVGAtlasRectHeader header_a = {
        .codepoint   = codepoint,
        .font_size   = font_size,
        .subpixel    = subpixel,
        .font_weight = font_weight,
        .font_idx    = xcl->current_font_idx,
    };

    for (int j = 0; j < num_rects; j++)
    {
        XVGAtlasRectHeader header_b = xcl->atlas_rects[j].header;
        header_b.atlas_idx          = 0;
        if (header_a.data == header_b.data)
        {
            XVGAtlasRect* rect = xcl->atlas_rects + j;
            XVG_ASSERT(rect->x * XVG_ATLAS_CELL + rect->w < XVG_ATLAS_WIDTH);
            XVG_ASSERT(rect->y * XVG_ATLAS_CELL + rect->h < XVG_ATLAS_HEIGHT);
            return *rect;
        }
    }

    // Test benches: log the key and lay out with xfont's advance, without pixels (XVG::record_glyph_misses)
    if (xcl->record_glyph_misses)
    {
        bool logged = false;
        for (int j = 0; j < xcl->num_glyph_misses && !logged; j++)
            logged = xcl->glyph_misses[j].data == header_a.data;
        if (!logged && xcl->num_glyph_misses < XVG_ARRLEN(xcl->glyph_misses))
            xcl->glyph_misses[xcl->num_glyph_misses++] = header_a;

        XVGAtlasRect       miss    = {0};
        const XVGFontSlot* sl      = _xvg_get_current_font_slot(xcl);
        float              advance = 0;
        uint16_t           glyph16 = (uint16_t)glyph_index;
        if (sl->xfont.units_per_em != 0)
        {
            XFontResult res = xfont_advances(&sl->xfont, &sl->xfont_inst, &glyph16, 1, &advance, 1);
            XVG_ASSERT(res.status >= 0);
        }
        const int upem = sl->xfont.units_per_em ? sl->xfont.units_per_em : 1;
        miss.advance_x = (int16_t)floorf(advance * font_size / upem * 64 + 0.5f);
        // As wide as its advance, like spaces in layout, so row bounds and word wrapping stay consistent while the
        // ink is missing. Not drawn: atlas_idx is 0
        const int w_px = miss.advance_x > 0 ? miss.advance_x >> 6 : 0;
        miss.w         = (uint8_t)(w_px > 255 ? 255 : w_px);
        return miss;
    }

    int did_raster = _xvg_raster_glyph(xcl, codepoint, glyph_index, font_size, font_weight, subpixel);
    if (did_raster)
    {
        XVG_ASSERT(num_rects + 1 == xarr_len(xcl->atlas_rects));
        XVGAtlasRect* rect = xcl->atlas_rects + num_rects;
        XVG_ASSERT(rect->x * XVG_ATLAS_CELL + rect->w < XVG_ATLAS_WIDTH);
        return *rect;
    }

    // Note: this stub has a texture view id of 0
    // sokol_gfx should assert in debug mode when trying to bind a texture view with an id of 0
    // In release it should skip all draws using that view. This is our desired behaviour
    XVGAtlasRect stub = {0};
    return stub;
}

xvg_text_t* _xvg_get_text(XVGCommandList* xcl)
{
    static xvg_text_t stub;

    xvg_text_t* ret = xcl->frame.num_text < XVG_ARRLEN(xcl->text) ? &xcl->text[xcl->frame.num_text] : &stub;

    xcl->frame.num_text++;

    return ret;
}

bool _xvg_push_glyph(XVGCommandList* xcl, int x, int y, const XVGAtlasRect* rect, uint32_t colour)
{
    bool should_push = rect->header.atlas_idx != 0;
    if (should_push)
    {
        xvg_text_t* obj = _xvg_get_text(xcl);
        // obj->topleft[0] = pen_x + (int)rect->bearing_x; // If using floating point coords
        // obj->topleft[1] = pen_y - (int)rect->bearing_y;
        obj->topleft      = _xvg_pack_xy_coord(x + (int)rect->bearing_x, y - (int)rect->bearing_y);
        obj->atlas_coords = (xvecu){.r = rect->x, .g = rect->y, .b = rect->w, .a = rect->h}.u32;
        obj->colour       = colour;
        obj->atlas_idx    = rect->header.atlas_idx;
    }
    return should_push;
}

int xvg_text_scale(const XVG* xvg)
{
    const int zoom  = xvg->text_zoom < 1 ? 1 : xvg->text_zoom;
    const int scale = (int)xvg->backingScaleFactor / zoom;
    return scale < 1 ? 1 : scale;
}

XVGAtlasRect xvg_add_glyph(XVG* xvg, XVGAtlasRectHeader key, int w, int h, int bearing_x, int bearing_y, int advance_x)
{
    XVGAtlasRect arect     = {0};
    arect.header           = key;
    arect.header.atlas_idx = 0;
    arect.bearing_x        = (int8_t)bearing_x;
    arect.bearing_y        = (int8_t)bearing_y;
    arect.advance_x        = (int16_t)advance_x;
    XVG_ASSERT(w >= 0 && w <= 255 && h >= 0 && h <= 255);
    XVG_ASSERT(advance_x < (1 << 15));

    if (w > 0 && h > 0)
    {
        stbrp_rect rect       = {.w = _xvg_atlas_cells(w), .h = _xvg_atlas_cells(h)};
        int        num_packed = _xvg_try_pack(xvg, &rect);
        if (!num_packed)
            return (XVGAtlasRect){0};

        arect.header.atlas_idx = (uint8_t)xvg->current_atlas.idx + 1;
        arect.x                = rect.x;
        arect.y                = rect.y;
        arect.w                = (uint8_t)w;
        arect.h                = (uint8_t)h;
        XVG_ASSERT(arect.x * XVG_ATLAS_CELL + arect.w < XVG_ATLAS_WIDTH);
        XVG_ASSERT(arect.y * XVG_ATLAS_CELL + arect.h < XVG_ATLAS_HEIGHT);
        _xvg_atlas_mark_dirty(_xvg_get_current_font_atlas(xvg), &arect);
    }
    xarr_push(xvg->atlas_rects, arect);
    return arect;
}

XVGAtlasRect xvg_get_icon_rect(XVG* xcl, uint32_t icon_id, unsigned pixel_size, bool* needs_raster)
{
    *needs_raster = false;

    XVGAtlasRectHeader header_a = {
        .codepoint = icon_id,
        .font_size = pixel_size,
        .font_idx  = XVG_ICON_FONT_IDX_TAG,
    };

    const int num_rects = xarr_len(xcl->atlas_rects);
    for (int j = 0; j < num_rects; j++)
    {
        XVGAtlasRectHeader header_b = xcl->atlas_rects[j].header;
        header_b.atlas_idx          = 0;
        if (header_a.data == header_b.data)
            return xcl->atlas_rects[j];
    }

    *needs_raster = true;
    return _xvg_reserve_icon_rect(xcl, icon_id, pixel_size);
}

XVGTextLayoutRow* _xvg_begin_row(XVG* xcl, XVGTextLayout* layout, int cursor_x_px, int cursor_y_px)
{
    XVG_ASSERT(layout->num_rows <= layout->cap_rows);
    XVGTextLayoutRow* rows = xvg_layout_get_rows(layout);
    if (layout->num_rows >= layout->cap_rows)
    {
        // realloc
        layout->cap_rows            *= 2;
        XVGTextLayoutRow* next_rows  = linked_arena_alloc(xcl->arena, sizeof(*next_rows) * layout->cap_rows);
        memcpy(next_rows, rows, sizeof(*next_rows) * layout->num_rows);

        xvg_layout_set_rows(layout, next_rows);
        rows = next_rows;
    }

    rows[layout->num_rows++] =
        (XVGTextLayoutRow){.begin_idx = layout->num_glyphs, .xmin = cursor_x_px, .cursor_y_px = cursor_y_px};
    return rows;
}

void _xvg_end_row(XVGTextLayout* layout, int ymin, int ymax, int xmax)
{
    // XVG_ASSERT(layout->num_rows > 0);
    if (layout->num_rows > 0)
    {
        XVGTextLayoutRow* rows = xvg_layout_get_rows(layout);
        XVGTextLayoutRow* row  = &rows[layout->num_rows - 1];

        row->end_idx = layout->num_glyphs;
        row->ymin    = ymin;
        row->ymax    = ymax;
        row->xmax    = xmax;
    }
}

// Lazy and fast layout
const XVGTextLayout* xvg_create_text_layout(
    XVGCommandList* xcl,
    const char*     text_start,
    const char*     text_end,
    unsigned        font_size,
    float           start_x,
    float           break_width,
    float           line_height_scale,
    bool            should_clip_ellipsis)
{
    static const XVGTextLayout stub = {0};
    XVGFontSlot*               sl   = _xvg_get_current_font_slot(xcl->xvg);
    XVG_ASSERT(sl->xfont.units_per_em != 0);
    if (sl->xfont.units_per_em == 0)
        return &stub;

    XVG_ASSERT(font_size > 0);
    XVG_ASSERT(font_size <= XVG_MAX_FONT_SIZE);
    if (font_size < 6) // Can text be smaller than 6?
        font_size = 6;
    if (font_size > XVG_MAX_FONT_SIZE)
        font_size = XVG_MAX_FONT_SIZE;

    // 0 puts all multiline text on the same line. 0 is a good default for most things, so make 0 1...
    if (line_height_scale <= 0)
        line_height_scale = 1;

    if (text_end == NULL)
        text_end = text_start + strlen(text_start);

    const size_t   text_len           = text_end - text_start;
    const int      backingScaleFactor = xvg_text_scale(xcl->xvg);
    const unsigned font_weight        = sl->weight;

    // Subpixel positioning (XVG::subpixel_steps): each glyph's pen rounds to the nearest 1/steps px, and the glyph is
    // rasterised at that phase
    int steps = xcl->xvg->subpixel_steps;
    steps     = steps < 1 ? 1 : steps > 4 ? 4 : steps;

    font_size   *= backingScaleFactor;
    start_x     *= backingScaleFactor;
    break_width *= backingScaleFactor;

    XVGTextLayout* layout = linked_arena_alloc_clear(xcl->arena, sizeof(*layout));
    layout->cap_glyphs    = text_len * 2;

    layout->cap_rows = text_len >> 4;
    if (layout->cap_rows < 8)
        layout->cap_rows = 8;
    if (layout->cap_glyphs < 32)
        layout->cap_glyphs = 32;
    XVGTextLayoutRow* rows   = linked_arena_alloc_clear(xcl->arena, sizeof(*rows) * layout->cap_rows);
    XVGGlyphLayout*   glyphs = linked_arena_alloc(xcl->arena, sizeof(*glyphs) * layout->cap_glyphs);
    xvg_layout_set_rows(layout, rows);
    xvg_layout_set_glyphs(layout, glyphs);

    // 26.6 pixels
    int64_t ascender_26_6, descender_26_6, height_26_6, space_advance;
    {
        // Rounded as FreeType rounds face->size->metrics: ascender up, descender down, height to nearest
        int asc = 0, desc = 0, gap = 0;
        xfont_get_vmetrics(&sl->xfont, &asc, &desc, &gap);
        const double scale = (double)font_size / sl->xfont.units_per_em;
        ascender_26_6      = (int64_t)ceil(asc * scale) * 64;
        descender_26_6     = (int64_t)floor(desc * scale) * 64;
        height_26_6        = (int64_t)floor((asc - desc + gap) * scale + 0.5) * 64;

        uint32_t    space_cp    = ' ';
        uint16_t    space_glyph = 0;
        float       advance     = 0;
        XFontResult res         = xfont_codepoints_to_glyphs(&sl->xfont, &space_cp, 1, &space_glyph, 1);
        XVG_ASSERT(res.status >= 0);
        res = xfont_advances(&sl->xfont, &sl->xfont_inst, &space_glyph, 1, &advance, 1);
        XVG_ASSERT(res.status >= 0);
        space_advance = (int64_t)floor(advance * scale * 64 + 0.5);
    }

    int64_t line_height = (double)height_26_6 * line_height_scale;

    layout->ascender    = ascender_26_6 >> 6;
    layout->descender   = descender_26_6 >> 6;
    layout->line_height = line_height >> 6;

    XVG_ASSERT(space_advance);

    // Clang-cl makes INT64_MAX a negative integer if we aren't super explicit with types here
    const int64_t break_row_x    = break_width != 0 ? (int64_t)(break_width * 64) : (int64_t)INT64_MAX;
    const int64_t break_row_x_px = break_row_x >> 6;
    XVG_ASSERT(break_row_x >= 0);

    // 'start_x' offsets the cursor on the first row. Successive rows wrap to x=0
    int64_t CursorX   = (int64_t)(start_x * 64);
    int64_t CursorY   = 0;
    int     line_xmax = 0, line_xmin = 0;
    int     line_ymax = 0, line_ymin = 0;
    int     layout_xmax = 0;

    rows                       = _xvg_begin_row(xcl->xvg, layout, CursorX >> 6, CursorY >> 6);
    const char* iter           = text_start;
    unsigned    prev_glyph_idx = 0;

    // -1 means "no space seen yet in this row" — must NOT be 0, since a space can legitimately be the
    // very first glyph of a row (eg. a run of text that begins with a literal space), which is itself a
    // valid break point at glyph index 0.
    int     num_glyphs_at_last_space = -1;
    int64_t CursorX_at_last_space    = -1;
    int     line_max_at_last_space   = 0;
    while (iter < text_end)
    {
        union XVGCodepoint
        {
            int  i32;
            char str[4]; // helps to view codepoint in a debugger
        };
        union XVGCodepoint cp = {0};

        const char* prev_iter = iter; // unused. just for debugging...

        iter = utf8codepoint(iter, &cp.i32);

        switch (cp.i32)
        {
        // case 32: // SP, space
        case 10: // LF, \n
        {
            layout_xmax = xm_maxi(layout_xmax, line_xmax);

            _xvg_end_row(layout, line_ymin, line_ymax, line_xmax);

            prev_glyph_idx = 0;
            line_xmin      = 0;
            line_xmax      = 0;
            line_ymin      = 0;
            line_ymax      = 0;

            num_glyphs_at_last_space = -1;
            CursorX_at_last_space    = -1;
            line_max_at_last_space   = 0;

            CursorX  = 0;
            CursorY += line_height;

            rows = _xvg_begin_row(xcl->xvg, layout, CursorX >> 6, CursorY >> 6);
            break;
        }
        default:
        {
            // char     c         = cp;
            unsigned glyph_idx = 0;
            {
                // One at a time until there's shaping to batch for
                uint32_t    cp32    = (uint32_t)cp.i32;
                uint16_t    glyph16 = 0;
                XFontResult res     = xfont_codepoints_to_glyphs(&sl->xfont, &cp32, 1, &glyph16, 1);
                XVG_ASSERT(res.status >= 0);
                glyph_idx = glyph16;
            }
            // XVG_ASSERT(glyph_idx != 0);

            // Kerning (between prev_glyph_idx and glyph_idx) would go here, into the cursor: before the space
            // bookkeeping below so word wrapping sees it, and before the glyph is fetched, as its subpixel phase
            // depends on the kerned position. xfont kerning isn't wired in yet (DEPRECATING_FREETYPE.md)

            // Whole pixels truncate, as they always have. Phases round to the nearest step, which can carry into the
            // next pixel
            int      pen_px = (int)(CursorX >> 6);
            unsigned phase  = 0;
            if (steps > 1)
            {
                const int64_t q = (CursorX * steps + 32) >> 6;
                pen_px          = (int)(q / steps);
                phase           = (unsigned)(q % steps);
            }

            XVGGlyphLayout glyph = {
                .rect = _xvg_get_atlas_rect(xcl->xvg, cp.i32, glyph_idx, font_size, font_weight, phase),
            };

            if (cp.i32 == 32) // space
            {
                glyph.rect.w             = space_advance >> 6;
                glyph.rect.advance_x     = space_advance;
                line_max_at_last_space   = line_xmax;
                num_glyphs_at_last_space = layout->num_glyphs;
                CursorX_at_last_space    = CursorX;
            }

            bool add_to_metadata = layout->num_glyphs < layout->cap_glyphs;
            if (add_to_metadata)
            {
                line_ymax = xm_maxi(line_ymax, glyph.rect.bearing_y);
                line_ymin = xm_mini(line_ymin, glyph.rect.bearing_y - glyph.rect.h);
                glyph.x   = pen_px;
                glyph.y   = CursorY >> 6;
                XVG_ASSERT(glyph.x >= 0);

                line_xmax = xm_maxi(line_xmax, glyph.x + glyph.rect.w + glyph.rect.bearing_x);

                glyphs[layout->num_glyphs++] = glyph;
            }
            // This assertion can fire on missing glyphs that overlab existing glyphs. eg diacritical marks (¨,`,´)
            // XVG_ASSERT(glyph.rect.advance_x > 0);

            CursorX        += glyph.rect.advance_x;
            prev_glyph_idx  = glyph_idx;

            bool should_break_word = line_xmax > break_row_x_px;
            if (should_break_word && should_clip_ellipsis)
            {
                unsigned dot_glyph_idx = 0;
                {
                    uint32_t    dot_cp    = '.';
                    uint16_t    dot_glyph = 0;
                    XFontResult res       = xfont_codepoints_to_glyphs(&sl->xfont, &dot_cp, 1, &dot_glyph, 1);
                    XVG_ASSERT(res.status >= 0);
                    dot_glyph_idx = dot_glyph;
                }
                XVGAtlasRect  dot_rect = _xvg_get_atlas_rect(xcl->xvg, '.', dot_glyph_idx, font_size, font_weight, 0);
                const int64_t ellipsis_width_px = (dot_rect.advance_x * 3) >> 6;

                const short row_begin_idx = rows[layout->num_rows - 1].begin_idx;

                // Pop glyphs from the tail of this row until the remaining content plus the ellipsis fits.
                while (layout->num_glyphs > row_begin_idx)
                {
                    const XVGGlyphLayout* last      = &glyphs[layout->num_glyphs - 1];
                    const int             last_edge = last->x + last->rect.w + last->rect.bearing_x;
                    if (last_edge + ellipsis_width_px <= break_row_x_px)
                        break;

                    // Rewind to where this glyph was placed. Subtracting its advance alone would leave its kerning
                    // behind. Its phase is kept (spaces have none: they aren't cached)
                    CursorX = ((int64_t)last->x << 6) + (int64_t)last->rect.header.subpixel * 64 / steps;
                    layout->num_glyphs--;
                }

                // Recompute this row's bounds from what's left (removing the tail can only shrink them).
                line_xmax = 0;
                line_ymax = 0;
                line_ymin = 0;
                for (int i = row_begin_idx; i < layout->num_glyphs; i++)
                {
                    const XVGGlyphLayout* g = &glyphs[i];
                    line_xmax               = xm_maxi(line_xmax, g->x + g->rect.w + g->rect.bearing_x);
                    line_ymax               = xm_maxi(line_ymax, g->rect.bearing_y);
                    line_ymin               = xm_mini(line_ymin, g->rect.bearing_y - g->rect.h);
                }

                // If 'break_row_x_px' is too narrow to fit all three dots (eg. an extremely small
                // break_width), stop adding dots once they'd overflow rather than drawing all three
                // regardless — the ellipsis itself gets clipped instead of the row overflowing.

                int num_dots_added = 0;
                for (; num_dots_added < 3 && layout->num_glyphs < layout->cap_glyphs; num_dots_added++)
                {
                    XVGGlyphLayout dot = {.rect = dot_rect, .x = (int)(CursorX >> 6), .y = (int)(CursorY >> 6)};
                    if (steps > 1)
                    {
                        const int64_t q = (CursorX * steps + 32) >> 6;
                        dot.x           = (int)(q / steps);
                        dot.rect        = _xvg_get_atlas_rect(
                            xcl->xvg,
                            '.',
                            dot_glyph_idx,
                            font_size,
                            font_weight,
                            (unsigned)(q % steps));
                    }
                    const int dot_right = dot.x + dot.rect.w + dot.rect.bearing_x;
                    if (dot_right > break_row_x_px)
                        break;

                    line_xmax = xm_maxi(line_xmax, dot_right);
                    line_ymax = xm_maxi(line_ymax, dot.rect.bearing_y);
                    line_ymin = xm_mini(line_ymin, dot.rect.bearing_y - dot.rect.h);

                    glyphs[layout->num_glyphs++]  = dot;
                    CursorX                      += dot.rect.advance_x;
                }

                iter = text_end; // stop the outer while loop; nothing is laid out past the ellipsis

                layout->was_clipped = true;
            }
            else if (should_break_word)
            {
                CursorX  = CursorX_at_last_space >= 0 ? (CursorX - CursorX_at_last_space - space_advance)
                                                      : glyph.rect.advance_x;
                CursorY += line_height;
                XVG_ASSERT(CursorX >= 0);

                // Break word
                XVG_ASSERT(layout->num_rows);
                XVG_ASSERT(num_glyphs_at_last_space <= layout->num_glyphs);
                _xvg_end_row(layout, line_ymin, line_ymax, line_xmax);
                rows = _xvg_begin_row(xcl->xvg, layout, 0, CursorY >> 6);

                XVGTextLayoutRow* prev_row    = &rows[layout->num_rows - 2];
                XVGTextLayoutRow* current_row = &rows[layout->num_rows - 1];

                prev_glyph_idx = 0;
                line_xmin      = 0;
                line_xmax      = 0;
                line_ymin      = 0;
                line_ymax      = 0;

                // 'num_glyphs_at_last_space' is the index of the most recent space seen in this row, which
                // is itself a valid break point even when that index is 0 (eg. a run of text that begins
                // with a literal space). Only a negative value means "no space was seen at all", in which
                // case we hard-break right before the glyph that overflowed instead of indexing glyphs[-1].
                int end_idx = -1;
                if (num_glyphs_at_last_space >= 0)
                {
                    XVG_ASSERT(layout->num_rows >= 2);

                    end_idx           = prev_row->end_idx;
                    prev_row->end_idx = num_glyphs_at_last_space;
                }
                else
                {
                    // No space anywhere in this row: hard-break before the glyph that overflowed so it
                    // doesn't get claimed by both rows.
                    prev_row->end_idx = layout->num_glyphs - 1;
                }

                // prev_row's true xmax may have changed due to line breaking + space trimming. It must be recalculated
                int prev_row_xmax = 0;
                if (prev_row->begin_idx < prev_row->end_idx)
                {
                    XVGGlyphLayout* g = &glyphs[prev_row->end_idx - 1];
                    prev_row_xmax     = g->x + g->rect.w + g->rect.bearing_x;
                }
                prev_row->xmax = prev_row_xmax;

                if (num_glyphs_at_last_space >= 0)
                {
                    XVG_ASSERT(prev_row->xmax == line_max_at_last_space);
                }

                XVG_ASSERT(prev_row->begin_idx <= prev_row->end_idx);
                XVG_ASSERT(prev_row->xmax <= break_row_x_px);
                layout_xmax = xm_maxi(layout_xmax, prev_row->xmax);

                current_row->begin_idx =
                    num_glyphs_at_last_space >= 0 ? num_glyphs_at_last_space : layout->num_glyphs - 1;
                current_row->end_idx = end_idx > 0 ? end_idx : layout->num_glyphs;

                // Skip spaces in new line
                for (int i = current_row->begin_idx; i < layout->num_glyphs; i++)
                {
                    XVGGlyphLayout* g = &glyphs[i];
                    if (g->rect.w == (space_advance >> 6) && g->rect.bearing_x == 0 && g->rect.h == 0)
                        current_row->begin_idx++;
                    else
                        break;
                }

                XVG_ASSERT(current_row->begin_idx <= current_row->end_idx);

                if (current_row->begin_idx < layout->num_glyphs)
                {
                    const int offset_x = glyphs[current_row->begin_idx].x;
                    for (int i = current_row->begin_idx; i < layout->num_glyphs; i++)
                    {
                        XVGGlyphLayout* g = &glyphs[i];
                        // Apply offsets to glyphs on new line
                        g->x -= offset_x;
                        g->y  = CursorY >> 6;
                        XVG_ASSERT(g->x >= 0);

                        // recalculate row stats
                        line_ymax = xm_maxi(line_ymax, g->rect.bearing_y);
                        // line_ymin = xm_mini(line_ymin, g->rect.bearing_y - glyph.rect.h);
                        line_ymin = xm_mini(line_ymin, g->rect.bearing_y - g->rect.h);
                        line_xmax = xm_maxi(line_xmax, g->x + g->rect.w + g->rect.bearing_x);
                    }
                }
                layout_xmax = xm_maxi(layout_xmax, line_xmax);

                num_glyphs_at_last_space = -1;
                CursorX_at_last_space    = -1;
                line_max_at_last_space   = 0;

                // This awful looking code helps to skip multiple spaces that may appear at the beginning of a new line
                // A more clever person than I could probably express this better
                int num_skipped = 0;
                while (*iter == ' ')
                {
                    iter++;
                    num_skipped++;
                }
                if (num_skipped == 1)
                    iter--;
            }
            break;
        }
        }
    }
    layout_xmax = xm_maxi(layout_xmax, line_xmax);
    _xvg_end_row(layout, line_ymin, line_ymax, line_xmax);
    layout->xmax = layout_xmax;

    layout->total_height       = (CursorY + line_height) >> 6;
    int row_0_top              = rows[0].ymax;
    int row_n_1_bottom         = rows[layout->num_rows - 1].ymin - rows[layout->num_rows - 1].cursor_y_px;
    layout->total_height_tight = row_0_top - row_n_1_bottom;

#ifndef NDEBUG
    int xmax_2 = 0;
    for (int i = 0; i < layout->num_rows; i++)
    {
        const XVGTextLayoutRow* r = rows + i;
        XVG_ASSERT(layout_xmax >= r->xmax);
        for (int j = r->begin_idx; j < r->end_idx; j++)
        {
            const XVGGlyphLayout* g  = glyphs + j;
            int                   gr = g->x + g->rect.bearing_x;
            XVG_ASSERT(gr <= r->xmax);
            XVG_ASSERT(gr <= break_row_x_px);
        }
        xmax_2 = xm_maxi(xmax_2, r->xmax);
    }
    XVG_ASSERT(xmax_2 == layout_xmax);
#endif

    XVG_ASSERT(layout->num_rows);
    // perhaps this assertion isn't great, in case the user passes a string like "\n"?
    // This results in an empty row layout, but no actual glyphs to be rendered...
    // XVG_ASSERT(layout->num_glyphs);
    if (layout->num_glyphs)
    {
        XVG_ASSERT(rows[0].begin_idx <= rows[0].end_idx);
    }

    return layout;
}

void xvg_draw_text_layout(
    XVGCommandList*      xcl,
    const XVGTextLayout* layout,
    int                  x,
    int                  y,
    int                  alignment,
    XVGDecoration        dec,
    uint32_t             colour)
{
    if (layout->num_glyphs == 0)
        return;

    const int backingScaleFactor = xvg_text_scale(xcl->xvg);

    const XVGTextLayoutRow* rows   = xvg_layout_get_rows(layout);
    const XVGGlyphLayout*   glyphs = xvg_layout_get_glyphs(layout);

    // By taking the ymin/ymax of the entire run of text, we can tightly fit the text vertically to where the user has
    // requested
    // If we use the ascender/descender metrics from Freetype, then there is always a little bit og padding. The padding
    // actually looks good, but it strips some control from the user
    int baseline_delta_y = 0;
    if (alignment & XVG_ALIGN_CENTRE_Y)
    {
        baseline_delta_y = (layout->ascender - (layout->total_height / 2));
    }
    else if (alignment & XVG_ALIGN_TOP)
    {
        baseline_delta_y = layout->ascender;
    }
    else if (alignment & XVG_ALIGN_BOTTOM)
    {
        baseline_delta_y = (layout->ascender - layout->total_height);
    }
    if (alignment & XVG_ALIGN_CENTRE_Y_TIGHT)
    {
        int half_height_rounded_up  = layout->total_height_tight - (layout->total_height_tight / 2);
        baseline_delta_y           += rows->ymax - half_height_rounded_up;
    }
    else if (alignment & XVG_ALIGN_TOP_TIGHT)
    {
        baseline_delta_y = rows->ymax;
    }
    else if (alignment & XVG_ALIGN_BOTTOM_TIGHT)
    {
        const XVGTextLayoutRow* r = &rows[layout->num_rows - 1];
        baseline_delta_y          = r->ymin - r->cursor_y_px;
    }

    int text_x = x * backingScaleFactor;
    int text_y = y * backingScaleFactor + baseline_delta_y;

    for (int i = 0; i < layout->num_rows; i++)
    {
        const XVGTextLayoutRow* row = rows + i;

        int row_x_offset = 0;

        if (alignment & XVG_ALIGN_CENTRE_X)
            row_x_offset = row->xmax / 2;
        else if (alignment & XVG_ALIGN_RIGHT)
            row_x_offset = row->xmax;

        int row_x_left = text_x - row_x_offset;

        for (int j = row->begin_idx; j < row->end_idx; j++)
        {
            const XVGGlyphLayout* gpos = &glyphs[j];

            bool did_push = _xvg_push_glyph(xcl, row_x_left + gpos->x, text_y + gpos->y, &gpos->rect, colour);
        }

        // Rows can end up empty (eg. a row whose only content was a leading space that got dropped after
        // a wrap) — skip decoration for those rather than drawing a degenerate/inverted-width rectangle.
        if (dec && row->end_idx > row->begin_idx)
        {
            float font_size = glyphs->rect.header.font_size;

            int y_baseline = y * backingScaleFactor + row->cursor_y_px + baseline_delta_y;
            // int underline_delta  = (abs(layout->descender) >> 2);
            // "looks good to me". Similar to what chrome looks like. Better than using the decender at some font sizes
            int underline_delta    = (int)(font_size * 0.2);
            int strikethough_delta = (abs(layout->ascender) >> 2);
            int thicc              = (float)xm_maxf(1, font_size * 0.1f / backingScaleFactor);

            // 'row->xmin' is the leading offset baked into this row's glyphs (eg. when a run continues
            // mid-line via 'start_x' in xvg_create_text_layout). Without it the decoration would always
            // start at the call's nominal x/column edge rather than where the text actually begins.
            int x_dec           = (row_x_left + row->xmin) / backingScaleFactor;
            int w_dec           = (row->xmax - row->xmin) / backingScaleFactor;
            int y_underline     = (y_baseline + underline_delta) / backingScaleFactor;
            int y_strikethrough = (y_baseline - strikethough_delta) / backingScaleFactor;

            bool should_draw_underline     = !!(dec & XVG_DECORATION_UNDERLINE);
            bool should_draw_strikethorugh = !!(dec & XVG_DECORATION_STRIKETHROUGH);

            // TODO: draw underline in segments, leaving gaps between glyphs that descend below the baseline.
            //       eg. lowercase 'g' and 'y'
            if (should_draw_underline)
                xvg_draw_solid_rectangle(xcl, x_dec, y_underline, w_dec, thicc, colour);
            if (should_draw_strikethorugh)
                xvg_draw_solid_rectangle(xcl, x_dec, y_strikethrough, w_dec, thicc, colour);
        }
    }
}

void xvg_draw_text_ex(
    XVGCommandList* xcl,
    float           x,
    float           y,
    const char*     text_start,
    const char*     text_end,
    unsigned        font_size,
    XVGAlign        alignment,
    XVGDecoration   decoration,
    uint32_t        colour,
    float           break_width,
    float           line_height)
{
    LINKED_ARENA_LEAK_DETECT_BEGIN(xcl->arena);

    const XVGTextLayout* layout =
        xvg_create_text_layout(xcl, text_start, text_end, font_size, 0, break_width, line_height, false);
    xvg_draw_text_layout(xcl, layout, x, y, alignment, decoration, colour);
    xvg_release_text_layout(xcl, layout);

    LINKED_ARENA_LEAK_DETECT_END(xcl->arena);
}

size_t xvg_get_text_layout_size(const XVGTextLayout* layout)
{
    return sizeof(XVGTextLayout) + (size_t)layout->num_rows * sizeof(XVGTextLayoutRow) +
           (size_t)layout->num_glyphs * sizeof(XVGGlyphLayout);
}

void xvg_copy_text_layout(const XVGTextLayout* layout, void* data)
{
    XVGTextLayout* copy = data;
    memcpy(copy, layout, sizeof(*copy));
    copy->offset_rows   = sizeof(XVGTextLayout);
    copy->offset_glyphs = sizeof(XVGTextLayout) + (size_t)layout->num_rows * sizeof(XVGTextLayoutRow);
    memcpy(xvg_layout_get_rows(copy), xvg_layout_get_rows(layout), (size_t)layout->num_rows * sizeof(XVGTextLayoutRow));
    memcpy(
        xvg_layout_get_glyphs(copy),
        xvg_layout_get_glyphs(layout),
        (size_t)layout->num_glyphs * sizeof(XVGGlyphLayout));
}
XVGTextLayout* xvg_copy_text_layout_with_arena(const XVGTextLayout* layout, LinkedArena* arena)
{
    size_t         total_size = xvg_get_text_layout_size(layout);
    XVGTextLayout* copy       = linked_arena_alloc(arena, total_size);
    xvg_copy_text_layout(layout, copy);
    return copy;
}

void xvg_draw_text(
    XVGCommandList* xcl,
    float           x,
    float           y,
    const char*     text_start,
    const char*     text_end,
    unsigned        font_size,
    XVGAlign        alignment,
    uint32_t        colour)
{
    xvg_draw_text_ex(xcl, x, y, text_start, text_end, font_size, alignment, 0, colour, 0, 1);
}

void xvg_init(XVG* xcl, XVGTextRasterType _text_raster_type)
{
    // Dual-source blending is optional on WebGPU (WGPUFeatureName_DualSourceBlending); without it, greyscale. The LCD
    // pipeline is only made when supported, so xvg_is_text_lcd_supported() reads it from pip_text_lcd
    const sg_features features = sg_query_features();
    xcl->_text_raster_type     = features.dual_source_blending ? _text_raster_type : XVG_TEXT_RASTER_GREY;

    xcl->arena       = linked_arena_create(0); // 0.5mb
    xcl->frame_arena = linked_arena_create(0);

    xcl->backingScaleFactor = 1;

    // Vertical hinting. Default: off
    // Been testing it and it. Doesn't look great.
    // FreeType has a sophistaced one, but arguably warps the text in ways the original font author may not agree with
    // and ruins the style.
#ifndef XVG_V_HINTING
#define XVG_V_HINTING 0
#endif
    xcl->v_hinting      = XVG_V_HINTING;
    xcl->subpixel_steps = 4;
#ifdef __APPLE__
    xcl->text_gamma_light = 2.7f;
    xcl->text_gamma_dark  = 0.6f;
#else
    xcl->text_gamma_light = 1.7f;
    xcl->text_gamma_dark  = 1.7f;
#endif
    xcl->text_zoom = 1;

    static const sg_color_target_state BLEND_DEFAULT = {
        .write_mask = SG_COLORMASK_RGBA,
        .blend      = {
                 .enabled          = true,
                 .src_factor_rgb   = SG_BLENDFACTOR_SRC_ALPHA,
                 .src_factor_alpha = SG_BLENDFACTOR_ONE,
                 .dst_factor_rgb   = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                 .dst_factor_alpha = SG_BLENDFACTOR_ONE,
        }};
    static const sg_color_target_state BLEND_DUAL_SOURCE = {
        .write_mask = SG_COLORMASK_RGB,
        .blend      = {
                 .enabled = true,
            //  .src_factor_rgb = SG_BLENDFACTOR_SRC1_COLOR, // use if no premultiplied alpha
                 .src_factor_rgb = SG_BLENDFACTOR_ONE, // use if premultiplied alpha
                 .dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC1_COLOR,
        }};

    // Text
    xarr_setcap(xcl->atlas_rects, 256);
    xarr_setlen(xcl->atlas_rects, 0);
    xcl->atlases[0] = _xvg_create_new_atlas(xcl);
    xarr_setlen(xcl->current_atlas.nodes, (XVG_ATLAS_CELLS * 2));

    stbrp_init_target(
        &xcl->current_atlas.rectpack_ctx,
        XVG_ATLAS_CELLS,
        XVG_ATLAS_CELLS,
        xcl->current_atlas.nodes,
        xarr_len(xcl->current_atlas.nodes));

    // Shader stuff
    xcl->smp_linear = sg_make_sampler(&(sg_sampler_desc){
        .min_filter    = SG_FILTER_LINEAR,
        .mag_filter    = SG_FILTER_LINEAR,
        .mipmap_filter = SG_FILTER_LINEAR,
        .wrap_u        = SG_WRAP_CLAMP_TO_EDGE,
        .wrap_v        = SG_WRAP_CLAMP_TO_EDGE,
    });

    xcl->smp_nearest_neighbour = sg_make_sampler(&(sg_sampler_desc){
        .min_filter    = SG_FILTER_NEAREST,
        .mag_filter    = SG_FILTER_NEAREST,
        .mipmap_filter = SG_FILTER_NEAREST,
        .wrap_u        = SG_WRAP_CLAMP_TO_EDGE,
        .wrap_v        = SG_WRAP_CLAMP_TO_EDGE,
    });

    // fallback_img
    static const uint32_t pixel_white = 0xffffffff;

    xcl->fallback_img      = sg_make_image(&(sg_image_desc){
             .width        = 1,
             .height       = 1,
             .pixel_format = SG_PIXELFORMAT_RGBA8,
             .data         = {
                         .ptr  = &pixel_white,
                         .size = sizeof(pixel_white),
        }});
    xcl->fallback_img_view = sg_make_view(&(sg_view_desc){.texture = xcl->fallback_img});

    xcl->pip_shapes = sg_make_pipeline(&(sg_pipeline_desc){
        .shader         = sg_make_shader(_xvg_shapes_shader_desc(sg_query_backend())),
        .primitive_type = SG_PRIMITIVETYPE_TRIANGLE_STRIP,
        .colors[0]      = BLEND_DEFAULT,
        .label          = XVG_LABEL("xcl-shapes-pipeline")});

    xcl->pip_text_grey = sg_make_pipeline(&(sg_pipeline_desc){
        .shader         = sg_make_shader(_xvg_text_singlechannel_shader_desc(sg_query_backend())),
        .primitive_type = SG_PRIMITIVETYPE_TRIANGLE_STRIP,
        .colors[0]      = BLEND_DEFAULT,
        .label          = XVG_LABEL("xcl-text-grey"),
    });
    XVG_ASSERT(xcl->pip_text_grey.id);

    if (features.dual_source_blending)
    {
        xcl->pip_text_lcd = sg_make_pipeline(&(sg_pipeline_desc){
            .shader         = sg_make_shader(_xvg_text_multichannel_shader_desc(sg_query_backend())),
            .primitive_type = SG_PRIMITIVETYPE_TRIANGLE_STRIP,
            .colors[0]      = BLEND_DUAL_SOURCE,
            .label          = XVG_LABEL("xcl-text-lcd"),
        });
        XVG_ASSERT(xcl->pip_text_lcd.id);
    }
}

void xvg_set_text_raster_type(XVG* xvg, XVGTextRasterType _text_raster_type)
{
    const int prev_channels = xvg_atlas_channels(xvg);
    xvg->_text_raster_type  = xvg_is_text_lcd_supported(xvg) ? _text_raster_type : XVG_TEXT_RASTER_GREY;

    const int channels = xvg_atlas_channels(xvg);
    if (channels != prev_channels)
    {
        // The atlas format changed: destroy every atlas, then make the first again. _xvg_try_pack() makes the rest
        // as they fill, as it does after xvg_init()
        for (int i = 0; i < XVG_ARRLEN(xvg->atlases); i++)
        {
            XVGAtlas* atlas = &xvg->atlases[i];
            if (atlas->img_data)
            {
                const sg_view_desc view = sg_query_view_desc(atlas->img_view);
                sg_destroy_view(atlas->img_view);
                sg_destroy_image(view.texture.image);
                sg_destroy_buffer(atlas->staging);
                XVG_FREE(atlas->img_data);
                memset(atlas, 0, sizeof(*atlas));
            }
        }
        xvg->atlases[0] = _xvg_create_new_atlas(xvg);
    }
    xvg_clear_atlases(xvg);
}

void xvg_deinit(XVG* xcl)
{
    xarr_free(xcl->atlas_rects);
    xarr_free(xcl->current_atlas.nodes);

    for (int i = 0; i < XVG_ARRLEN(xcl->fonts); i++)
    {
        XVGFontSlot* sl = &xcl->fonts[i];
        if (sl->data && sl->owned)
        {
            XFILES_FREE(sl->data);
        }
        // TODO: free kbts here?
    }
    for (int i = 0; i < XVG_ARRLEN(xcl->atlases); i++)
    {
        XVGAtlas* atlas = &xcl->atlases[i];
        if (atlas->img_data)
        {
            XVG_FREE(atlas->img_data);
        }
    }

    linked_arena_destroy(xcl->frame_arena);
    linked_arena_destroy(xcl->arena);
}

XVGCommandList* xvg_command_list_create(XVG* xvg)
{
    XVG_ASSERT(xvg->arena_top == NULL); // dont create these within a frame! Create them at startup
    // TODO: support creating these within a frame and not just at startup

    XVGCommandList* xcl = linked_arena_alloc_clear(xvg->arena, sizeof(*xcl));

    xcl->xvg   = xvg;
    xcl->arena = xvg->arena;

    xcl->shapes_sbo = sg_make_buffer(&(sg_buffer_desc){
        .usage.storage_buffer  = true,
        .usage.write_transient = true,
        .size                  = sizeof(xcl->shapes),
        .label                 = XVG_LABEL("xcl-shapes"),
    });
    xcl->shapes_sbv = sg_make_view(&(sg_view_desc){
        .storage_buffer = xcl->shapes_sbo,
    });

    xcl->lines_sbo = sg_make_buffer(&(sg_buffer_desc){
        .usage.storage_buffer  = true,
        .usage.write_transient = true,
        .size                  = sizeof(xcl->line_segments),
        .label                 = XVG_LABEL("xcl-line-buffer"),
    });
    xcl->lines_sbv = sg_make_view(&(sg_view_desc){.storage_buffer = xcl->lines_sbo});

    xcl->text_sbo = sg_make_buffer(&(sg_buffer_desc){
        .usage.storage_buffer  = true,
        .usage.write_transient = true,
        .size                  = sizeof(xcl->text),
        .label                 = XVG_LABEL("xcl-text-buffer"),
    });
    XVG_ASSERT(xcl->text_sbo.id);
    xcl->text_sbv = sg_make_view(&(sg_view_desc){
        .storage_buffer = xcl->text_sbo,
    });
    XVG_ASSERT(xcl->text_sbv.id);

    return xcl;
}

void xvg_begin_frame(XVG* xcl)
{
    // Oh no, you forgot to call xvg_end_frame()
    // Or perhaps you called a function that caused you to continue processing in your or the OS's event loop
    XVG_ASSERT(xcl->arena_top == NULL);
    xcl->arena_top = linked_arena_get_top(xcl->arena);
    linked_arena_clear(xcl->frame_arena);
    xcl->current_font_idx = 0;
}

void xvg_clear_atlases(XVG* xcl)
{
    xarr_setlen(xcl->atlas_rects, 0);

    // Atlases keep their GPU images and CPU buffers and are refilled in order. Zeroed so stale glyphs don't
    // linger in GPU captures; dirty so the GPU copy is zeroed too
    for (int i = 0; i < XVG_ARRLEN(xcl->atlases); i++)
    {
        XVGAtlas* atlas = &xcl->atlases[i];
        if (atlas->img_data)
        {
            memset(atlas->img_data, 0, (size_t)XVG_ATLAS_HEIGHT * XVG_ATLAS_WIDTH * xvg_atlas_channels(xcl));
            atlas->dirty_y0 = 0;
            atlas->dirty_y1 = XVG_ATLAS_HEIGHT;
            atlas->full     = false;
        }
    }

    xcl->current_atlas.idx = 0;
    memset(&xcl->current_atlas.rectpack_ctx, 0, sizeof(xcl->current_atlas.rectpack_ctx));
    stbrp_init_target(
        &xcl->current_atlas.rectpack_ctx,
        XVG_ATLAS_CELLS,
        XVG_ATLAS_CELLS,
        xcl->current_atlas.nodes,
        xarr_len(xcl->current_atlas.nodes));
}

void xvg_end_frame(XVG* xcl)
{
    linked_arena_release(xcl->arena, xcl->arena_top);
    xcl->arena_top = NULL;

    const size_t row_stride = (size_t)XVG_ATLAS_WIDTH * xvg_atlas_channels(xcl);
    for (int i = 0; i < XVG_ARRLEN(xcl->atlases); i++)
    {
        XVGAtlas* atlas = &xcl->atlases[i];
        if (atlas->dirty_y1 > atlas->dirty_y0)
        {
            // Images can't be written to from the CPU persistently, only copied into from a staging buffer.
            // Must happen outside a pass. Only the rows written since the last upload: rows are contiguous in
            // img_data, so they go to the start of the staging buffer and from there to the same rows of the image
            const int    y0       = atlas->dirty_y0;
            const int    num_rows = atlas->dirty_y1 - y0;
            sg_view_desc desc     = sg_query_view_desc(atlas->img_view);
            sg_write_buffer_transient(&(sg_write_buffer_desc){
                .src.data   = {.ptr = atlas->img_data + (size_t)y0 * row_stride, .size = (size_t)num_rows * row_stride},
                .dst.buffer = atlas->staging,
            });
            sg_copy_buffer_to_image(&(sg_copy_buffer_to_image_desc){
                .src =
                    {.buffer          = atlas->staging,
                     .bytes_per_row   = (int)row_stride,
                     .bytes_per_slice = (int)(num_rows * row_stride)},
                .dst  = {.image = desc.texture.image, .y = y0},
                .size = {.width = XVG_ATLAS_WIDTH, .height = num_rows, .num_slices = 1},
            });
            xvg_texture_bump(xcl, atlas->img_view);
            atlas->dirty_y0 = 0;
            atlas->dirty_y1 = 0;
        }
    }
}

void xvg_command_list_begin_frame(XVGCommandList* xcl) { memset(&xcl->frame, 0, sizeof(xcl->frame)); }

void xvg_command_list_end_frame(XVGCommandList* xcl)
{
    xvg_command_batch_draw(xcl, XVG_LABEL("xvg_end_frame"));
    XVG* xvg = xcl->xvg;

    // Upload data
    if (xcl->frame.num_shapes)
    {
        if (xcl->frame.num_shapes > XVG_ARRLEN(xcl->shapes))
            xcl->frame.num_shapes = XVG_ARRLEN(xcl->shapes);
        size_t   num_bytes = sizeof(xcl->shapes[0]) * xcl->frame.num_shapes;
        sg_range range     = {.ptr = xcl->shapes, .size = num_bytes};
        sg_write_buffer_transient(&(sg_write_buffer_desc){.src.data = range, .dst.buffer = xcl->shapes_sbo});
    }
    if (xcl->frame.num_line_segments)
    {
        if (xcl->frame.num_line_segments > XVG_ARRLEN(xcl->line_segments))
            xcl->frame.num_line_segments = XVG_ARRLEN(xcl->line_segments);
        size_t   num_bytes = sizeof(xcl->line_segments[0]) * xcl->frame.num_line_segments;
        sg_range range     = {.ptr = xcl->line_segments, .size = num_bytes};
        sg_write_buffer_transient(&(sg_write_buffer_desc){.src.data = range, .dst.buffer = xcl->lines_sbo});
    }
    else
    {
        // sokol_gfx as of Oct 2026 requires "write_transient" buffers to receive new data every frame. If you bind
        // these buffers for a draw call without writing to them, you trip on sokols assertions.
        // If you're not drawing line segments, then you will likely trip on this assertion.
        // Here we write 8 bytes as a cheap workaround to that issue.
        static const uint64_t dummy = 0;
        sg_write_buffer_transient(&(sg_write_buffer_desc){.src.data = SG_RANGE(dummy), .dst.buffer = xcl->lines_sbo});
    }
    if (xcl->frame.num_text)
    {
        if (xcl->frame.num_text > XVG_ARRLEN(xcl->text))
            xcl->frame.num_text = XVG_ARRLEN(xcl->text);

        size_t   num_bytes = sizeof(xcl->text[0]) * xcl->frame.num_text;
        sg_range range     = {.ptr = xcl->text, .size = num_bytes};
        sg_write_buffer_transient(&(sg_write_buffer_desc){.src.data = range, .dst.buffer = xcl->text_sbo});
    }
    // Custom draw uploads, in replay order. Each buffer is written once: if it's in more than one draw, the first wins
    sg_buffer uploaded_buffers[XVG_COMMANDS_CAPACITY];
    int       num_uploaded_buffers = 0;
    {
        int cmd_idx        = xcl->frame.first_command_idx;
        int inf_protection = 0;
        while (cmd_idx > 0 && cmd_idx < XVG_ARRLEN(xcl->commands) && inf_protection++ < XVG_ARRLEN(xcl->commands))
        {
            const XVGCommand* cmd = xcl->commands + cmd_idx;
            if (cmd->type == XVG_CMD_CUSTOM_DRAW)
            {
                for (int i = 0; i < XVG_ARRLEN(cmd->custom_draw->uploads); i++)
                {
                    const XVGCustomUpload* up = &cmd->custom_draw->uploads[i];
                    if (up->buffer.id == 0 || up->size == 0)
                        continue;

                    bool seen = false;
                    for (int j = 0; j < num_uploaded_buffers && !seen; j++)
                        seen = uploaded_buffers[j].id == up->buffer.id;
                    XVG_ASSERT(!seen); // Only one draw per frame can upload to a buffer
                    XVG_ASSERT(num_uploaded_buffers < XVG_ARRLEN(uploaded_buffers));
                    if (seen || num_uploaded_buffers >= XVG_ARRLEN(uploaded_buffers))
                        continue;

                    uploaded_buffers[num_uploaded_buffers++] = up->buffer;
                    sg_write_buffer_transient(&(sg_write_buffer_desc){
                        .src.data   = {.ptr = up->ptr, .size = up->size},
                        .dst.buffer = up->buffer,
                    });
                }
            }
            cmd_idx = cmd->next_idx;
        }
    }

    // Process commands
    // Logical size of the current pass's render target. Set by each pass, in the order they're replayed
    float pass_width       = 0;
    float pass_height      = 0;
    int   ncommands        = 0;
    int   num_batch_groups = 0;
    int   cmd_idx          = xcl->frame.first_command_idx;
    int   inf_protection   = 0;
    while (cmd_idx > 0 && cmd_idx < XVG_ARRLEN(xcl->commands) && inf_protection++ < XVG_ARRLEN(xcl->commands))
    {
        XVG_ASSERT(inf_protection < XVG_ARRLEN(xcl->commands));
        XVGCommand* cmd = xcl->commands + cmd_idx;
        switch (cmd->type)
        {
        case XVG_CMD_NONE:
            break;
        case XVG_CMD_BEGIN_PASS:
        {
            XVGCommandBeginPass* p = &cmd->beginPass;
            XVG_ASSERT(p->pass_idx > 0 && p->pass_idx < XVG_ARRLEN(xcl->passes));
            sg_begin_pass(&xcl->passes[p->pass_idx]);
            pass_width  = p->width;
            pass_height = p->height;
            break;
        }
        case XVG_CMD_END_PASS:
            sg_end_pass();
            break;
        case XVG_CMD_SET_SCISSOR:
        {
            XVGCommandSetScissor* s = &cmd->scissor;
            sg_apply_scissor_rect(s->x, s->y, s->w, s->h, true);
            break;
        }
        case XVG_CMD_SET_VIEWPORT:
        {
            XVGCommandSetViewport* s = &cmd->viewport;
            sg_apply_viewport(s->x, s->y, s->w, s->h, true);
            break;
        }
        case XVG_CMD_CUSTOM:
        {
            XVGCommandCustom* custom = &cmd->custom;
            custom->func(custom->uptr);
            break;
        }
        case XVG_CMD_CUSTOM_PASS:
        {
            XVGCommandCustomPass* custom = &cmd->custom_pass;
            custom->func(custom->uptr);
            break;
        }
        case XVG_CMD_CUSTOM_DRAW:
        {
            const XVGCustomDraw* d = cmd->custom_draw;

#ifndef NDEBUG
            // Every bound storage buffer must be uploaded this frame or be immutable. Otherwise its contents can change
            // without anything recorded here changing
            for (int i = 0; i < XVG_ARRLEN(d->bindings.views); i++)
            {
                const sg_view view = d->bindings.views[i];
                if (view.id == 0)
                    continue;
                const sg_view_type view_type = sg_query_view_type(view);
                if (view_type != SG_VIEWTYPE_STORAGEBUFFER)
                    continue;

                const sg_buffer       buf       = sg_query_view_buffer(view);
                const sg_buffer_usage usage     = sg_query_buffer_usage(buf);
                const bool            immutable = !usage.write_transient && !usage.copy_dst;
                bool                  uploaded  = false;
                for (int j = 0; j < num_uploaded_buffers && !uploaded; j++)
                    uploaded = uploaded_buffers[j].id == buf.id;
                XVG_ASSERT(uploaded || immutable);
            }
#endif

            sg_apply_pipeline(d->pipeline);
            // Draws that make their vertices from sg_draw indices bind nothing. sokol drops the draw if given empty
            // bindings, so only apply them when something is set
            {
                bool has_bindings = d->bindings.index_buffer.id != 0;
                for (int i = 0; i < XVG_ARRLEN(d->bindings.vertex_buffers) && !has_bindings; i++)
                    has_bindings = d->bindings.vertex_buffers[i].id != 0;
                for (int i = 0; i < XVG_ARRLEN(d->bindings.views) && !has_bindings; i++)
                    has_bindings = d->bindings.views[i].id != 0;
                for (int i = 0; i < XVG_ARRLEN(d->bindings.samplers) && !has_bindings; i++)
                    has_bindings = d->bindings.samplers[i].id != 0;
                if (has_bindings)
                    sg_apply_bindings(&d->bindings);
            }
            for (int i = 0; i < XVG_ARRLEN(d->uniforms); i++)
            {
                const XVGCustomUniforms* u = &d->uniforms[i];
                if (u->size)
                    sg_apply_uniforms(u->slot, &(sg_range){.ptr = u->ptr, .size = u->size});
            }
            sg_draw(d->base_element, d->num_elements, d->num_instances);
            break;
        }
        case XVG_CMD_DRAW:
        {
            num_batch_groups++;

            XVGCommandDraw* draw = &cmd->draw;

            draw->shape_buffer_start = xm_mini(draw->shape_buffer_start, XVG_ARRLEN(xcl->shapes));
            draw->shape_buffer_end   = xm_mini(draw->shape_buffer_end, XVG_ARRLEN(xcl->shapes));

            const int num_shapes = draw->shape_buffer_end - draw->shape_buffer_start;
            XVG_ASSERT(num_shapes >= 0);
            if (num_shapes)
            {
                sg_apply_pipeline(xvg->pip_shapes);

                for (int i = 0; i < XVG_ARRLEN(draw->shape_texture); i++)
                {
                    if (draw->shape_texture[i].id == 0)
                        draw->shape_texture[i] = xvg->fallback_img_view;
                }

                sg_sampler smp = draw->shape_sampler;
                if (smp.id == 0)
                    smp = xvg->smp_linear;

                sg_apply_bindings(&(sg_bindings){
                    .views[VIEW_vs_xvg_shapes_buffer]      = xcl->shapes_sbv,
                    .views[VIEW_fs_xvg_shapes_line_buffer] = xcl->lines_sbv,
                    .views[VIEW_fs_xvg_shapes_tex1]        = draw->shape_texture[0],
                    .views[VIEW_fs_xvg_shapes_tex2]        = draw->shape_texture[1],
                    .views[VIEW_fs_xvg_shapes_tex3]        = draw->shape_texture[2],
                    .views[VIEW_fs_xvg_shapes_tex4]        = draw->shape_texture[3],
                    .samplers[SMP_fs_xvg_shapes_smp]       = smp,
                });

                vs_xvg_shapes_uniforms_t uniforms = {
                    .u_size                  = {pass_width, pass_height},
                    .u_storage_buffer_offset = draw->shape_buffer_start,
                };

                sg_image      img            = sg_query_view_desc(draw->shape_texture[0]).texture.image;
                sg_image_desc img_desc       = sg_query_image_desc(img);
                uniforms.u_texture_size_1[0] = img_desc.width;
                uniforms.u_texture_size_1[1] = img_desc.height;

                img                          = sg_query_view_desc(draw->shape_texture[1]).texture.image;
                img_desc                     = sg_query_image_desc(img);
                uniforms.u_texture_size_2[0] = img_desc.width;
                uniforms.u_texture_size_2[1] = img_desc.height;

                img                          = sg_query_view_desc(draw->shape_texture[2]).texture.image;
                img_desc                     = sg_query_image_desc(img);
                uniforms.u_texture_size_3[0] = img_desc.width;
                uniforms.u_texture_size_3[1] = img_desc.height;

                img                          = sg_query_view_desc(draw->shape_texture[3]).texture.image;
                img_desc                     = sg_query_image_desc(img);
                uniforms.u_texture_size_4[0] = img_desc.width;
                uniforms.u_texture_size_4[1] = img_desc.height;

                sg_apply_uniforms(UB_vs_xvg_shapes_uniforms, &SG_RANGE(uniforms));
                sg_draw(0, 4, num_shapes);
            }

            draw->text_buffer_start = xm_mini(draw->text_buffer_start, XVG_ARRLEN(xcl->text));
            draw->text_buffer_end   = xm_mini(draw->text_buffer_end, XVG_ARRLEN(xcl->text));

            const int num_text = draw->text_buffer_end - draw->text_buffer_start;
            XVG_ASSERT(num_text >= 0);
            if (num_text)
            {
                sg_apply_pipeline(xvg_is_text_lcd(xvg) ? xvg->pip_text_lcd : xvg->pip_text_grey);
                // clang-format off
                sg_apply_bindings(&(sg_bindings){
                    .views[VIEW_vs_xvg_text_buffer] = xcl->text_sbv,
                    .views[VIEW_fs_xvg_text_atlas1] = xvg->atlases[0].img_view.id ? xvg->atlases[0].img_view : xvg->fallback_img_view,
                    .views[VIEW_fs_xvg_text_atlas2] = xvg->atlases[1].img_view.id ? xvg->atlases[1].img_view : xvg->fallback_img_view,
                    .views[VIEW_fs_xvg_text_atlas3] = xvg->atlases[2].img_view.id ? xvg->atlases[2].img_view : xvg->fallback_img_view,
                    .views[VIEW_fs_xvg_text_atlas4] = xvg->atlases[3].img_view.id ? xvg->atlases[3].img_view : xvg->fallback_img_view,
                    .views[VIEW_fs_xvg_text_atlas5] = xvg->atlases[4].img_view.id ? xvg->atlases[4].img_view : xvg->fallback_img_view,
                    .views[VIEW_fs_xvg_text_atlas6] = xvg->atlases[5].img_view.id ? xvg->atlases[5].img_view : xvg->fallback_img_view,
                    .views[VIEW_fs_xvg_text_atlas7] = xvg->atlases[6].img_view.id ? xvg->atlases[6].img_view : xvg->fallback_img_view,
                    .views[VIEW_fs_xvg_text_atlas8] = xvg->atlases[7].img_view.id ? xvg->atlases[7].img_view : xvg->fallback_img_view,
                    .samplers[SMP_fs_xvg_text_smp] = xvg->smp_nearest_neighbour,
                });
                // clang-format on

                // Glyph positions are in xvg_text_scale() pixels: a smaller view size draws each texel text_zoom times
                const float            text_scale = (float)xvg_text_scale(xvg);
                vs_xvg_text_uniforms_t uniforms   = {
                      .u_view_size  = {pass_width * text_scale, pass_height * text_scale},
                      .u_sbo_offset = draw->text_buffer_start,
                      .u_text_gamma = {xvg->text_gamma_light, xvg->text_gamma_dark},
                };
                sg_apply_uniforms(UB_vs_xvg_text_uniforms, &SG_RANGE(uniforms));

                sg_draw(0, 4, num_text);
            }
            break;
        }
        }

        XVG_ASSERT(cmd->next_idx >= 0 && cmd->next_idx < XVG_ARRLEN(xcl->commands));
        cmd_idx = cmd->next_idx;
        ncommands++;
    }

    // Oh dear, you've run out of capacity! Expect clipped content
    // #define your own array capacity macros for these arrays
    XVG_ASSERT(xcl->frame.num_commands < XVG_ARRLEN(xcl->commands));
    XVG_ASSERT(xcl->frame.num_passes < XVG_ARRLEN(xcl->passes));
    XVG_ASSERT(xcl->frame.num_shapes < XVG_ARRLEN(xcl->shapes));
    XVG_ASSERT(xcl->frame.num_line_segments < XVG_ARRLEN(xcl->line_segments));
    XVG_ASSERT(xcl->frame.num_text < XVG_ARRLEN(xcl->text));
}

#endif // XVG_IMPL
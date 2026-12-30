#ifndef XVG_V2_H
#define XVG_V2_H

// Tile binned compute renderer. Draw calls push items, the GPU bins them into 16x16 tiles, hashes each tile and
// repaints only the tiles whose hash changed into a storage image that keeps its pixels between frames.
//
// Stands alone: the context (XVG), fonts, glyph and icon atlases, text layout and fills live here. Every name is
// xvg_ / XVG, so this header can share a TU with xvg.h. #define XVG_IMPL in one TU for the implementation.
//
// FRAME:
//   xvg_begin_frame(xvg)
//   xvg_command_list_begin_frame(xcl)
//   ... draw calls ...
//   ... your effect passes ...
//   xvg_end_frame(xvg)                  atlas upload
//   xvg_command_list_bin(xcl, target)   compute pass: binning, hashing, dirty tiles
//   ... your own passes that read the bin results (blur chains) ...
//   xvg_command_list_paint(xcl)         compute pass: paints the dirty tiles into 'target'
//
// The bin and paint calls begin and end their own sokol passes, so call them outside any pass
//
// Lists share nothing but the XVG, so several can live at once. A list can paint an offscreen storage image that
// another list draws as an image fill: bin and paint it first, and bump the fill's generation whenever its content
// changes. Moved items already change tile hashes, so set force_all only when something outside the list overwrites
// the target's pixels, eg. a shared atlas that is repacked every frame. Set write_alpha when the image is drawn over
// other content: the paint is otherwise opaque over black

#ifndef XVG_DEBUG_FORCE_REPAINT
#define XVG_DEBUG_FORCE_REPAINT 0
#endif
#ifndef XVG_DEBUG_VISUALISE
// Set to 1 to tint repainted tiles
#define XVG_DEBUG_VISUALISE 0
#endif

#include "sokol_gfx.h"
#include "xvg_shaders_v2.glsl.h"
#include <linked_arena.h>
#include <stb_rect_pack.h>
#include <xhl/font.h>
#include <xhl/vector.h>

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

// Must match the defines in xvg_shaders_v2.glsl
#define XVG_TILE_SIZE             16                               // tile edge, device px
#define XVG_REGION_TILES          8                                // coarse region edge, tiles
#define XVG_ITEMS_CAPACITY        8192                             // items per frame
#define XVG_BITSET_WORDS          (XVG_ITEMS_CAPACITY / 32)        // bitset words per region
#define XVG_TILE_LIST_CAPACITY    128                              // item ids per tile
#define XVG_TILE_LIST_WORDS       (1 + XVG_TILE_LIST_CAPACITY / 2) // count, then ids as u16 pairs
#define XVG_TEXTURE_SLOTS         16                               // texture views bound to the paint
#define XVG_CAPTURES_CAPACITY     8                                // captures per frame
#define XVG_LAYERS                256
#define XVG_ARGS_WORDS            64 // size of the args buffer
#define XVG_ARGS_CAPTURE_DISPATCH 3  // args word of capture 0's paint dispatch args, 3 words per capture
#define XVG_ARGS_CAPTURE_DRAW     27 // args word of capture 0's blur chain draw args, 4 words per capture
#define XVG_BLUR_DRAW_VERTICES    6  // vertices per blur chain draw: one quad as two triangles
#define XVG_PREP_THREADS          64 // workgroup size of dispatch A
#define XVG_BIN_THREADS           64 // dispatch B
#define XVG_COMPARE_THREADS       (XVG_REGION_TILES * XVG_REGION_TILES) // dispatch B2 and B3. B3: one per tile of a region
// Line segment capacity of a command list. Apps may define it first. The shader reads the buffer length, so only this
// decides
#ifndef XVG_LINE_SEGMENTS_CAPACITY
#define XVG_LINE_SEGMENTS_CAPACITY 8192
#endif
#define XVG_ATLAS_SLOTS 8 // glyph atlases: texture table slots 1-8 are xvg->atlases[0..7]

#define XVG_EFFECTS_CAPACITY   32   // effect reservations per frame
#define XVG_EFFECTS_ATLAS_SIZE 2048 // effects atlas edge in px, also the stbrp_node count

// View slots, the same in every program
#define XVG_VIEW_ITEMS             0
#define XVG_VIEW_LINE_SEGMENTS     1
#define XVG_VIEW_ITEM_INFO         2
#define XVG_VIEW_BITSET            3
#define XVG_VIEW_ARGS              4
#define XVG_VIEW_TILE_LISTS        5
#define XVG_VIEW_TILE_HASH         6
#define XVG_VIEW_PREV_HASH         7
#define XVG_VIEW_CAPTURE_TILE_HASH 8
#define XVG_VIEW_CAPTURE_STATE     9
#define XVG_VIEW_DIRTY             10
#define XVG_VIEW_TARGET            11
#define XVG_VIEW_TEXTURE0          12

_Static_assert(XVG_BITSET_WORDS % (XVG_REGION_TILES * XVG_REGION_TILES) == 0, "B3 clears 4 bitset words per thread");
_Static_assert(XVG_VIEW_ITEMS == VIEW_xvg_items_sb, "Must match xvg_shaders_v2.glsl");
_Static_assert(XVG_VIEW_LINE_SEGMENTS == VIEW_xvg_line_segments_sb, "Must match xvg_shaders_v2.glsl");
_Static_assert(XVG_VIEW_ITEM_INFO == VIEW_xvg_item_info_sb, "Must match xvg_shaders_v2.glsl");
_Static_assert(XVG_VIEW_BITSET == VIEW_xvg_bitset_sb, "Must match xvg_shaders_v2.glsl");
_Static_assert(XVG_VIEW_ARGS == VIEW_xvg_args_sb, "Must match xvg_shaders_v2.glsl");
_Static_assert(XVG_VIEW_TILE_LISTS == VIEW_xvg_tile_lists_sb, "Must match xvg_shaders_v2.glsl");
_Static_assert(XVG_VIEW_TILE_LISTS == VIEW_xvg_tile_lists_out_sb, "Must match xvg_shaders_v2.glsl");
_Static_assert(XVG_VIEW_TILE_HASH == VIEW_xvg_tile_hash_sb, "Must match xvg_shaders_v2.glsl");
_Static_assert(XVG_VIEW_PREV_HASH == VIEW_xvg_prev_hash_sb, "Must match xvg_shaders_v2.glsl");
_Static_assert(XVG_VIEW_CAPTURE_TILE_HASH == VIEW_xvg_capture_tile_hash_sb, "Must match xvg_shaders_v2.glsl");
_Static_assert(XVG_VIEW_CAPTURE_STATE == VIEW_xvg_capture_state_sb, "Must match xvg_shaders_v2.glsl");
_Static_assert(XVG_VIEW_CAPTURE_STATE == VIEW_xvg_capture_state_out_sb, "Must match xvg_shaders_v2.glsl");
_Static_assert(XVG_ARGS_CAPTURE_DRAW == XVG_ARGS_CAPTURE_DISPATCH + 3 * XVG_CAPTURES_CAPACITY, "args layout");
_Static_assert(XVG_ARGS_CAPTURE_DRAW + 4 * XVG_CAPTURES_CAPACITY <= XVG_ARGS_WORDS, "args layout");
_Static_assert(sizeof(xvg_frame_t) == 2656, "Must match xvg_shaders_v2.glsl");
_Static_assert(sizeof(xvg_capture_paint_t) == 16, "Must match xvg_shaders_v2.glsl");
_Static_assert(XVG_ARRLEN(((xvg_frame_t*)0)->u_capture_src) == XVG_CAPTURES_CAPACITY, "One rect per capture");
_Static_assert(XVG_ARRLEN(((xvg_frame_t*)0)->u_capture_dst) == XVG_CAPTURES_CAPACITY, "One rect per capture");
_Static_assert(XVG_ARRLEN(((xvg_frame_t*)0)->u_capture_out) == XVG_CAPTURES_CAPACITY, "One output per capture");
_Static_assert(XVG_ARRLEN(((xvg_frame_t*)0)->u_capture_layer) * 4 == XVG_CAPTURES_CAPACITY, "4 layers per ivec4");
// capture_state: two changed-bit banks and one hash per capture, 24 words, as xvg_shaders_v2.glsl indexes it (its
// XVG_CAPTURES_CAPACITY is tied to this one by the u_capture_* array lengths above)
_Static_assert(3 * XVG_CAPTURES_CAPACITY == 24, "capture_state is 24 words");
_Static_assert(XVG_VIEW_DIRTY == VIEW_xvg_dirty_sb, "Must match xvg_shaders_v2.glsl");
_Static_assert(XVG_VIEW_DIRTY == VIEW_xvg_dirty_out_sb, "Must match xvg_shaders_v2.glsl");
_Static_assert(XVG_VIEW_TARGET == VIEW_xvg_target, "Must match xvg_shaders_v2.glsl");
_Static_assert(XVG_VIEW_TEXTURE0 == VIEW_xvg_tex0, "Must match xvg_shaders_v2.glsl");
// Line segment ranges are u16 (XVGBufferRange, the item's aux)
_Static_assert(XVG_LINE_SEGMENTS_CAPACITY <= (1 << 16) - 1, "It's not going to fit!");

// Values must match the shape type defines in xvg_shaders_v2.glsl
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
    XVG_SHAPE_LINE_ROUND,
    XVG_SHAPE_LINE_PLOT,
    XVG_SHAPE_LINE_PLOT_FILL_TOP,
    XVG_SHAPE_LINE_PLOT_FILL_BOTTOM,
} XVGShapeType;

// Values must match the colour type defines in xvg_shaders_v2.glsl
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

typedef enum XVGTextRasterType
{
    XVG_TEXT_RASTER_GREY = 0,
    XVG_TEXT_RASTER_RGB  = 1, // For RGB layout LCD screens
    XVG_TEXT_RASTER_BGR  = 2, // For BGR layout LCD screens
} XVGTextRasterType;

enum
{
    // Atlases are packed in 2x2 px cells so a rect's x and y fit in 8 bits (XVGAtlasRect) while the atlas is 512 px.
    // w and h stay in pixels. A rect spans ceil((w + 1) / 2) cells, leaving at least 1 px of padding right and below.
    // Glyph items multiply x and y by XVG_ATLAS_CELL into texels
    XVG_ATLAS_CELL   = 2,
    XVG_ATLAS_CELLS  = 256,
    XVG_ATLAS_WIDTH  = XVG_ATLAS_CELLS * XVG_ATLAS_CELL,
    XVG_ATLAS_HEIGHT = XVG_ATLAS_WIDTH,
    // Largest font size in pixels: XVGAtlasRect's w and h are 8 bit
    XVG_MAX_FONT_SIZE = 127,
};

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

    uint8_t x, y, w, h; // x, y in XVG_ATLAS_CELL cells, w, h in px

    int16_t advance_x;
    int16_t advance_y;

    int8_t bearing_x;
    int8_t bearing_y;
} XVGAtlasRect;

typedef struct XVGAtlas
{
    unsigned char* img_data;
    // The image, its view and staging buffer are made by xvg_end_frame, the first one after the atlas is, so glyphs
    // can be rasterised outside a frame (where sokol may not be current). 0 until then
    sg_view   img_view;
    sg_buffer staging;  // img_data goes through this into the image, see xvg_end_frame()
    int       channels; // bytes per pixel of img_data and the image: xvg_atlas_channels() when it was made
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
    // WARNING: these values are scaled by xvg_text_scale()
    // You are free to use them, however you may need to remember to divide by it to work in your own pixel space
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

    XVGAtlasRect* atlas_rects; // xarr

    struct
    {
        int           idx;
        stbrp_context rectpack_ctx;
        stbrp_node    nodes[XVG_ATLAS_CELLS * 2];
    } current_atlas;

#ifndef XVG_MAX_FONT_SLOTS
#define XVG_MAX_FONT_SLOTS 8
#endif // XVG_MAX_FONT_SLOTS

    // Will default to the first font a user passes the library
    XVGFont     current_font;
    int         current_font_idx;
    XVGFontSlot fonts[XVG_MAX_FONT_SLOTS];

    // Texture table slots 1-8 of the paint (XVG_TEXTURE_SLOTS)
    XVGAtlas atlases[XVG_ATLAS_SLOTS];

    XVGTextRasterType _text_raster_type; // Set using xvg_set_text_raster_type()
    // Number of pixels to place glyphs on. 1 = 1 pixel.
    // Defaults to 4, as it looks better and mostly eliminates the need for horizontal hinting
    int subpixel_steps;
    // Vertical hinting. Generally doesn't look great. defaults to off
    bool v_hinting;
    // The paint's gammas for reshaping text coverage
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
} XVG;

// clang-format off

// LCD text needs no dual-source blending here (the paint composites per channel), so every raster type is available
void xvg_init(XVG*, XVGTextRasterType raster_type);
void xvg_deinit(XVG*);
// Sets the raster mode. Mixed LCD + greyscale text isn't supported. Pick one, and switch at the beginning of the next
// frame
// [WARNING] This wipes all text atlases!
void xvg_set_text_raster_type(XVG*, XVGTextRasterType);

void xvg_begin_frame(XVG*);
// Releases the frame's allocations from 'arena' and uploads the atlases. Outside any pass, before
// xvg_command_list_bin
void xvg_end_frame(XVG*);
// Empties every glyph & icon atlas immediately, so text and icons are rasterised again as they're drawn.
// It's recommended to call this at the beginning of a frame eg. after display scaling, then xvg_invalidate each list.
// Text layouts kept across frames (eg. xvg_copy_text_layout_with_arena) point at emptied atlas rects
void xvg_clear_atlases(XVG*);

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
bool xvg_set_font_ex(XVG*, XVGFont font, int weight);

// Lays out text with the current font. Allocates from 'arena'; give the layout back with xvg_release_text_layout.
// 'start_x' is the x position (in the same coordinate space as 'break_width') that the first row's
// cursor begins at. This lets a run of text that continues mid-line (eg. after a differently-styled
// run on the same visual line) know how much room is left before it must wrap. Rows after the first
// always begin at x=0, ie. the left edge of the wrapping column. Pass 0 if the run always begins a
// fresh row/column.
// 'line_height_scale' scales the font size. Passing 0 defaults the scale to 1.0f (100%)
// 'should_clip_ellipsis' truncates the current row instead of wrapping it once it would exceed
// 'break_width': trailing glyphs are removed and replaced with three '.' glyphs, and no further
// text is laid out after that point (even text after an explicit '\n').
// Glyphs missing from the atlases are rasterised into them on the CPU, so this is safe outside a frame
const XVGTextLayout* xvg_create_text_layout(XVG*, LinkedArena* arena, const char* text_start, const char* text_end, unsigned font_size, float start_x, float break_width, float line_height_scale, bool should_clip_ellipsis);
static void xvg_release_text_layout(LinkedArena* arena, const XVGTextLayout* layout) { linked_arena_release(arena, layout); }

// ICONS
// Still a draft API. Render directly into the atlas used by text.
XVGAtlasRect xvg_get_icon_rect(XVG*, unsigned icon_id, unsigned pixel_size, bool* needs_raster);
// Pixels per logical unit that text layouts use: backingScaleFactor / XVG::text_zoom, at least 1
int xvg_text_scale(const XVG* xvg);
// LCD (RGB/BGR) text: RGBA8 atlases. Otherwise greyscale: R8 atlases
static bool xvg_is_text_lcd(const XVG* xvg) { return xvg->_text_raster_type != XVG_TEXT_RASTER_GREY; }
// Bytes per atlas pixel: 4 (RGBA8) for LCD text, 1 (R8) for greyscale
static int xvg_atlas_channels(const XVG* xvg) { return xvg_is_text_lcd(xvg) ? 4 : 1; }
// Test benches only, see XVG::record_glyph_misses. Caches a glyph rasterised elsewhere under 'key' (as logged in
// glyph_misses; atlas_idx is ignored), with its bitmap's size and bearings in pixels and its advance in 26.6 px. Write
// its pixels through _xvg_get_atlas_write_ptr() (xvg_atlas_channels() bytes per pixel, linear coverage) when the
// returned rect's header.atlas_idx != 0. Glyphs without ink (w or h 0) are cached without pixels. All atlases full:
// returns a zeroed rect
XVGAtlasRect xvg_add_glyph(XVG* xvg, XVGAtlasRectHeader key, int w, int h, int bearing_x, int bearing_y, int advance_x);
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

// clang-format on

// 80 bytes, device px. Mirrors xvg_item in xvg_shaders_v2.glsl word for word
typedef struct XVGItem
{
    float    topleft[2];
    float    bottomright[2];
    uint32_t clip_xy; // int16 x 2
    uint32_t clip_wh; // uint16 x 2
    uint32_t kind; // shape 5 | colour type 3 | tex slot 5 | sampler 1 | text coverage 1 | lcd 1 | layer 8 | stroke x8 8
    uint32_t param;  // border radii (unorm4x8, logical px) / arc rotate+range (unorm2x16) / round line stroke offsets
    uint32_t tex_xy; // int16 x 2, texels
    uint32_t tex_wh; // texels: w 16 | h 15 | premultiplied image fill 1
    uint32_t aux;    // line plots: first | count << 16 into line_segments. Textured items: fnv(view id, generation)
    uint32_t colour1;
    uint32_t colour2;
    uint32_t _pad0; // std430 aligns the vec2 below to 8 bytes. Always 0
    float    gradient_a[2];
    float    gradient_b[2];
    uint32_t rank;  // position within its layer, in record order
    uint32_t _pad1; // the struct's size rounds up to its 8 byte alignment. Always 0
} XVGItem;
_Static_assert(sizeof(XVGItem) == 80, "Must match xvg_item");
_Static_assert(sizeof(XVGItem) == sizeof(xvg_item_t), "Must match xvg_item");

// What the bin's uniforms are made from besides the list's 'frame', for xvg_command_list_unchanged. Texture sizes
// aren't here: a view's image can't change size, so the view ids stand for them
typedef struct XVGBinInputs
{
    uint32_t target; // view id
    uint32_t write_alpha;
    float    text_gamma_light;
    float    text_gamma_dark;
    float    scale;
    uint32_t atlas_views[XVG_ATLAS_SLOTS];
    uint32_t fallback_view;
} XVGBinInputs;

typedef struct XVGCommandList
{
    XVG*         xvg;   // not owned
    LinkedArena* arena; // not owned. xvg->arena

    // GPU buffers, indexed by XVG_VIEW_ITEMS .. XVG_VIEW_DIRTY. The ones sized for tiles_x * tiles_y are recreated
    // zero filled when the tile counts change
    sg_buffer   buffers[XVG_VIEW_TARGET];
    sg_view     buffer_views[XVG_VIEW_TARGET];
    sg_pipeline pip_prep, pip_bin, pip_capture_compare, pip_tile_compare, pip_paint, pip_capture;
    int         tiles_x, tiles_y; // what the buffers were made for. 0 before the first frame

    // Set by xvg_command_list_bin, read by xvg_command_list_paint. The paint must see the same uniforms the bin did
    sg_view     target;
    xvg_frame_t uniforms;

    // Effects atlas. Created on the first xvg_reserve_effect
    sg_image      effects_img;
    sg_view       effects_texture_view;
    sg_view       effects_attachment_view;
    stbrp_context effects_pack;
    stbrp_node    effects_nodes[XVG_EFFECTS_ATLAS_SIZE];

    // Flags. Set them yourself, read by xvg_command_list_bin
    bool force_all;       // repaint every tile every frame. For targets whose pixels something else overwrites
    bool debug_visualise; // tint repainted tiles with a colour that flips each frame
    // The paint writes alpha = coverage (1 - mean transmittance) instead of 1, with premultiplied colour. For an
    // offscreen target drawn over something else. Captures stay opaque
    bool write_alpha;

    bool invalidated;     // force_all for the next frame only. Set on resize, new target, visualise switched and by
                          // xvg_invalidate
    uint32_t frame_count; // visualise tint parity

    struct
    {
        unsigned num_items;
        unsigned num_line_segments;
        unsigned num_textures;
        unsigned num_captures;
        unsigned num_effects;

        uint8_t  layer;   // layer of items recorded from now on
        uint32_t clip_xy; // clip in effect, device px, packed as in XVGItem. 0,0,65535,65535 = unbounded
        uint32_t clip_wh;

        uint32_t layer_count[XVG_LAYERS];   // rank source
        float    layer_opacity[XVG_LAYERS]; // 1 after begin_frame

        sg_view textures[XVG_TEXTURE_SLOTS]; // slots 1-8 = xvg->atlases[0..7], rest first come

        struct
        {
            uint8_t layer;
            xvec4i  src;       // device px, x0 y0 x1 y1 in .data[0..3], trimmed so the output stays in dst_view
            xvec4i  scene_dst; // device px, x0 y0 x1 y1 in .data[0..3]
            sg_view dst_view;  // storage view of the output image
            xvec2i  dst_xy;
        } captures[XVG_CAPTURES_CAPACITY];
    } frame, last_frame; // last_*: the copy xvg_command_list_unchanged compares with

    XVGItem items[XVG_ITEMS_CAPACITY];
    float   line_segments[XVG_LINE_SEGMENTS_CAPACITY];
    XVGItem overflow_item; // what _xvg_push_item returns when 'items' is full

    XVGItem      last_items[XVG_ITEMS_CAPACITY];
    float        last_line_segments[XVG_LINE_SEGMENTS_CAPACITY];
    XVGBinInputs last_inputs;
} XVGCommandList;

// At startup, outside a frame
XVGCommandList* xvg_command_list_create(XVG*);
// GPU resources. Memory belongs to the arena
void xvg_command_list_destroy(XVGCommandList*);

// After xvg_begin_frame(xvg). Clears 'frame': layer 0, opacities 1, clip 0,0,65535,65535 device px (unbounded).
// The bin clamps item bounds to the target and the paint's clip test is a plain box test, so 65535 is harmless.
// Code reading the clip back treats 65535 as unbounded
void xvg_command_list_begin_frame(XVGCommandList*);
// Layer bases, uploads, then a compute pass binning the items into tiles, finding the dirty ones and running the
// capture paints. The capture paints sample textures, so everything a capture may read must be ready before this
// call, not just before the paint: xvg_end_frame(xvg) for the atlas uploads, and your effect passes.
// 'target' is a storage image view of an RGBA8 image made with usage.storage_image. Resizes buffers when needed
void xvg_command_list_bin(XVGCommandList*, sg_view target);
// Compute pass painting the dirty tiles into the target given to xvg_command_list_bin. Call after xvg_end_frame(xvg)
void xvg_command_list_paint(XVGCommandList*);

// True when the list's recording and the inputs to its uniforms are byte for byte what they were last time this
// returned false, so its bin and paint would change nothing. Call after recording, before xvg_command_list_bin,
// on every frame the list is binned, and bin whenever it returns false. 'target' is what you'll pass to the bin.
// Takes a copy of the recording when it returns false. Always false on the first bin, after xvg_invalidate, with
// force_all or visualising on, and the frame after visualising is switched off. frame_count isn't compared.
// Doesn't see texture pixels that change without a new generation, or atlas uploads: check those yourself
bool xvg_command_list_unchanged(XVGCommandList*, sg_view target);

// Repaint every tile next frame. Call after xvg_clear_atlases
void xvg_invalidate(XVGCommandList*);

// Clip for items recorded from now on, logical px (scaled here).
// w or h 0 clips everything. xvg_set_clip(xcl, 0, 0, 65535, 65535) lifts the clip
void xvg_set_clip(XVGCommandList*, int x, int y, int w, int h);

void xvg_set_layer(XVGCommandList*, uint8_t layer);                        // items recorded from now on
void xvg_set_layer_opacity(XVGCommandList*, uint8_t layer, float opacity); // 0-1, scales each item's alpha

// Paint the scene as it looks below 'layer' (items on lower layers only) over 'src' into the storage image
// 'dst_storage_view', pixel p landing on p - src.xy + dst_xy. 'src' is device px, x0 y0 x1 y1 half-open in
// .data[0..3], and may reach outside the target: pixels there are opaque black. Grow it by however far your
// filter reads. 'src' is trimmed so its output stays inside the image. 'scene_dst' is the scene rect that shows the
// result (device px, x0 y0 x1 y1), usually the rect of what's drawn on 'layer'.
//
// The GPU repaints the output only when something under it changed: the items below 'layer' touching 'src', 'src'
// itself, 'layer', 'dst_xy' or the output image. When it does, every tile of 'scene_dst' is repainted too, so draw the
// output with a fill of generation 0 inside 'scene_dst'. Its pixels are ready after xvg_command_list_bin, so passes
// reading them go between bin and paint, and draw with sg_draw_indirect from xvg_capture_blur_args so they too run
// only when it changed. Don't capture into the list's own target. Call between xvg_command_list_begin_frame and
// xvg_command_list_bin. Returns the capture index, -1 when there are already XVG_CAPTURES_CAPACITY this frame
int xvg_capture(XVGCommandList*, uint8_t layer, xvec4i src, xvec4i scene_dst, sg_view dst_storage_view, xvec2i dst_xy);

// Where the passes reading capture 'idx' find their sg_draw_indirect args: XVG_BLUR_DRAW_VERTICES vertices, one
// instance when the capture changed this frame, else none. Written on the GPU by xvg_command_list_bin, so use them in
// render passes after it. The buffer is the same for every capture and lives as long as the list
typedef struct XVGIndirectArgs
{
    sg_buffer buffer;
    int       offset; // bytes
} XVGIndirectArgs;
XVGIndirectArgs xvg_capture_blur_args(const XVGCommandList*, int idx);

// Next item, zeroed except for the clip, layer (in 'kind', so OR the rest in) and rank.
// When full you get the list's overflow_item, which nothing draws, so expect missing content
XVGItem* _xvg_push_item(XVGCommandList*);

// Fill for the draw functions: a solid colour, gradient, shadow or image. Colours are ABGR (0xffff007f is yellow, 50%
// opacity), so hex codes from Figma, Photoshop or web browsers paste straight in.
//
// 'generation' must change whenever the pixels of an image fill's texture may have, so the tiles it covers get
// repainted. Ignored by untextured fills. (XVGFill){.colour1 = col} is generation 0: right for colours, gradients,
// glyph and icon atlases. 'premultiplied' says an image fill's texels have rgb already multiplied by their alpha, so
// it isn't multiplied in again (the tint and opacity still are). Image fill textures must be under 32768 texels high
typedef struct XVGFill
{
    XVGColourType type;
    uint32_t      colour1; // the tint of image fills
    uint32_t      colour2;
    float         gradient_a[2]; // logical px, or turns for conic gradients
    float         gradient_b[2];

    // Image fills
    uint32_t   xy; // texels: int16 x | int16 y << 16
    uint32_t   wh; // texels: w | h << 16
    sg_view    texture;
    sg_sampler sampler;

    uint32_t generation;
    bool     premultiplied;
} XVGFill;

XVGFill xvg_make_linear_gradient(uint32_t col_1, uint32_t col_2, float x_1, float y_1, float x_2, float y_2);
XVGFill
xvg_make_radial_gradient(uint32_t col_inner, uint32_t col_outer, float cx, float cy, float x_radius, float y_radius);
XVGFill xvg_make_conic_gradient(uint32_t col_1, uint32_t col_2, float angle_1, float angle_2);
// Shadows blur radius is on the inside of the shape.
// Be sure to expand the area (w/h) by the radius value when drawing drop shadows
// Be sure to expand the spread by (radius * -1) when drawing inner shadows
// This will help you to maintain the correct shape proportions
// If 'is_inner_shadow' is false, shadow is drop shadow
XVGFill xvg_make_shadow(
    uint32_t col_outer,
    uint32_t col_inner,
    float    x_translate,
    float    y_translate,
    float    radius,
    float    spread,
    bool     is_inner_shadow);
// x/y/w/h are the coords from the image getting sampled, NOT the location you are drawing to
// Saturation can be applied to change the colour of the image, inluding the opacity ie. ffffff7f (50% opacity)
XVGFill xvg_make_image_fill(sg_view texture, sg_sampler sampler, int x, int y, int w, int h, uint32_t sat);
// Makes 'fill' an image fill over x/y/w/h of 'texture', keeping its colours
void xvg_fill_apply_image(XVGFill* fill, sg_view texture, sg_sampler sampler, int x, int y, int w, int h);

// Effects: output of your own shaders, drawn by the scene as image fills. Reserve a rect in the list's effects atlas
// (an RGBA8 colour attachment, made on the first call), render into it with your own sokol pass before
// xvg_command_list_bin (capture paints in the bin may read it), then draw 'fill' with any draw function. The atlas is
// repacked from empty every frame in reservation order, so the same reservations in the same order land on the same
// rects; a rect that moves changes the texel coords of every item drawing it, so its tiles repaint.
//
// Your pass: colour attachment 'attachments', load action LOAD (other effects share the atlas), a pipeline made for
// SG_PIXELFORMAT_RGBA8 with no depth and sample count 1, and sg_apply_viewport over 'rect' with origin_top_left so
// you only touch your own pixels. Render every frame you reserve: tiles over the rect can repaint for other reasons
// and sample whatever the rect holds. The atlas keeps its pixels between frames, so skipping the render of an
// unchanged effect is safe only when every reservation before it this frame matches last frame's (same sizes, same
// order): otherwise its rect may have moved onto pixels it never rendered.
//
// 'generation' must change whenever your output may have; a frame counter repaints the rect every frame. 'fill'
// samples linearly, so draw it at w x h device px for texel exact output.
typedef struct XVGEffectRect
{
    xvec4i  rect;        // x y w h in the effects atlas, device px. All 0 when the atlas or the frame is full
    sg_view attachments; // colour attachment view of the effects atlas
    XVGFill fill;        // image fill over 'rect' carrying 'generation'. Transparent when 'rect' is empty
} XVGEffectRect;
// 'w', 'h' in device px. Call between xvg_command_list_begin_frame and xvg_command_list_bin
XVGEffectRect xvg_reserve_effect(XVGCommandList*, int w, int h, uint32_t generation);

// Shapes. Logical px, scaled by backingScaleFactor when recorded. Each pushes one item with the clip, layer and rank in
// effect. If 'stroke' is 0 the shape is filled. Strokes are on the INSIDE of the shape, and capped at 31.875 device px.
// 'angle' and 'rotate' are in turns: 1 turn == 360 degrees

// clang-format off

// Hard corners, edges snapped to pixels. Horizontal and vertical only
void xvg_draw_solid_rectangle_with_gradient(XVGCommandList*, int x, int y, int width, int height, XVGFill fill);
static void xvg_draw_solid_rectangle(XVGCommandList* xcl, int x, int y, int width, int height, unsigned col) { xvg_draw_solid_rectangle_with_gradient(xcl, x, y, width, height, (XVGFill){.colour1 = col}); }

// Soft corners & edges
void xvg_draw_rectangle_with_gradient_ex(XVGCommandList*, float x, float y, float w, float h, float br_tr, float br_br, float br_tl, float br_bl, float stroke, XVGFill fill);
static void xvg_draw_rectangle_with_gradient(XVGCommandList* xcl, float x, float y, float w, float h, float br, float stroke_px, XVGFill fill) { xvg_draw_rectangle_with_gradient_ex(xcl, x, y, w, h, br, br, br, br, stroke_px, fill); }
static void xvg_draw_rectangle(XVGCommandList* xcl, float x, float y, float w, float h, float br, float stroke_px, uint32_t col) { xvg_draw_rectangle_with_gradient_ex(xcl, x, y, w, h, br, br, br, br, stroke_px, (XVGFill){.colour1 = col}); }

// Circle
void xvg_draw_circle_with_gradient(XVGCommandList*, float cx, float cy, float radius_px, float sw, XVGFill fill);
static void xvg_draw_circle(XVGCommandList* xcl, float cx, float cy, float radius_px, float stroke_width, uint32_t col) { xvg_draw_circle_with_gradient(xcl, cx, cy, radius_px, stroke_width, (XVGFill){.colour1 = col}); }

// Equilateral triangle
void xvg_draw_triangle_with_gradient(XVGCommandList*, float x, float y, float w, float h, float rotate, float stroke, XVGFill fill);
void xvg_draw_triangle(XVGCommandList*, float x, float y, float w, float h, float rotate, float stroke_px, uint32_t col);

// Pie
void xvg_draw_pie_with_gradient(XVGCommandList*, float cx, float cy, float radius_px, float angle_start, float angle_end, float stroke_px, XVGFill fill);
static void xvg_draw_pie(XVGCommandList* xcl, float cx, float cy, float radius_px, float start_turn, float end_turn, float stroke_px, uint32_t col) { xvg_draw_pie_with_gradient(xcl, cx, cy, radius_px, start_turn, end_turn, stroke_px, (XVGFill){.colour1 = col}); }

// Arc (stroked). Round & sharp (butt) edges are available
void xvg_draw_arc_with_gradient(XVGCommandList*, float cx, float cy, float radius_px, float start_turn, float end_turn, float stroke_px, bool butt, XVGFill fill);
static void xvg_draw_arc(XVGCommandList* xcl, float cx, float cy, float radius_px, float start_turn, float end_turn, float stroke_px, bool butt, uint32_t col) { xvg_draw_arc_with_gradient(xcl, cx, cy, radius_px, start_turn, end_turn, stroke_px, butt, (XVGFill){.colour1 = col}); }

// Line with round edges. Never textured
void xvg_draw_line_round_with_gradient(XVGCommandList*, float x0, float y0, float x1, float y1, float stroke, XVGFill fill);
static void xvg_draw_line_round(XVGCommandList* xcl, float x0, float y0, float x1, float y1, float stroke_px, unsigned col) { xvg_draw_line_round_with_gradient(xcl, x0, y0, x1, y1, stroke_px, (XVGFill){.colour1 = col}); }

// Range of a list's line_segments, for drawing a plot again
typedef union XVGBufferRange
{
    uint32_t u32;
    struct
    {
        uint16_t begin_idx;
        uint16_t end_idx;
    };
} XVGBufferRange;

// Line plots. 'data' is 'w' normalised values where 0 == (y + h), and 1 == y, one per logical px. They're resampled to
// one per device px into the list's line_segments, and the range returned (begin, end) can be drawn again with
// _xvg_draw_line_plot_ex. 'br' crops the line at the corners of the rectangle. Never textured
XVGBufferRange xvg_draw_line_plot(XVGCommandList*, int x, int y, int w, int h, const float* data, float br, float stroke_px, uint32_t col);
XVGBufferRange xvg_draw_line_plot_with_gradient(XVGCommandList*, int x, int y, int w, int h, const float* data, float br, float stroke_px, XVGFill fill);
XVGBufferRange xvg_draw_line_plot_background(XVGCommandList*, int x, int y, int w, int h, const float* data, float br, uint32_t col);
XVGBufferRange xvg_draw_line_plot_background_with_gradient(XVGCommandList*, int x, int y, int w, int h, const float* data, float br, XVGFill fill);
void _xvg_draw_line_plot_ex(XVGCommandList*, int x, int y, int width, int height, float crop_br, float stroke_width, XVGFill fill, XVGShapeType shape_type, XVGBufferRange range);
XVGBufferRange _xvg_draw_line_plot_with_gradient_impl(XVGCommandList*, int x, int y, int width, int height, const float* data, float crop_br, float stroke_width, XVGFill fill, XVGShapeType shape_type);

// Text. One item per glyph. Layouts for these come from the list's arena
void xvg_draw_text(XVGCommandList*, float x, float y, const char* text_begin, const char* text_end, unsigned font_size, XVGAlign align, uint32_t col);
void xvg_draw_text_ex(XVGCommandList*, float x, float y, const char* text_start, const char* text_end, unsigned font_size, XVGAlign alignment, XVGDecoration decoration, uint32_t colour, float break_width, float line_height_scale);
void xvg_draw_text_layout(XVGCommandList*, const XVGTextLayout* layout, int x, int y, int align, XVGDecoration dec, uint32_t col);

// clang-format on

// Rectangle item with the text coverage bit, the lcd bit from xvg_is_text_lcd. 'pen_x', 'pen_y' in xvg_text_scale px.
// Returns false for glyphs without ink
bool _xvg_push_glyph(XVGCommandList*, int pen_x, int pen_y, const XVGAtlasRect* rect, uint32_t colour);
// Texture table slot 1-16 of the fill's texture, 0 for no texture. Slots 1-8 are the glyph atlases, the rest first
// come. Asserts and returns 0 when full
unsigned _xvg_set_bound_texture(XVGCommandList*, const XVGFill* fill);

#endif // XVG_V2_H

#ifdef XVG_IMPL
#undef XVG_IMPL

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <utf8.h>
#include <xhl/array2.h>
#include <xhl/files.h>
#include <xhl/maths.h>

#if !defined(XVG_MALLOC) || !defined(XVG_FREE)
#include <stdlib.h>
#define XVG_MALLOC(sz) malloc(sz)
#define XVG_FREE(ptr)  free(ptr)
#endif

#define XVG_FNV_SEED 2166136261u // XVG_FNV_SEED in xvg_shaders_v2.glsl
_Static_assert(XVG_ARRLEN(((XVG*)0)->atlases) == XVG_ATLAS_SLOTS, "Glyph atlases fill texture slots 1-8");
_Static_assert(XVG_ATLAS_SLOTS < XVG_TEXTURE_SLOTS, "Room for first come textures");

// xvg_fnv in xvg_shaders_v2.glsl
static uint32_t _xvg_fnv(uint32_t h, uint32_t word) { return (h ^ word) * 16777619u; }

// View of texture table entry 'i' (0 based). Atlas views are read here, when binding, rather than when recording:
// switching grey/LCD text remakes them. Empty entries get the 1x1 white texture
static sg_view _xvg_texture_view(const XVGCommandList* xcl, int i)
{
    const XVG* xvg  = xcl->xvg;
    sg_view    view = i < XVG_ATLAS_SLOTS ? xvg->atlases[i].img_view : xcl->frame.textures[i];
    if (view.id == 0)
        view = xvg->fallback_img_view;
    return view;
}

XVGCommandList* xvg_command_list_create(XVG* xvg)
{
    XVG_ASSERT(xvg->arena_top == NULL); // dont create these within a frame! Create them at startup

    XVGCommandList* xcl = linked_arena_alloc_clear(xvg->arena, sizeof(*xcl));
    xcl->xvg            = xvg;
    xcl->arena          = xvg->arena;

    const sg_backend backend = sg_query_backend();
    xcl->pip_prep            = sg_make_pipeline(&(sg_pipeline_desc){
                   .compute = true,
                   .shader  = sg_make_shader(xvg_prep_shader_desc(backend)),
                   .label   = XVG_LABEL("xvg-prep"),
    });
    xcl->pip_bin             = sg_make_pipeline(&(sg_pipeline_desc){
                    .compute = true,
                    .shader  = sg_make_shader(xvg_bin_shader_desc(backend)),
                    .label   = XVG_LABEL("xvg-bin"),
    });
    xcl->pip_capture_compare = sg_make_pipeline(&(sg_pipeline_desc){
        .compute = true,
        .shader  = sg_make_shader(xvg_capture_compare_shader_desc(backend)),
        .label   = XVG_LABEL("xvg-capture-compare"),
    });
    xcl->pip_tile_compare    = sg_make_pipeline(&(sg_pipeline_desc){
           .compute = true,
           .shader  = sg_make_shader(xvg_tile_compare_shader_desc(backend)),
           .label   = XVG_LABEL("xvg-tile-compare"),
    });
    xcl->pip_paint           = sg_make_pipeline(&(sg_pipeline_desc){
                  .compute = true,
                  .shader  = sg_make_shader(xvg_paint_shader_desc(backend)),
                  .label   = XVG_LABEL("xvg-paint"),
    });
    xcl->pip_capture         = sg_make_pipeline(&(sg_pipeline_desc){
                .compute = true,
                .shader  = sg_make_shader(xvg_capture_shader_desc(backend)),
                .label   = XVG_LABEL("xvg-capture"),
    });

    // Buffers whose size doesn't depend on the target. The CPU writes items and line segments every frame. Dispatch A
    // writes item_info and args before anything reads them, but they start zeroed anyway
    xcl->buffers[XVG_VIEW_ITEMS]         = sg_make_buffer(&(sg_buffer_desc){
                .usage = {.storage_buffer = true, .write_transient = true},
                .size  = sizeof(xcl->items),
                .label = XVG_LABEL("xvg-items"),
    });
    xcl->buffers[XVG_VIEW_LINE_SEGMENTS] = sg_make_buffer(&(sg_buffer_desc){
        .usage = {.storage_buffer = true, .write_transient = true},
        .size  = sizeof(xcl->line_segments),
        .label = XVG_LABEL("xvg-line-segments"),
    });
    {
        void* const    top   = linked_arena_get_top(xvg->frame_arena);
        const size_t   size  = sizeof(xvg_info_t) * XVG_ITEMS_CAPACITY;
        const void*    zeros = linked_arena_alloc_clear(xvg->frame_arena, size);
        const sg_range info  = {.ptr = zeros, .size = size};
        const sg_range args  = {.ptr = zeros, .size = sizeof(uint32_t) * XVG_ARGS_WORDS};

        xcl->buffers[XVG_VIEW_ITEM_INFO] = sg_make_buffer(&(sg_buffer_desc){
            .usage = {.storage_buffer = true},
            .data  = info,
            .label = XVG_LABEL("xvg-item-info"),
        });
        xcl->buffers[XVG_VIEW_ARGS]      = sg_make_buffer(&(sg_buffer_desc){
                 .usage = {.storage_buffer = true, .indirect_buffer = true},
                 .data  = args,
                 .label = XVG_LABEL("xvg-args"),
        });
        linked_arena_release(xvg->frame_arena, top);
    }
    const int fixed[] = {XVG_VIEW_ITEMS, XVG_VIEW_LINE_SEGMENTS, XVG_VIEW_ITEM_INFO, XVG_VIEW_ARGS};
    for (int i = 0; i < XVG_ARRLEN(fixed); i++)
    {
        const int slot          = fixed[i];
        xcl->buffer_views[slot] = sg_make_view(&(sg_view_desc){.storage_buffer.buffer = xcl->buffers[slot]});
    }
    return xcl;
}

void xvg_command_list_destroy(XVGCommandList* xcl)
{
    // Invalid handles are ignored by sokol, so slots never made are fine
    for (int i = 0; i < XVG_ARRLEN(xcl->buffers); i++)
    {
        sg_destroy_view(xcl->buffer_views[i]);
        sg_destroy_buffer(xcl->buffers[i]);
    }
    const sg_pipeline pips[] = {
        xcl->pip_prep,
        xcl->pip_bin,
        xcl->pip_capture_compare,
        xcl->pip_tile_compare,
        xcl->pip_paint,
        xcl->pip_capture,
    };
    for (int i = 0; i < XVG_ARRLEN(pips); i++)
    {
        const sg_shader shd = sg_query_pipeline_desc(pips[i]).shader;
        sg_destroy_pipeline(pips[i]);
        sg_destroy_shader(shd);
    }
    sg_destroy_view(xcl->effects_texture_view);
    sg_destroy_view(xcl->effects_attachment_view);
    sg_destroy_image(xcl->effects_img);
}

void xvg_command_list_begin_frame(XVGCommandList* xcl)
{
    memset(&xcl->frame, 0, sizeof(xcl->frame));
    xcl->frame.clip_wh = 0xffffffff;
    for (int i = 0; i < XVG_LAYERS; i++)
        xcl->frame.layer_opacity[i] = 1;
}

void xvg_command_list_bin(XVGCommandList* xcl, sg_view target)
{
    XVG*           xvg       = xcl->xvg;
    const sg_image img       = sg_query_view_image(target);
    const int      width     = sg_query_image_width(img);
    const int      height    = sg_query_image_height(img);
    const int      tiles_x   = (width + XVG_TILE_SIZE - 1) / XVG_TILE_SIZE;
    const int      tiles_y   = (height + XVG_TILE_SIZE - 1) / XVG_TILE_SIZE;
    const int      regions_x = (tiles_x + XVG_REGION_TILES - 1) / XVG_REGION_TILES;
    const int      regions_y = (tiles_y + XVG_REGION_TILES - 1) / XVG_REGION_TILES;

    // Buffers sized for the target. Made zero filled: the bitset must start empty (dispatch A only ORs into it and B3
    // clears it after use) and so must prev_hash. Every tile is repainted on the first frame after. capture_state
    // doesn't depend on the target but is zeroed with the rest, so every capture counts as changed after a resize too
    const bool resized = tiles_x != xcl->tiles_x || tiles_y != xcl->tiles_y;
    if (resized)
    {
        const int tiles   = tiles_x * tiles_y;
        const int regions = regions_x * regions_y;
        const struct
        {
            int         slot;
            int         words;
            const char* label;
        } sized[] = {
            {XVG_VIEW_BITSET, regions * XVG_BITSET_WORDS, XVG_LABEL("xvg-bitset")},
            {XVG_VIEW_TILE_LISTS, tiles * XVG_TILE_LIST_WORDS, XVG_LABEL("xvg-tile-lists")},
            {XVG_VIEW_TILE_HASH, tiles, XVG_LABEL("xvg-tile-hash")},
            {XVG_VIEW_PREV_HASH, tiles, XVG_LABEL("xvg-prev-hash")},
            {XVG_VIEW_CAPTURE_TILE_HASH, XVG_CAPTURES_CAPACITY * tiles, XVG_LABEL("xvg-capture-tile-hash")},
            {XVG_VIEW_CAPTURE_STATE, 3 * XVG_CAPTURES_CAPACITY, XVG_LABEL("xvg-capture-state")},
            {XVG_VIEW_DIRTY, tiles, XVG_LABEL("xvg-dirty")},
        };
        int max_words = 0;
        for (int i = 0; i < XVG_ARRLEN(sized); i++)
            max_words = xm_maxi(max_words, sized[i].words);

        void* const top   = linked_arena_get_top(xvg->frame_arena);
        const void* zeros = linked_arena_alloc_clear(xvg->frame_arena, sizeof(uint32_t) * max_words);
        for (int i = 0; i < XVG_ARRLEN(sized); i++)
        {
            const int slot = sized[i].slot;
            sg_destroy_view(xcl->buffer_views[slot]);
            sg_destroy_buffer(xcl->buffers[slot]);
            xcl->buffers[slot]      = sg_make_buffer(&(sg_buffer_desc){
                     .usage = {.storage_buffer = true},
                     .data  = {.ptr = zeros, .size = sizeof(uint32_t) * sized[i].words},
                     .label = sized[i].label,
            });
            xcl->buffer_views[slot] = sg_make_view(&(sg_view_desc){.storage_buffer.buffer = xcl->buffers[slot]});
        }
        linked_arena_release(xvg->frame_arena, top);

        xcl->tiles_x     = tiles_x;
        xcl->tiles_y     = tiles_y;
        xcl->invalidated = true;
    }
    // Pixels of a new target are unknown
    const bool new_target = target.id != xcl->target.id;
    if (new_target)
        xcl->invalidated = true;
    xcl->target = target;
    // Visualise switched on or off: repaint everything so no tile keeps a tint, or lacks one, from before the switch.
    // Last frame's flag is still in the uniforms
    const bool visualise = xcl->debug_visualise || XVG_DEBUG_VISUALISE;
    // Tint for this frame's repainted tiles, RGBA8 packed (r in the low byte). 0 means no tint. The hue steps by the
    // golden ratio each frame so consecutive frames always differ. Alpha is the mix strength
    uint32_t visualise_tint = 0;
    if (visualise)
    {
        const float hue = (float)(((xcl->frame_count * 0x9E3779B1u) >> 8) & 0xFFFFFF) / (float)0x1000000 * 6.0f;
        const float r   = xm_clampf(fabsf(hue - 3.0f) - 1.0f, 0.0f, 1.0f);
        const float g   = xm_clampf(2.0f - fabsf(hue - 2.0f), 0.0f, 1.0f);
        const float b   = xm_clampf(2.0f - fabsf(hue - 4.0f), 0.0f, 1.0f);
        visualise_tint  = (uint32_t)(r * 255.0f + 0.5f) | (uint32_t)(g * 255.0f + 0.5f) << 8 |
                         (uint32_t)(b * 255.0f + 0.5f) << 16 | 0x40u << 24;
    }
    const bool visualise_switched = visualise != (xcl->uniforms.u_flags[1] != 0);
    if (visualise_switched)
        xcl->invalidated = true;

    const int num_items         = xm_mini((int)xcl->frame.num_items, XVG_ITEMS_CAPACITY);
    const int num_line_segments = xm_mini((int)xcl->frame.num_line_segments, XVG_LINE_SEGMENTS_CAPACITY);
    const int num_captures      = (int)xcl->frame.num_captures;

    // Uniforms, starting with the layer bases: a prefix sum over the per layer counts. Each item's draw position is
    // layer_base[layer] + rank, worked out on the GPU
    {
        xvg_frame_t* u     = &xcl->uniforms;
        const bool   force = xcl->force_all || xcl->invalidated || XVG_DEBUG_FORCE_REPAINT;
        *u                 = (xvg_frame_t){
                            .u_target     = {width, height, tiles_x, tiles_y},
                            .u_grid       = {regions_x, regions_y, num_items, num_captures},
                            .u_flags      = {force, (int)visualise_tint, (int)xcl->frame_count, xcl->write_alpha},
                            .u_text_gamma = {xvg->text_gamma_light, xvg->text_gamma_dark, xvg->backingScaleFactor},
        };
        int base = 0;
        for (int l = 0; l < XVG_LAYERS; l++)
        {
            u->u_layer_base[l >> 2][l & 3]     = base;
            u->u_layer_opacity[l >> 2][l & 3]  = xcl->frame.layer_opacity[l];
            base                              += xcl->frame.layer_count[l];
        }
        // Captures. Each one's cutoff is the base of its layer: the capture paint composites only items before it
        for (int c = 0; c < num_captures; c++)
        {
            for (int i = 0; i < 4; i++)
            {
                u->u_capture_src[c][i] = xcl->frame.captures[c].src.data[i];
                u->u_capture_dst[c][i] = xcl->frame.captures[c].scene_dst.data[i];
            }
            u->u_capture_layer[c >> 2][c & 3] = xcl->frame.captures[c].layer;
            // Hashed by B2 only, so a moved or replaced output is painted again
            u->u_capture_out[c][0] = xcl->frame.captures[c].dst_xy.x;
            u->u_capture_out[c][1] = xcl->frame.captures[c].dst_xy.y;
            u->u_capture_out[c][2] = (int)xcl->frame.captures[c].dst_view.id;
            u->u_capture_out[c][3] = 0;
        }
        for (int i = 0; i < XVG_TEXTURE_SLOTS; i++)
        {
            const sg_view  view                        = _xvg_texture_view(xcl, i);
            const sg_image tex                         = sg_query_view_image(view);
            u->u_texture_size[i >> 1][(i & 1) * 2 + 0] = (float)sg_query_image_width(tex);
            u->u_texture_size[i >> 1][(i & 1) * 2 + 1] = (float)sg_query_image_height(tex);
        }
    }

    // Uploads. Transient buffers must be written every frame they're bound, so at least one item and segment go up.
    // The item count in the uniforms keeps the GPU off the stale one
    const int upload_items    = xm_maxi(1, num_items);
    const int upload_segments = xm_maxi(1, num_line_segments);
    sg_write_buffer_transient(&(sg_write_buffer_desc){
        .src.data   = {.ptr = xcl->items, .size = sizeof(XVGItem) * upload_items},
        .dst.buffer = xcl->buffers[XVG_VIEW_ITEMS],
    });
    sg_write_buffer_transient(&(sg_write_buffer_desc){
        .src.data   = {.ptr = xcl->line_segments, .size = sizeof(float) * upload_segments},
        .dst.buffer = xcl->buffers[XVG_VIEW_LINE_SEGMENTS],
    });

    const sg_view* v = xcl->buffer_views;
    sg_begin_pass(&(sg_pass){.compute = true, .label = XVG_LABEL("xvg-bin")});

    // Dispatch A: draw positions, tile ranges, item hashes, coarse region bits. At least one group: thread 0 zeroes
    // the args even with no items
    sg_apply_pipeline(xcl->pip_prep);
    sg_apply_bindings(&(sg_bindings){
        .views =
            {
                [XVG_VIEW_ITEMS]         = v[XVG_VIEW_ITEMS],
                [XVG_VIEW_LINE_SEGMENTS] = v[XVG_VIEW_LINE_SEGMENTS],
                [XVG_VIEW_ITEM_INFO]     = v[XVG_VIEW_ITEM_INFO],
                [XVG_VIEW_BITSET]        = v[XVG_VIEW_BITSET],
                [XVG_VIEW_ARGS]          = v[XVG_VIEW_ARGS],
            },
    });
    sg_apply_uniforms(UB_xvg_frame, &SG_RANGE(xcl->uniforms));
    const int prep_groups = xm_maxi(1, (num_items + XVG_PREP_THREADS - 1) / XVG_PREP_THREADS);
    sg_dispatch(prep_groups, 1, 1);

    // Dispatch B: each tile's list in draw order, and its hash. Tiles under a capture's source rect also hash the part
    // of their list below its cutoff
    sg_apply_pipeline(xcl->pip_bin);
    sg_apply_bindings(&(sg_bindings){
        .views =
            {
                [XVG_VIEW_ITEM_INFO]         = v[XVG_VIEW_ITEM_INFO],
                [XVG_VIEW_BITSET]            = v[XVG_VIEW_BITSET],
                [XVG_VIEW_TILE_LISTS]        = v[XVG_VIEW_TILE_LISTS],
                [XVG_VIEW_TILE_HASH]         = v[XVG_VIEW_TILE_HASH],
                [XVG_VIEW_CAPTURE_TILE_HASH] = v[XVG_VIEW_CAPTURE_TILE_HASH],
            },
    });
    sg_apply_uniforms(UB_xvg_frame, &SG_RANGE(xcl->uniforms));
    sg_dispatch(tiles_x, tiles_y, 1);

    // Dispatch B2: per capture slot, whether its source changed since last frame, written into capture_state and as
    // the capture paint's dispatch args and the blur chain's draw args. Every slot every frame, so unused ones forget
    // their hash
    sg_apply_pipeline(xcl->pip_capture_compare);
    sg_apply_bindings(&(sg_bindings){
        .views =
            {
                [XVG_VIEW_ARGS]              = v[XVG_VIEW_ARGS],
                [XVG_VIEW_CAPTURE_TILE_HASH] = v[XVG_VIEW_CAPTURE_TILE_HASH],
                [XVG_VIEW_CAPTURE_STATE]     = v[XVG_VIEW_CAPTURE_STATE],
            },
    });
    sg_apply_uniforms(UB_xvg_frame, &SG_RANGE(xcl->uniforms));
    sg_dispatch(XVG_CAPTURES_CAPACITY, 1, 1);

    // Dispatch B3: the dirty list and its count in args word 0, prev_hash, and the bitset cleared for next frame.
    // Tiles in the scene rect of a changed capture are dirty too. One group per coarse region
    sg_apply_pipeline(xcl->pip_tile_compare);
    sg_apply_bindings(&(sg_bindings){
        .views =
            {
                [XVG_VIEW_BITSET]        = v[XVG_VIEW_BITSET],
                [XVG_VIEW_ARGS]          = v[XVG_VIEW_ARGS],
                [XVG_VIEW_TILE_HASH]     = v[XVG_VIEW_TILE_HASH],
                [XVG_VIEW_PREV_HASH]     = v[XVG_VIEW_PREV_HASH],
                [XVG_VIEW_CAPTURE_STATE] = v[XVG_VIEW_CAPTURE_STATE],
                [XVG_VIEW_DIRTY]         = v[XVG_VIEW_DIRTY],
            },
    });
    sg_apply_uniforms(UB_xvg_frame, &SG_RANGE(xcl->uniforms));
    sg_dispatch(regions_x, regions_y, 1);

    // Capture paints, after B wrote the tile lists. Dispatched indirectly with the grid B2 wrote: one group per tile
    // over the unclamped source rect when its source changed, none when it didn't, so the output keeps last frame's
    // pixels. The capture pipeline doesn't bind args, so it can be read as dispatch args
    if (num_captures > 0)
    {
        sg_bindings b = {
            .views =
                {
                    [XVG_VIEW_ITEMS]         = v[XVG_VIEW_ITEMS],
                    [XVG_VIEW_LINE_SEGMENTS] = v[XVG_VIEW_LINE_SEGMENTS],
                    [XVG_VIEW_TILE_LISTS]    = v[XVG_VIEW_TILE_LISTS],
                },
            .samplers =
                {
                    [SMP_xvg_smp_linear]  = xvg->smp_linear,
                    [SMP_xvg_smp_nearest] = xvg->smp_nearest_neighbour,
                },
        };
        sg_apply_pipeline(xcl->pip_capture);
        for (int c = 0; c < num_captures; c++)
        {
            // An image can't be written and sampled by one dispatch. Items below the cutoff sampling this capture's
            // own output would read last frame's pixels anyway, so they get the white texture instead
            const sg_view  dst       = xcl->frame.captures[c].dst_view;
            const sg_image dst_img   = sg_query_view_image(dst);
            b.views[XVG_VIEW_TARGET] = dst;
            for (int i = 0; i < XVG_TEXTURE_SLOTS; i++)
            {
                sg_view        view = _xvg_texture_view(xcl, i);
                const sg_image tex  = sg_query_view_image(view);
                if (tex.id == dst_img.id)
                    view = xvg->fallback_img_view;
                b.views[XVG_VIEW_TEXTURE0 + i] = view;
            }
            const xvg_capture_paint_t cp = {
                .u_capture_paint = {c, xcl->frame.captures[c].dst_xy.x, xcl->frame.captures[c].dst_xy.y, 0},
            };
            sg_apply_bindings(&b);
            sg_apply_uniforms(UB_xvg_frame, &SG_RANGE(xcl->uniforms));
            sg_apply_uniforms(UB_xvg_capture_paint, &SG_RANGE(cp));
            const int offset = (int)sizeof(uint32_t) * (XVG_ARGS_CAPTURE_DISPATCH + 3 * c);
            sg_dispatch_indirect(xcl->buffers[XVG_VIEW_ARGS], offset);
        }
    }

    sg_end_pass();

    xcl->invalidated = false;
    xcl->frame_count++;
}

void xvg_command_list_paint(XVGCommandList* xcl)
{
    XVG_ASSERT(xcl->target.id != 0); // Call xvg_command_list_bin first

    XVG*           xvg = xcl->xvg;
    const sg_view* v   = xcl->buffer_views;
    sg_bindings    b   = {
             .views =
            {
                [XVG_VIEW_ITEMS]         = v[XVG_VIEW_ITEMS],
                [XVG_VIEW_LINE_SEGMENTS] = v[XVG_VIEW_LINE_SEGMENTS],
                [XVG_VIEW_TILE_LISTS]    = v[XVG_VIEW_TILE_LISTS],
                [XVG_VIEW_DIRTY]         = v[XVG_VIEW_DIRTY],
                [XVG_VIEW_TARGET]        = xcl->target,
            },
             .samplers =
            {
                [SMP_xvg_smp_linear]  = xvg->smp_linear,
                [SMP_xvg_smp_nearest] = xvg->smp_nearest_neighbour,
            },
    };
    for (int i = 0; i < XVG_TEXTURE_SLOTS; i++)
        b.views[XVG_VIEW_TEXTURE0 + i] = _xvg_texture_view(xcl, i);

    // One group per dirty tile, counted by B3 into args word 0. The paint pipeline doesn't bind args, so it can be
    // read as dispatch args
    sg_begin_pass(&(sg_pass){.compute = true, .label = XVG_LABEL("xvg-paint")});
    sg_apply_pipeline(xcl->pip_paint);
    sg_apply_bindings(&b);
    sg_apply_uniforms(UB_xvg_frame, &SG_RANGE(xcl->uniforms));
    sg_dispatch_indirect(xcl->buffers[XVG_VIEW_ARGS], 0);
    sg_end_pass();
}

bool xvg_command_list_unchanged(XVGCommandList* xcl, sg_view target)
{
    const XVG* xvg               = xcl->xvg;
    const int  num_items         = xm_mini((int)xcl->frame.num_items, XVG_ITEMS_CAPACITY);
    const int  num_line_segments = xm_mini((int)xcl->frame.num_line_segments, XVG_LINE_SEGMENTS_CAPACITY);

    // The rest of the uniforms come from 'frame' and the target's size, which its view id stands for
    XVGBinInputs inputs = {
        .target           = target.id,
        .write_alpha      = xcl->write_alpha,
        .text_gamma_light = xvg->text_gamma_light,
        .text_gamma_dark  = xvg->text_gamma_dark,
        .scale            = xvg->backingScaleFactor,
        .fallback_view    = xvg->fallback_img_view.id,
    };
    for (int i = 0; i < XVG_ATLAS_SLOTS; i++)
        inputs.atlas_views[i] = xvg->atlases[i].img_view.id;

    // Changed whatever the bytes say. No bin yet (tiles_x 0) means the copy is empty. The visualise tint changes
    // every frame, and the frame after it's switched off untints. Last frame's tint is still in the uniforms
    const bool force     = xcl->force_all || XVG_DEBUG_FORCE_REPAINT;
    const bool visualise = xcl->debug_visualise || XVG_DEBUG_VISUALISE || xcl->uniforms.u_flags[1] != 0;
    bool       unchanged = xcl->tiles_x != 0 && !xcl->invalidated && !force && !visualise;
    // Cheapest first. Equal frames mean equal counts, so the items and segments compare as far as they go
    if (unchanged)
    {
        const int cmp = memcmp(&inputs, &xcl->last_inputs, sizeof(inputs));
        unchanged     = cmp == 0;
    }
    if (unchanged)
    {
        const int cmp = memcmp(&xcl->frame, &xcl->last_frame, sizeof(xcl->frame));
        unchanged     = cmp == 0;
    }
    if (unchanged)
    {
        const int cmp = memcmp(xcl->items, xcl->last_items, sizeof(XVGItem) * num_items);
        unchanged     = cmp == 0;
    }
    if (unchanged)
    {
        const int cmp = memcmp(xcl->line_segments, xcl->last_line_segments, sizeof(float) * num_line_segments);
        unchanged     = cmp == 0;
    }

    if (!unchanged)
    {
        xcl->last_inputs = inputs;
        memcpy(&xcl->last_frame, &xcl->frame, sizeof(xcl->frame));
        memcpy(xcl->last_items, xcl->items, sizeof(XVGItem) * num_items);
        memcpy(xcl->last_line_segments, xcl->line_segments, sizeof(float) * num_line_segments);
    }
    return unchanged;
}

void xvg_invalidate(XVGCommandList* xcl) { xcl->invalidated = true; }

void xvg_set_clip(XVGCommandList* xcl, int x, int y, int w, int h)
{
    // Clamped in float: 65535 scaled up won't fit the packed fields, and may not fit an int
    const float scale = xcl->xvg->backingScaleFactor;
    const int   cx    = (int)xm_clampf(x * scale, INT16_MIN, INT16_MAX);
    const int   cy    = (int)xm_clampf(y * scale, INT16_MIN, INT16_MAX);
    const int   cw    = (int)xm_clampf(w * scale, 0, 0xffff);
    const int   ch    = (int)xm_clampf(h * scale, 0, 0xffff);

    xcl->frame.clip_xy = (uint32_t)(uint16_t)cx | ((uint32_t)(uint16_t)cy << 16);
    xcl->frame.clip_wh = (uint32_t)cw | ((uint32_t)ch << 16);
}

void xvg_set_layer(XVGCommandList* xcl, uint8_t layer) { xcl->frame.layer = layer; }

int xvg_capture(
    XVGCommandList* xcl,
    uint8_t         layer,
    xvec4i          src,
    xvec4i          scene_dst,
    sg_view         dst_storage_view,
    xvec2i          dst_xy)
{
    XVG_ASSERT(dst_storage_view.id != 0);

    // Oh dear, more captures this frame than XVG_CAPTURES_CAPACITY!
    const bool full = xcl->frame.num_captures >= XVG_CAPTURES_CAPACITY;
    XVG_ASSERT(!full);
    if (full)
        return -1;

    // Trim 'src' so its output, p - src.xy + dst_xy, stays inside the image: out of bounds image stores are dropped on
    // some backends and undefined on others. Moving an edge of src moves the matching edge of the output with it
    const sg_image img = sg_query_view_image(dst_storage_view);
    const int      iw  = sg_query_image_width(img);
    const int      ih  = sg_query_image_height(img);
    // Capture into an image of your own, not the list's target. Views differ even when their images are the same
    const sg_image target_img = sg_query_view_image(xcl->target);
    XVG_ASSERT(img.id != target_img.id);
    if (dst_xy.x < 0)
    {
        src.data[0] -= dst_xy.x;
        dst_xy.x     = 0;
    }
    if (dst_xy.y < 0)
    {
        src.data[1] -= dst_xy.y;
        dst_xy.y     = 0;
    }
    src.data[2] = xm_mini(src.data[2], src.data[0] + iw - dst_xy.x);
    src.data[3] = xm_mini(src.data[3], src.data[1] + ih - dst_xy.y);

    const int idx                      = (int)xcl->frame.num_captures++;
    xcl->frame.captures[idx].layer     = layer;
    xcl->frame.captures[idx].src       = src;
    xcl->frame.captures[idx].scene_dst = scene_dst;
    xcl->frame.captures[idx].dst_view  = dst_storage_view;
    xcl->frame.captures[idx].dst_xy    = dst_xy;
    return idx;
}

XVGIndirectArgs xvg_capture_blur_args(const XVGCommandList* xcl, int idx)
{
    XVG_ASSERT(idx >= 0 && idx < XVG_CAPTURES_CAPACITY);
    const XVGIndirectArgs args = {
        .buffer = xcl->buffers[XVG_VIEW_ARGS],
        .offset = (int)sizeof(uint32_t) * (XVG_ARGS_CAPTURE_DRAW + 4 * idx),
    };
    return args;
}

void xvg_set_layer_opacity(XVGCommandList* xcl, uint8_t layer, float opacity)
{
    xcl->frame.layer_opacity[layer] = opacity;
}

XVGEffectRect xvg_reserve_effect(XVGCommandList* xcl, int w, int h, uint32_t generation)
{
    XVG_ASSERT(w > 0 && h > 0);
    XVG* xvg = xcl->xvg;

    if (xcl->effects_img.id == 0)
    {
        xcl->effects_img             = sg_make_image(&(sg_image_desc){
                        .usage.color_attachment = true,
                        .width                  = XVG_EFFECTS_ATLAS_SIZE,
                        .height                 = XVG_EFFECTS_ATLAS_SIZE,
                        .pixel_format           = SG_PIXELFORMAT_RGBA8,
                        .sample_count           = 1,
                        .label                  = XVG_LABEL("xvg-effects-atlas"),
        });
        xcl->effects_texture_view    = sg_make_view(&(sg_view_desc){.texture.image = xcl->effects_img});
        xcl->effects_attachment_view = sg_make_view(&(sg_view_desc){.color_attachment.image = xcl->effects_img});
    }

    // Packed from empty each frame. stbrp has no randomness, so the same sizes in the same order get the same rects
    if (xcl->frame.num_effects == 0)
        stbrp_init_target(
            &xcl->effects_pack,
            XVG_EFFECTS_ATLAS_SIZE,
            XVG_EFFECTS_ATLAS_SIZE,
            xcl->effects_nodes,
            XVG_ARRLEN(xcl->effects_nodes));

    // Oh dear, more effects this frame than XVG_EFFECTS_CAPACITY, or more pixels than the atlas holds!
    const bool full = xcl->frame.num_effects >= XVG_EFFECTS_CAPACITY;
    XVG_ASSERT(!full);
    if (full)
        return (XVGEffectRect){0};
    stbrp_rect r      = {.w = w, .h = h};
    const int  packed = stbrp_pack_rects(&xcl->effects_pack, &r, 1);
    XVG_ASSERT(packed);
    if (!packed)
        return (XVGEffectRect){0};

    const xvec4i rect = {.x = r.x, .y = r.y, .width = w, .height = h};
    xcl->frame.num_effects++;

    XVGFill fill    = xvg_make_image_fill(xcl->effects_texture_view, xvg->smp_linear, rect.x, rect.y, w, h, 0xffffffff);
    fill.generation = generation;
    return (XVGEffectRect){
        .rect        = rect,
        .attachments = xcl->effects_attachment_view,
        .fill        = fill,
    };
}

XVGItem* _xvg_push_item(XVGCommandList* xcl)
{
    // Oh dear, you've run out of capacity! Raise XVG_ITEMS_CAPACITY here and in xvg_shaders_v2.glsl
    const bool full = xcl->frame.num_items >= XVG_ITEMS_CAPACITY;
    XVG_ASSERT(!full);
    if (full)
    {
        // Callers read and write it (kind |= ...), nothing draws it. One per list: lists may record on different
        // threads
        xcl->overflow_item = (XVGItem){0};
        return &xcl->overflow_item;
    }

    const uint8_t layer = xcl->frame.layer;
    XVGItem*      item  = &xcl->items[xcl->frame.num_items++];
    *item               = (XVGItem){
                      .clip_xy = xcl->frame.clip_xy,
                      .clip_wh = xcl->frame.clip_wh,
                      .kind    = (uint32_t)layer << 16,
                      .rank    = xcl->frame.layer_count[layer]++,
    };
    return item;
}

// Arc, pie and triangle 'param': two turns wrapped to 0-1, unorm2x16 as v1
static uint32_t _xvg_pack_turns(float rotate_turns, float range_turns)
{
    const float rotate = rotate_turns - floorf(rotate_turns);
    const float range  = range_turns - floorf(range_turns);
    return (uint32_t)(rotate * 65535.0f) | ((uint32_t)(range * 65535.0f) << 16);
}

unsigned _xvg_set_bound_texture(XVGCommandList* xcl, const XVGFill* fill)
{
    const uint32_t id = fill->texture.id;
    if (id == 0)
        return 0;

    const XVG* xvg = xcl->xvg;
    for (unsigned i = 0; i < XVG_ATLAS_SLOTS; i++)
    {
        if (xvg->atlases[i].img_view.id == id)
            return i + 1;
    }

    const unsigned end = XVG_ATLAS_SLOTS + xcl->frame.num_textures;
    for (unsigned i = XVG_ATLAS_SLOTS; i < end; i++)
    {
        if (xcl->frame.textures[i].id == id)
            return i + 1;
    }

    // Oh dear, more textures this frame than the paint can bind! Raise XVG_TEXTURE_SLOTS here and in
    // xvg_shaders_v2.glsl, or put your images in fewer textures
    const bool full = end >= XVG_TEXTURE_SLOTS;
    XVG_ASSERT(!full);
    if (full)
        return 0;

    xcl->frame.textures[end] = fill->texture;
    xcl->frame.num_textures++;
    return end + 1;
}

// Every shape item. 'x0 y0 x1 y1', 'stroke' (the width the shader wants, which is half the drawn width for arcs and
// lines) and the fill's points are logical px, scaled to device px here. 'param' is already packed
static XVGItem* _xvg_push_shape(
    XVGCommandList* xcl,
    XVGShapeType    shape_type,
    const XVGFill*  fill,
    float           x0,
    float           y0,
    float           x1,
    float           y1,
    float           stroke,
    uint32_t        param)
{
    XVG_ASSERT(stroke >= 0);
    const float scale = xcl->xvg->backingScaleFactor;
    // Conic gradients hold turns, not points
    const float    gs        = fill->type == XVG_COLOUR_CONIC_GRADIENT ? 1 : scale;
    const uint32_t stroke_x8 = (uint32_t)xm_minf(255, stroke * scale * 8);

    XVGItem* item         = _xvg_push_item(xcl);
    item->topleft[0]      = x0 * scale;
    item->topleft[1]      = y0 * scale;
    item->bottomright[0]  = x1 * scale;
    item->bottomright[1]  = y1 * scale;
    item->kind           |= (uint32_t)shape_type | ((uint32_t)fill->type << 5) | (stroke_x8 << 24);
    item->param           = param;
    item->colour1         = fill->colour1;
    item->colour2         = fill->colour2;
    item->gradient_a[0]   = fill->gradient_a[0] * gs;
    item->gradient_a[1]   = fill->gradient_a[1] * gs;
    item->gradient_b[0]   = fill->gradient_b[0] * gs;
    item->gradient_b[1]   = fill->gradient_b[1] * gs;

    // Image fill. Any sampler other than the nearest one samples linearly. Slots are first come, and generations
    // aren't unique, so aux hashes the view's id with the generation: a different texture landing in the same slot
    // still changes the item's hash. sg_view ids change when a view is remade
    const unsigned slot = _xvg_set_bound_texture(xcl, fill);
    if (slot)
    {
        const uint32_t nearest = fill->sampler.id == xcl->xvg->smp_nearest_neighbour.id;

        item->kind   |= (slot << 8) | (nearest << 13);
        item->tex_xy  = fill->xy;
        // Bit 31, the top of the height, is the premultiplied flag
        XVG_ASSERT((fill->wh >> 16) < 32768);
        item->tex_wh           = fill->wh | ((uint32_t)fill->premultiplied << 31);
        const uint32_t id_hash = _xvg_fnv(XVG_FNV_SEED, fill->texture.id);
        item->aux              = _xvg_fnv(id_hash, fill->generation);
    }
    return item;
}

void xvg_draw_solid_rectangle_with_gradient(XVGCommandList* xcl, int x, int y, int width, int height, XVGFill fill)
{
    _xvg_push_shape(xcl, XVG_SHAPE_RECTANGLE, &fill, x, y, x + width, y + height, 0, 0);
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
    XVGFill         fill)
{
    const XVGShapeType shape_type = stroke > 0 ? XVG_SHAPE_ROUNDED_RECTANGLE_STROKE : XVG_SHAPE_ROUNDED_RECTANGLE_FILL;

    // One byte per corner, logical px as v1 (the shader scales them): tr, br, tl, bl from the low byte up
    const uint32_t tr    = (uint32_t)xm_clampf(br_tr, 0, 255);
    const uint32_t br    = (uint32_t)xm_clampf(br_br, 0, 255);
    const uint32_t tl    = (uint32_t)xm_clampf(br_tl, 0, 255);
    const uint32_t bl    = (uint32_t)xm_clampf(br_bl, 0, 255);
    const uint32_t radii = tr | (br << 8) | (tl << 16) | (bl << 24);

    _xvg_push_shape(xcl, shape_type, &fill, x, y, x + w, y + h, stroke, radii);
}

void xvg_draw_circle_with_gradient(XVGCommandList* xcl, float cx, float cy, float radius_px, float sw, XVGFill fill)
{
    const XVGShapeType shape_type = sw > 0 ? XVG_SHAPE_CIRCLE_STROKE : XVG_SHAPE_CIRCLE_FILL;
    _xvg_push_shape(xcl, shape_type, &fill, cx - radius_px, cy - radius_px, cx + radius_px, cy + radius_px, sw, 0);
}

void xvg_draw_triangle_with_gradient(
    XVGCommandList* xcl,
    float           x,
    float           y,
    float           w,
    float           h,
    float           rotate,
    float           stroke,
    XVGFill         fill)
{
    const XVGShapeType shape_type = stroke > 0 ? XVG_SHAPE_TRIANGLE_STROKE : XVG_SHAPE_TRIANGLE_FILL;
    const uint32_t     param      = _xvg_pack_turns(rotate, 0);
    _xvg_push_shape(xcl, shape_type, &fill, x, y, x + w, y + h, stroke, param);
}

void xvg_draw_triangle(
    XVGCommandList* xcl,
    float           x,
    float           y,
    float           w,
    float           h,
    float           rotate,
    float           stroke_px,
    uint32_t        col)
{
    xvg_draw_triangle_with_gradient(xcl, x, y, w, h, rotate, stroke_px, (XVGFill){.colour1 = col});
}

void xvg_draw_pie_with_gradient(
    XVGCommandList* xcl,
    float           cx,
    float           cy,
    float           radius_px,
    float           angle_start,
    float           angle_end,
    float           stroke_px,
    XVGFill         fill)
{
    const XVGShapeType shape_type = stroke_px > 0 ? XVG_SHAPE_PIE_STROKE : XVG_SHAPE_PIE_FILL;
    const float        range      = angle_end - angle_start;
    const float        rotate     = angle_end + angle_start;
    const uint32_t     param      = _xvg_pack_turns(rotate * 0.5f, range * 0.5f);
    _xvg_push_shape(
        xcl,
        shape_type,
        &fill,
        cx - radius_px,
        cy - radius_px,
        cx + radius_px,
        cy + radius_px,
        stroke_px,
        param);
}

void xvg_draw_arc_with_gradient(
    XVGCommandList* xcl,
    float           cx,
    float           cy,
    float           radius_px,
    float           start_turn,
    float           end_turn,
    float           stroke_px,
    bool            butt,
    XVGFill         fill)
{
    if (start_turn == end_turn)
        return;

    const XVGShapeType shape_type = butt ? XVG_SHAPE_ARC_BUTT_STROKE : XVG_SHAPE_ARC_ROUND_STROKE;

    const float turn_low  = xm_minf(start_turn, end_turn);
    const float turn_high = xm_maxf(start_turn, end_turn);
    float       range     = (turn_high - turn_low) * 0.5f;
    float       rotate    = turn_low + range;
    if (butt)
    {
        range  -= 0.25f;
        rotate += 0.5f;
    }
    const uint32_t param = _xvg_pack_turns(rotate, range);

    _xvg_push_shape(
        xcl,
        shape_type,
        &fill,
        cx - radius_px,
        cy - radius_px,
        cx + radius_px,
        cy + radius_px,
        stroke_px * 0.5f,
        param);
}

void xvg_draw_line_round_with_gradient(
    XVGCommandList* xcl,
    float           x0,
    float           y0,
    float           x1,
    float           y1,
    float           stroke,
    XVGFill         fill)
{
    const float xl = xm_minf(x0, x1) - stroke;
    const float xr = xm_maxf(x0, x1) + stroke;
    const float yt = xm_minf(y0, y1) - stroke;
    const float yb = xm_maxf(y0, y1) + stroke;

    // Which corners of the rect the line runs between, one byte each from the low byte up
    const uint32_t offsets =
        (x0 > x1 ? 0xffu : 0) | (y0 > y1 ? 0xffu << 8 : 0) | (x0 > x1 ? 0 : 0xffu << 16) | (y0 > y1 ? 0 : 0xffu << 24);

    bool line_is_descending = y0 > y1;
    if (x0 > x1)
        line_is_descending = !line_is_descending;

    fill.texture  = (sg_view){0};
    XVGItem* item = _xvg_push_shape(xcl, XVG_SHAPE_LINE_ROUND, &fill, xl, yt, xr, yb, stroke * 0.5f, offsets);
    item->aux     = line_is_descending ? 1 : 0;
}

void _xvg_draw_line_plot_ex(
    XVGCommandList* xcl,
    int             x,
    int             y,
    int             width,
    int             height,
    float           crop_br,
    float           stroke_width,
    XVGFill         fill,
    XVGShapeType    shape_type,
    XVGBufferRange  range)
{
    XVG_ASSERT(range.end_idx >= range.begin_idx);
    XVG_ASSERT(range.end_idx <= XVG_LINE_SEGMENTS_CAPACITY);

    // Same corner radius all round, logical px, packed as the rectangles' radii
    const uint32_t r     = (uint32_t)xm_clampf(crop_br, 0, 255);
    const uint32_t radii = r | (r << 8) | (r << 16) | (r << 24);

    // Never textured: aux holds the segment range, so there's nowhere to hash a texture
    fill.texture  = (sg_view){0};
    XVGItem* item = _xvg_push_shape(
        xcl,
        shape_type,
        &fill,
        x,
        y - stroke_width * 0.5f,
        x + width,
        y + height + stroke_width,
        stroke_width,
        radii);
    const uint32_t count = range.end_idx > range.begin_idx ? range.end_idx - range.begin_idx : 0;
    item->aux            = (uint32_t)range.begin_idx | (count << 16);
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
    XVGFill         fill,
    XVGShapeType    shape_type)
{
    // Resample to one value per device px, linearly. Past the last value it's held. At scale 1 it's a copy, at 2 the
    // same values as v1
    const unsigned first = xcl->frame.num_line_segments;
    XVGBufferRange range = {.begin_idx = first, .end_idx = first};

    const float scale     = xcl->xvg->backingScaleFactor;
    const int   N         = (int)(width * scale);
    const int   remaining = XVG_LINE_SEGMENTS_CAPACITY - (int)first;
    // Oh dear, you've run out of line segments! Raise XVG_LINE_SEGMENTS_CAPACITY
    const bool fits = N > 0 && N <= remaining;
    XVG_ASSERT(fits);
    if (!fits)
        return range;

    float*      dst       = xcl->line_segments + first;
    const float inv_scale = 1.0f / scale;
    for (int i = 0; i < N; i++)
    {
        const float pos = i * inv_scale;
        const int   j   = xm_mini((int)pos, width - 1);
        const int   k   = xm_mini(j + 1, width - 1);
        const float t   = pos - j;
        // Exact at t = 0.5, so scale 2 matches v1 bit for bit. t = 0 never reads the next value
        const float a = data[j];
        dst[i]        = t == 0 ? a : a * (1 - t) + data[k] * t;
    }
    xcl->frame.num_line_segments += N;
    range.end_idx                 = first + N;

    _xvg_draw_line_plot_ex(xcl, x, y, width, height, crop_br, stroke_width, fill, shape_type, range);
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
    XVGFill         fill)
{
    return _xvg_draw_line_plot_with_gradient_impl(xcl, x, y, w, h, data, br, sw, fill, XVG_SHAPE_LINE_PLOT);
}

XVGBufferRange
xvg_draw_line_plot(XVGCommandList* xcl, int x, int y, int w, int h, const float* data, float br, float sw, uint32_t col)
{
    XVGFill fill = {.colour1 = col};
    return _xvg_draw_line_plot_with_gradient_impl(xcl, x, y, w, h, data, br, sw, fill, XVG_SHAPE_LINE_PLOT);
}

XVGBufferRange xvg_draw_line_plot_background_with_gradient(
    XVGCommandList* xcl,
    int             x,
    int             y,
    int             w,
    int             h,
    const float*    data,
    float           crop_br,
    XVGFill         fill)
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
        fill,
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
    XVGFill fill = {.colour1 = colour};
    return _xvg_draw_line_plot_with_gradient_impl(
        xcl,
        x,
        y,
        w,
        h,
        data,
        crop_br,
        0,
        fill,
        XVG_SHAPE_LINE_PLOT_FILL_TOP);
}

bool _xvg_push_glyph(XVGCommandList* xcl, int pen_x, int pen_y, const XVGAtlasRect* rect, uint32_t colour)
{
    const uint32_t atlas_idx   = rect->header.atlas_idx;
    const bool     should_push = atlas_idx != 0;
    if (should_push)
    {
        XVG_ASSERT(atlas_idx <= XVG_ATLAS_SLOTS);
        const XVG* xvg = xcl->xvg;
        // Layouts are in xvg_text_scale px. These are device px unless the backing scale isn't whole (or text is
        // zoomed), when the glyph's texels stretch over the device px it covers, as in v1
        const float    s      = xvg->backingScaleFactor / (float)xvg_text_scale(xvg);
        const int      x      = pen_x + (int)rect->bearing_x;
        const int      y      = pen_y - (int)rect->bearing_y;
        const uint32_t is_lcd = xvg_is_text_lcd(xvg);
        const uint32_t view   = xvg->atlases[atlas_idx - 1].img_view.id;

        XVGItem* item        = _xvg_push_item(xcl);
        item->topleft[0]     = x * s;
        item->topleft[1]     = y * s;
        item->bottomright[0] = (x + rect->w) * s;
        item->bottomright[1] = (y + rect->h) * s;
        // Sharp rectangle | atlas slot | nearest sampler | text coverage | lcd
        item->kind   |= (uint32_t)XVG_SHAPE_RECTANGLE | (atlas_idx << 8) | (1u << 13) | (1u << 14) | (is_lcd << 15);
        item->tex_xy  = ((uint32_t)rect->x * XVG_ATLAS_CELL) | (((uint32_t)rect->y * XVG_ATLAS_CELL) << 16);
        // h is 8 bits, so bit 31 (premultiplied) stays 0
        item->tex_wh = (uint32_t)rect->w | ((uint32_t)rect->h << 16);
        // Atlases are generation 0: a glyph's pixels never change once rasterised. Clearing the atlases needs
        // xvg_invalidate
        const uint32_t id_hash = _xvg_fnv(XVG_FNV_SEED, view);
        item->aux              = _xvg_fnv(id_hash, 0);
        item->colour1          = colour;
    }
    return should_push;
}

// ███████╗██╗██╗     ██╗     ███████╗
// ██╔════╝██║██║     ██║     ██╔════╝
// █████╗  ██║██║     ██║     ███████╗
// ██╔══╝  ██║██║     ██║     ╚════██║
// ██║     ██║███████╗███████╗███████║
// ╚═╝     ╚═╝╚══════╝╚══════╝╚══════╝

XVGFill xvg_make_linear_gradient(
    uint32_t col_stop_1,
    uint32_t col_stop_2,
    float    x_stop_1,
    float    y_stop_1,
    float    x_stop_2,
    float    y_stop_2)
{
    return (XVGFill){
        .type       = XVG_COLOUR_LINEAR_GRADIENT,
        .colour1    = col_stop_1,
        .colour2    = col_stop_2,
        .gradient_a = {x_stop_1, y_stop_1},
        .gradient_b = {x_stop_2, y_stop_2},
    };
}

XVGFill xvg_make_radial_gradient(
    uint32_t col_stop_1,
    uint32_t col_stop_2,
    float    cx_stop_1,
    float    cy_stop_1,
    float    x_radius_stop_2,
    float    y_radius_stop_2)
{
    return (XVGFill){
        .type       = XVG_COLOUR_RADIAL_GRADIENT,
        .colour1    = col_stop_1,
        .colour2    = col_stop_2,
        .gradient_a = {cx_stop_1, cy_stop_1},
        .gradient_b = {x_radius_stop_2, y_radius_stop_2},
    };
}

XVGFill xvg_make_conic_gradient(uint32_t col_stop_1, uint32_t col_stop_2, float turn_stop_1, float turn_stop_2)
{
    float angle = 0.5f + turn_stop_1;
    float range = turn_stop_2 - turn_stop_1;
    return (XVGFill){
        .type       = XVG_COLOUR_CONIC_GRADIENT,
        .colour1    = col_stop_1,
        .colour2    = col_stop_2,
        .gradient_a = {angle, angle},
        .gradient_b = {range, range},
    };
}

XVGFill xvg_make_shadow(
    uint32_t col_stop_outer,
    uint32_t col_stop_inner,
    float    x_translate,
    float    y_translate,
    float    radius,
    float    spread,
    bool     is_inner_shadow)
{
    return (XVGFill){
        .type       = is_inner_shadow ? XVG_COLOUR_INNER_SHADOW : XVG_COLOUR_DROP_SHADOW,
        .colour1    = col_stop_outer,
        .colour2    = col_stop_inner,
        .gradient_a = {x_translate, y_translate},
        .gradient_b = {radius, spread},
    };
}

void xvg_fill_apply_image(XVGFill* fill, sg_view texture, sg_sampler sampler, int x, int y, int w, int h)
{
    XVG_ASSERT(texture.id);
    XVG_ASSERT(sampler.id);
    XVG_ASSERT(w > 0);
    XVG_ASSERT(h > 0);
    // Plain int16s, as XVGItem::tex_xy holds them
    fill->xy      = (uint32_t)(uint16_t)x | ((uint32_t)(uint16_t)y << 16);
    fill->wh      = (uint32_t)w | ((uint32_t)h << 16);
    fill->texture = texture;
    fill->sampler = sampler;
}

XVGFill xvg_make_image_fill(sg_view texture, sg_sampler sampler, int x, int y, int w, int h, uint32_t sat)
{
    XVGFill fill = {.colour1 = sat};
    xvg_fill_apply_image(&fill, texture, sampler, x, y, w, h);
    return fill;
}

//  ██████╗ ██████╗ ███╗   ██╗████████╗███████╗██╗  ██╗████████╗
// ██╔════╝██╔═══██╗████╗  ██║╚══██╔══╝██╔════╝╚██╗██╔╝╚══██╔══╝
// ██║     ██║   ██║██╔██╗ ██║   ██║   █████╗   ╚███╔╝    ██║
// ██║     ██║   ██║██║╚██╗██║   ██║   ██╔══╝   ██╔██╗    ██║
// ╚██████╗╚██████╔╝██║ ╚████║   ██║   ███████╗██╔╝ ██╗   ██║
//  ╚═════╝ ╚═════╝ ╚═╝  ╚═══╝   ╚═╝   ╚══════╝╚═╝  ╚═╝   ╚═╝

// CPU pixels only, so it's safe outside a frame. xvg_end_frame makes the image when it next runs
XVGAtlas _xvg_create_new_atlas(XVG* xvg)
{
    const int    channels = xvg_atlas_channels(xvg);
    const size_t img_size = (size_t)XVG_ATLAS_HEIGHT * XVG_ATLAS_WIDTH * channels;

    XVGAtlas atlas = {.channels = channels};
    atlas.img_data = XVG_MALLOC(img_size);
    memset(atlas.img_data, 0, img_size);

    return atlas;
}

void xvg_init(XVG* xvg, XVGTextRasterType _text_raster_type)
{
    xvg->_text_raster_type = _text_raster_type;

    xvg->arena       = linked_arena_create(0); // 0.5mb
    xvg->frame_arena = linked_arena_create(0);

    xvg->backingScaleFactor = 1;

    // Vertical hinting. Default: off
    // Been testing it and it. Doesn't look great.
    // FreeType has a sophistaced one, but arguably warps the text in ways the original font author may not agree with
    // and ruins the style.
#ifndef XVG_V_HINTING
#define XVG_V_HINTING 0
#endif
    xvg->v_hinting      = XVG_V_HINTING;
    xvg->subpixel_steps = 4;
#ifdef __APPLE__
    xvg->text_gamma_light = 2.7f;
    xvg->text_gamma_dark  = 0.6f;
#else
    xvg->text_gamma_light = 1.7f;
    xvg->text_gamma_dark  = 1.7f;
#endif
    xvg->text_zoom = 1;

    // Text
    xarr_setcap(xvg->atlas_rects, 256);
    xarr_setlen(xvg->atlas_rects, 0);
    xvg->atlases[0] = _xvg_create_new_atlas(xvg);

    stbrp_init_target(
        &xvg->current_atlas.rectpack_ctx,
        XVG_ATLAS_CELLS,
        XVG_ATLAS_CELLS,
        xvg->current_atlas.nodes,
        XVG_ARRLEN(xvg->current_atlas.nodes));

    xvg->smp_linear = sg_make_sampler(&(sg_sampler_desc){
        .min_filter    = SG_FILTER_LINEAR,
        .mag_filter    = SG_FILTER_LINEAR,
        .mipmap_filter = SG_FILTER_LINEAR,
        .wrap_u        = SG_WRAP_CLAMP_TO_EDGE,
        .wrap_v        = SG_WRAP_CLAMP_TO_EDGE,
    });

    xvg->smp_nearest_neighbour = sg_make_sampler(&(sg_sampler_desc){
        .min_filter    = SG_FILTER_NEAREST,
        .mag_filter    = SG_FILTER_NEAREST,
        .mipmap_filter = SG_FILTER_NEAREST,
        .wrap_u        = SG_WRAP_CLAMP_TO_EDGE,
        .wrap_v        = SG_WRAP_CLAMP_TO_EDGE,
    });

    // fallback_img
    static const uint32_t pixel_white = 0xffffffff;

    xvg->fallback_img      = sg_make_image(&(sg_image_desc){
             .width        = 1,
             .height       = 1,
             .pixel_format = SG_PIXELFORMAT_RGBA8,
             .data         = {
                         .ptr  = &pixel_white,
                         .size = sizeof(pixel_white),
        }});
    xvg->fallback_img_view = sg_make_view(&(sg_view_desc){.texture.image = xvg->fallback_img});
}

void xvg_set_text_raster_type(XVG* xvg, XVGTextRasterType _text_raster_type)
{
    const int prev_channels = xvg_atlas_channels(xvg);
    xvg->_text_raster_type  = _text_raster_type;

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
                // Invalid handles (an atlas xvg_end_frame hasn't made the image of yet) are ignored by sokol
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

void xvg_deinit(XVG* xvg)
{
    xarr_free(xvg->atlas_rects);

    for (int i = 0; i < XVG_ARRLEN(xvg->fonts); i++)
    {
        XVGFontSlot* sl = &xvg->fonts[i];
        if (sl->data && sl->owned)
        {
            XFILES_FREE(sl->data);
        }
    }
    for (int i = 0; i < XVG_ARRLEN(xvg->atlases); i++)
    {
        XVGAtlas* atlas = &xvg->atlases[i];
        if (atlas->img_data)
        {
            XVG_FREE(atlas->img_data);
        }
    }

    linked_arena_destroy(xvg->frame_arena);
    linked_arena_destroy(xvg->arena);
}

void xvg_begin_frame(XVG* xvg)
{
    // Oh no, you forgot to call xvg_end_frame()
    // Or perhaps you called a function that caused you to continue processing in your or the OS's event loop
    XVG_ASSERT(xvg->arena_top == NULL);
    xvg->arena_top = linked_arena_get_top(xvg->arena);
    linked_arena_clear(xvg->frame_arena);
    xvg->current_font_idx = 0;
}

void xvg_clear_atlases(XVG* xvg)
{
    xarr_setlen(xvg->atlas_rects, 0);

    // Atlases keep their GPU images and CPU buffers and are refilled in order. Zeroed so stale glyphs don't
    // linger in GPU captures; dirty so the GPU copy is zeroed too
    for (int i = 0; i < XVG_ARRLEN(xvg->atlases); i++)
    {
        XVGAtlas* atlas = &xvg->atlases[i];
        if (atlas->img_data)
        {
            memset(atlas->img_data, 0, (size_t)XVG_ATLAS_HEIGHT * XVG_ATLAS_WIDTH * atlas->channels);
            atlas->dirty_y0 = 0;
            atlas->dirty_y1 = XVG_ATLAS_HEIGHT;
            atlas->full     = false;
        }
    }

    xvg->current_atlas.idx = 0;
    memset(&xvg->current_atlas.rectpack_ctx, 0, sizeof(xvg->current_atlas.rectpack_ctx));
    stbrp_init_target(
        &xvg->current_atlas.rectpack_ctx,
        XVG_ATLAS_CELLS,
        XVG_ATLAS_CELLS,
        xvg->current_atlas.nodes,
        XVG_ARRLEN(xvg->current_atlas.nodes));
}

void xvg_end_frame(XVG* xvg)
{
    linked_arena_release(xvg->arena, xvg->arena_top);
    xvg->arena_top = NULL;

    for (int i = 0; i < XVG_ARRLEN(xvg->atlases); i++)
    {
        XVGAtlas* atlas = &xvg->atlases[i];

        // GPU side of an atlas made since the last frame
        if (atlas->img_data != NULL && atlas->img_view.id == 0)
        {
            const size_t   img_size = (size_t)XVG_ATLAS_HEIGHT * XVG_ATLAS_WIDTH * atlas->channels;
            const sg_image img      = sg_make_image(&(sg_image_desc){
                     .width          = XVG_ATLAS_WIDTH,
                     .height         = XVG_ATLAS_HEIGHT,
                     .pixel_format   = atlas->channels == 4 ? SG_PIXELFORMAT_RGBA8 : SG_PIXELFORMAT_R8,
                     .usage.copy_dst = true,
            });
            XVG_ASSERT(img.id);
            atlas->img_view = sg_make_view(&(sg_view_desc){.texture.image = img});
            atlas->staging  = sg_make_buffer(&(sg_buffer_desc){
                 .usage = {.staging_buffer = true, .write_transient = true, .copy_src = true},
                 .size  = img_size,
            });
            XVG_ASSERT(atlas->img_view.id);
            XVG_ASSERT(atlas->staging.id);
        }

        if (atlas->dirty_y1 > atlas->dirty_y0)
        {
            // Images can't be written to from the CPU persistently, only copied into from a staging buffer.
            // Must happen outside a pass. Only the rows written since the last upload: rows are contiguous in
            // img_data, so they go to the start of the staging buffer and from there to the same rows of the image
            const size_t row_stride = (size_t)XVG_ATLAS_WIDTH * atlas->channels;
            const int    y0         = atlas->dirty_y0;
            const int    num_rows   = atlas->dirty_y1 - y0;
            sg_view_desc desc       = sg_query_view_desc(atlas->img_view);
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
            atlas->dirty_y0 = 0;
            atlas->dirty_y1 = 0;
        }
    }
}

// ███████╗ ██████╗ ███╗   ██╗████████╗███████╗
// ██╔════╝██╔═══██╗████╗  ██║╚══██╔══╝██╔════╝
// █████╗  ██║   ██║██╔██╗ ██║   ██║   ███████╗
// ██╔══╝  ██║   ██║██║╚██╗██║   ██║   ╚════██║
// ██║     ╚██████╔╝██║ ╚████║   ██║   ███████║
// ╚═╝      ╚═════╝ ╚═╝  ╚═══╝   ╚═╝   ╚══════╝

XVGFontSlot* _xvg_get_current_font_slot(XVG* xvg) { return &xvg->fonts[xvg->current_font_idx]; }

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

XVGFont _xvg_add_font_from_memory_impl(XVG* xvg, const void* data, size_t datalen, bool owned)
{
    for (int i = 0; i < XVG_ARRLEN(xvg->fonts); i++)
    {
        XVGFontSlot* sl = xvg->fonts + i;
        if (sl->data == NULL)
        {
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

//  █████╗ ████████╗██╗      █████╗ ███████╗███████╗███████╗
// ██╔══██╗╚══██╔══╝██║     ██╔══██╗██╔════╝██╔════╝██╔════╝
// ███████║   ██║   ██║     ███████║███████╗█████╗  ███████╗
// ██╔══██║   ██║   ██║     ██╔══██║╚════██║██╔══╝  ╚════██║
// ██║  ██║   ██║   ███████╗██║  ██║███████║███████╗███████║
// ╚═╝  ╚═╝   ╚═╝   ╚══════╝╚═╝  ╚═╝╚══════╝╚══════╝╚══════╝

enum
{
    XVG_ICON_FONT_IDX_TAG = (1 << 5) - 1, // max value representable in XVGAtlasRectHeader::font_idx (5 bits)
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

XVGAtlas* _xvg_get_current_font_atlas(XVG* xvg)
{
    XVG_ASSERT(xvg->current_atlas.idx < XVG_ARRLEN(xvg->atlases));
    return xvg->atlases + xvg->current_atlas.idx;
}

int _xvg_try_pack(XVG* xvg, stbrp_rect* rect)
{
    XVGAtlas* atlas = _xvg_get_current_font_atlas(xvg);

    int num_packed = stbrp_pack_rects(&xvg->current_atlas.rectpack_ctx, rect, 1);

    bool failed_to_pack = num_packed == 0;
    if (failed_to_pack)
    {
        atlas->full = true;

        bool can_create_new_atlas = (xvg->current_atlas.idx + 1) < XVG_ARRLEN(xvg->atlases);
        if (can_create_new_atlas) // atlas is full
        {
            // Move to the next atlas. After xvg_clear_atlases() it may already exist (emptied), so reuse it
            xvg->current_atlas.idx++;
            atlas = xvg->atlases + xvg->current_atlas.idx;
            if (atlas->img_data == NULL)
                *atlas = _xvg_create_new_atlas(xvg);

            // Clear rectpack
            memset(&xvg->current_atlas.rectpack_ctx, 0, sizeof(xvg->current_atlas.rectpack_ctx));
            stbrp_init_target(
                &xvg->current_atlas.rectpack_ctx,
                XVG_ATLAS_CELLS,
                XVG_ATLAS_CELLS,
                xvg->current_atlas.nodes,
                XVG_ARRLEN(xvg->current_atlas.nodes));

            rect->was_packed = 0;
            num_packed       = stbrp_pack_rects(&xvg->current_atlas.rectpack_ctx, rect, 1);
            XVG_ASSERT(num_packed == 1);
        }
    }
    return num_packed;
}

void _xvg_get_atlas_write_ptr(XVG* xvg, const XVGAtlasRect* in_rect, unsigned char** out_pixels, unsigned* out_stride)
{
    int idx = in_rect->header.atlas_idx;
    idx     = xm_clampi(idx, 1, XVG_ARRLEN(xvg->atlases));

    const int      channels = xvg_atlas_channels(xvg);
    const unsigned stride   = XVG_ATLAS_WIDTH * channels;
    XVGAtlas*      atlas    = xvg->atlases + idx - 1;
    unsigned char* dst =
        atlas->img_data + in_rect->y * XVG_ATLAS_CELL * stride + in_rect->x * XVG_ATLAS_CELL * channels;
    // Fires when XVG::_text_raster_type was written directly instead of through xvg_set_text_raster_type(), so the
    // atlas is the other format and these writes would overrun it. Checked on the CPU: this runs during text layout,
    // which may be outside a frame, where sokol isn't current
    XVG_ASSERT(atlas->channels == channels);
    if (out_pixels != NULL)
        *out_pixels = dst;
    if (out_stride != NULL)
        *out_stride = stride;
}

// Get cached rect. Rasters the rect to an atlas if not already cached
// 'subpixel': horizontal phase, see XVGAtlasRectHeader
XVGAtlasRect _xvg_get_atlas_rect(
    XVG*     xvg,
    int      codepoint,
    uint32_t glyph_index,
    unsigned font_size,
    unsigned font_weight,
    unsigned subpixel)
{
    const int num_rects = xarr_len(xvg->atlas_rects);
    XVG_ASSERT(font_size < (1 << 10));
    XVG_ASSERT(subpixel < 4);

    XVGAtlasRectHeader header_a = {
        .codepoint   = codepoint,
        .font_size   = font_size,
        .subpixel    = subpixel,
        .font_weight = font_weight,
        .font_idx    = xvg->current_font_idx,
    };

    for (int j = 0; j < num_rects; j++)
    {
        XVGAtlasRectHeader header_b = xvg->atlas_rects[j].header;
        header_b.atlas_idx          = 0;
        if (header_a.data == header_b.data)
        {
            XVGAtlasRect* rect = xvg->atlas_rects + j;
            XVG_ASSERT(rect->x * XVG_ATLAS_CELL + rect->w < XVG_ATLAS_WIDTH);
            XVG_ASSERT(rect->y * XVG_ATLAS_CELL + rect->h < XVG_ATLAS_HEIGHT);
            return *rect;
        }
    }

    // Test benches: log the key and lay out with xfont's advance, without pixels (XVG::record_glyph_misses)
    if (xvg->record_glyph_misses)
    {
        bool logged = false;
        for (int j = 0; j < xvg->num_glyph_misses && !logged; j++)
            logged = xvg->glyph_misses[j].data == header_a.data;
        if (!logged && xvg->num_glyph_misses < XVG_ARRLEN(xvg->glyph_misses))
            xvg->glyph_misses[xvg->num_glyph_misses++] = header_a;

        XVGAtlasRect       miss    = {0};
        const XVGFontSlot* sl      = _xvg_get_current_font_slot(xvg);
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

    // Not cached: rasterise into the current atlas. The glyph is moved right by subpixel / XVG::subpixel_steps px
    int did_raster = 0;
    {
        XVGAtlas*    atlas = _xvg_get_current_font_atlas(xvg);
        XVGFontSlot* sl    = _xvg_get_current_font_slot(xvg);
        if (sl->xfont.units_per_em != 0 && !atlas->full)
        {
            const float x_offset = subpixel ? (float)subpixel / xvg->subpixel_steps : 0;
            const bool  is_lcd   = xvg_is_text_lcd(xvg);
            const bool  is_bgr   = xvg->_text_raster_type == XVG_TEXT_RASTER_BGR;

            {
                // Outline and raster working memory are scratch, released at the end of this scope. A 127 px LCD
                // glyph needs ~4 MB
                void* const frame_top = linked_arena_get_top(xvg->frame_arena);

                const XFontRasterMode mode  = !is_lcd  ? XFONT_RASTER_GREY
                                              : is_bgr ? XFONT_RASTER_LCD_BGR
                                                       : XFONT_RASTER_LCD;
                const float           scale = (float)font_size / sl->xfont.units_per_em;

                const size_t outline_mem_len = xfont_outline_mem_size(&sl->xfont);
                void*        outline_mem     = linked_arena_alloc(xvg->frame_arena, outline_mem_len);
                XFontStatus  status          = XFONT_OK;

                if (xvg->v_hinting && sl->xfont_hints_weight != sl->weight)
                {
                    status =
                        xfont_hints_init(&sl->xfont, &sl->xfont_inst, outline_mem, outline_mem_len, &sl->xfont_hints);
                    XVG_ASSERT(status >= 0);
                    sl->xfont_hints_weight = sl->weight;
                }

                XFontGlyphOutline outline = {0};
                status                    = xfont_outline(
                    &sl->xfont,
                    &sl->xfont_inst,
                    (uint16_t)glyph_index,
                    outline_mem,
                    outline_mem_len,
                    &outline);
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
                    did_raster      = _xvg_try_pack(xvg, &rect);
                    if (did_raster)
                    {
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
                        void* raster_working_memory = linked_arena_alloc(xvg->frame_arena, raster_working_memory_len);
                        status                      = xfont_raster(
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
        }
    }
    if (did_raster)
    {
        XVG_ASSERT(num_rects + 1 == xarr_len(xvg->atlas_rects));
        XVGAtlasRect* rect = xvg->atlas_rects + num_rects;
        XVG_ASSERT(rect->x * XVG_ATLAS_CELL + rect->w < XVG_ATLAS_WIDTH);
        return *rect;
    }

    // atlas_idx 0: never drawn
    XVGAtlasRect stub = {0};
    return stub;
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

XVGAtlasRect xvg_get_icon_rect(XVG* xvg, unsigned icon_id, unsigned pixel_size, bool* needs_raster)
{
    *needs_raster = false;

    XVGAtlasRectHeader header_a = {
        .codepoint = icon_id,
        .font_size = pixel_size,
        .font_idx  = XVG_ICON_FONT_IDX_TAG,
    };

    const int num_rects = xarr_len(xvg->atlas_rects);
    for (int j = 0; j < num_rects; j++)
    {
        XVGAtlasRectHeader header_b = xvg->atlas_rects[j].header;
        header_b.atlas_idx          = 0;
        if (header_a.data == header_b.data)
            return xvg->atlas_rects[j];
    }

    *needs_raster = true;

    // Reserve a rect for the caller to rasterise into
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

// ████████╗███████╗██╗  ██╗████████╗
// ╚══██╔══╝██╔════╝╚██╗██╔╝╚══██╔══╝
//    ██║   █████╗   ╚███╔╝    ██║
//    ██║   ██╔══╝   ██╔██╗    ██║
//    ██║   ███████╗██╔╝ ██╗   ██║
//    ╚═╝   ╚══════╝╚═╝  ╚═╝   ╚═╝

XVGTextLayoutRow* _xvg_begin_row(LinkedArena* arena, XVGTextLayout* layout, int cursor_x_px, int cursor_y_px)
{
    XVG_ASSERT(layout->num_rows <= layout->cap_rows);
    XVGTextLayoutRow* rows = xvg_layout_get_rows(layout);
    if (layout->num_rows >= layout->cap_rows)
    {
        // realloc
        layout->cap_rows            *= 2;
        XVGTextLayoutRow* next_rows  = linked_arena_alloc(arena, sizeof(*next_rows) * layout->cap_rows);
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
    XVG*         xvg,
    LinkedArena* arena,
    const char*  text_start,
    const char*  text_end,
    unsigned     font_size,
    float        start_x,
    float        break_width,
    float        line_height_scale,
    bool         should_clip_ellipsis)
{
    static const XVGTextLayout stub = {0};
    XVGFontSlot*               sl   = _xvg_get_current_font_slot(xvg);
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
    const int      backingScaleFactor = xvg_text_scale(xvg);
    const unsigned font_weight        = sl->weight;

    // Subpixel positioning (XVG::subpixel_steps): each glyph's pen rounds to the nearest 1/steps px, and the glyph is
    // rasterised at that phase
    int steps = xvg->subpixel_steps;
    steps     = steps < 1 ? 1 : steps > 4 ? 4 : steps;

    font_size   *= backingScaleFactor;
    start_x     *= backingScaleFactor;
    break_width *= backingScaleFactor;

    XVGTextLayout* layout = linked_arena_alloc_clear(arena, sizeof(*layout));
    layout->cap_glyphs    = text_len * 2;

    layout->cap_rows = text_len >> 4;
    if (layout->cap_rows < 8)
        layout->cap_rows = 8;
    if (layout->cap_glyphs < 32)
        layout->cap_glyphs = 32;
    XVGTextLayoutRow* rows   = linked_arena_alloc_clear(arena, sizeof(*rows) * layout->cap_rows);
    XVGGlyphLayout*   glyphs = linked_arena_alloc(arena, sizeof(*glyphs) * layout->cap_glyphs);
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
    int     line_xmax = 0;
    int     line_ymax = 0, line_ymin = 0;
    int     layout_xmax = 0;

    rows             = _xvg_begin_row(arena, layout, CursorX >> 6, CursorY >> 6);
    const char* iter = text_start;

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

        iter = utf8codepoint(iter, &cp.i32);

        switch (cp.i32)
        {
        case 10: // LF, \n
        {
            layout_xmax = xm_maxi(layout_xmax, line_xmax);

            _xvg_end_row(layout, line_ymin, line_ymax, line_xmax);

            line_xmax = 0;
            line_ymin = 0;
            line_ymax = 0;

            num_glyphs_at_last_space = -1;
            CursorX_at_last_space    = -1;
            line_max_at_last_space   = 0;

            CursorX  = 0;
            CursorY += line_height;

            rows = _xvg_begin_row(arena, layout, CursorX >> 6, CursorY >> 6);
            break;
        }
        default:
        {
            unsigned glyph_idx = 0;
            {
                // One at a time until there's shaping to batch for
                uint32_t    cp32    = (uint32_t)cp.i32;
                uint16_t    glyph16 = 0;
                XFontResult res     = xfont_codepoints_to_glyphs(&sl->xfont, &cp32, 1, &glyph16, 1);
                XVG_ASSERT(res.status >= 0);
                glyph_idx = glyph16;
            }

            // Kerning (between the previous glyph and glyph_idx) would go here, into the cursor: before the space
            // bookkeeping below so word wrapping sees it, and before the glyph is fetched, as its subpixel phase
            // depends on the kerned position. xfont kerning isn't wired in yet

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
                .rect = _xvg_get_atlas_rect(xvg, cp.i32, glyph_idx, font_size, font_weight, phase),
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
            // Missing glyphs that overlap existing glyphs (eg. diacritical marks (¨,`,´)) can have no advance

            CursorX += glyph.rect.advance_x;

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
                XVGAtlasRect  dot_rect = _xvg_get_atlas_rect(xvg, '.', dot_glyph_idx, font_size, font_weight, 0);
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
                        dot.rect =
                            _xvg_get_atlas_rect(xvg, '.', dot_glyph_idx, font_size, font_weight, (unsigned)(q % steps));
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
                rows = _xvg_begin_row(arena, layout, 0, CursorY >> 6);

                XVGTextLayoutRow* prev_row    = &rows[layout->num_rows - 2];
                XVGTextLayoutRow* current_row = &rows[layout->num_rows - 1];

                line_xmax = 0;
                line_ymin = 0;
                line_ymax = 0;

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
    // A string like "\n" gives an empty row layout, with no glyphs to render
    if (layout->num_glyphs)
    {
        XVG_ASSERT(rows[0].begin_idx <= rows[0].end_idx);
    }

    return layout;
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

    // The ymin/ymax of the whole run fit the text tightly to where it was asked for. Freetype's ascender/descender
    // metrics would always leave a little padding
    int baseline_delta_y = 0;
    if (alignment & XVG_ALIGN_CENTRE_Y)
        baseline_delta_y = (layout->ascender - (layout->total_height / 2));
    else if (alignment & XVG_ALIGN_TOP)
        baseline_delta_y = layout->ascender;
    else if (alignment & XVG_ALIGN_BOTTOM)
        baseline_delta_y = (layout->ascender - layout->total_height);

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

            _xvg_push_glyph(xcl, row_x_left + gpos->x, text_y + gpos->y, &gpos->rect, colour);
        }

        // Rows can end up empty (eg. a row whose only content was a leading space dropped after a wrap): no
        // decoration for those
        if (dec && row->end_idx > row->begin_idx)
        {
            float font_size = glyphs->rect.header.font_size;

            int y_baseline = y * backingScaleFactor + row->cursor_y_px + baseline_delta_y;
            // "looks good to me". Similar to chrome. Better than using the descender at some font sizes
            int underline_delta    = (int)(font_size * 0.2);
            int strikethough_delta = (abs(layout->ascender) >> 2);
            int thicc              = (float)xm_maxf(1, font_size * 0.1f / backingScaleFactor);

            // 'row->xmin' is the leading offset baked into this row's glyphs (a run continuing mid-line via
            // 'start_x'), so the decoration starts where the text does
            int x_dec           = (row_x_left + row->xmin) / backingScaleFactor;
            int w_dec           = (row->xmax - row->xmin) / backingScaleFactor;
            int y_underline     = (y_baseline + underline_delta) / backingScaleFactor;
            int y_strikethrough = (y_baseline - strikethough_delta) / backingScaleFactor;

            bool should_draw_underline     = !!(dec & XVG_DECORATION_UNDERLINE);
            bool should_draw_strikethorugh = !!(dec & XVG_DECORATION_STRIKETHROUGH);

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

    const XVGTextLayout* layout = xvg_create_text_layout(
        xcl->xvg,
        xcl->arena,
        text_start,
        text_end,
        font_size,
        0,
        break_width,
        line_height,
        false);
    xvg_draw_text_layout(xcl, layout, x, y, alignment, decoration, colour);
    xvg_release_text_layout(xcl->arena, layout);

    LINKED_ARENA_LEAK_DETECT_END(xcl->arena);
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

#endif // XVG_IMPL

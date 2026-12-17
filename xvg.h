#ifndef XVG_H
#define XVG_H

// NOTE: depends on sokol_gfx (commit) 96691ad0505d0e136552d0a11e239ae5a78d9fbd
#include "sokol_gfx.h"
#include "xvg_shaders.glsl.h"
#include <linked_arena.h>
#include <stb_rect_pack.h>
#include <string.h>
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

    // Set by xvg_invalidate(). The next frame must draw in full, whatever its hash. Cleared by
    // xvg_invalidate_done() once a frame's GPU work has run
    bool invalidate_pending;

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
    // Offscreen pass reuse, see xvg_command_end_pass(). Indexed by the slot of the colour attachment view: the hash of
    // the last pass recorded on that target. 0 when that pass can't be skipped, so the next one on the target runs
    uint32_t pass_hashes[XVG_TEXTURE_GENERATIONS_CAPACITY];

    // Runtime flag for the compute painter. Off: every frame is drawn on the raster pipelines, as before
    bool paint_enabled;

    sg_pipeline pip_shapes;
    sg_pipeline pip_text_grey; // R8 atlases, normal alpha blending
    sg_pipeline pip_text_lcd;  // RGBA8 atlases, dual-source blending. id 0 when the backend doesn't support it

    // GPU binning, see xvg_command_list_bin_paint(). id 0 when the backend has no compute
    sg_pipeline pip_bin_clear;
    sg_pipeline pip_bin_items;
    sg_pipeline pip_bin_tiles;
    sg_pipeline pip_bin_mark;
    sg_pipeline pip_bin_args;
    // Writes the gate buffer's final gate word and gated args, see xvg_command_list_gate_args()
    sg_pipeline pip_gate_args;
    // Compute painter, see xvg_command_list_end_frame(). id 0 when the backend has no compute
    sg_pipeline pip_paint;
    // Debug overlay of the painter, see xvg_command_paint_overlay()
    sg_pipeline pip_paint_overlay;
    // Clears an effect's region of the effects texture. Made with the first effects texture, in its pixel format
    sg_pipeline pip_effect_clear;
} XVG;

// Commands
typedef struct XVGCommandBeginPass
{
    int   pass_idx;
    float width, height;
    // Set by xvg_command_end_pass(): the pass's hash is unchanged, so replay skips it up to its end pass
    bool skip;
} XVGCommandBeginPass;

typedef struct XVGCommandEndPass
{
    // Scene segments: the painter paints the scene from the items before this, so passes after it (blur captures,
    // the composite) see the scene as it is here. Set by xvg_command_list_build_paint()
    uint32_t paint_cutoff;
} XVGCommandEndPass;

typedef struct XVGCommandSetScissor
{
    int x, y, w, h;
} XVGCommandSetScissor;

typedef struct XVGCommandDraw
{
    int        shape_buffer_start;
    int        shape_buffer_end;
    sg_view    shape_texture[4];
    sg_sampler shape_sampler;

    int text_buffer_start;
    int text_buffer_end;
} XVGCommandDraw;

// Compute painter. Layouts are std430 and shared with the painter block of xvg_shaders.glsl
enum
{
    XVG_PAINT_SHAPE  = 0,
    XVG_PAINT_GLYPH  = 1,
    XVG_PAINT_EFFECT = 2,
};
#define XVG_PAINT_FLAG_NEAREST (1u << 8) // in kind_flags; otherwise the linear sampler

// One per run of items: a draw's shapes, a draw's glyphs, or an effect. Written by the CPU
typedef struct XVGPaintDraw
{
    uint32_t item_start;    // index of this run's first item
    uint32_t item_count;    //
    uint32_t kind_flags;    // kind in bits 0-7, XVG_PAINT_FLAG_NEAREST
    uint32_t first_index;   // first index into shapes[] or text[]; 0 for effects
    uint32_t clip_idx;      // into clips[]
    uint32_t tex_map;       // shapes: byte (tex_idx - 1) is the texture table entry. Effects: byte 0
    uint32_t _pad[2];       //
    float    scale[2];      // device px per shape logical px, or per glyph px
    int32_t  effect_src[2]; // effects: top-left of the region in the effects texture, device px
    int32_t  effect_dst[4]; // effects: x0, y0, x1, y1 on the target, device px, half-open
} XVGPaintDraw;
_Static_assert(sizeof(XVGPaintDraw) == 64, "Must match the std430 layout in xvg_shaders.glsl");

typedef struct XVGPaintTexture
{
    int32_t  width;      // texels; 1 for entry 0
    int32_t  height;     //
    uint32_t view_id;    // sg_view id
    uint32_t generation; // xvg_texture_generation()
} XVGPaintTexture;
_Static_assert(sizeof(XVGPaintTexture) == 16, "Must match the std430 layout in xvg_shaders.glsl");
// Texture table: 0 no texture, 1-14 the frame's other textures in first-use order, 15-22 glyph atlases 1-8
#define XVG_PAINT_TEXTURES_LEN     23
#define XVG_PAINT_TEXTURES_OTHER   14
#define XVG_PAINT_TEXTURES_ATLAS_0 14 // entry of atlas_idx a is XVG_PAINT_TEXTURES_ATLAS_0 + a
#define XVG_PAINT_VIEW_OF_ENTRY    8  // painter view slot of texture table entry e is 8 + e
#define XVG_PAINT_SMP_LINEAR       0
#define XVG_PAINT_SMP_NEAREST      1

// Written by the GPU item pass
typedef struct XVGPaintItem
{
    uint32_t kind_flags; // copied from its draw record
    uint32_t index;      // into shapes[] or text[]; 0 for effects
    uint32_t draw_idx;   // into draws[]
    uint32_t clip_idx;   // copied from its draw record
    int32_t  bounds[4];  // x0, y0, x1, y1 device px, half-open, already ∩ clip and target. Empty: never binned
} XVGPaintItem;
_Static_assert(sizeof(XVGPaintItem) == 32, "Must match the std430 layout in xvg_shaders.glsl");

// A tracked custom draw in a scene segment, rendered into its own region of the effects texture before the painter
typedef struct XVGPaintEffect
{
    int      cmd_idx;     // its XVG_CMD_CUSTOM in xcl->commands
    uint32_t inputs_hash; // copied from the command
    int32_t  src[2];      // top-left of its region in the effects texture, device px
    int32_t  dst[4];      // x0, y0, x1, y1 on the target, device px, half-open: bounds ∩ clip ∩ target
    bool     render;      // false: hash and region match last frame's, so the texture still holds it
} XVGPaintEffect;

typedef void (*XVGCustomFunc)(void* uptr);

typedef struct XVGCommandCustom
{
    void*         uptr;
    XVGCustomFunc func;
    // Set by xvg_command_custom_draw(). A plain xvg_command_custom() isn't tracked: it redraws everything
    bool     tracked;
    uint32_t inputs_hash; // Changes whenever anything func reads changes
    xvec4f   bounds;      // Logical pixels of the pass; everything func draws
} XVGCommandCustom;

typedef struct XVGCommandCustomPass
{
    uint32_t      inputs_hash; // Changes whenever anything func reads changes
    void*         uptr;
    XVGCustomFunc func;
    bool          gated; // xvg_command_custom_pass_gated(): the scene paint before it dispatches from the gated args
} XVGCommandCustomPass;

typedef enum XVGCommandType
{
    XVG_CMD_NONE,
    XVG_CMD_BEGIN_PASS,
    XVG_CMD_END_PASS,
    XVG_CMD_SET_SCISSOR,
    XVG_CMD_DRAW,
    XVG_CMD_CUSTOM,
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
        XVGCommandEndPass     endPass;
        XVGCommandDraw        draw;
        XVGCommandSetScissor  scissor;
        XVGCommandCustom      custom;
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

#define XVG_PAINT_DIRTY_RECTS_CAPACITY 16 // The size of u_dirty_rects in xvg_shaders.glsl
#define XVG_GATE_CAPACITY 16              // Gated passes per frame. The size of u_watch_rects in xvg_shaders.glsl
#define XVG_GATE_RECTS_CAPACITY 16        // The size of u_gate_rects in xvg_shaders.glsl
#define XVG_GATE_ARGS_CAPACITY 32         // The size of u_gate_args in xvg_shaders.glsl
    struct
    {
        int first_command_idx;
        int last_command_idx;

        XVGCommandDraw draw;

        int pass_begin_idx; // XVG_CMD_BEGIN_PASS of the pass being recorded. 0 outside a pass

        unsigned num_commands;
        unsigned num_passes;
        unsigned num_shapes;
        unsigned num_line_segments;
        unsigned num_text;

        // Forced-dirty rects (plan §4 step 4) of xvg_command_list_force_dirty(), device px of the scene, half-open
        unsigned num_dirty_rects;
        int32_t  dirty_rects[XVG_PAINT_DIRTY_RECTS_CAPACITY][4];

        // The gate (plan §7). One inputs_hash and watch rect per gated pass, in record order, device px, half-open
        unsigned num_gated;
        uint32_t gated_hashes[XVG_GATE_CAPACITY];
        int32_t  watch_rects[XVG_GATE_CAPACITY][4];
        // xvg_command_list_gate_force_dirty()
        unsigned num_gate_rects;
        int32_t  gate_rects[XVG_GATE_RECTS_CAPACITY][4];
        // xvg_command_list_gate_args(): base x, y, z, unused
        unsigned num_gate_args;
        int32_t  gate_args[XVG_GATE_ARGS_CAPACITY][4];
        // xvg_command_list_gate_open(), or a gated pass whose hash or count differs from last frame's (end_frame)
        bool gate_open;
    } frame;

#ifndef XVG_COMMANDS_CAPACITY
#define XVG_COMMANDS_CAPACITY 128
#endif
#define XVG_PAINT_DRAWS_CAPACITY (2 * XVG_COMMANDS_CAPACITY)
#define XVG_PAINT_CLIPS_CAPACITY XVG_COMMANDS_CAPACITY
#ifndef XVG_PAINT_EFFECTS_CAPACITY
#define XVG_PAINT_EFFECTS_CAPACITY 32
#endif

    // Built by xvg_command_list_build_paint(). All scene segments of the frame as one scene
    struct
    {
        int32_t  target_size[2]; // device px of the scene target
        unsigned num_draws;
        unsigned num_clips;
        unsigned num_items;
        // The frame is drawn on the raster pipelines: the painter is off or unavailable, the paint wasn't built this
        // frame, or a custom command is in a scene segment
        bool raster_only;

        XVGPaintDraw draws[XVG_PAINT_DRAWS_CAPACITY];
        int32_t      clips[XVG_PAINT_CLIPS_CAPACITY][4]; // x0, y0, x1, y1 device px, half-open

        // Effects (plan §6): this frame's, and the ones the effects texture holds from the last painted frame
        unsigned       num_effects;
        unsigned       num_effects_prev;
        XVGPaintEffect effects[XVG_PAINT_EFFECTS_CAPACITY];
        XVGPaintEffect effects_prev[XVG_PAINT_EFFECTS_CAPACITY];
        // Scene's width and pixel format; regions are shelf packed with a one-tile transparent gutter. Regrown only
        sg_image effects_img;
        sg_view  effects_att, effects_tex;

        // Built only while xvg->paint_enabled. Uploaded as the painter's textures[] buffer
        XVGPaintTexture textures[XVG_PAINT_TEXTURES_LEN];
        // Texture views and samplers per the painter slot map. Storage buffers and the output image are not set here
        sg_bindings bindings;

        // GPU buffers of xvg_command_list_bin_paint(). Sized for the target and item count, regrown only
        sg_buffer draws_sbo, clips_sbo, items_sbo, coarse_sbo, tile_items_sbo, tile_counts_sbo;
        sg_view   draws_sbv, clips_sbv, items_sbv, coarse_sbv, tile_items_sbv, tile_counts_sbv;
        // textures[] for the painter, and XVG::texture_generations for the item hashes
        sg_buffer textures_sbo, generations_sbo;
        sg_view   textures_sbv, generations_sbv;
        // One uint32_t FNV-1a hash per item (plan §4 step 1), written by the item pass for the tile hashes
        sg_buffer item_hashes_sbo;
        sg_view   item_hashes_sbv;
        // Target size the tile hashes in tile_counts were binned at. {0, 0} after a raster frame: the hashes are stale,
        // so the next binning repaints every tile
        int32_t hashed_size[2];

        // Gate buffer, layout: see xvg_bin_common in xvg_shaders.glsl. Storage and indirect. Made with the list when
        // the backend has compute, else id 0. Written on the GPU every frame that has gated passes or gated args
        sg_buffer gate_sbo;
        sg_view   gate_sbv;
        // Last frame's gated passes' inputs_hash, compared at end_frame to open the gate
        unsigned num_gated_prev;
        uint32_t gated_hashes_prev[XVG_GATE_CAPACITY];

        // Debug overlay, see xvg_command_paint_overlay(). Set by its last call, read when the frame is replayed
        bool     overlay_flash;
        int32_t  overlay_counter[2];
        uint32_t overlay_frame; // Cycles the flash tint
    } paint;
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
// Returns whether the pass will run. An offscreen pass made only of custom draws (xvg_command_custom_draw(), plus
// scissors) that clears its target is skipped when its hash (target, pass action, size, scissors and each draw's
// inputs_hash) matches the last pass recorded on that target. Its target then keeps last frame's pixels, so only bump
// the target's texture generation when this returns true. Any other pass always runs. A target written outside xvg
// passes (eg. raw sokol calls in a custom pass) must never also be the target of a skippable pass
bool xvg_command_end_pass(XVGCommandList*, const char* label);
void xvg_command_set_scissor(XVGCommandList*, int x, int y, int w, int h, const char* label);
void xvg_command_batch_draw(XVGCommandList*, const char* label);
void xvg_command_custom(XVGCommandList*, void* uptr, XVGCustomFunc func, const char* label);
// Calls func at replay, inside the current pass, like xvg_command_custom(). inputs_hash must change whenever anything
// func reads changes. bounds are logical pixels of the pass and must cover everything func draws. Nothing clips to it
void xvg_command_custom_draw(
    XVGCommandList*,
    uint32_t      inputs_hash,
    xvec4f        bounds,
    void*         uptr,
    XVGCustomFunc func,
    const char*   label);
// Calls func once at replay, outside any pass. func may begin and end its own passes.
// inputs_hash must change whenever anything func reads changes
void xvg_command_custom_pass(
    XVGCommandList* xcl,
    uint32_t        inputs_hash,
    void*           uptr,
    XVGCustomFunc   func,
    const char*     label);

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
// Forces the next frame to draw in full. Call it on the first frame, resize, a backingScaleFactor change, recreation of
// a render target, device loss, and anything else whose effect on the window you don't trust
static void xvg_invalidate(XVG* xvg) { xvg->invalidate_pending = true; }
// Call once a frame's GPU work has run. A frame that skipped its GPU work leaves the invalidate pending
static void xvg_invalidate_done(XVG* xvg) { xvg->invalidate_pending = false; }
// Empties every glyph & icon atlas immediately, so text and icons are rasterised again as they're drawn.
// It's recommended to call this at the beginning of a frame eg. after display scaling
// Text layouts kept across frames (eg. xvg_copy_text_layout_with_arena) point at emptied atlas rects
// Might need a generation counter to auto-detect this problem. Or just write software so fast fast we're not tempted
// to cache anything?
void xvg_clear_atlases(XVG*);
void xvg_command_list_begin_frame(XVGCommandList* xcl);
void xvg_command_list_end_frame(XVGCommandList* xcl);
// Fills xcl->paint from the frame's commands. Scene segments are the passes whose colour attachment is scene.
// scene_storage is a storage image view of the same image, the painter's output (id 0: drawn raster).
// Call after recording and before xvg_command_list_end_frame(). While xvg->paint_enabled and the frame isn't
// raster_only, xvg_command_list_end_frame() paints the scene segments with the compute painter instead of replaying them
void xvg_command_list_build_paint(XVGCommandList* xcl, sg_view scene, sg_view scene_storage);
// GPU item pass, binning, tile hashes and compare (plan §4 steps 0-4) of the paint built by
// xvg_command_list_build_paint(). Uploads draws[] and clips[], grows the buffers, then runs its own compute pass: clear,
// item pass, fine binning and tile hash of every tile, dispatch args. Fills xcl->paint.items_sbv, tile_items_sbv and
// tile_counts_sbv for the painter, which is dispatched indirectly over the dirty tiles. Call outside any pass.
// tile_counts layout: see xvg_bin_common in xvg_shaders.glsl. Nothing is read back
void xvg_command_list_bin_paint(XVGCommandList* xcl);
// Marks a device px rect of the scene (x0, y0, x1, y1, half-open) dirty this frame whatever its tile hashes say. For
// passes that read the scene mid-frame, eg. a capture: outside dirty tiles the scene holds last frame's finished image
void xvg_command_list_force_dirty(XVGCommandList* xcl, const int32_t rect[4]);

// The gate (one per command list): decides on the GPU, with nothing read back, whether gated work runs this frame.
// It opens when a tile meeting a watch rect changed (tile hash differs from last frame's, or an invalidate), when a
// gated pass's inputs_hash or the number of gated passes differs from last frame's, or on
// xvg_command_list_gate_open(). Frames drawn raster always open it. While it's open the watch rects and the gate
// rects are forced dirty; while closed they aren't. Every item that samples something gated work writes must lie in
// a watch rect or gate rect, or it keeps stale pixels.
//
// Like xvg_command_custom_pass(), but for gated work, eg. a capture of the scene. func runs at replay every frame, so
// it should record only indirect dispatches from the gate buffer (xvg_command_list_gate_args()). The scene paint just
// before it dispatches from the gated capture-paint args, so it paints nothing while the gate is closed.
// watch_rect: device px of the scene, half-open, covering everything the pass reads from the scene
void xvg_command_custom_pass_gated(
    XVGCommandList* xcl,
    uint32_t        inputs_hash,
    const int32_t   watch_rect[4],
    void*           uptr,
    XVGCustomFunc   func,
    const char*     label);
// Opens the gate this frame, eg. for gated work whose inputs the CPU can't hash
void xvg_command_list_gate_open(XVGCommandList* xcl);
// Forces a device px rect of the scene (x0, y0, x1, y1, half-open) dirty this frame only if the gate is open
void xvg_command_list_gate_force_dirty(XVGCommandList* xcl, const int32_t rect[4]);
// Registers indirect dispatch args (x, y, z workgroups) that come out as given when the gate is open and 0 when it's
// closed. Call while recording. Returns the byte offset for sg_dispatch_indirect(xvg_command_list_gate_buffer(xcl),
// offset), valid at replay of this frame. Returns -1 when out of XVG_GATE_ARGS_CAPACITY (asserts): skip the dispatch
int xvg_command_list_gate_args(XVGCommandList* xcl, int x, int y, int z);
// The gate buffer (storage and indirect usage), id 0 without compute. uint32_t words: 0 the gate (nonzero open),
// 1-3 the capture paints' args, 4 + 3i the gated args i. Valid at replay, once the frame's binning has run (or on raster
// frames, from the start of xvg_command_list_end_frame())
static sg_buffer xvg_command_list_gate_buffer(const XVGCommandList* xcl) { return xcl->paint.gate_sbo; }
// Storage buffer view of the gate buffer, for shaders that read the gate word (word 0)
static sg_view xvg_command_list_gate_view(const XVGCommandList* xcl) { return xcl->paint.gate_sbv; }
// Debug overlay of the compute painter, recorded as a custom command. Record it in the pass that presents the scene
// stretched over its whole viewport, after the scene is drawn. flash tints each tile painted this frame, in a hue that
// changes every frame. counter_x >= 0 draws "painted/total" tiles at that device px of the scene, read on the GPU
// from the binning buffers, so nothing comes back to the CPU. Draws nothing on frames drawn on the raster pipelines
void xvg_command_paint_overlay(XVGCommandList* xcl, bool flash, int counter_x, int counter_y);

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

// 32-bit FNV-1a, folding 32-bit words rather than bytes. A trailing partial word is zero padded
#define XVG_HASH_SEED 2166136261u
static uint32_t xvg_hash_words(uint32_t h, const void* data, size_t size)
{
    const unsigned char* p = (const unsigned char*)data;
    size_t               i = 0;
    for (; i + 4 <= size; i += 4)
    {
        uint32_t w;
        memcpy(&w, p + i, 4);
        h = (h ^ w) * 16777619u;
    }
    if (i < size)
    {
        uint32_t w = 0;
        memcpy(&w, p + i, size - i);
        h = (h ^ w) * 16777619u;
    }
    return h;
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
    xcl->frame.pass_begin_idx = idx != 0 ? (int)(cmd - xcl->commands) : 0;
}

bool xvg_command_end_pass(XVGCommandList* xcl, const char* label)
{
    xvg_command_batch_draw(xcl, XVG_LABEL("xvg_command_end_pass()"));

    XVGCommand* end_cmd   = _xvg_get_command(xcl, XVG_CMD_END_PASS, label);
    const int   begin_idx = xcl->frame.pass_begin_idx;
    xcl->frame.pass_begin_idx = 0;
    if (begin_idx <= 0 || end_cmd == xcl->commands)
        return true; // Out of commands or passes: nothing to key it by

    // Offscreen pass reuse (plan §7). The hash covers the target and the inputs_hash of each custom draw. Shapes, text,
    // plain custom commands and custom passes aren't hashed, so a pass with any of them always runs. So does a pass on
    // the swapchain, one that loads its target (it adds to what another pass drew), and any pass while an invalidate
    // is pending
    XVG*                 xvg      = xcl->xvg;
    XVGCommandBeginPass* p        = &xcl->commands[begin_idx].beginPass;
    const sg_pass*       pass     = &xcl->passes[p->pass_idx];
    const sg_view        target   = pass->attachments.colors[0];
    const uint32_t       slot     = xvg_texture_slot(target);
    bool                 can_skip = target.id != 0 && slot < XVG_TEXTURE_GENERATIONS_CAPACITY && !xvg->invalidate_pending;
    for (int i = 0; i < SG_MAX_COLOR_ATTACHMENTS; i++)
        can_skip = can_skip && pass->action.colors[i].load_action != SG_LOADACTION_LOAD;
    can_skip = can_skip && pass->action.depth.load_action != SG_LOADACTION_LOAD;
    can_skip = can_skip && pass->action.stencil.load_action != SG_LOADACTION_LOAD;

    uint32_t hash = XVG_HASH_SEED;
    hash          = xvg_hash_words(hash, &pass->attachments, sizeof(pass->attachments));
    hash          = xvg_hash_words(hash, &pass->action, sizeof(pass->action));
    hash          = xvg_hash_words(hash, &p->width, sizeof(p->width));
    hash          = xvg_hash_words(hash, &p->height, sizeof(p->height));
    {
        const int end_idx        = (int)(end_cmd - xcl->commands);
        int       cmd_idx        = xcl->commands[begin_idx].next_idx;
        int       inf_protection = 0;
        int       num_custom     = 0;
        while (can_skip && cmd_idx != end_idx)
        {
            if (cmd_idx <= 0 || cmd_idx >= XVG_ARRLEN(xcl->commands) || inf_protection++ >= XVG_ARRLEN(xcl->commands))
            {
                can_skip = false; // The list was reordered under the pass
                break;
            }
            const XVGCommand* cmd = xcl->commands + cmd_idx;
            if (cmd->type == XVG_CMD_SET_SCISSOR)
                hash = xvg_hash_words(hash, &cmd->scissor, sizeof(cmd->scissor));
            else if (cmd->type == XVG_CMD_CUSTOM && cmd->custom.tracked)
            {
                hash = xvg_hash_words(hash, &cmd->custom.inputs_hash, sizeof(cmd->custom.inputs_hash));
                num_custom++;
            }
            else if (cmd->type != XVG_CMD_NONE)
                can_skip = false; // Shapes, text, untracked custom commands, custom passes, nested passes
            cmd_idx = cmd->next_idx;
        }
        // An empty pass only clears, which costs next to nothing, and its target may be written outside xvg passes
        // (eg. by a custom pass), which no hash here would see
        can_skip = can_skip && num_custom > 0;
    }
    if (hash == 0)
        hash = 1; // 0 means "always runs"

    if (slot < XVG_TEXTURE_GENERATIONS_CAPACITY)
    {
        const bool skip         = can_skip && xvg->pass_hashes[slot] == hash;
        xvg->pass_hashes[slot]  = can_skip ? hash : 0;
        p->skip                 = skip;
        return !skip;
    }
    return true;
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

void xvg_command_custom_draw(
    XVGCommandList* xcl,
    uint32_t        inputs_hash,
    xvec4f          bounds,
    void*           uptr,
    XVGCustomFunc   func,
    const char*     label)
{
    XVG_ASSERT(func);
    XVG_ASSERT(bounds.w >= 0 && bounds.h >= 0);
    xvg_command_batch_draw(xcl, XVG_LABEL("xvg_command_custom_draw()"));

    XVGCommand*       cmd    = _xvg_get_command(xcl, XVG_CMD_CUSTOM, label);
    XVGCommandCustom* custom = &cmd->custom;

    custom->uptr        = uptr;
    custom->func        = func;
    custom->tracked     = true;
    custom->inputs_hash = inputs_hash;
    custom->bounds      = bounds;
}

void xvg_command_custom_pass(
    XVGCommandList* xcl,
    uint32_t        inputs_hash,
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
    custom->gated       = false;
}

void xvg_command_custom_pass_gated(
    XVGCommandList* xcl,
    uint32_t        inputs_hash,
    const int32_t   watch_rect[4],
    void*           uptr,
    XVGCustomFunc   func,
    const char*     label)
{
    xvg_command_custom_pass(xcl, inputs_hash, uptr, func, label);
    XVGCommand* cmd       = &xcl->commands[xcl->frame.last_command_idx];
    XVG_ASSERT(cmd->type == XVG_CMD_CUSTOM_PASS);
    cmd->custom_pass.gated = true;

    const unsigned n = xcl->frame.num_gated;
    XVG_ASSERT(n < XVG_GATE_CAPACITY);
    if (n < XVG_GATE_CAPACITY)
    {
        xcl->frame.gated_hashes[n] = inputs_hash;
        memcpy(xcl->frame.watch_rects[n], watch_rect, sizeof(xcl->frame.watch_rects[n]));
        xcl->frame.num_gated = n + 1;
    }
    else
    {
        // Out of watch rects: the last one grows to cover everything, and the gate stays open
        fprintf(stderr, "[xvg] more than %d gated passes, opening the gate\n", XVG_GATE_CAPACITY);
        int32_t* r = xcl->frame.watch_rects[XVG_GATE_CAPACITY - 1];
        r[0]       = INT32_MIN;
        r[1]       = INT32_MIN;
        r[2]       = INT32_MAX;
        r[3]       = INT32_MAX;
        xcl->frame.gate_open = true;
    }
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

    if (features.compute)
    {
        xcl->pip_bin_clear = sg_make_pipeline(&(sg_pipeline_desc){
            .compute = true,
            .shader  = sg_make_shader(_xvg_bin_clear_shader_desc(sg_query_backend())),
            .label   = XVG_LABEL("xcl-bin-clear"),
        });
        xcl->pip_bin_items = sg_make_pipeline(&(sg_pipeline_desc){
            .compute = true,
            .shader  = sg_make_shader(_xvg_bin_items_shader_desc(sg_query_backend())),
            .label   = XVG_LABEL("xcl-bin-items"),
        });
        xcl->pip_bin_tiles = sg_make_pipeline(&(sg_pipeline_desc){
            .compute = true,
            .shader  = sg_make_shader(_xvg_bin_tiles_shader_desc(sg_query_backend())),
            .label   = XVG_LABEL("xcl-bin-tiles"),
        });
        xcl->pip_bin_mark = sg_make_pipeline(&(sg_pipeline_desc){
            .compute = true,
            .shader  = sg_make_shader(_xvg_bin_mark_shader_desc(sg_query_backend())),
            .label   = XVG_LABEL("xcl-bin-mark"),
        });
        xcl->pip_bin_args = sg_make_pipeline(&(sg_pipeline_desc){
            .compute = true,
            .shader  = sg_make_shader(_xvg_bin_args_shader_desc(sg_query_backend())),
            .label   = XVG_LABEL("xcl-bin-args"),
        });
        xcl->pip_gate_args = sg_make_pipeline(&(sg_pipeline_desc){
            .compute = true,
            .shader  = sg_make_shader(_xvg_gate_args_shader_desc(sg_query_backend())),
            .label   = XVG_LABEL("xcl-gate-args"),
        });
        xcl->pip_paint = sg_make_pipeline(&(sg_pipeline_desc){
            .compute = true,
            .shader  = sg_make_shader(_xvg_paint_shader_desc(sg_query_backend())),
            .label   = XVG_LABEL("xcl-paint"),
        });
        xcl->pip_paint_overlay = sg_make_pipeline(&(sg_pipeline_desc){
            .shader         = sg_make_shader(_xvg_paint_overlay_shader_desc(sg_query_backend())),
            .primitive_type = SG_PRIMITIVETYPE_TRIANGLE_STRIP,
            .colors[0]      = BLEND_DEFAULT,
            .label          = XVG_LABEL("xcl-paint-overlay"),
        });
        XVG_ASSERT(
            xcl->pip_bin_clear.id && xcl->pip_bin_items.id && xcl->pip_bin_tiles.id && xcl->pip_bin_mark.id &&
            xcl->pip_bin_args.id && xcl->pip_gate_args.id && xcl->pip_paint.id && xcl->pip_paint_overlay.id);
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

    // Gate buffer, layout: see xvg_bin_common in xvg_shaders.glsl. Written only on the GPU
    if (xvg->pip_gate_args.id)
    {
        xcl->paint.gate_sbo = sg_make_buffer(&(sg_buffer_desc){
            .usage = {.storage_buffer = true, .indirect_buffer = true},
            .size  = sizeof(uint32_t) * (4 + 3 * XVG_GATE_ARGS_CAPACITY),
            .label = XVG_LABEL("xcl-gate"),
        });
        xcl->paint.gate_sbv = sg_make_view(&(sg_view_desc){
            .storage_buffer = xcl->paint.gate_sbo,
            .label          = XVG_LABEL("xcl-gate"),
        });
        XVG_ASSERT(xcl->paint.gate_sbo.id && xcl->paint.gate_sbv.id);
    }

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

void xvg_command_list_build_paint(XVGCommandList* xcl, sg_view scene, sg_view scene_storage)
{
    xvg_command_batch_draw(xcl, XVG_LABEL("xvg_command_list_build_paint"));
    XVG* xvg = xcl->xvg;

    xcl->paint.num_draws    = 0;
    xcl->paint.num_clips    = 0;
    xcl->paint.num_items    = 0;
    xcl->paint.num_effects  = 0;
    xcl->paint.raster_only  = false;

    {
        sg_image      img         = sg_query_view_desc(scene).color_attachment.image;
        sg_image_desc img_desc    = sg_query_image_desc(img);
        xcl->paint.target_size[0] = img_desc.width;
        xcl->paint.target_size[1] = img_desc.height;
    }
    const float text_scale = (float)xvg_text_scale(xvg);

    // Texture table and bindings: fixed entries now, other textures as draws use them
    memset(xcl->paint.textures, 0, sizeof(xcl->paint.textures));
    memset(&xcl->paint.bindings, 0, sizeof(xcl->paint.bindings));
    if (xvg->paint_enabled)
    {
        xcl->paint.textures[0].width  = 1;
        xcl->paint.textures[0].height = 1;
        // Unused table slots still need a valid view
        for (int e = 1; e < XVG_PAINT_TEXTURES_LEN; e++)
            xcl->paint.bindings.views[XVG_PAINT_VIEW_OF_ENTRY + e] = xvg->fallback_img_view;
        for (int a = 0; a < XVG_ARRLEN(xvg->atlases); a++)
        {
            sg_view view = xvg->atlases[a].img_view;
            if (view.id == 0)
                view = xvg->fallback_img_view;
            sg_image         img  = sg_query_view_desc(view).texture.image;
            sg_image_desc    desc = sg_query_image_desc(img);
            const int        e    = XVG_PAINT_TEXTURES_ATLAS_0 + 1 + a;
            XVGPaintTexture* pt   = &xcl->paint.textures[e];
            pt->width             = desc.width;
            pt->height            = desc.height;
            pt->view_id           = view.id;
            pt->generation        = xvg_texture_generation(xvg, view);
            xcl->paint.bindings.views[XVG_PAINT_VIEW_OF_ENTRY + e] = view;
        }
        xcl->paint.bindings.samplers[XVG_PAINT_SMP_LINEAR]  = xvg->smp_linear;
        xcl->paint.bindings.samplers[XVG_PAINT_SMP_NEAREST] = xvg->smp_nearest_neighbour;
        xcl->paint.bindings.views[VIEW_cs_xvg_paint_scene]  = scene_storage;
    }

    bool     in_scene       = false;
    float    pass_width     = 1;
    float    pass_height    = 1;
    uint32_t clip_idx       = 0;
    uint32_t num_items      = 0;
    uint32_t num_textures   = 0; // texture table entries 1-14 in use
    uint32_t effects_entry  = 0; // texture table entry of the effects texture; 0 until an effect uses it
    int32_t  effects_x      = 0; // shelf packing cursor of the effects texture
    int32_t  effects_y      = 0;
    int32_t  effects_row_h  = 0;
    int      cmd_idx        = xcl->frame.first_command_idx;
    int      inf_protection = 0;
    while (cmd_idx > 0 && cmd_idx < XVG_ARRLEN(xcl->commands) && inf_protection++ < XVG_ARRLEN(xcl->commands))
    {
        XVGCommand* cmd = xcl->commands + cmd_idx;
        switch (cmd->type)
        {
        case XVG_CMD_NONE:
            break;
        case XVG_CMD_BEGIN_PASS:
        {
            XVGCommandBeginPass* p = &cmd->beginPass;
            XVG_ASSERT(p->pass_idx > 0 && p->pass_idx < XVG_ARRLEN(xcl->passes));
            in_scene   = xcl->passes[p->pass_idx].attachments.colors[0].id == scene.id;
            pass_width  = p->width;
            pass_height = p->height;
            if (in_scene)
            {
                // Sokol resets the scissor at every pass
                XVG_ASSERT(xcl->paint.num_clips < XVG_PAINT_CLIPS_CAPACITY);
                if (xcl->paint.num_clips < XVG_PAINT_CLIPS_CAPACITY)
                {
                    clip_idx   = xcl->paint.num_clips++;
                    int32_t* c = xcl->paint.clips[clip_idx];
                    c[0]       = 0;
                    c[1]       = 0;
                    c[2]       = xcl->paint.target_size[0];
                    c[3]       = xcl->paint.target_size[1];
                }
            }
            break;
        }
        case XVG_CMD_END_PASS:
            cmd->endPass.paint_cutoff = num_items;
            in_scene                  = false;
            break;
        case XVG_CMD_SET_SCISSOR:
        {
            if (!in_scene)
                break;
            XVGCommandSetScissor* s = &cmd->scissor;
            XVG_ASSERT(xcl->paint.num_clips < XVG_PAINT_CLIPS_CAPACITY);
            if (xcl->paint.num_clips < XVG_PAINT_CLIPS_CAPACITY)
            {
                clip_idx   = xcl->paint.num_clips++;
                int32_t* c = xcl->paint.clips[clip_idx];
                c[0]       = s->x;
                c[1]       = s->y;
                c[2]       = s->x + s->w;
                c[3]       = s->y + s->h;
            }
            break;
        }
        case XVG_CMD_CUSTOM:
            if (in_scene && !cmd->custom.tracked)
                xcl->paint.raster_only = true;
            if (in_scene && cmd->custom.tracked && xvg->paint_enabled)
            {
                // Effect (plan §6): bounds rounded outward to device px, ∩ clip ∩ target. Clipped away: nothing to draw
                const XVGCommandCustom* custom = &cmd->custom;
                const float             sx     = xcl->paint.target_size[0] / pass_width;
                const float             sy     = xcl->paint.target_size[1] / pass_height;
                const int32_t*          c      = xcl->paint.clips[clip_idx];
                int32_t                 dst[4] = {
                    (int32_t)floorf(custom->bounds.x * sx),
                    (int32_t)floorf(custom->bounds.y * sy),
                    (int32_t)ceilf((custom->bounds.x + custom->bounds.w) * sx),
                    (int32_t)ceilf((custom->bounds.y + custom->bounds.h) * sy),
                };
                dst[0] = xm_maxi(dst[0], xm_maxi(c[0], 0));
                dst[1] = xm_maxi(dst[1], xm_maxi(c[1], 0));
                dst[2] = xm_mini(dst[2], xm_mini(c[2], xcl->paint.target_size[0]));
                dst[3] = xm_mini(dst[3], xm_mini(c[3], xcl->paint.target_size[1]));
                if (dst[0] >= dst[2] || dst[1] >= dst[3])
                    break;

                XVG_ASSERT(xcl->paint.num_effects < XVG_PAINT_EFFECTS_CAPACITY); // Raise XVG_PAINT_EFFECTS_CAPACITY
                XVG_ASSERT(xcl->paint.num_draws < XVG_PAINT_DRAWS_CAPACITY);
                if (xcl->paint.num_effects >= XVG_PAINT_EFFECTS_CAPACITY || xcl->paint.num_draws >= XVG_PAINT_DRAWS_CAPACITY)
                {
                    xcl->paint.raster_only = true;
                    break;
                }

                // Shelf pack, rows as wide as the target, with a one-tile gutter right of and below each region
                const int32_t w = dst[2] - dst[0];
                const int32_t h = dst[3] - dst[1];
                if (effects_x > 0 && effects_x + w > xcl->paint.target_size[0])
                {
                    effects_y     += effects_row_h + 16;
                    effects_x      = 0;
                    effects_row_h  = 0;
                }

                // The effects texture takes a table entry on first use. Its view and size are filled in below, once
                // the texture fits every region
                if (effects_entry == 0)
                {
                    XVG_ASSERT(num_textures < XVG_PAINT_TEXTURES_OTHER); // Raise the painter's texture slots
                    if (num_textures >= XVG_PAINT_TEXTURES_OTHER)
                    {
                        if (!xcl->paint.raster_only)
                            fprintf(stderr, "[xvg] painter texture table full, drawing the frame raster\n");
                        xcl->paint.raster_only = true;
                        break;
                    }
                    effects_entry = ++num_textures;
                }

                XVGPaintEffect* fx = &xcl->paint.effects[xcl->paint.num_effects++];
                memset(fx, 0, sizeof(*fx));
                fx->cmd_idx     = cmd_idx;
                fx->inputs_hash = custom->inputs_hash;
                fx->src[0]      = effects_x;
                fx->src[1]      = effects_y;
                memcpy(fx->dst, dst, sizeof(dst));
                effects_x     += w + 16;
                effects_row_h  = xm_maxi(effects_row_h, h);

                XVGPaintDraw* pd = &xcl->paint.draws[xcl->paint.num_draws++];
                memset(pd, 0, sizeof(*pd));
                pd->item_start    = num_items;
                pd->item_count    = 1;
                pd->kind_flags    = XVG_PAINT_EFFECT | XVG_PAINT_FLAG_NEAREST;
                pd->clip_idx      = clip_idx;
                pd->tex_map       = effects_entry;
                pd->scale[0]      = sx;
                pd->scale[1]      = sy;
                pd->effect_src[0] = fx->src[0];
                pd->effect_src[1] = fx->src[1];
                memcpy(pd->effect_dst, dst, sizeof(dst));
                num_items++;
            }
            break;
        case XVG_CMD_CUSTOM_PASS:
            XVG_ASSERT(!in_scene);
            break;
        case XVG_CMD_DRAW:
        {
            if (!in_scene)
                break;
            XVGCommandDraw* draw = &cmd->draw;

            uint32_t kind_flags = XVG_PAINT_SHAPE;
            {
                const uint32_t smp_id = draw->shape_sampler.id;
                if (smp_id == xvg->smp_nearest_neighbour.id)
                    kind_flags |= XVG_PAINT_FLAG_NEAREST;
                else
                    XVG_ASSERT(smp_id == 0 || smp_id == xvg->smp_linear.id);
            }

            const int shape_start = xm_mini(draw->shape_buffer_start, XVG_ARRLEN(xcl->shapes));
            const int shape_end   = xm_mini(draw->shape_buffer_end, XVG_ARRLEN(xcl->shapes));
            const int text_start  = xm_mini(draw->text_buffer_start, XVG_ARRLEN(xcl->text));
            const int text_end    = xm_mini(draw->text_buffer_end, XVG_ARRLEN(xcl->text));

            const float shape_scale[2] = {
                xcl->paint.target_size[0] / pass_width,
                xcl->paint.target_size[1] / pass_height,
            };
            const int runs[2][3] = {
                {XVG_PAINT_SHAPE, shape_start, shape_end},
                {XVG_PAINT_GLYPH, text_start, text_end},
            };
            for (int r = 0; r < 2; r++)
            {
                const int count = runs[r][2] - runs[r][1];
                XVG_ASSERT(count >= 0);
                if (count <= 0)
                    continue;
                XVG_ASSERT(xcl->paint.num_draws < XVG_PAINT_DRAWS_CAPACITY);
                if (xcl->paint.num_draws >= XVG_PAINT_DRAWS_CAPACITY)
                    break;

                XVGPaintDraw* pd = &xcl->paint.draws[xcl->paint.num_draws++];
                memset(pd, 0, sizeof(*pd));
                pd->item_start  = num_items;
                pd->item_count  = count;
                pd->kind_flags  = runs[r][0] == XVG_PAINT_SHAPE ? kind_flags : XVG_PAINT_GLYPH;
                pd->first_index = runs[r][1];
                pd->clip_idx    = clip_idx;
                pd->scale[0]    = shape_scale[0];
                pd->scale[1]    = shape_scale[1];
                if (runs[r][0] == XVG_PAINT_SHAPE && xvg->paint_enabled)
                {
                    // Map the draw's tex_idx 1-4 to texture table entries, adding textures in first-use order
                    for (int t = 0; t < XVG_ARRLEN(draw->shape_texture); t++)
                    {
                        const sg_view view = draw->shape_texture[t];
                        if (view.id == 0)
                            continue; // tex_idx unused by this draw. Byte stays 0, the no-texture entry
                        uint32_t entry = 0;
                        for (uint32_t e = 1; e <= num_textures; e++)
                        {
                            if (xcl->paint.textures[e].view_id == view.id)
                            {
                                entry = e;
                                break;
                            }
                        }
                        if (entry == 0)
                        {
                            XVG_ASSERT(num_textures < XVG_PAINT_TEXTURES_OTHER); // Raise the painter's texture slots
                            if (num_textures >= XVG_PAINT_TEXTURES_OTHER)
                            {
                                if (!xcl->paint.raster_only)
                                    fprintf(stderr, "[xvg] painter texture table full, drawing the frame raster\n");
                                xcl->paint.raster_only = true;
                                continue;
                            }
                            entry              = ++num_textures;
                            sg_image      img  = sg_query_view_desc(view).texture.image;
                            sg_image_desc desc = sg_query_image_desc(img);
                            XVGPaintTexture* pt = &xcl->paint.textures[entry];
                            pt->width           = desc.width;
                            pt->height          = desc.height;
                            pt->view_id         = view.id;
                            pt->generation      = xvg_texture_generation(xvg, view);
                            xcl->paint.bindings.views[XVG_PAINT_VIEW_OF_ENTRY + entry] = view;
                        }
                        pd->tex_map |= entry << (8 * t);
                    }
                }
                if (runs[r][0] == XVG_PAINT_GLYPH)
                {
                    pd->scale[0] /= text_scale;
                    pd->scale[1] /= text_scale;
                }
                num_items += count;
            }
            break;
        }
        default:
            XVG_ASSERT(false && "Unknown command type");
            xcl->paint.raster_only = true;
            break;
        }
        cmd_idx = cmd->next_idx;
    }

    // Item indices are stored as uint16_t in the tile lists
    XVG_ASSERT(num_items < 0xffff);
    if (num_items >= 0xffff)
        xcl->paint.raster_only = true;
    xcl->paint.num_items = num_items;

    if (!xvg->paint_enabled || xvg->pip_paint.id == 0 || scene_storage.id == 0)
        xcl->paint.raster_only = true;

    // Effects texture: as wide as the scene, regrown to fit every region. A new texture holds no effects
    if (!xcl->paint.raster_only && xcl->paint.num_effects > 0)
    {
        const int32_t need_h = effects_y + effects_row_h;
        sg_image_desc old    = sg_query_image_desc(xcl->paint.effects_img);
        if (xcl->paint.effects_img.id == 0 || old.width != xcl->paint.target_size[0] || old.height < need_h)
        {
            if (xcl->paint.effects_img.id)
            {
                sg_destroy_view(xcl->paint.effects_att);
                sg_destroy_view(xcl->paint.effects_tex);
                sg_destroy_image(xcl->paint.effects_img);
            }
            const sg_image       scene_img = sg_query_view_desc(scene).color_attachment.image;
            const sg_pixel_format format    = sg_query_image_desc(scene_img).pixel_format;
            const int32_t        height    = xm_maxi(need_h, xcl->paint.target_size[1]);
            xcl->paint.effects_img         = sg_make_image(&(sg_image_desc){
                        .usage.color_attachment = true,
                        .width                  = xcl->paint.target_size[0],
                        .height                 = height,
                        .pixel_format           = format,
                        .sample_count           = 1,
                        .label                  = XVG_LABEL("xvg-effects"),
            });
            xcl->paint.effects_att = sg_make_view(&(sg_view_desc){.color_attachment.image = xcl->paint.effects_img});
            xcl->paint.effects_tex = sg_make_view(&(sg_view_desc){.texture.image = xcl->paint.effects_img});
            xcl->paint.num_effects_prev = 0;

            if (xvg->pip_effect_clear.id == 0)
            {
                xvg->pip_effect_clear = sg_make_pipeline(&(sg_pipeline_desc){
                    .shader              = sg_make_shader(_xvg_clear_shader_desc(sg_query_backend())),
                    .colors[0]           = {.pixel_format = format, .write_mask = SG_COLORMASK_RGBA},
                    .depth.pixel_format  = SG_PIXELFORMAT_NONE,
                    .sample_count        = 1,
                    .label               = XVG_LABEL("xvg-effect-clear"),
                });
            }
        }

        // Skip each effect whose hash and region match what the texture holds. Any render is a write to the texture
        bool any_render = false;
        for (unsigned i = 0; i < xcl->paint.num_effects; i++)
        {
            XVGPaintEffect* fx = &xcl->paint.effects[i];
            fx->render         = true;
            if (i < xcl->paint.num_effects_prev)
            {
                const XVGPaintEffect* prev = &xcl->paint.effects_prev[i];
                const bool            same = prev->inputs_hash == fx->inputs_hash &&
                                  memcmp(prev->src, fx->src, sizeof(fx->src)) == 0 &&
                                  memcmp(prev->dst, fx->dst, sizeof(fx->dst)) == 0;
                fx->render = !same;
            }
            any_render = any_render || fx->render;
        }
        if (any_render)
            xvg_texture_bump(xvg, xcl->paint.effects_tex);
        memcpy(xcl->paint.effects_prev, xcl->paint.effects, sizeof(xcl->paint.effects[0]) * xcl->paint.num_effects);
        xcl->paint.num_effects_prev = xcl->paint.num_effects;

        sg_image_desc    desc = sg_query_image_desc(xcl->paint.effects_img);
        XVGPaintTexture* pt   = &xcl->paint.textures[effects_entry];
        pt->width             = desc.width;
        pt->height            = desc.height;
        pt->view_id           = xcl->paint.effects_tex.id;
        pt->generation        = xvg_texture_generation(xvg, xcl->paint.effects_tex);
        xcl->paint.bindings.views[XVG_PAINT_VIEW_OF_ENTRY + effects_entry] = xcl->paint.effects_tex;
    }
    // Effects not rendered this frame leave the texture's regions unknown
    if (xcl->paint.raster_only)
        xcl->paint.num_effects_prev = 0;
}

// (Re)creates a storage buffer and its view when it's smaller than size bytes
static void _xvg_paint_grow_sbo(sg_buffer* buf, sg_view* view, size_t size, bool transient, const char* label)
{
    if (buf->id && sg_query_buffer_size(*buf) >= size)
        return;
    if (buf->id)
    {
        sg_destroy_view(*view);
        sg_destroy_buffer(*buf);
    }
    *buf = sg_make_buffer(&(sg_buffer_desc){
        .usage = {.storage_buffer = true, .write_transient = transient},
        .size  = size,
        .label = label,
    });
    *view = sg_make_view(&(sg_view_desc){.storage_buffer = *buf, .label = label});
    XVG_ASSERT(buf->id && view->id);
}

void xvg_command_list_bin_paint(XVGCommandList* xcl)
{
    XVG* xvg = xcl->xvg;
    XVG_ASSERT(xvg->pip_bin_items.id && xcl->paint.gate_sbv.id); // No compute: the frame must be drawn raster
    if (xvg->pip_bin_items.id == 0 || xcl->paint.gate_sbv.id == 0)
        return;

    const unsigned num_items = xcl->paint.num_items;
    const unsigned num_draws = xcl->paint.num_draws;
    const int      width     = xcl->paint.target_size[0];
    const int      height    = xcl->paint.target_size[1];
    XVG_ASSERT(width > 0 && height > 0);
    XVG_ASSERT(num_items < 0xffff); // uint16_t tile lists. xvg_command_list_build_paint() marks the frame raster

    const int tiles_x          = (width + 15) / 16;
    const int tiles_y          = (height + 15) / 16;
    const int regions_x        = (width + 127) / 128;
    const int regions_y        = (height + 127) / 128;
    const int words_per_region = (int)((num_items + 31) / 32);
    const int num_words        = regions_x * regions_y * words_per_region;
    const int num_tiles        = tiles_x * tiles_y;
    // sg_dispatch takes at most 65535 groups per dimension
    XVG_ASSERT(tiles_x < 65536 && tiles_y < 65536 && (num_words + 63) / 64 < 65536 && (num_tiles + 63) / 64 < 65536);

    // Buffers. Zero-sized ones get one element so there's always something to bind
    {
        _xvg_paint_grow_sbo(
            &xcl->paint.draws_sbo,
            &xcl->paint.draws_sbv,
            sizeof(xcl->paint.draws),
            true,
            XVG_LABEL("xcl-paint-draws"));
        _xvg_paint_grow_sbo(
            &xcl->paint.clips_sbo,
            &xcl->paint.clips_sbv,
            sizeof(xcl->paint.clips),
            true,
            XVG_LABEL("xcl-paint-clips"));
        _xvg_paint_grow_sbo(
            &xcl->paint.items_sbo,
            &xcl->paint.items_sbv,
            sizeof(XVGPaintItem) * xm_maxi(num_items, 1),
            false,
            XVG_LABEL("xcl-paint-items"));
        _xvg_paint_grow_sbo(
            &xcl->paint.coarse_sbo,
            &xcl->paint.coarse_sbv,
            sizeof(uint32_t) * xm_maxi(num_words, 1),
            false,
            XVG_LABEL("xcl-paint-coarse"));
        _xvg_paint_grow_sbo(
            &xcl->paint.item_hashes_sbo,
            &xcl->paint.item_hashes_sbv,
            sizeof(uint32_t) * xm_maxi(num_items, 1),
            false,
            XVG_LABEL("xcl-paint-item-hashes"));
        _xvg_paint_grow_sbo(
            &xcl->paint.tile_items_sbo,
            &xcl->paint.tile_items_sbv,
            sizeof(uint32_t) * 64 * tiles_x * tiles_y,
            false,
            XVG_LABEL("xcl-paint-tile-items"));
        // Also the painter's indirect dispatch args. Layout: see xvg_bin_common in xvg_shaders.glsl. The tile hashes
        // live here too, so a new buffer repaints every tile (hashed_size)
        {
            const size_t size = sizeof(uint32_t) * (5 + 4 * (size_t)num_tiles);
            const size_t have = xcl->paint.tile_counts_sbo.id ? sg_query_buffer_size(xcl->paint.tile_counts_sbo) : 0;
            if (have < size)
            {
                if (xcl->paint.tile_counts_sbo.id)
                {
                    sg_destroy_view(xcl->paint.tile_counts_sbv);
                    sg_destroy_buffer(xcl->paint.tile_counts_sbo);
                }
                xcl->paint.tile_counts_sbo = sg_make_buffer(&(sg_buffer_desc){
                    .usage = {.storage_buffer = true, .indirect_buffer = true},
                    .size  = size,
                    .label = XVG_LABEL("xcl-paint-tile-counts"),
                });
                xcl->paint.tile_counts_sbv = sg_make_view(&(sg_view_desc){
                    .storage_buffer = xcl->paint.tile_counts_sbo,
                    .label          = XVG_LABEL("xcl-paint-tile-counts"),
                });
                XVG_ASSERT(xcl->paint.tile_counts_sbo.id && xcl->paint.tile_counts_sbv.id);
                xcl->paint.hashed_size[0] = 0;
                xcl->paint.hashed_size[1] = 0;
            }
        }

        // Transient buffers must be written every frame they're bound, even when empty
        sg_write_buffer_transient(&(sg_write_buffer_desc){
            .src.data   = {.ptr = xcl->paint.draws, .size = sizeof(XVGPaintDraw) * xm_maxi(num_draws, 1)},
            .dst.buffer = xcl->paint.draws_sbo,
        });
        sg_write_buffer_transient(&(sg_write_buffer_desc){
            .src.data   = {.ptr = xcl->paint.clips, .size = sizeof(xcl->paint.clips[0]) * xm_maxi(xcl->paint.num_clips, 1)},
            .dst.buffer = xcl->paint.clips_sbo,
        });

        _xvg_paint_grow_sbo(
            &xcl->paint.textures_sbo,
            &xcl->paint.textures_sbv,
            sizeof(xcl->paint.textures),
            true,
            XVG_LABEL("xcl-paint-textures"));
        _xvg_paint_grow_sbo(
            &xcl->paint.generations_sbo,
            &xcl->paint.generations_sbv,
            sizeof(xvg->texture_generations),
            true,
            XVG_LABEL("xcl-paint-generations"));
        sg_write_buffer_transient(&(sg_write_buffer_desc){
            .src.data   = SG_RANGE(xcl->paint.textures),
            .dst.buffer = xcl->paint.textures_sbo,
        });
        sg_write_buffer_transient(&(sg_write_buffer_desc){
            .src.data   = SG_RANGE(xvg->texture_generations),
            .dst.buffer = xcl->paint.generations_sbo,
        });
    }

    cs_xvg_bin_uniforms_t uniforms = {
        .u_target_size      = {width, height},
        .u_num_items        = (int)num_items,
        .u_num_draws        = (int)num_draws,
        .u_regions_x        = regions_x,
        .u_words_per_region = words_per_region,
        .u_tiles_x          = tiles_x,
        .u_num_words        = num_words,
        .u_num_line_segments = (int)xcl->frame.num_line_segments, // Uploaded and clamped by xvg_command_list_end_frame()
        .u_num_generations   = XVG_TEXTURE_GENERATIONS_CAPACITY,
    };

    // Tile hash seed and compare inputs (plan §4 steps 3-4)
    {
        _Static_assert(
            sizeof(uniforms.u_dirty_rects) == sizeof(xcl->frame.dirty_rects),
            "XVG_PAINT_DIRTY_RECTS_CAPACITY must match u_dirty_rects in xvg_shaders.glsl");
        // Frame-wide inputs no item hash covers. Changing them also invalidates; the seed is a second line of defence
        const int32_t sizes[3] = {width, height, (int32_t)xvg->_text_raster_type};
        uint32_t      seed     = xvg_hash_words(XVG_HASH_SEED, sizes, sizeof(sizes));
        seed                   = xvg_hash_words(seed, &xvg->text_gamma_light, sizeof(xvg->text_gamma_light));
        seed                   = xvg_hash_words(seed, &xvg->text_gamma_dark, sizeof(xvg->text_gamma_dark));
        uniforms.u_frame_seed  = (int)seed;

        // Stale hashes: a raster frame, resize or new tile_counts buffer since the last binning
        const bool size_changed   = xcl->paint.hashed_size[0] != width || xcl->paint.hashed_size[1] != height;
        uniforms.u_invalidate     = xvg->invalidate_pending || size_changed;
        xcl->paint.hashed_size[0] = width;
        xcl->paint.hashed_size[1] = height;

        uniforms.u_num_dirty_rects = (int)xcl->frame.num_dirty_rects;
        memcpy(uniforms.u_dirty_rects, xcl->frame.dirty_rects, sizeof(xcl->frame.dirty_rects));
    }

    // The gate (plan §7)
    {
        _Static_assert(sizeof(uniforms.u_watch_rects) == sizeof(xcl->frame.watch_rects), "XVG_GATE_CAPACITY");
        _Static_assert(sizeof(uniforms.u_gate_rects) == sizeof(xcl->frame.gate_rects), "XVG_GATE_RECTS_CAPACITY");
        _Static_assert(sizeof(uniforms.u_gate_args) == sizeof(xcl->frame.gate_args), "XVG_GATE_ARGS_CAPACITY");
        uniforms.u_gate_open       = xcl->frame.gate_open;
        uniforms.u_gate_all        = 0;
        uniforms.u_num_watch_rects = (int)xcl->frame.num_gated;
        uniforms.u_num_gate_rects  = (int)xcl->frame.num_gate_rects;
        uniforms.u_num_gate_args   = (int)xcl->frame.num_gate_args;
        memcpy(uniforms.u_watch_rects, xcl->frame.watch_rects, sizeof(xcl->frame.watch_rects));
        memcpy(uniforms.u_gate_rects, xcl->frame.gate_rects, sizeof(xcl->frame.gate_rects));
        memcpy(uniforms.u_gate_args, xcl->frame.gate_args, sizeof(xcl->frame.gate_args));
    }

    sg_begin_pass(&(sg_pass){.compute = true, .label = XVG_LABEL("xvg bin paint")});

    // Clear the coarse bitsets, the overflow counter and the dirty tile count. Seed the gate with the CPU's open flag
    {
        sg_apply_pipeline(xvg->pip_bin_clear);
        sg_bindings b                                 = {0};
        b.views[VIEW_cs_xvg_bin_clear_coarse_buffer] = xcl->paint.coarse_sbv;
        b.views[VIEW_cs_xvg_bin_clear_counts_buffer] = xcl->paint.tile_counts_sbv;
        b.views[VIEW_cs_xvg_bin_clear_gate_buffer]   = xcl->paint.gate_sbv;
        sg_apply_bindings(&b);
        sg_apply_uniforms(UB_cs_xvg_bin_uniforms, &SG_RANGE(uniforms));
        sg_dispatch(xm_maxi((num_words + 63) / 64, 1), 1, 1);
    }

    // Item pass and coarse binning, one thread per item
    if (num_items > 0)
    {
        sg_apply_pipeline(xvg->pip_bin_items);
        sg_bindings b                                = {0};
        b.views[VIEW_cs_xvg_bin_items_shapes_buffer] = xcl->shapes_sbv;
        b.views[VIEW_cs_xvg_bin_items_text_buffer]   = xcl->text_sbv;
        b.views[VIEW_cs_xvg_bin_items_draws_buffer]  = xcl->paint.draws_sbv;
        b.views[VIEW_cs_xvg_bin_items_clips_buffer]  = xcl->paint.clips_sbv;
        b.views[VIEW_cs_xvg_bin_items_items_buffer]  = xcl->paint.items_sbv;
        b.views[VIEW_cs_xvg_bin_items_coarse_buffer] = xcl->paint.coarse_sbv;
        b.views[VIEW_cs_xvg_bin_items_lines_buffer]       = xcl->lines_sbv;
        b.views[VIEW_cs_xvg_bin_items_textures_buffer]    = xcl->paint.textures_sbv;
        b.views[VIEW_cs_xvg_bin_items_generations_buffer] = xcl->paint.generations_sbv;
        b.views[VIEW_cs_xvg_bin_items_hashes_buffer]      = xcl->paint.item_hashes_sbv;
        sg_apply_bindings(&b);
        sg_apply_uniforms(UB_cs_xvg_bin_uniforms, &SG_RANGE(uniforms));
        sg_dispatch((int)(num_items + 63) / 64, 1, 1);
    }

    // Fine binning, tile hash and compare of every tile: keeps each tile's changed flag and opens the gate
    {
        sg_apply_pipeline(xvg->pip_bin_tiles);
        sg_bindings b                                     = {0};
        b.views[VIEW_cs_xvg_bin_tiles_items_buffer]       = xcl->paint.items_sbv;
        b.views[VIEW_cs_xvg_bin_tiles_coarse_buffer]      = xcl->paint.coarse_sbv;
        b.views[VIEW_cs_xvg_bin_tiles_tile_items_buffer]  = xcl->paint.tile_items_sbv;
        b.views[VIEW_cs_xvg_bin_tiles_tile_counts_buffer] = xcl->paint.tile_counts_sbv;
        b.views[VIEW_cs_xvg_bin_tiles_hashes_buffer]      = xcl->paint.item_hashes_sbv;
        b.views[VIEW_cs_xvg_bin_tiles_gate_buffer]        = xcl->paint.gate_sbv;
        sg_apply_bindings(&b);
        sg_apply_uniforms(UB_cs_xvg_bin_uniforms, &SG_RANGE(uniforms));
        sg_dispatch(tiles_x, tiles_y, 1);
    }

    // Now the gate is decided: append the dirty tiles, forcing the gate rects only while it's open
    {
        sg_apply_pipeline(xvg->pip_bin_mark);
        sg_bindings b                               = {0};
        b.views[VIEW_cs_xvg_bin_mark_counts_buffer] = xcl->paint.tile_counts_sbv;
        b.views[VIEW_cs_xvg_bin_mark_gate_buffer]   = xcl->paint.gate_sbv;
        sg_apply_bindings(&b);
        sg_apply_uniforms(UB_cs_xvg_bin_uniforms, &SG_RANGE(uniforms));
        sg_dispatch((num_tiles + 63) / 64, 1, 1);
    }

    // The painter's dispatch args from the dirty tile count, and the capture paints' args masked by the gate
    {
        sg_apply_pipeline(xvg->pip_bin_args);
        sg_bindings b                               = {0};
        b.views[VIEW_cs_xvg_bin_args_counts_buffer] = xcl->paint.tile_counts_sbv;
        b.views[VIEW_cs_xvg_bin_args_gate_buffer]   = xcl->paint.gate_sbv;
        sg_apply_bindings(&b);
        sg_apply_uniforms(UB_cs_xvg_bin_uniforms, &SG_RANGE(uniforms));
        sg_dispatch(1, 1, 1);
    }

    // The final gate word and the gated args of xvg_command_list_gate_args()
    {
        sg_apply_pipeline(xvg->pip_gate_args);
        sg_bindings b                              = {0};
        b.views[VIEW_cs_xvg_gate_args_gate_buffer] = xcl->paint.gate_sbv;
        sg_apply_bindings(&b);
        sg_apply_uniforms(UB_cs_xvg_bin_uniforms, &SG_RANGE(uniforms));
        sg_dispatch(1, 1, 1);
    }

    sg_end_pass();
}

static void _xvg_paint_overlay_draw(void* uptr)
{
    XVGCommandList* xcl = (XVGCommandList*)uptr;
    XVG*            xvg = xcl->xvg;
    if (xcl->paint.raster_only || xvg->pip_paint_overlay.id == 0 || xcl->paint.tile_counts_sbv.id == 0)
        return;

    const int tiles_x = (xcl->paint.target_size[0] + 15) / 16;
    const int tiles_y = (xcl->paint.target_size[1] + 15) / 16;
    xcl->paint.overlay_frame++;

    // 1 + overlay_frame % 6 keeps u_flash nonzero
    const vs_xvg_paint_overlay_uniforms_t uniforms = {
        .u_target_size = {xcl->paint.target_size[0], xcl->paint.target_size[1]},
        .u_tiles_x     = tiles_x,
        .u_flash       = xcl->paint.overlay_flash ? (int)(1 + xcl->paint.overlay_frame % 6) : 0,
        .u_counter_pos = {xcl->paint.overlay_counter[0], xcl->paint.overlay_counter[1]},
    };

    sg_apply_pipeline(xvg->pip_paint_overlay);
    sg_apply_bindings(&(sg_bindings){.views[VIEW_vs_xvg_paint_overlay_counts] = xcl->paint.tile_counts_sbv});
    sg_apply_uniforms(UB_vs_xvg_paint_overlay_uniforms, &SG_RANGE(uniforms));
    // One instance per tile, then the counter
    sg_draw(0, 4, tiles_x * tiles_y + 1);
}

void xvg_command_paint_overlay(XVGCommandList* xcl, bool flash, int counter_x, int counter_y)
{
    xcl->paint.overlay_flash      = flash;
    xcl->paint.overlay_counter[0] = counter_x;
    xcl->paint.overlay_counter[1] = counter_y;
    xvg_command_custom(xcl, xcl, _xvg_paint_overlay_draw, XVG_LABEL("xvg paint overlay"));
}

void xvg_command_list_force_dirty(XVGCommandList* xcl, const int32_t rect[4])
{
    const unsigned n = xcl->frame.num_dirty_rects;
    XVG_ASSERT(n < XVG_PAINT_DIRTY_RECTS_CAPACITY);
    if (n < XVG_PAINT_DIRTY_RECTS_CAPACITY)
    {
        memcpy(xcl->frame.dirty_rects[n], rect, sizeof(xcl->frame.dirty_rects[n]));
        xcl->frame.num_dirty_rects = n + 1;
    }
    else
    {
        // Out of rects: the last one grows to cover everything, which is always correct
        fprintf(stderr, "[xvg] more than %d forced-dirty rects, repainting every tile\n", XVG_PAINT_DIRTY_RECTS_CAPACITY);
        int32_t* r = xcl->frame.dirty_rects[XVG_PAINT_DIRTY_RECTS_CAPACITY - 1];
        r[0]       = INT32_MIN;
        r[1]       = INT32_MIN;
        r[2]       = INT32_MAX;
        r[3]       = INT32_MAX;
    }
}

void xvg_command_list_gate_open(XVGCommandList* xcl) { xcl->frame.gate_open = true; }

void xvg_command_list_gate_force_dirty(XVGCommandList* xcl, const int32_t rect[4])
{
    const unsigned n = xcl->frame.num_gate_rects;
    XVG_ASSERT(n < XVG_GATE_RECTS_CAPACITY);
    if (n < XVG_GATE_RECTS_CAPACITY)
    {
        memcpy(xcl->frame.gate_rects[n], rect, sizeof(xcl->frame.gate_rects[n]));
        xcl->frame.num_gate_rects = n + 1;
    }
    else
    {
        // Out of rects: the last one grows to cover everything, which is always correct
        fprintf(stderr, "[xvg] more than %d gate rects, repainting every tile while open\n", XVG_GATE_RECTS_CAPACITY);
        int32_t* r = xcl->frame.gate_rects[XVG_GATE_RECTS_CAPACITY - 1];
        r[0]       = INT32_MIN;
        r[1]       = INT32_MIN;
        r[2]       = INT32_MAX;
        r[3]       = INT32_MAX;
    }
}

int xvg_command_list_gate_args(XVGCommandList* xcl, int x, int y, int z)
{
    const unsigned n = xcl->frame.num_gate_args;
    XVG_ASSERT(n < XVG_GATE_ARGS_CAPACITY);
    if (n >= XVG_GATE_ARGS_CAPACITY)
    {
        fprintf(stderr, "[xvg] more than %d gated args\n", XVG_GATE_ARGS_CAPACITY);
        return -1;
    }
    xcl->frame.gate_args[n][0] = x;
    xcl->frame.gate_args[n][1] = y;
    xcl->frame.gate_args[n][2] = z;
    xcl->frame.gate_args[n][3] = 0;
    xcl->frame.num_gate_args   = n + 1;
    return (int)(sizeof(uint32_t) * (4 + 3 * n));
}

void xvg_command_list_begin_frame(XVGCommandList* xcl)
{
    memset(&xcl->frame, 0, sizeof(xcl->frame));
    // Until xvg_command_list_build_paint() says otherwise
    xcl->paint.raster_only = true;
}

// Replays one batch of shapes and text on the raster pipelines, in a pass whose logical size is pass_width x pass_height
static void _xvg_replay_draw(XVGCommandList* xcl, XVGCommandDraw* draw, float pass_width, float pass_height)
{
    XVG* xvg = xcl->xvg;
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
}

// One compute pass painting the dirty tiles of the scene from the items before cutoff. Dispatched indirectly with the
// args binning wrote, so the dirty list never comes back to the CPU: byte 4 of tile_counts, or when gated, byte 4 of
// the gate buffer (the same args, or 0 while the gate is closed)
static void _xvg_paint_tiles(XVGCommandList* xcl, uint32_t cutoff, bool gated)
{
    XVG*      xvg     = xcl->xvg;
    const int tiles_x = (xcl->paint.target_size[0] + 15) / 16;

    sg_bindings b                                  = xcl->paint.bindings;
    b.views[VIEW_cs_xvg_paint_shapes_buffer]      = xcl->shapes_sbv;
    b.views[VIEW_cs_xvg_paint_line_buffer]        = xcl->lines_sbv;
    b.views[VIEW_cs_xvg_paint_text_buffer]        = xcl->text_sbv;
    b.views[VIEW_cs_xvg_paint_draws_buffer]       = xcl->paint.draws_sbv;
    b.views[VIEW_cs_xvg_paint_items_buffer]       = xcl->paint.items_sbv;
    b.views[VIEW_cs_xvg_paint_textures_buffer]    = xcl->paint.textures_sbv;
    b.views[VIEW_cs_xvg_paint_tile_items_buffer]  = xcl->paint.tile_items_sbv;
    b.views[VIEW_cs_xvg_paint_tile_counts_buffer] = xcl->paint.tile_counts_sbv;

    const cs_xvg_paint_uniforms_t uniforms = {
        .u_target_size = {xcl->paint.target_size[0], xcl->paint.target_size[1]},
        .u_tiles_x     = tiles_x,
        .u_item_cutoff = (int)cutoff,
        .u_text_gamma  = {xvg->text_gamma_light, xvg->text_gamma_dark},
        .u_text_raster = (int)xvg->_text_raster_type,
        .u_num_draws   = (int)xcl->paint.num_draws,
    };

    sg_begin_pass(&(sg_pass){.compute = true, .label = XVG_LABEL("xvg paint")});
    sg_apply_pipeline(xvg->pip_paint);
    sg_apply_bindings(&b);
    sg_apply_uniforms(UB_cs_xvg_paint_uniforms, &SG_RANGE(uniforms));
    sg_dispatch_indirect(gated ? xcl->paint.gate_sbo : xcl->paint.tile_counts_sbo, (int)sizeof(uint32_t));
    sg_end_pass();
}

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

    // Compute painter (plan §7 order): binning first, then the commands in order. Scene segments draw nothing; each
    // one's end paints the scene from the items before it, so the passes after it (blur captures, the composite) see
    // the scene as raster replay would have left it. Offscreen passes replay raster where they were recorded
    const bool paint     = !xcl->paint.raster_only;
    sg_image   scene_img = {0};

    // The CPU's half of the gate (plan §7): open if a gated pass's inputs_hash, or their count, differs from last
    // frame's. Then this frame's become last frame's
    {
        const unsigned n          = xcl->frame.num_gated;
        const bool     same_n     = n == xcl->paint.num_gated_prev;
        const int      cmp        = memcmp(xcl->frame.gated_hashes, xcl->paint.gated_hashes_prev, sizeof(uint32_t) * n);
        xcl->frame.gate_open      = xcl->frame.gate_open || !same_n || cmp != 0;
        xcl->paint.num_gated_prev = n;
        memcpy(xcl->paint.gated_hashes_prev, xcl->frame.gated_hashes, sizeof(xcl->frame.gated_hashes));
    }
    // A raster frame draws the whole scene, so the gate is open: write the gate word and gated args on their own
    const bool any_gated = xcl->frame.num_gated > 0 || xcl->frame.num_gate_args > 0;
    if (!paint && any_gated && xcl->paint.gate_sbv.id)
    {
        cs_xvg_bin_uniforms_t uniforms = {.u_gate_open = 1, .u_gate_all = 1};
        uniforms.u_num_gate_args       = (int)xcl->frame.num_gate_args;
        memcpy(uniforms.u_gate_args, xcl->frame.gate_args, sizeof(xcl->frame.gate_args));

        sg_begin_pass(&(sg_pass){.compute = true, .label = XVG_LABEL("xvg gate")});
        sg_apply_pipeline(xvg->pip_gate_args);
        sg_bindings b                              = {0};
        b.views[VIEW_cs_xvg_gate_args_gate_buffer] = xcl->paint.gate_sbv;
        sg_apply_bindings(&b);
        sg_apply_uniforms(UB_cs_xvg_bin_uniforms, &SG_RANGE(uniforms));
        sg_dispatch(1, 1, 1);
        sg_end_pass();
    }
    if (!paint)
    {
        // The scene is drawn raster, so the tile hashes no longer describe it: the next painted frame paints every tile
        xcl->paint.hashed_size[0] = 0;
        xcl->paint.hashed_size[1] = 0;
    }
    if (paint)
    {
        // Effects (plan §6), before anything samples them. Each changed one is cleared to transparent in its region,
        // then drawn with the viewport placing its device rect on that region. The scissor keeps it there
        bool any_render = false;
        for (unsigned i = 0; i < xcl->paint.num_effects; i++)
            any_render = any_render || xcl->paint.effects[i].render;
        if (any_render)
        {
            sg_begin_pass(&(sg_pass){
                .action.colors[0]     = {.load_action = SG_LOADACTION_LOAD, .store_action = SG_STOREACTION_STORE},
                .attachments.colors[0] = xcl->paint.effects_att,
                .label                 = XVG_LABEL("xvg effects"),
            });
            for (unsigned i = 0; i < xcl->paint.num_effects; i++)
            {
                const XVGPaintEffect* fx = &xcl->paint.effects[i];
                if (!fx->render)
                    continue;
                const int w = fx->dst[2] - fx->dst[0];
                const int h = fx->dst[3] - fx->dst[1];
                sg_apply_viewport(fx->src[0], fx->src[1], w, h, true);
                sg_apply_scissor_rect(fx->src[0], fx->src[1], w, h, true);
                sg_apply_pipeline(xvg->pip_effect_clear);
                sg_draw(0, 3, 1);

                sg_apply_viewport(
                    fx->src[0] - fx->dst[0],
                    fx->src[1] - fx->dst[1],
                    xcl->paint.target_size[0],
                    xcl->paint.target_size[1],
                    true);
                const XVGCommandCustom* custom = &xcl->commands[fx->cmd_idx].custom;
                custom->func(custom->uptr);
            }
            sg_end_pass();
        }

        xvg_command_list_bin_paint(xcl);

        scene_img = sg_query_view_desc(xcl->paint.bindings.views[VIEW_cs_xvg_paint_scene]).storage_image.image;
    }
    bool in_scene = false; // In a scene segment while painting: its draws aren't replayed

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
            if (p->skip)
            {
                // Unchanged offscreen pass (xvg_command_end_pass()): jump to its end pass, which then moves on past it.
                // Only custom draws and scissors lie between, none of which run outside a pass
                int next = cmd->next_idx;
                while (next > 0 && next < XVG_ARRLEN(xcl->commands) && xcl->commands[next].type != XVG_CMD_END_PASS)
                    next = xcl->commands[next].next_idx;
                XVG_ASSERT(next > 0 && next < XVG_ARRLEN(xcl->commands));
                cmd_idx = next > 0 && next < XVG_ARRLEN(xcl->commands) ? xcl->commands[next].next_idx : 0;
                ncommands++;
                continue;
            }
            pass_width  = p->width;
            pass_height = p->height;
            if (paint)
            {
                sg_view col = xcl->passes[p->pass_idx].attachments.colors[0];
                in_scene    = col.id && sg_query_view_desc(col).color_attachment.image.id == scene_img.id;
            }
            sg_begin_pass(&xcl->passes[p->pass_idx]);
            break;
        }
        case XVG_CMD_END_PASS:
        {
            sg_end_pass();
            // A scene segment ending just before a gated pass is that pass's capture paint: it dispatches from the
            // gated args, so a closed gate paints nothing there
            const int  next  = cmd->next_idx;
            const bool gated = next > 0 && next < XVG_ARRLEN(xcl->commands) &&
                               xcl->commands[next].type == XVG_CMD_CUSTOM_PASS && xcl->commands[next].custom_pass.gated;
            if (in_scene)
                _xvg_paint_tiles(xcl, cmd->endPass.paint_cutoff, gated);
            in_scene = false;
            break;
        }
        case XVG_CMD_SET_SCISSOR:
        {
            XVGCommandSetScissor* s = &cmd->scissor;
            sg_apply_scissor_rect(s->x, s->y, s->w, s->h, true);
            break;
        }
        case XVG_CMD_CUSTOM:
        {
            XVGCommandCustom* custom = &cmd->custom;
            // Tracked ones are effects, drawn before the painter. xvg_command_list_build_paint() marks frames with
            // untracked ones raster_only
            XVG_ASSERT(!in_scene || custom->tracked);
            if (in_scene)
                break;
            custom->func(custom->uptr);
            break;
        }
        case XVG_CMD_CUSTOM_PASS:
        {
            XVGCommandCustomPass* custom = &cmd->custom_pass;
            custom->func(custom->uptr);
            break;
        }
        case XVG_CMD_DRAW:
            if (in_scene)
                break;
            num_batch_groups++;
            _xvg_replay_draw(xcl, &cmd->draw, pass_width, pass_height);
            break;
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
// xvg_shaders_v2.glsl: tile-binned compute renderer. Layout of every buffer and binding is in the design doc, §12.
//
// Blocks shared by the programs:
//   xvg2_common  item struct, defines and unpacking helpers. Every program
//   xvg2_fnv     the FNV-1a fold for item and tile hashes
//   xvg2_frame   uniform block 0. Every program
//   xvg2_segments the line segment buffer, view slot 1
//   xvg2_sdf     xvg_eval_item and the textures and samplers it reads. Paint only.
//                Include it after xvg2_common, xvg2_frame and xvg2_segments

@module xvg2

@block xvg2_common
#define XVG_TILE_SIZE          16
#define XVG_REGION_TILES       8                                // coarse region edge, tiles
#define XVG_ITEMS_CAPACITY     8192
#define XVG_BITSET_WORDS       (XVG_ITEMS_CAPACITY / 32)        // per region
#define XVG_TILE_LIST_CAPACITY 128                              // record ids per tile
#define XVG_TILE_LIST_WORDS    (1 + XVG_TILE_LIST_CAPACITY / 2) // count, then ids as u16 pairs
#define XVG_CAPTURES_CAPACITY  8
#define XVG_ARGS_WORDS         64
#define XVG_ARGS_CAPTURE_DISPATCH 3  // word of capture 0's dispatch args, 3 words per capture
#define XVG_ARGS_CAPTURE_DRAW     27 // word of capture 0's blur draw args, 4 words per capture
#define XVG_BLUR_DRAW_VERTICES    6  // vertices per blur chain draw: one quad as two triangles
#define XVG_PREP_THREADS       64
#define XVG_BIN_THREADS        64
#define XVG_COMPARE_THREADS    (XVG_REGION_TILES * XVG_REGION_TILES) // one per tile of a coarse region

// 80 bytes, device pixels. Must match XVG2Item in xvg_v2.h
struct xvg_item
{
    vec2 topleft;
    vec2 bottomright;

    uint clip_xy; // int16 x 2
    uint clip_wh; // uint16 x 2
    uint kind;    // shape type 5 | colour type 3 | tex slot 5 | sampler 1 | text coverage 1 | lcd 1 | layer 8 | stroke x8 8
    uint param;   // border radii (unorm4x8) / arc rotate+range (unorm2x16) / round-line stroke offsets

    uint tex_xy;  // int16 x 2, texels
    uint tex_wh;  // texels: w 16 | h 15 | premultiplied image fill 1
    uint aux;     // line plots: first | count << 16 into the line segments. Round lines: 1 if descending
    uint colour1;

    uint colour2;
    vec2 gradient_a;
    vec2 gradient_b;
    uint rank;
};

struct xvg_word
{
    uint v;
};

// item_info[sorted]. Tile range is tx | ty << 16, half-open; dead items have tx0 >= tx1
struct xvg_info
{
    uint tile_min;
    uint tile_max;
    uint hash;
    uint record; // index into items[]
};

// Same values as XVGShapeType and XVGColourType in xvg.h. 0 is the sharp rectangle (and glyphs): no SDF
#define XVG_SHAPE_RECTANGLE_FILL        1
#define XVG_SHAPE_RECTANGLE_STROKE      2
#define XVG_SHAPE_CIRCLE_FILL           3
#define XVG_SHAPE_CIRCLE_STROKE         4
#define XVG_SHAPE_TRIANGLE_FILL         5
#define XVG_SHAPE_TRIANGLE_STROKE       6
#define XVG_SHAPE_PIE_FILL              7
#define XVG_SHAPE_PIE_STROKE            8
#define XVG_SHAPE_ARC_ROUND_STROKE      9
#define XVG_SHAPE_ARC_BUTT_STROKE       10
#define XVG_SHAPE_LINE_ROUND            11
#define XVG_SHAPE_LINE_PLOT             12
#define XVG_SHAPE_LINE_PLOT_FILL_TOP    13
#define XVG_SHAPE_LINE_PLOT_FILL_BOTTOM 14

#define XVG_COLOUR_SOLID           0
#define XVG_COLOUR_LINEAR_GRADIENT 1
#define XVG_COLOUR_RADIAL_GRADIENT 2
#define XVG_COLOUR_CONIC_GRADIENT  3
#define XVG_COLOUR_DROP_SHADOW     4
#define XVG_COLOUR_INNER_SHADOW    5

// Bits of xvg_item.kind (§12.2)
uint  xvg_item_shape(xvg_item it)       { return it.kind & 31u; }
uint  xvg_item_colour_type(xvg_item it) { return (it.kind >> 5) & 7u; }
uint  xvg_item_tex_slot(xvg_item it)    { return (it.kind >> 8) & 31u; } // 0 = none, 1-16
uint  xvg_item_sampler(xvg_item it)     { return (it.kind >> 13) & 1u; } // 0 = linear, 1 = nearest
bool  xvg_item_text(xvg_item it)        { return ((it.kind >> 14) & 1u) != 0u; }
bool  xvg_item_lcd(xvg_item it)         { return ((it.kind >> 15) & 1u) != 0u; }
uint  xvg_item_layer(xvg_item it)       { return (it.kind >> 16) & 255u; }
float xvg_item_stroke(xvg_item it)      { return float(it.kind >> 24) * (1.0 / 8.0); } // px

ivec2 xvg_unpack_i16x2(uint v) { return ivec2(int(v << 16) >> 16, int(v) >> 16); }
ivec2 xvg_unpack_u16x2(uint v) { return ivec2(int(v & 0xffffu), int(v >> 16)); }

// x0 y0 x1 y1, device px, half-open
ivec4 xvg_item_clip(xvg_item it)
{
    ivec2 xy = xvg_unpack_i16x2(it.clip_xy);
    ivec2 wh = xvg_unpack_u16x2(it.clip_wh);
    return ivec4(xy, xy + wh);
}

// Line plots: first segment and count
uvec2 xvg_item_segments(xvg_item it) { return uvec2(it.aux & 0xffffu, it.aux >> 16); }
@end

@block xvg2_fnv
#define XVG_FNV_SEED 2166136261u

uint xvg_fnv(uint h, uint word)
{
    return (h ^ word) * 16777619u;
}
@end

@block xvg2_frame
// Uniform slot 0, every program (§12.4). Tables are packed four to a vector: entry i is a[i >> 2][i & 3]
layout(binding=0) uniform xvg_frame {
    ivec4 u_target;          // width px, height px, tiles_x, tiles_y
    ivec4 u_grid;            // regions_x, regions_y, item count, capture count
    ivec4 u_flags;           // force_all, visualise, frame counter, write alpha
    vec4  u_text_gamma;      // xy = light, dark. z = backing scale (device px per logical px)
    vec4  u_texture_size[8]; // texels of texture view s in [s >> 1].xy (even s) or .zw (odd s)
    ivec4 u_layer_base[64];
    vec4  u_layer_opacity[64];
    ivec4 u_capture_src[8];  // x0 y0 x1 y1, device px, half-open
    ivec4 u_capture_dst[8];
    ivec4 u_capture_layer[2];
    ivec4 u_capture_out[8];  // xy = dst_xy in the output image, z = output storage view id, w = 0
};

float xvg_layer_opacity(uint layer) { return u_layer_opacity[layer >> 2][layer & 3u]; }
@end

@block xvg2_segments
// View slot 1 (§12.5). Line plots read [first, first + count) of it
struct xvg_line_segment {
    float y;
};

layout(binding=1) readonly buffer xvg_line_segments_sb {
    xvg_line_segment line_buffer[];
};
@end

@block xvg2_sdf
// View slots 12-27, sampler slots 0-1 (§12.5)
layout(binding=12) uniform texture2D xvg_tex0;
layout(binding=13) uniform texture2D xvg_tex1;
layout(binding=14) uniform texture2D xvg_tex2;
layout(binding=15) uniform texture2D xvg_tex3;
layout(binding=16) uniform texture2D xvg_tex4;
layout(binding=17) uniform texture2D xvg_tex5;
layout(binding=18) uniform texture2D xvg_tex6;
layout(binding=19) uniform texture2D xvg_tex7;
layout(binding=20) uniform texture2D xvg_tex8;
layout(binding=21) uniform texture2D xvg_tex9;
layout(binding=22) uniform texture2D xvg_tex10;
layout(binding=23) uniform texture2D xvg_tex11;
layout(binding=24) uniform texture2D xvg_tex12;
layout(binding=25) uniform texture2D xvg_tex13;
layout(binding=26) uniform texture2D xvg_tex14;
layout(binding=27) uniform texture2D xvg_tex15;
layout(binding=0) uniform sampler xvg_smp_linear;
layout(binding=1) uniform sampler xvg_smp_nearest;

// 'slot' is the item's tex slot, 1-16. Separate texture bindings can't be indexed portably, so every slot is
// spelled out. Compute has no derivatives, so always mip 0
#define XVG_SAMPLE(i, tex) \
    if (slot == i) \
        return nearest != 0u ? textureLod(sampler2D(tex, xvg_smp_nearest), uv, 0.0) \
                             : textureLod(sampler2D(tex, xvg_smp_linear), uv, 0.0);

vec4 xvg_sample(uint slot, uint nearest, vec2 uv)
{
    XVG_SAMPLE(1u, xvg_tex0)
    XVG_SAMPLE(2u, xvg_tex1)
    XVG_SAMPLE(3u, xvg_tex2)
    XVG_SAMPLE(4u, xvg_tex3)
    XVG_SAMPLE(5u, xvg_tex4)
    XVG_SAMPLE(6u, xvg_tex5)
    XVG_SAMPLE(7u, xvg_tex6)
    XVG_SAMPLE(8u, xvg_tex7)
    XVG_SAMPLE(9u, xvg_tex8)
    XVG_SAMPLE(10u, xvg_tex9)
    XVG_SAMPLE(11u, xvg_tex10)
    XVG_SAMPLE(12u, xvg_tex11)
    XVG_SAMPLE(13u, xvg_tex12)
    XVG_SAMPLE(14u, xvg_tex13)
    XVG_SAMPLE(15u, xvg_tex14)
    XVG_SAMPLE(16u, xvg_tex15)
    return vec4(1);
}
#undef XVG_SAMPLE

// Glyph atlases live in slots 1-8 (§2). Integer texel coords, like v1's text shaders: normalised coords
// aren't reliable enough to land on the texel we want
#define XVG_FETCH(i, tex) \
    if (slot == i) \
        return texelFetch(sampler2D(tex, xvg_smp_nearest), texel, 0);

vec4 xvg_fetch_atlas(uint slot, ivec2 texel)
{
    XVG_FETCH(1u, xvg_tex0)
    XVG_FETCH(2u, xvg_tex1)
    XVG_FETCH(3u, xvg_tex2)
    XVG_FETCH(4u, xvg_tex3)
    XVG_FETCH(5u, xvg_tex4)
    XVG_FETCH(6u, xvg_tex5)
    XVG_FETCH(7u, xvg_tex6)
    XVG_FETCH(8u, xvg_tex7)
    return vec4(0);
}
#undef XVG_FETCH

// Our render targets are UNORM, so blending happens on sRGB-encoded values, not linear light. That makes light text
// on dark too thin and dark text on light too heavy, and leaves LCD colour fringes. We can't blend in linear space
// without knowing the background, so reshape the coverage instead, so gamma-space blending lands where linear
// blending would have:
//   light text on dark: cov' = cov^(1/gamma)           (exact for white on black)
//   dark text on light: cov' = 1 - (1 - cov)^(1/gamma) (exact for black on white)
// and mix the two by the text's luminance. Assumes the background contrasts with the text.
// 'gamma' is u_text_gamma.xy: the first curve's and the second's. 1.0 leaves coverage as it is
vec3 xvg_text_coverage(vec3 cov, float text_luma, vec2 gamma)
{
    vec3 light = pow(cov, vec3(1.0 / gamma.x));
    vec3 dark  = vec3(1.0) - pow(vec3(1.0) - cov, vec3(1.0 / gamma.y));
    return mix(dark, light, text_luma);
}

#define PI 3.141592653589793

// The MIT License
// Copyright © 2017 Inigo Quilez
// Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions: The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

// b.x = half width
// b.y = half height
// r.x = roundness top-right  
// r.y = roundness boottom-right
// r.z = roundness top-left
// r.w = roundness bottom-left
float sdRoundBox(in vec2 p, in vec2 b, in vec4 r)
{
    r.xy = (p.x>0.0)?r.xy : r.zw;
    r.x  = (p.y>0.0)?r.x  : r.y;
    vec2 q = abs(p)-b+r.x;
    return min(max(q.x,q.y),0.0) + length(max(q,0.0)) - r.x;
}

// (r is half the base)
float sdEquilateralTriangle( in vec2 p, in float r )
{
    const float k = sqrt(3.0);
    p.x = abs(p.x);
    p -= vec2(0.5,0.5*k)*max(p.x+k*p.y,0.0);
    p -= vec2(clamp(p.x,-r,r),-r/k );
    return length(p)*sign(-p.y);
}

// c is the sin/cos of the angle. r is the radius
float sdPie( in vec2 p, in vec2 c, in float r )
{
    p.x = abs(p.x);
    float l = length(p) - r;
	float m = length(p - c*clamp(dot(p,c),0.0,r) );
    return max(l,m*sign(c.y*p.x-c.x*p.y));
}

// sc is the sin/cos of the aperture
float sdArc( in vec2 p, in vec2 sc, in float ra, float rb )
{
    p.x = abs(p.x);
    return ((sc.y*p.x>sc.x*p.y) ? length(p-sc*ra) : 
                                  abs(length(p)-ra)) - rb;
}

float sdRing( in vec2 p, in vec2 n, in float r, float th )
{
    p.x = abs(p.x);
    p = mat2x2(-n.x,-n.y,n.y,-n.x)*p;
    return max( abs(length(p)-r)-th*0.5,
                length(vec2(p.x,max(0.0,abs(r-p.y)-th*0.5)))*sign(p.x) );
}

float sdSegment(in vec2 p, in vec2 a, in vec2 b)
{
    vec2  ba = b - a;
    vec2  pa = p - a;
    float h  = clamp(dot(pa, ba) / dot(ba, ba), 0.0, 1.0);
    return length(pa - h * ba);
}

// One item at one pixel. 'px' is the pixel centre in device px (pixel + 0.5). Returns premultiplied colour;
// 'coverage' is the per-channel alpha the paint multiplies its transmittance by (vec3(alpha) for shapes and grey
// glyphs, one per channel for LCD glyphs, whose returned .a is then only their mean).
// Steps 1-3 of the per-item work (§4): rect and clip reject, the vs_xvg_shapes setup, the fs_xvg_shapes body.
// The setup and body are v1's with only their inputs changed: p and texcoord come from 'px' instead of
// interpolation, and the packed fields come from xvg_item
vec4 xvg_eval_item(xvg_item vert, vec2 px, out vec3 coverage)
{
    coverage = vec3(0);

    // [1. Rect and clip reject] v1's rasteriser covered the pixel centres inside the rect
    {
        vec4 clip    = vec4(xvg_item_clip(vert));
        bool outside = any(lessThan(px, vert.topleft)) || any(greaterThanEqual(px, vert.bottomright))
                    || any(lessThan(px, clip.xy)) || any(greaterThanEqual(px, clip.zw));
        if (outside)
            return vec4(0);
    }

    // [Glyph] vs_xvg_text + fs_xvg_text_singlechannel / _multichannel. The rect is the glyph's atlas cell at 1
    // texel per device px, so the texel is the atlas origin plus the pixel's offset into the rect. Grey atlases
    // spread .r over all three channels, LCD atlases keep one coverage per channel, so with per-channel
    // transmittance in the paint both come out as v1's single- and dual-source blends did
    if (xvg_item_text(vert))
    {
        vec2 uv       = (px - vert.topleft) / (vert.bottomright - vert.topleft);
        vec2 texcoord = mix(vec2(xvg_unpack_i16x2(vert.tex_xy)),
                            vec2(xvg_unpack_i16x2(vert.tex_xy) + xvg_unpack_u16x2(vert.tex_wh & 0x7fffffffu)), uv);
        vec4 pixel_coverages = xvg_fetch_atlas(xvg_item_tex_slot(vert), ivec2(texcoord));

        vec4 colour = unpackUnorm4x8(vert.colour1).abgr;
        // Rec. 709 weights on the sRGB-encoded colour. Picks the coverage curve in xvg_text_coverage(), once per glyph
        float text_luma = dot(colour.rgb, vec3(0.2126, 0.7152, 0.0722));

        vec3 cov = xvg_item_lcd(vert) ? pixel_coverages.rgb : pixel_coverages.rrr;
        cov      = xvg_text_coverage(cov, text_luma, u_text_gamma.xy);

        // Premultiplied. v1 multichannel: src = colour.rgb * a * cov, src1 = a * cov. Layer opacity scales alpha (§5)
        float a  = colour.a * xvg_layer_opacity(xvg_item_layer(vert));
        coverage = a * cov;
        return vec4(colour.rgb * coverage, dot(coverage, vec3(1.0 / 3.0)));
    }

    // [2. Per-item setup] vs_xvg_shapes. Its flat outputs are locals here
    vec2  p;
    vec2  texcoord;
    uint  tex_idx;
    uint  sdf_type;
    uint  grad_type;
    uint  buffer_idx_range;
    vec2  aux_range = vec2(0); // v1's unpacked buffer_idx_range: first, end
    float px_scale;
    float px_inc = 0;
    float feather;
    float stroke_width;
    vec4  borderradius_arcpie;
    uint  colour1;
    uint  colour2;
    vec2  gradient_a = vec2(0);
    vec2  gradient_b = vec2(0);
    {
        float vw = vert.bottomright.x - vert.topleft.x;
        float vh = vert.bottomright.y - vert.topleft.y;

        // What the rasteriser interpolated: 0-1 across the rect, y down
        vec2 uv = (px - vert.topleft) / vec2(vw, vh);

        p        = vec2(uv.x * 2 - 1, 1 - uv.y * 2);
        px_scale = vw / vh;

        tex_idx   = xvg_item_tex_slot(vert);
        sdf_type  = xvg_item_shape(vert);
        grad_type = xvg_item_colour_type(vert);
        feather   = 2.0 * u_text_gamma.z / vh; // v1: 1 logical px

        float stroke_width_px = xvg_item_stroke(vert);
        stroke_width = px_scale * 2 * stroke_width_px / vw;

        vec2 texcoords_xy = vec2(xvg_unpack_i16x2(vert.tex_xy));
        // Bit 31 is the premultiplied flag, not part of the height
        vec2 texcoords_rb = vec2(xvg_unpack_u16x2(vert.tex_wh & 0x7fffffffu)) + texcoords_xy;

        vec2 texture_size = vec2(1);
        if (tex_idx != 0u)
        {
            uint s       = tex_idx - 1u;
            vec4 sizes   = u_texture_size[s >> 1];
            texture_size = (s & 1u) != 0u ? sizes.zw : sizes.xy;
        }
        texcoords_xy = texcoords_xy / texture_size;
        texcoords_rb = texcoords_rb / texture_size;

        texcoord = mix(texcoords_xy, texcoords_rb, uv);

        borderradius_arcpie = vec4(0);
        if (sdf_type == XVG_SHAPE_RECTANGLE_FILL
        ||  sdf_type == XVG_SHAPE_RECTANGLE_STROKE
        ||  sdf_type == XVG_SHAPE_LINE_PLOT
        ||  sdf_type == XVG_SHAPE_LINE_PLOT_FILL_TOP
        ||  sdf_type == XVG_SHAPE_LINE_PLOT_FILL_BOTTOM
            )
        {
            // Radii are logical px, as v1 stores them: scaled to device px here so they keep v1's 0-255 range
            borderradius_arcpie = (unpackUnorm4x8(vert.param) * 255 * u_text_gamma.z) / vec4(vh * 0.5);
        }

        if (sdf_type == XVG_SHAPE_TRIANGLE_FILL
        ||  sdf_type == XVG_SHAPE_TRIANGLE_STROKE
        ||  sdf_type == XVG_SHAPE_PIE_FILL
        ||  sdf_type == XVG_SHAPE_PIE_STROKE
        ||  sdf_type == XVG_SHAPE_ARC_ROUND_STROKE
        ||  sdf_type == XVG_SHAPE_ARC_BUTT_STROKE
        )
        {
            vec2 arcpie   = 2 * PI * unpackUnorm2x16(vert.param);
            borderradius_arcpie.xy = vec2(cos(arcpie.x), sin(arcpie.x));
            borderradius_arcpie.zw = vec2(sin(arcpie.y), cos(arcpie.y));
        }

        // v1 passed these through snorm2x16 varyings, which clamp to -1..1
        borderradius_arcpie = clamp(borderradius_arcpie, -1.0, 1.0);
        colour1 = vert.colour1;
        colour2 = vert.colour2;

        buffer_idx_range = vert.aux;
        if (sdf_type == XVG_SHAPE_LINE_PLOT
        ||  sdf_type == XVG_SHAPE_LINE_ROUND
        ||  sdf_type == XVG_SHAPE_LINE_PLOT_FILL_TOP
        ||  sdf_type == XVG_SHAPE_LINE_PLOT_FILL_BOTTOM
        )
        {
            uvec2 segments   = xvg_item_segments(vert);
            vec2 range       = vec2(segments.x, segments.x + segments.y);
            aux_range        = range;
            px_inc           = 2.0 / max(range.y - range.x, 1.0);
        }

        if (grad_type == XVG_COLOUR_LINEAR_GRADIENT)
        {
            gradient_a = (vert.gradient_a - vert.topleft) / vec2(vw, vh); // stop 1 xy
            gradient_b = (vert.gradient_b - vert.topleft) / vec2(vw, vh); // stop 2 xy
        }
        if (grad_type == XVG_COLOUR_RADIAL_GRADIENT)
        {
            gradient_a = (vert.gradient_a - vert.topleft) / vec2(vw, vh); // stop 2 cx,cy
            gradient_b = vec2(vw, vh) / vert.gradient_b;                  // stop 1 radius
        }
        if (grad_type == XVG_COLOUR_CONIC_GRADIENT)
        {
            float rotation = vert.gradient_a.x* 2 * PI;      // turns to radians
            gradient_a = vec2(cos(rotation), sin(rotation)); // rotation
            gradient_b = vert.gradient_b;                    // range (turns)
        }
        if (grad_type == XVG_COLOUR_DROP_SHADOW || grad_type == XVG_COLOUR_INNER_SHADOW)
        {
            gradient_a = vert.gradient_a / vec2(-vw, vh); // translate x/y
            gradient_b = vert.gradient_b / vh;            // blur radius & spread
        }
    }

    // [3. Shape and colour] fs_xvg_shapes
    vec4 col = vec4(1);
    if (tex_idx != 0u)
        col = xvg_sample(tex_idx, xvg_item_sampler(vert), texcoord);

    vec2 p_scale = vec2(px_scale, 1);
    float shape = 1;

    if (sdf_type == XVG_SHAPE_RECTANGLE_FILL)
    {
        vec2 b = p_scale;
        float d = sdRoundBox(p * p_scale, b, borderradius_arcpie);
        shape = smoothstep(feather, 0, d + feather * 0.5);
    }
    if (sdf_type == XVG_SHAPE_RECTANGLE_STROKE)
    {
        vec2 b = p_scale;
        float d = sdRoundBox(p * p_scale, b, borderradius_arcpie);
        // Clamp the AA band to the stroke width itself: if feather stays fixed while the
        // stroke gets thinner than it, the outer/inner ramps overlap and the stroke never
        // reaches full opacity (and bleeds into neighbouring pixels).
        float aa = min(feather, stroke_width);
        float outer = smoothstep(aa, 0, d + aa * 0.5);
        float inner = smoothstep(aa, 0, d + stroke_width + aa * 0.5);
        shape = outer - inner;
    }
    if (sdf_type == XVG_SHAPE_CIRCLE_FILL)
    {
        float d = 1 - length(p);
        float outer = smoothstep(0, feather, d + feather * 0.5);
        shape = outer;
    }
    if (sdf_type == XVG_SHAPE_CIRCLE_STROKE)
    {
        float d = 1 - length(p);
        float aa = min(feather, stroke_width);
        float outer = smoothstep(0, aa, d + aa * 0.5);
        float inner = smoothstep(0, aa, d + aa * 0.5 - stroke_width);
        shape = outer - inner;
    }
    if (sdf_type == XVG_SHAPE_TRIANGLE_FILL)
    {
        vec2 p2 = vec2(p.x * borderradius_arcpie.x - p.y * borderradius_arcpie.y,
                       p.x * borderradius_arcpie.y + p.y * borderradius_arcpie.x);
        float d = sdEquilateralTriangle(p2, 0.86);
        float outer = smoothstep(feather, 0, d + feather * 0.5);
        shape = outer;
    }
    if (sdf_type == XVG_SHAPE_TRIANGLE_STROKE)
    {
        vec2 p2 = vec2(p.x * borderradius_arcpie.x - p.y * borderradius_arcpie.y,
                       p.x * borderradius_arcpie.y + p.y * borderradius_arcpie.x);
        float d = sdEquilateralTriangle(p2, 0.86);
        float aa = min(feather, stroke_width);
        float outer = smoothstep(aa, 0, d + aa * 0.5);
        float inner = smoothstep(aa, 0, d + aa * 0.5 + stroke_width);
        shape = outer - inner;
    }
    if (sdf_type == XVG_SHAPE_PIE_FILL)
    {
        vec2 p2 = vec2(p.x * borderradius_arcpie.x - p.y * borderradius_arcpie.y,
                       p.x * borderradius_arcpie.y + p.y * borderradius_arcpie.x);
        float d = sdPie(p2, borderradius_arcpie.zw, 1.0);
        float outer = smoothstep(feather, 0, d + feather * 0.5);
        shape = outer;
    }
    if (sdf_type == XVG_SHAPE_PIE_STROKE)
    {
        vec2 p2 = vec2(p.x * borderradius_arcpie.x - p.y * borderradius_arcpie.y,
                       p.x * borderradius_arcpie.y + p.y * borderradius_arcpie.x);
        float d = sdPie(p2, borderradius_arcpie.zw, 1.0);
        float aa = min(feather, stroke_width);
        float outer = smoothstep(aa, 0, d + aa * 0.5);
        float inner = smoothstep(aa, 0, d + aa * 0.5 + stroke_width);
        shape = outer - inner;
    }
    if (sdf_type == XVG_SHAPE_ARC_ROUND_STROKE)
    {
        vec2 p2 = vec2(p.x * borderradius_arcpie.x - p.y * borderradius_arcpie.y,
                       p.x * borderradius_arcpie.y + p.y * borderradius_arcpie.x);
        float d = sdArc(p2, borderradius_arcpie.zw, 1.0 - stroke_width, stroke_width);
        // sdArc already encodes distance-to-centerline minus half-thickness, so this only
        // needs feather <= 2*stroke_width to hit full opacity; clamp for very thin strokes.
        float aa = min(feather, stroke_width * 2);
        float outer = smoothstep(aa, 0, d + aa * 0.5);
        shape = outer;
    }
    if (sdf_type == XVG_SHAPE_ARC_BUTT_STROKE)
    {
        vec2 p2 = vec2(p.x * borderradius_arcpie.x - p.y * borderradius_arcpie.y,
                       p.x * borderradius_arcpie.y + p.y * borderradius_arcpie.x);
        float d = sdRing(p2, borderradius_arcpie.zw, 1.0 - stroke_width, stroke_width*2);
        float aa = min(feather, stroke_width * 2);
        float outer = smoothstep(aa, 0, d + aa * 0.5);
        shape = outer;
    }
    if (sdf_type == XVG_SHAPE_LINE_ROUND)
    {
        vec2 p2  = p * p_scale;

        vec2 pt0 = vec2(-px_scale + stroke_width * 2,
            (buffer_idx_range == 0) ?  (1 - stroke_width * 2) : (-1 + stroke_width * 2));
        vec2 pt1 = vec2(px_scale - stroke_width * 2,
            (buffer_idx_range == 0) ? (-1 + stroke_width * 2) : (1 - stroke_width * 2));

        float d  = sdSegment(p2, pt0, pt1) - stroke_width;
        float aa = min(feather, stroke_width * 2);
        d        = smoothstep(aa, 0, d + aa * 0.5);
        shape = d;
    }
    if (sdf_type == XVG_SHAPE_LINE_PLOT)
    {
        // Read buffer data

        vec2 range = aux_range;

        float buffer_idx = mix(range.x, range.y, p.x * 0.5 + 0.5);

        // TODO: We read 5 samples to deal with macOS backingScaleFactor nonsense. Windows and Linux don't do this.
        // It might be worth making a macro just for mac so those devices can read 5 samples, and others can read 3.

        // A fragment only ever tests against segments built from buffer samples near its own
        // column - unlike the vertical extent (tested in full via p.y), sideways reach is
        // bounded by how many indices we look. Near-horizontal stretches don't care (their
        // stroke width is expressed mostly vertically), but near-vertical ones express their
        // width mostly sideways, so reach must cover at least half the stroke width in x or
        // the stroke comes out looking thinner than configured on steep stretches of the curve.
        float index_spacing = px_inc * px_scale; // p_iso-space width covered by one buffer index step
        float reach = clamp(ceil((stroke_width * 0.5) / max(index_spacing, 1e-6)), 2.0, 16.0);

        // If we pad the storage buffer by 1 on each side with real values, then we can get nicer looking clipped edges
        float idx          = min(buffer_idx,         range.y - 1);
        float idx_prev1    = max(buffer_idx - 1,     range.x);
        float idx_prev_far = max(buffer_idx - reach, range.x);
        float idx_next1    = min(buffer_idx + 1,     range.y - 1);
        float idx_next_far = min(buffer_idx + reach, range.y - 1);

        float line_y          = line_buffer[int(idx)].y;
        float line_y_prev1    = line_buffer[int(idx_prev1)].y;
        float line_y_prev_far = line_buffer[int(idx_prev_far)].y;
        float line_y_next1    = line_buffer[int(idx_next1)].y;
        float line_y_next_far = line_buffer[int(idx_next_far)].y;

        line_y          = line_y          * 2 - 1;
        line_y_prev1    = line_y_prev1    * 2 - 1;
        line_y_prev_far = line_y_prev_far * 2 - 1;
        line_y_next1    = line_y_next1    * 2 - 1;
        line_y_next_far = line_y_next_far * 2 - 1;

        // Technically makes the line less accurate, but it helps top half the stroke width getting cropped at the top & bottom edges of the rectangle.
        // Might remove later if this causes other issues...
        float stroke_scale = 1 - stroke_width;
        line_y          *= stroke_scale;
        line_y_prev1    *= stroke_scale;
        line_y_prev_far *= stroke_scale;
        line_y_next1    *= stroke_scale;
        line_y_next_far *= stroke_scale;

        // build points, aspect-corrected so distance is isotropic (1 unit == vh*0.5 px on both axes).
        // Without this, stroke width varies with segment angle since p.x and p.y otherwise represent
        // different pixel scales (the rect is usually wider than it is tall).
        vec2 p_iso = p * p_scale;
        vec2 a_far = vec2((p.x - px_inc * reach) * px_scale, line_y_prev_far);
        vec2 a1    = vec2((p.x - px_inc)         * px_scale, line_y_prev1);
        vec2 b     = vec2( p.x                   * px_scale, line_y);
        vec2 c1    = vec2((p.x + px_inc)         * px_scale, line_y_next1);
        vec2 c_far = vec2((p.x + px_inc * reach) * px_scale, line_y_next_far);

        // The two 1-pixel-long inner segments trace the curve accurately close to the sample
        // point; the two outer segments reach out to `reach` so the distance field stays
        // continuous (no under-covered stroke) at joints and on steep/near-vertical stretches.
        float d = sdSegment(p_iso, a1, b);
        d = min(d, sdSegment(p_iso, b, c1));
        d = min(d, sdSegment(p_iso, a_far, a1));
        d = min(d, sdSegment(p_iso, c1, c_far));

        float f = min(feather, stroke_width);

        shape = smoothstep(f, 0, d - stroke_width * 0.5 + f * 0.5);
        shape = clamp(shape, 0, 1);

        // Crop with rounded rectange
        vec2  crop_b = p_scale;
        float crop_d = sdRoundBox(p * p_scale, crop_b, borderradius_arcpie);
        float crop_shape = smoothstep(feather, 0, crop_d + feather * 0.5);

        shape *= crop_shape;
    }
    if (sdf_type == XVG_SHAPE_LINE_PLOT_FILL_TOP || sdf_type == XVG_SHAPE_LINE_PLOT_FILL_BOTTOM)
    {
        vec2 range = aux_range;
        float buffer_idx = mix(range.x, range.y, p.x * 0.5 + 0.5);
        float idx      = min(buffer_idx,     range.y - 1);
        float line_y      = line_buffer[int(idx)].y;

        float uv_y = p.y * 0.5 + 0.5;

        bool should_fill = sdf_type == XVG_SHAPE_LINE_PLOT_FILL_TOP ? uv_y < line_y : uv_y > line_y;
        shape = should_fill ? 1.0 : 0.0;
    }


    float t = 0;
    if (grad_type == XVG_COLOUR_LINEAR_GRADIENT)
    {
        vec2 uv_norm = vec2(p.x * 0.5 + 0.5,  p.y * -0.5 + 0.5);

        vec2 v  = gradient_a - gradient_b;
        vec2 w  = gradient_a - uv_norm;
        t = dot(v, w) / dot(v, v);
        t = clamp(t, 0, 1);
    }
    if (grad_type == XVG_COLOUR_RADIAL_GRADIENT)
    {
        // translate & scale
        vec2 uv_norm       = vec2(p.x * 0.5 + 0.5,  p.y * -0.5 + 0.5);
        vec2 ellipse_space = (uv_norm - gradient_a) * gradient_b;

        t = clamp(length(ellipse_space), 0.0, 1.0);
    }
    if (grad_type == XVG_COLOUR_CONIC_GRADIENT)
    {
        // Change start/end position of the gradient
        vec2 p2 = p * p_scale;
        vec2 p3 = vec2(p2.x * gradient_a.x - p2.y * gradient_a.y,
                       p2.x * gradient_a.y + p2.y * gradient_a.x);
        float angle = atan(p3.x, p3.y);

        // Crops the gradient range
        float range = gradient_b.x;
        t = angle / (PI * 2) + 0.5;
        t = smoothstep(0, range, t);
    }
    if (grad_type == XVG_COLOUR_DROP_SHADOW || grad_type == XVG_COLOUR_INNER_SHADOW)
    {
        vec2  xy_offset   = gradient_a;
        float blur_radius = gradient_b.x;
        float blur_spread = gradient_b.y;
        vec2 p2 = (p + xy_offset) * p_scale;

        if (sdf_type == XVG_SHAPE_RECTANGLE_FILL)
        {
            vec4 br = borderradius_arcpie;

            float d = sdRoundBox(p2, p_scale - blur_radius * 2 - blur_spread * 2, br);
            d = smoothstep(blur_radius * 4, 0, d + blur_radius * 2);
            t = d;
        }
        if (sdf_type == XVG_SHAPE_CIRCLE_FILL)
        {
            float d = 1 - length(p2);
            d = 1 - smoothstep(blur_radius * 4, 0, d - (blur_spread * 2));
            t = d;
        }
        if (sdf_type == XVG_SHAPE_TRIANGLE_FILL)
        {
            vec2 p3 = vec2(p2.x * borderradius_arcpie.x - p2.y * borderradius_arcpie.y,
                           p2.x * borderradius_arcpie.y + p2.y * borderradius_arcpie.x);
            float d = sdEquilateralTriangle(p3, 0.86 - blur_radius*4 - blur_spread*4);
            d = smoothstep(blur_radius * 4, 0, d + blur_radius*2);
            t = d;
        }
        if (sdf_type == XVG_SHAPE_PIE_FILL)
        {
            vec2 p3 = vec2(p2.x * borderradius_arcpie.x - p2.y * borderradius_arcpie.y,
                           p2.x * borderradius_arcpie.y + p2.y * borderradius_arcpie.x);
            float d = sdPie(p3, borderradius_arcpie.zw, 1 - blur_radius*2 - blur_spread*2);
            d = smoothstep(blur_radius * 4, 0, d+blur_radius*2);
            t = d;
        }
        if (sdf_type == XVG_SHAPE_ARC_ROUND_STROKE)
        {
            vec2 p3 = vec2(p2.x * borderradius_arcpie.x - p2.y * borderradius_arcpie.y,
                           p2.x * borderradius_arcpie.y + p2.y * borderradius_arcpie.x);
            float d = sdArc(p3, borderradius_arcpie.zw, 1.0 - stroke_width-blur_radius*2- blur_spread*2, stroke_width);
            d = smoothstep(blur_radius * 4, 0, d + blur_radius*2);
            t = d;
        }
        if (sdf_type == XVG_SHAPE_ARC_BUTT_STROKE)
        {
            vec2 p3 = vec2(p2.x * borderradius_arcpie.x - p2.y * borderradius_arcpie.y,
                           p2.x * borderradius_arcpie.y + p2.y * borderradius_arcpie.x);
            float d = sdRing(p3, borderradius_arcpie.zw, 1.0 - stroke_width-blur_radius*2- blur_spread*2, stroke_width*2);
            d = smoothstep(blur_radius * 4, 0, d + blur_radius*2);
            t = d;
        }
        if (sdf_type == XVG_SHAPE_LINE_ROUND)
        {
            vec2 p3 = p * p_scale; // Don't apply translate to this positon

            vec2 pt0 = vec2(-px_scale + stroke_width * 2,
                (buffer_idx_range == 0) ?  (1 - stroke_width * 2) : (-1 + stroke_width * 2));
            vec2 pt1 = vec2(px_scale - stroke_width * 2,
                (buffer_idx_range == 0) ? (-1 + stroke_width * 2) : (1 - stroke_width * 2));

            pt0 -= xy_offset * p_scale;
            pt1 -= xy_offset * p_scale;

            float d  = sdSegment(p3, pt0, pt1) - blur_spread - stroke_width;
            d = smoothstep(blur_radius * 4, 0, d + blur_radius*2);
            t = d;
        }

        // For very complex shapes, remove masking. This helps preseve blurred corners and divots
        // For inner shadows, we want the masking
        shape = grad_type == XVG_COLOUR_DROP_SHADOW ? 1 : shape;
    }
    vec4 tint = mix(unpackUnorm4x8(colour1).abgr, unpackUnorm4x8(colour2).abgr, t);

    // [Output, premultiplied image fill] tex_wh bit 31. The texel's rgb already carries its own alpha, so only the
    // tint alpha, shape and layer opacity (§5) scale it
    if ((vert.tex_wh >> 31) != 0u)
    {
        float m  = tint.a * shape * xvg_layer_opacity(xvg_item_layer(vert));
        vec4  pm = vec4(col.rgb * tint.rgb * m, col.a * m);
        coverage = vec3(pm.a);
        return pm;
    }

    col *= tint;

    col.a *= shape;

    // [Output] v1 blended with src alpha. Layer opacity scales item alpha (§5)
    col.a   *= xvg_layer_opacity(xvg_item_layer(vert));
    coverage = vec3(col.a);
    return vec4(col.rgb * col.a, col.a);
}
@end

// Dispatch A, item prep (§3). One thread per item: its draw position, tile range, hash and coarse region bits.
// Everything written is indexed by 'sorted', so later dispatches see items in draw order
@cs cs_xvg2_prep
@include_block xvg2_common
@include_block xvg2_fnv
@include_block xvg2_frame
@include_block xvg2_segments

layout(local_size_x = XVG_PREP_THREADS) in;

// View slots 0-4 (§12.5). Slot 1 comes with xvg2_segments
layout(binding=0) readonly buffer xvg_items_sb {
    xvg_item items[];
};

layout(binding=2) writeonly buffer xvg_item_info_sb {
    xvg_info item_info[];
};

// Bit 'sorted & 31' of word 'region * XVG_BITSET_WORDS + (sorted >> 5)'. Only touched with atomics here
layout(binding=3) buffer xvg_bitset_sb {
    xvg_word bitset[];
};

layout(binding=4) writeonly buffer xvg_args_sb {
    xvg_word args[];
};

void main()
{
    uint i = gl_GlobalInvocationID.x;

    // [Zero the dirty counter and indirect args] Dispatch args are (0, 1, 1), draw args all 0
    if (i == 0u)
    {
        for (int w = 0; w < XVG_ARGS_WORDS; w++)
        {
            // y or z of the final paint's dispatch args (words 0-2) or of a capture paint's (3 words each from
            // XVG_ARGS_CAPTURE_DISPATCH up to XVG_ARGS_CAPTURE_DRAW)
            bool paint_yz   = w > 0 && w < XVG_ARGS_CAPTURE_DISPATCH;
            bool capture_yz = w >= XVG_ARGS_CAPTURE_DISPATCH && w < XVG_ARGS_CAPTURE_DRAW &&
                              ((w - XVG_ARGS_CAPTURE_DISPATCH) % 3) != 0;
            args[w].v       = paint_yz || capture_yz ? 1u : 0u;
        }
    }

    if (i >= uint(u_grid.z))
        return;

    xvg_item it    = items[i];
    uint     layer = xvg_item_layer(it);
    uint     sorted = uint(u_layer_base[layer >> 2][layer & 3u]) + it.rank;
    if (sorted >= uint(u_grid.z))
        return; // bad layer counts from the CPU

    // [Tile range] Rect rounded out with a 1 px margin, then clipped. Clamped in float first so huge or negative
    // coordinates can't overflow the int conversion
    uvec2 tile_min = uvec2(0);
    uvec2 tile_max = uvec2(0);
    bool  dead     = true;
    {
        vec2  lo   = clamp(floor(it.topleft) - 1.0, vec2(-1.0), vec2(u_target.xy));
        vec2  hi   = clamp(ceil(it.bottomright) + 1.0, vec2(-1.0), vec2(u_target.xy));
        ivec4 clip = xvg_item_clip(it);
        ivec2 p0   = clamp(max(ivec2(lo), clip.xy), ivec2(0), u_target.xy);
        ivec2 p1   = clamp(min(ivec2(hi), clip.zw), ivec2(0), u_target.xy);
        if (all(lessThan(p0, p1)))
        {
            dead     = false;
            tile_min = uvec2(p0 / XVG_TILE_SIZE);
            tile_max = uvec2((p1 + (XVG_TILE_SIZE - 1)) / XVG_TILE_SIZE);
        }
    }

    // [Hash] Every word of the item but 'rank': a rank shifts whenever an earlier item in the layer comes or goes,
    // and the tile hash already folds items in draw order. Then the words it reads from elsewhere
    uint h = XVG_FNV_SEED;
    {
        h = xvg_fnv(h, floatBitsToUint(it.topleft.x));
        h = xvg_fnv(h, floatBitsToUint(it.topleft.y));
        h = xvg_fnv(h, floatBitsToUint(it.bottomright.x));
        h = xvg_fnv(h, floatBitsToUint(it.bottomright.y));
        h = xvg_fnv(h, it.clip_xy);
        h = xvg_fnv(h, it.clip_wh);
        h = xvg_fnv(h, it.kind);
        h = xvg_fnv(h, it.param);
        h = xvg_fnv(h, it.tex_xy);
        h = xvg_fnv(h, it.tex_wh);
        h = xvg_fnv(h, it.aux);
        h = xvg_fnv(h, it.colour1);
        h = xvg_fnv(h, it.colour2);
        h = xvg_fnv(h, floatBitsToUint(it.gradient_a.x));
        h = xvg_fnv(h, floatBitsToUint(it.gradient_a.y));
        h = xvg_fnv(h, floatBitsToUint(it.gradient_b.x));
        h = xvg_fnv(h, floatBitsToUint(it.gradient_b.y));

        // Line plots read their samples. Dead ones paint nothing, so skip the walk
        uint shape = xvg_item_shape(it);
        bool plot  = shape == XVG_SHAPE_LINE_PLOT || shape == XVG_SHAPE_LINE_PLOT_FILL_TOP
                  || shape == XVG_SHAPE_LINE_PLOT_FILL_BOTTOM;
        if (plot && !dead)
        {
            uvec2 seg = xvg_item_segments(it);
            // C only records ranges inside the buffer, so no clamp here
            uint  end = seg.x + seg.y;
            for (uint k = seg.x; k < end; k++)
                h = xvg_fnv(h, floatBitsToUint(line_buffer[k].y));
        }

        // Layer opacity scales the item's alpha in the paint (§5)
        h = xvg_fnv(h, floatBitsToUint(xvg_layer_opacity(layer)));
    }

    xvg_info info;
    info.tile_min    = tile_min.x | (tile_min.y << 16);
    info.tile_max    = tile_max.x | (tile_max.y << 16);
    info.hash        = h;
    info.record      = i;
    item_info[sorted] = info;

    // [Coarse regions] Set this item's bit in every region its tile range overlaps
    if (!dead)
    {
        uvec2 r0   = tile_min / uint(XVG_REGION_TILES);
        uvec2 r1   = (tile_max - 1u) / uint(XVG_REGION_TILES); // inclusive
        uint  word = sorted >> 5;
        uint  bit  = 1u << (sorted & 31u);
        for (uint ry = r0.y; ry <= r1.y; ry++)
        {
            for (uint rx = r0.x; rx <= r1.x; rx++)
            {
                uint r = ry * uint(u_grid.x) + rx;
                atomicOr(bitset[r * uint(XVG_BITSET_WORDS) + word].v, bit);
            }
        }
    }
}
@end

// Dispatch B, tile binning and tile hash (§3). One workgroup per tile. The coarse region's bitset is walked in
// rounds of one word per thread, so each round covers XVG_BIN_THREADS * 32 consecutive 'sorted' positions and a
// prefix sum over the threads' survivor counts keeps the list in draw order
@cs cs_xvg2_bin
@include_block xvg2_common
@include_block xvg2_fnv
@include_block xvg2_frame

layout(local_size_x = XVG_BIN_THREADS) in;

// View slots 2, 3, 5, 6 and 8 (§12.5). sokol-shdc wants a buffer name declared with the same access in every program,
// so item_info and bitset are only read here but not declared readonly. The paint reads the tile lists readonly,
// hence the separate name for the same slot
layout(binding=2) buffer xvg_item_info_sb {
    xvg_info item_info[];
};

layout(binding=3) buffer xvg_bitset_sb {
    xvg_word bitset[];
};

layout(binding=5) writeonly buffer xvg_tile_lists_out_sb {
    xvg_word tile_lists[];
};

layout(binding=6) writeonly buffer xvg_tile_hash_sb {
    xvg_word tile_hash[];
};

// [c * tiles + t]: tile t's hash over the items before capture c's cutoff. Written only for tiles of the target that
// overlap the capture's source rect
layout(binding=8) writeonly buffer xvg_capture_tile_hash_sb {
    xvg_word capture_tile_hash[];
};

shared uint s_scan[XVG_BIN_THREADS];
shared uint s_ids[XVG_TILE_LIST_CAPACITY];
shared uint s_hash[XVG_TILE_LIST_CAPACITY];
shared uint s_sorted[XVG_TILE_LIST_CAPACITY];

void main()
{
    uint  lane = gl_LocalInvocationIndex;
    uvec2 tile = gl_WorkGroupID.xy;
    if (tile.x >= uint(u_target.z) || tile.y >= uint(u_target.w))
        return; // whole group
    uint t      = tile.y * uint(u_target.z) + tile.x;
    uint region = (tile.y / uint(XVG_REGION_TILES)) * uint(u_grid.x) + tile.x / uint(XVG_REGION_TILES);
    uint words  = (uint(u_grid.z) + 31u) / 32u;
    uint rounds = (words + uint(XVG_BIN_THREADS) - 1u) / uint(XVG_BIN_THREADS);

    // [Bin] Survivors are stored by list position; past the capacity they're counted but dropped
    uint total = 0u;
    for (uint r = 0u; r < rounds; r++)
    {
        uint w    = r * uint(XVG_BIN_THREADS) + lane;
        uint bits = w < words ? bitset[region * uint(XVG_BITSET_WORDS) + w].v : 0u;

        // Which of this word's items touch this tile
        uint keep = 0u;
        for (uint b = bits; b != 0u; b &= b - 1u)
        {
            int  bit  = findLSB(b);
            uint s    = w * 32u + uint(bit);
            uint tmin = item_info[s].tile_min;
            uint tmax = item_info[s].tile_max;
            bool in_x = tile.x >= (tmin & 0xffffu) && tile.x < (tmax & 0xffffu);
            bool in_y = tile.y >= (tmin >> 16) && tile.y < (tmax >> 16);
            if (in_x && in_y)
                keep |= 1u << uint(bit);
        }
        uint count = uint(bitCount(keep));

        // Inclusive prefix sum over the threads' counts (Hillis-Steele)
        s_scan[lane] = count;
        barrier();
        for (uint d = 1u; d < uint(XVG_BIN_THREADS); d <<= 1)
        {
            uint v = s_scan[lane] + (lane >= d ? s_scan[lane - d] : 0u);
            barrier();
            s_scan[lane] = v;
            barrier();
        }

        uint k = total + s_scan[lane] - count;
        for (uint b = keep; b != 0u; b &= b - 1u)
        {
            uint s = w * 32u + uint(findLSB(b));
            if (k < uint(XVG_TILE_LIST_CAPACITY))
            {
                s_ids[k]    = item_info[s].record;
                s_hash[k]   = item_info[s].hash;
                s_sorted[k] = s;
            }
            k++;
        }
        total += s_scan[XVG_BIN_THREADS - 1];
        barrier(); // s_scan is rewritten next round
    }
    uint n = min(total, uint(XVG_TILE_LIST_CAPACITY));

    // [Write the list] Two ids per word, so one word per thread covers the capacity
    uint base = t * uint(XVG_TILE_LIST_WORDS);
    if (lane == 0u)
        tile_lists[base].v = n;
    for (uint j = lane; 2u * j < n; j += uint(XVG_BIN_THREADS))
    {
        uint lo = s_ids[2u * j];
        uint hi = 2u * j + 1u < n ? s_ids[2u * j + 1u] : 0u;
        tile_lists[base + 1u + j].v = (lo & 0xffffu) | (hi << 16);
    }

    // [Tile hash] Two-level FNV: thread j folds list positions 2j and 2j+1, then the partials are folded in order.
    // Grouped by list position, not bitset word, so items moving between words (an insert earlier in draw order
    // shifts every later 'sorted') don't change the hash. The seed holds the frame-wide inputs (§3)
    {
        uint p = XVG_FNV_SEED;
        if (2u * lane < n)
            p = xvg_fnv(p, s_hash[2u * lane]);
        if (2u * lane + 1u < n)
            p = xvg_fnv(p, s_hash[2u * lane + 1u]);
        s_scan[lane] = p;
    }
    barrier();
    if (lane == 0u)
    {
        uint h = XVG_FNV_SEED;
        h      = xvg_fnv(h, uint(u_target.x));
        h      = xvg_fnv(h, uint(u_target.y));
        h      = xvg_fnv(h, floatBitsToUint(u_text_gamma.x));
        h      = xvg_fnv(h, floatBitsToUint(u_text_gamma.y));
        h      = xvg_fnv(h, floatBitsToUint(u_text_gamma.z));
        h      = xvg_fnv(h, n);
        for (uint j = 0u; 2u * j < n; j++)
            h = xvg_fnv(h, s_scan[j]);
        tile_hash[t].v = h;
    }

    // [Capture hashes] Lane c handles capture c when this tile overlaps its source rect: the same seed, then the
    // list's prefix before the cutoff, layer_base[capture layer]. The list is in sorted order, so the prefix ends
    // at the first item at or past the cutoff. Items at or above the capture's layer never change this hash
    uint num_captures = min(uint(u_grid.w), uint(XVG_CAPTURES_CAPACITY));
    if (lane < num_captures)
    {
        int   c      = int(lane);
        ivec4 src    = u_capture_src[c];
        ivec2 p0     = ivec2(tile) * XVG_TILE_SIZE;
        bool  in_src = p0.x < src.z && p0.x + XVG_TILE_SIZE > src.x && p0.y < src.w && p0.y + XVG_TILE_SIZE > src.y;
        if (in_src)
        {
            int  layer  = u_capture_layer[c >> 2][c & 3];
            uint cutoff = uint(u_layer_base[layer >> 2][layer & 3]);
            uint m      = 0u;
            while (m < n && s_sorted[m] < cutoff)
                m++;

            uint h = XVG_FNV_SEED;
            h      = xvg_fnv(h, uint(u_target.x));
            h      = xvg_fnv(h, uint(u_target.y));
            h      = xvg_fnv(h, floatBitsToUint(u_text_gamma.x));
            h      = xvg_fnv(h, floatBitsToUint(u_text_gamma.y));
            h      = xvg_fnv(h, floatBitsToUint(u_text_gamma.z));
            h      = xvg_fnv(h, m);
            for (uint k = 0u; k < m; k++)
                h = xvg_fnv(h, s_hash[k]);
            uint tiles = uint(u_target.z * u_target.w);
            capture_tile_hash[lane * tiles + t].v = h;
        }
    }
}
@end

// Dispatch B2, capture compare (§3, §7). One workgroup per capture slot, XVG_CAPTURES_CAPACITY groups every frame.
// The capture tile hashes over the source rect's tiles in the target are folded into a region hash, along with the
// rect, the layer and where the output goes. If it differs from last frame's, or force_all is set, the capture
// changed: its paint gets its tile grid and its blur chain one instance, else both get zero work. Unused slots
// write zero work and forget their hash, so a capture that comes back counts as changed.
// A capture beneath it on a lower layer may be drawn inside the source rect. Its output is drawn with a fill whose
// hash doesn't change when the output does, and is rewritten after this frame's capture paints. So a capture also
// changes the frame after a lower layer capture whose scene rect overlaps its source rect changed
@cs cs_xvg2_capture_compare
@include_block xvg2_common
@include_block xvg2_fnv
@include_block xvg2_frame

layout(local_size_x = XVG_COMPARE_THREADS) in;

// View slots 4, 8 and 9 (§12.5). B3 reads capture_state readonly, so the writer here uses another name for the
// same slot
layout(binding=4) writeonly buffer xvg_args_sb {
    xvg_word args[];
};

layout(binding=8) buffer xvg_capture_tile_hash_sb {
    xvg_word capture_tile_hash[];
};

// Persistent. Words 0-15: capture c changed (0/1), in two banks of XVG_CAPTURES_CAPACITY. This frame writes bank
// u_flags.z & 1 and reads last frame's from the other, so no group reads a word another group writes.
// Words 16-23: capture c's region hash, 0 for an unused slot
layout(binding=9) buffer xvg_capture_state_out_sb {
    xvg_word capture_state[];
};

shared uint s_part[XVG_COMPARE_THREADS];

void main()
{
    uint lane = gl_LocalInvocationIndex;
    int  c    = int(gl_WorkGroupID.x);
    if (c >= XVG_CAPTURES_CAPACITY)
        return; // whole group
    bool  used = c < u_grid.w;
    ivec4 src  = u_capture_src[c];

    // [Partials] The source rect's tiles in the target, the same ones B hashed. Thread j folds tiles j, j + 64, ...
    // of the range in row-major order
    ivec2 lo   = clamp(src.xy, ivec2(0), u_target.xy);
    ivec2 hi   = clamp(src.zw, ivec2(0), u_target.xy);
    ivec2 t0   = lo / XVG_TILE_SIZE;
    ivec2 t1   = (hi + (XVG_TILE_SIZE - 1)) / XVG_TILE_SIZE;
    ivec2 size = used && all(lessThan(lo, hi)) ? t1 - t0 : ivec2(0);
    uint  num  = uint(size.x * size.y);
    uint  base = uint(c) * uint(u_target.z * u_target.w);
    {
        uint p = XVG_FNV_SEED;
        for (uint k = lane; k < num; k += uint(XVG_COMPARE_THREADS))
        {
            ivec2 tile = t0 + ivec2(int(k % uint(size.x)), int(k / uint(size.x)));
            uint  t    = uint(tile.y * u_target.z + tile.x);
            p          = xvg_fnv(p, capture_tile_hash[base + t].v);
        }
        s_part[lane] = p;
    }
    barrier();
    if (lane != 0u)
        return;

    // [Region hash] Also the rect, the cutoff layer and the output's position and image: any of them moving means
    // the output pixels must be painted again
    uint h = XVG_FNV_SEED;
    {
        int layer = u_capture_layer[c >> 2][c & 3];
        h         = xvg_fnv(h, uint(src.x));
        h         = xvg_fnv(h, uint(src.y));
        h         = xvg_fnv(h, uint(src.z));
        h         = xvg_fnv(h, uint(src.w));
        h         = xvg_fnv(h, uint(layer));
        h         = xvg_fnv(h, uint(u_capture_out[c].x));
        h         = xvg_fnv(h, uint(u_capture_out[c].y));
        h         = xvg_fnv(h, uint(u_capture_out[c].z));
        h         = xvg_fnv(h, num);
        for (uint j = 0u; j < min(num, uint(XVG_COMPARE_THREADS)); j++)
            h = xvg_fnv(h, s_part[j]);
        h = h == 0u ? 1u : h; // 0 marks an unused slot
    }

    // [Lower captures] Changed last frame on a lower layer, with its scene rect overlapping this source rect
    int  bank        = (u_flags.z & 1) * XVG_CAPTURES_CAPACITY;
    int  prev_bank   = XVG_CAPTURES_CAPACITY - bank;
    bool under_lower = false;
    {
        int layer        = u_capture_layer[c >> 2][c & 3];
        int num_captures = min(u_grid.w, XVG_CAPTURES_CAPACITY);
        for (int j = 0; j < num_captures; j++)
        {
            ivec4 dst     = u_capture_dst[j];
            bool  lower   = u_capture_layer[j >> 2][j & 3] < layer;
            bool  overlap = dst.x < src.z && dst.z > src.x && dst.y < src.w && dst.w > src.y;
            if (lower && overlap && capture_state[prev_bank + j].v != 0u)
                under_lower = true;
        }
    }

    uint prev    = capture_state[2 * XVG_CAPTURES_CAPACITY + c].v;
    bool changed = used && (h != prev || u_flags.x != 0 || under_lower);
    capture_state[bank + c].v                      = changed ? 1u : 0u;
    capture_state[2 * XVG_CAPTURES_CAPACITY + c].v = used ? h : 0u;

    // [Capture paint dispatch args] The tile grid over the unclamped source rect, as the capture paint walks it
    // (§12.4): rounded outward with floor division, since src may be negative. Empty or unchanged is (0, 1, 1)
    uvec2 grid = uvec2(0);
    if (changed && all(lessThan(src.xy, src.zw)))
    {
        ivec2 g0 = ivec2(floor(vec2(src.xy) / float(XVG_TILE_SIZE)));
        ivec2 g1 = ivec2(ceil(vec2(src.zw) / float(XVG_TILE_SIZE)));
        grid     = uvec2(g1 - g0);
    }
    int d = XVG_ARGS_CAPTURE_DISPATCH + 3 * c;
    args[d + 0].v = grid.x;
    args[d + 1].v = grid.x != 0u ? grid.y : 1u;
    args[d + 2].v = 1u;

    // [Blur chain draw args] sg_draw_indirect_args: vertices, instances, first vertex, first instance
    int r = XVG_ARGS_CAPTURE_DRAW + 4 * c;
    args[r + 0].v = uint(XVG_BLUR_DRAW_VERTICES);
    args[r + 1].v = changed ? 1u : 0u;
    args[r + 2].v = 0u;
    args[r + 3].v = 0u;
}
@end

// Dispatch B3, tile compare (§3). One workgroup per coarse region, one thread per tile of it. A tile whose hash
// changed, or every tile when forced, is appended to the dirty list; the count is the paint's indirect
// num_groups_x. The region padding past the target only clears the bitset
@cs cs_xvg2_tile_compare
@include_block xvg2_common
@include_block xvg2_frame

layout(local_size_x = XVG_COMPARE_THREADS) in;

// View slots 3, 4, 6, 7, 9 and 10 (§12.5). Same names and access as in A and B, except dirty: the paint reads it
// readonly, so the writer uses another name for the same slot
layout(binding=3) buffer xvg_bitset_sb {
    xvg_word bitset[];
};

// Only word 0, the dirty counter, and only with atomics here
layout(binding=4) buffer xvg_args_sb {
    xvg_word args[];
};

layout(binding=6) buffer xvg_tile_hash_sb {
    xvg_word tile_hash[];
};

layout(binding=7) buffer xvg_prev_hash_sb {
    xvg_word prev_hash[];
};

// Capture c changed this frame is word (u_flags.z & 1) * XVG_CAPTURES_CAPACITY + c, written by B2
layout(binding=9) readonly buffer xvg_capture_state_sb {
    xvg_word capture_state[];
};

layout(binding=10) writeonly buffer xvg_dirty_out_sb {
    xvg_word dirty[];
};

void main()
{
    uint lane   = gl_LocalInvocationIndex;
    uint region = gl_WorkGroupID.y * uint(u_grid.x) + gl_WorkGroupID.x;

    // [Clear the bitset for next frame] B was its last reader. XVG_BITSET_WORDS / XVG_COMPARE_THREADS words per
    // thread, strided so neighbouring threads write neighbouring words
    {
        uint base = region * uint(XVG_BITSET_WORDS);
        for (uint w = lane; w < uint(XVG_BITSET_WORDS); w += uint(XVG_COMPARE_THREADS))
            bitset[base + w].v = 0u;
    }

    uvec2 tile = gl_WorkGroupID.xy * uint(XVG_REGION_TILES) +
                 uvec2(lane % uint(XVG_REGION_TILES), lane / uint(XVG_REGION_TILES));
    if (tile.x >= uint(u_target.z) || tile.y >= uint(u_target.w))
        return;
    uint t = tile.y * uint(u_target.z) + tile.x;

    // [Captures] A tile in the scene rect a changed capture is drawn into must resample the new output
    bool resample = false;
    {
        ivec2 p0           = ivec2(tile) * XVG_TILE_SIZE;
        int   num_captures = min(u_grid.w, XVG_CAPTURES_CAPACITY);
        int   bank         = (u_flags.z & 1) * XVG_CAPTURES_CAPACITY;
        for (int c = 0; c < num_captures; c++)
        {
            ivec4 dst    = u_capture_dst[c];
            bool  in_dst = p0.x < dst.z && p0.x + XVG_TILE_SIZE > dst.x && p0.y < dst.w && p0.y + XVG_TILE_SIZE > dst.y;
            if (in_dst && capture_state[bank + c].v != 0u)
                resample = true;
        }
    }

    // [Compare] Each tile is appended at most once, so the list never outgrows 'tiles'
    uint h         = tile_hash[t].v;
    bool dirty_now = h != prev_hash[t].v || u_flags.x != 0 || resample;
    prev_hash[t].v = h;
    if (dirty_now)
    {
        uint k     = atomicAdd(args[0].v, 1u);
        dirty[k].v = t;
    }
}
@end

// Tile painting shared by the scene paint and the capture paint (§4, §7). Items are composited front to back
// with the under operator into premultiplied colour and per-channel transmittance, so LCD glyphs need no
// dual-source blending. Include it after xvg2_common, xvg2_frame, xvg2_segments and xvg2_sdf
@block xvg2_paint_tile
// View slots 0 and 5 (§12.5). Slot 1, the textures and the samplers come with xvg2_sdf
layout(binding=0) readonly buffer xvg_items_sb {
    xvg_item items[];
};

layout(binding=5) readonly buffer xvg_tile_lists_sb {
    xvg_word tile_lists[];
};

#define XVG_NO_CUTOFF 0xffffffffu

shared uint s_ids[XVG_TILE_LIST_CAPACITY];
shared uint s_count;

// Record id k of the tile list starting at word 'base'
uint xvg_tile_list_id(int base, uint k)
{
    uint word = tile_lists[base + 1 + int(k >> 1)].v;
    return (k & 1u) != 0u ? (word >> 16) : (word & 0xffffu);
}

// Loads tile t's list into s_ids and returns how many to composite: the items before 'cutoff' in sorted
// space, or all of them for XVG_NO_CUTOFF. t < 0 is an empty list. Has a barrier, so every thread of the group
// must call it
int xvg_load_tile_list(int t, uint cutoff)
{
    int  base  = t * XVG_TILE_LIST_WORDS;
    int  count = t >= 0 ? min(int(tile_lists[base].v), XVG_TILE_LIST_CAPACITY) : 0;
    uint lane  = gl_LocalInvocationIndex;
    for (uint k = lane; k < uint(count); k += uint(XVG_TILE_SIZE * XVG_TILE_SIZE))
        s_ids[k] = xvg_tile_list_id(base, k);

    // [Cutoff] The list is in draw order, which is sorted order, so the items at or past the cutoff are its
    // end. Exactly one lane sees where 'below' turns false, and stores the new count
    bool cut = cutoff != XVG_NO_CUTOFF && count > 0;
    if (cut)
    {
        for (uint k = lane; k < uint(count); k += uint(XVG_TILE_SIZE * XVG_TILE_SIZE))
        {
            xvg_item it         = items[xvg_tile_list_id(base, k)];
            uint     layer      = xvg_item_layer(it);
            bool     below      = uint(u_layer_base[layer >> 2][layer & 3u]) + it.rank < cutoff;
            bool     next_below = false;
            if (k + 1u < uint(count))
            {
                xvg_item next   = items[xvg_tile_list_id(base, k + 1u)];
                uint     nlayer = xvg_item_layer(next);
                next_below      = uint(u_layer_base[nlayer >> 2][nlayer & 3u]) + next.rank < cutoff;
            }
            if (k == 0u && !below)
                s_count = 0u;
            if (below && !next_below)
                s_count = k + 1u;
        }
    }
    barrier();

    if (cut)
        count = int(s_count);
    return count;
}

// Front to back at pixel centre px. Premultiplied colour in rgb; what's left shows the clear colour, opaque black,
// which adds nothing. Alpha is the coverage, 1 - mean transmittance
vec4 xvg_composite(int count, vec2 px)
{
    vec3 colour      = vec3(0);
    vec3 transmitted = vec3(1);
    for (int k = count - 1; k >= 0; k--)
    {
        vec3 coverage;
        vec4 src     = xvg_eval_item(items[s_ids[k]], px, coverage);
        colour      += transmitted * src.rgb;
        transmitted *= vec3(1.0) - coverage;
        if (all(lessThan(transmitted, vec3(1.0 / 512.0))))
            break;
    }
    return vec4(colour, 1.0 - dot(transmitted, vec3(1.0 / 3.0)));
}
@end

// One workgroup per dirty tile, one thread per pixel (§4). The whole tile is written; the target is never read
@cs cs_xvg2_paint
@include_block xvg2_common
@include_block xvg2_frame
@include_block xvg2_segments
@include_block xvg2_sdf
@include_block xvg2_paint_tile

layout(local_size_x = XVG_TILE_SIZE, local_size_y = XVG_TILE_SIZE) in;

// View slots 10 and 11 (§12.5)
layout(binding=10) readonly buffer xvg_dirty_sb {
    xvg_word dirty[];
};

layout(binding=11, rgba8) uniform writeonly image2D xvg_target;

void main()
{
    int t  = int(dirty[gl_WorkGroupID.x].v);
    int ty = t / u_target.z;
    int tx = t - ty * u_target.z;

    int count = xvg_load_tile_list(t, XVG_NO_CUTOFF);

    ivec2 p = ivec2(tx, ty) * XVG_TILE_SIZE + ivec2(gl_LocalInvocationID.xy);
    if (p.x >= u_target.x || p.y >= u_target.y)
        return;

    vec4 composite = xvg_composite(count, vec2(p) + 0.5);
    vec3 colour    = composite.rgb;

    // [Visualise] A tint the CPU picks anew each frame, so repainted tiles take this frame's colour and untouched
    // ones keep an older one. Packed RGBA8, alpha is the mix strength, 0 is no tint
    if (u_flags.y != 0)
    {
        vec4 tint = unpackUnorm4x8(uint(u_flags.y));
        colour    = mix(colour, tint.rgb, tint.a);
    }

    // Opaque unless the list writes alpha, for an offscreen target drawn over something else
    float alpha = u_flags.w != 0 ? composite.a : 1.0;
    imageStore(xvg_target, p, vec4(colour, alpha));
}
@end

// Capture paint (§7): the scene as it looks beneath a layer. One workgroup per tile of the grid over capture c's
// source rect, unclamped, one thread per pixel. Items at or past the cutoff, layer_base[capture layer] in sorted
// space, are skipped. Pixel p inside the source rect goes to p - src.xy + dst_xy of the output image; where p is
// outside the target it gets the clear colour, opaque black, so the blur never reads stale pixels
@cs cs_xvg2_capture
@include_block xvg2_common
@include_block xvg2_frame
@include_block xvg2_segments
@include_block xvg2_sdf
@include_block xvg2_paint_tile

layout(local_size_x = XVG_TILE_SIZE, local_size_y = XVG_TILE_SIZE) in;

// Uniform slot 1 (§12.4)
layout(binding=1) uniform xvg_capture_paint {
    ivec4 u_capture_paint; // x = capture index, yz = dst_xy in the output image, w unused
};

// View slot 11 (§12.5): the capture's output image, not the scene
layout(binding=11, rgba8) uniform writeonly image2D xvg_target;

void main()
{
    int   c      = u_capture_paint.x;
    ivec4 src    = u_capture_src[c];
    int   layer  = u_capture_layer[c >> 2][c & 3];
    uint  cutoff = uint(u_layer_base[layer >> 2][layer & 3]);

    // [Tile] The grid starts at the tile holding src.xy, rounded down even when negative. A tile outside the
    // target has an empty list but still reaches the barrier
    ivec2 tile   = ivec2(floor(vec2(src.xy) / float(XVG_TILE_SIZE))) + ivec2(gl_WorkGroupID.xy);
    bool  inside = all(greaterThanEqual(tile, ivec2(0))) && tile.x < u_target.z && tile.y < u_target.w;
    int   t      = inside ? tile.y * u_target.z + tile.x : -1;

    int count = xvg_load_tile_list(t, cutoff);

    ivec2 p = tile * XVG_TILE_SIZE + ivec2(gl_LocalInvocationID.xy);
    if (any(lessThan(p, src.xy)) || any(greaterThanEqual(p, src.zw)))
        return;

    vec3 colour = vec3(0);
    if (all(lessThan(p, u_target.xy)) && all(greaterThanEqual(p, ivec2(0))))
        colour = xvg_composite(count, vec2(p) + 0.5).rgb;

    // Opaque, as the scene paint
    imageStore(xvg_target, p - src.xy + u_capture_paint.yz, vec4(colour, 1.0));
}
@end

@program prep cs_xvg2_prep
@program bin cs_xvg2_bin
@program capture_compare cs_xvg2_capture_compare
@program tile_compare cs_xvg2_tile_compare
@program paint cs_xvg2_paint
@program capture cs_xvg2_capture

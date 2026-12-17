// ███████╗██╗  ██╗ █████╗ ██████╗ ███████╗███████╗
// ██╔════╝██║  ██║██╔══██╗██╔══██╗██╔════╝██╔════╝
// ███████╗███████║███████║██████╔╝█████╗  ███████╗
// ╚════██║██╔══██║██╔══██║██╔═══╝ ██╔══╝  ╚════██║
// ███████║██║  ██║██║  ██║██║     ███████╗███████║
// ╚══════╝╚═╝  ╚═╝╚═╝  ╚═╝╚═╝     ╚══════╝╚══════╝

@vs vs_xvg_shapes

// Tightly packed rectangle
struct xvg_shape
{
    // TODO: compress to int16
    vec2 topleft;
    vec2 bottomright;

    // unorm4x8 comprised of:
    //   - uint tex_idx;
    //   - uint sdf_type && grad_type; // 4 bits each
    //   - float stroke_width;
    //   - float feather;
    uint sdf_data;

    // packed with either:
    // - border radius (unorm4x8)
    // - arc/pie rotate and range (unorm2x16)
    // - round line stroke offsets
    uint borderradius_arcpie;
    
    uint texcoords_xy; // unorm2x16
    uint texcoords_wh; // unorm2x16

    // line pots (unorm2x16)
    // straight line (bool)
    uint buffer_idx_range; // unorm2x16
    uint _unused;

    uint colour1;
    uint colour2;

    vec2 gradient_a;
    vec2 gradient_b;
};

layout(binding=0) readonly buffer vs_xvg_shapes_buffer {
    xvg_shape vtx[];
};

layout(binding=0) uniform vs_xvg_shapes_uniforms {
    vec2 u_size;
    vec2 u_texture_size_1;
    vec2 u_texture_size_2;
    vec2 u_texture_size_3;
    vec2 u_texture_size_4;
    int  u_storage_buffer_offset;
};

#define PI 3.141592653589793

// 0-15
out vec2 p;
out vec2 texcoord;

// 16-31
out flat uint tex_idx;
out flat uint sdf_type;
out flat uint grad_type;
out flat uint buffer_idx_range;

// 32-47
out flat float px_scale;
out flat float px_inc;
out flat float feather;
out flat float stroke_width;

// 48-63
// - border_radius (right)
// - vec2(cos(rotate), sin(rotate))
out flat uint borderradius_arcpie_compressed_1; // snorm2x16
// - border_radius (left)
// - vec2(sin(range), cos(range))
out flat uint borderradius_arcpie_compressed_2; // snorm2x16
out flat uint colour1;
out flat uint colour2;

// 64-79
// linear_gradient_begin
// radial_gradient_pos
// conic_gradient_rotate
// inner_shadow_translate_xy
out flat vec2 gradient_a;
// linear_gradient_end
// radial_gradient_radius_scale
// conic_gradient_angle
// inner_shadow_blur_radius
out flat vec2 gradient_b;

// 80-95, nothing. 16 bytes spare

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

void main() {
    xvg_shape vert = vtx[gl_InstanceIndex + u_storage_buffer_offset];

    // Triangle strip, one instance per shape:
    //  0.5f,  0.5f,
    // -0.5f, -0.5f,
    //  0.5f, -0.5f,
    // -0.5f,  0.5f,

    // Is odd
    bool is_right = (gl_VertexIndex & 1) == 1;
    bool is_bottom = gl_VertexIndex >= 2;

    vec2 pos = vec2(
        is_right  ? vert.bottomright.x : vert.topleft.x,
        is_bottom ? vert.bottomright.y : vert.topleft.y
    );

    pos = (pos + pos) / u_size - vec2(1);
    pos.y = -pos.y;

    float vw = vert.bottomright.x - vert.topleft.x;
    float vh = vert.bottomright.y - vert.topleft.y;

    gl_Position = vec4(pos, 1, 1);

    p        = vec2(is_right  ? 1 : -1, is_bottom ? -1 : 1);
    px_scale = vw / vh;

    vec4 sdf_data = unpackUnorm4x8(vert.sdf_data);

    tex_idx   = (vert.sdf_data >> 0) & 0xff;
    sdf_type  = (vert.sdf_data >> 8) & 0x0f;
    grad_type = (vert.sdf_data >> 12) & 0x0f;
    feather   = 2 / vh;

    float stroke_width_px = sdf_data.w * (255.0 / 16.0);
    stroke_width = px_scale * 2 * stroke_width_px / vw;

    vec2 texcoords_xy = unpackUnorm2x16(vert.texcoords_xy) * vec2(65535) - vec2(32767);
    vec2 texcoords_rb = unpackUnorm2x16(vert.texcoords_wh) * vec2(65535) + texcoords_xy;

    vec2 texture_size = tex_idx == 1 ? u_texture_size_1 : tex_idx == 2 ? u_texture_size_2 : tex_idx == 3 ? u_texture_size_3 : tex_idx == 4 ? u_texture_size_4 : vec2(1);
    texcoords_xy = texcoords_xy / texture_size;
    texcoords_rb = texcoords_rb / texture_size;

    texcoord = vec2(
        is_right  ? texcoords_rb.x : texcoords_xy.x,
        is_bottom ? texcoords_rb.y : texcoords_xy.y
    );

    vec4 borderradius_arcpie = vec4(0);
    if (sdf_type == XVG_SHAPE_RECTANGLE_FILL
    ||  sdf_type == XVG_SHAPE_RECTANGLE_STROKE
    ||  sdf_type == XVG_SHAPE_LINE_PLOT
    ||  sdf_type == XVG_SHAPE_LINE_PLOT_FILL_TOP
    ||  sdf_type == XVG_SHAPE_LINE_PLOT_FILL_BOTTOM
        )
    {
        borderradius_arcpie = (unpackUnorm4x8(vert.borderradius_arcpie) * 255) / vec4(vh * 0.5);        
    }

    if (sdf_type == XVG_SHAPE_TRIANGLE_FILL
    ||  sdf_type == XVG_SHAPE_TRIANGLE_STROKE
    ||  sdf_type == XVG_SHAPE_PIE_FILL
    ||  sdf_type == XVG_SHAPE_PIE_STROKE
    ||  sdf_type == XVG_SHAPE_ARC_ROUND_STROKE
    ||  sdf_type == XVG_SHAPE_ARC_BUTT_STROKE
    )
    {
        vec2 arcpie   = 2 * PI * unpackUnorm2x16(vert.borderradius_arcpie);
        borderradius_arcpie.xy = vec2(cos(arcpie.x), sin(arcpie.x));
        borderradius_arcpie.zw = vec2(sin(arcpie.y), cos(arcpie.y));
    }

    // 48-63
    borderradius_arcpie_compressed_1 = packSnorm2x16(borderradius_arcpie.xy);
    borderradius_arcpie_compressed_2 = packSnorm2x16(borderradius_arcpie.zw);
    colour1 = vert.colour1;
    colour2 = vert.colour2;

    if (sdf_type == XVG_SHAPE_LINE_PLOT
    ||  sdf_type == XVG_SHAPE_LINE_ROUND
    ||  sdf_type == XVG_SHAPE_LINE_PLOT_FILL_TOP
    ||  sdf_type == XVG_SHAPE_LINE_PLOT_FILL_BOTTOM
    )
    {
        vec2 range       = unpackUnorm2x16(vert.buffer_idx_range) * vec2(65535);
        buffer_idx_range = vert.buffer_idx_range;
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
@end

// Per-pixel shape code, shared by fs_xvg_shapes and the compute painter. Parameters are the shape
// vertex shader outputs, and col is the texture sample (vec4(1) without a texture). Needs line_buffer[]
@block xvg_shape_eval
#define PI 3.141592653589793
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

#define XVG_COLOUR_SOLID  0
#define XVG_COLOUR_LINEAR_GRADIENT 1
#define XVG_COLOUR_RADIAL_GRADIENT 2
#define XVG_COLOUR_CONIC_GRADIENT  3
#define XVG_COLOUR_DROP_SHADOW     4
#define XVG_COLOUR_INNER_SHADOW    5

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

vec4 xvg_shape_eval(
    vec4  col,
    vec2  p,
    uint  sdf_type,
    uint  grad_type,
    uint  buffer_idx_range,
    float px_scale,
    float px_inc,
    float feather,
    float stroke_width,
    uint  borderradius_arcpie_compressed_1,
    uint  borderradius_arcpie_compressed_2,
    uint  colour1,
    uint  colour2,
    vec2  gradient_a,
    vec2  gradient_b)
{
    vec2 p_scale = vec2(px_scale, 1);
    float shape = 1;

    vec4 borderradius_arcpie = vec4(unpackSnorm2x16(borderradius_arcpie_compressed_1),
                                    unpackSnorm2x16(borderradius_arcpie_compressed_2));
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

        vec2 range = unpackUnorm2x16(buffer_idx_range) * vec2(65535);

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
        vec2 range = unpackUnorm2x16(buffer_idx_range) * vec2(65535);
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
    col *= mix(unpackUnorm4x8(colour1).abgr, unpackUnorm4x8(colour2).abgr, t);

    col.a *= shape;
    return col;
}
@end

@fs fs_xvg_shapes
precision mediump float;
layout(binding=2) uniform texture2D fs_xvg_shapes_tex1;
layout(binding=3) uniform texture2D fs_xvg_shapes_tex2;
layout(binding=4) uniform texture2D fs_xvg_shapes_tex3;
layout(binding=5) uniform texture2D fs_xvg_shapes_tex4;
layout(binding=0) uniform sampler fs_xvg_shapes_smp;

struct xvg_line_segment {
    float y;
};

layout(binding=1) readonly buffer fs_xvg_shapes_line_buffer {
    xvg_line_segment line_buffer[];
};

// 0-15
in vec2 p;
in vec2 texcoord;
// 16-31
in flat uint tex_idx;
in flat uint sdf_type;
in flat uint grad_type; 
in flat uint buffer_idx_range;
// 32-47
in flat float px_scale;
in flat float px_inc;
in flat float feather;
in flat float stroke_width;

// 48-63
in flat uint borderradius_arcpie_compressed_1; // snorm2x16
in flat uint borderradius_arcpie_compressed_2; // snorm2x16
in flat uint colour1;
in flat uint colour2;

// 64-79
in flat vec2 gradient_a;
in flat vec2 gradient_b;


out vec4 frag_color;

@include_block xvg_shape_eval

void main()
{
    vec4 col = vec4(1);
    if (tex_idx == 1)
        col = texture(sampler2D(fs_xvg_shapes_tex1, fs_xvg_shapes_smp), texcoord);
    if (tex_idx == 2)
        col = texture(sampler2D(fs_xvg_shapes_tex2, fs_xvg_shapes_smp), texcoord);
    if (tex_idx == 3)
        col = texture(sampler2D(fs_xvg_shapes_tex3, fs_xvg_shapes_smp), texcoord);
    if (tex_idx == 4)
        col = texture(sampler2D(fs_xvg_shapes_tex4, fs_xvg_shapes_smp), texcoord);

    frag_color = xvg_shape_eval(col, p, sdf_type, grad_type, buffer_idx_range, px_scale, px_inc, feather, stroke_width,
        borderradius_arcpie_compressed_1, borderradius_arcpie_compressed_2, colour1, colour2, gradient_a, gradient_b);
}
@end

@program _xvg_shapes vs_xvg_shapes fs_xvg_shapes

// ████████╗███████╗██╗  ██╗████████╗
// ╚══██╔══╝██╔════╝╚██╗██╔╝╚══██╔══╝
//    ██║   █████╗   ╚███╔╝    ██║
//    ██║   ██╔══╝   ██╔██╗    ██║
//    ██║   ███████╗██╔╝ ██╗   ██║
//    ╚═╝   ╚══════╝╚═╝  ╚═╝   ╚═╝

@vs vs_xvg_text

struct xvg_text
{
    uint topleft; // Unorm2x16. Contains signed xy coords, requires -32767 delta
    uint atlas_coords; // Unorm4x8
    uint atlas_idx;
    uint colour; // Unorm4x8
};

layout(binding=0) readonly buffer vs_xvg_text_buffer {
    xvg_text vtx[];
};

layout(binding=0) uniform vs_xvg_text_uniforms {
    vec2  u_view_size;
    int   u_sbo_offset;
    vec2  u_text_gamma; // XVG::text_gamma_light, XVG::text_gamma_dark, see xvg_text_gamma below
};

out vec2 texcoord;
out flat uint atlas_idx;
out flat vec4 colour;
out flat float text_luma;
out flat vec2 text_gamma;

void main() {
    xvg_text obj = vtx[gl_InstanceIndex + u_sbo_offset];

    // Triangle strip, one instance per glyph:
    //  0.5f,  0.5f,
    // -0.5f, -0.5f,
    //  0.5f, -0.5f,
    // -0.5f,  0.5f,

    // Is odd
    bool is_right = (gl_VertexIndex & 1) == 1;
    bool is_bottom = gl_VertexIndex >= 2;

    vec4 atlas_coords = unpackUnorm4x8(obj.atlas_coords) * 255;
    atlas_coords.xy  *= 2; // XVG_ATLAS_CELL: x and y are in 2x2 px cells, w and h in pixels
    texcoord = vec2(
        is_right  ? (atlas_coords.x + atlas_coords.z) : atlas_coords.x,
        is_bottom ? (atlas_coords.y + atlas_coords.w) : atlas_coords.y
    );

    atlas_idx = obj.atlas_idx;

    vec2 topleft = unpackUnorm2x16(obj.topleft) * vec2(65535) - vec2(32767);
    // vec2 topleft = obj.topleft;

    vec2 pos = vec2(
        is_right  ? (topleft.x + atlas_coords.z) : topleft.x,
        is_bottom ? (topleft.y + atlas_coords.w) : topleft.y
    );
    pos = (pos + pos) / u_view_size - vec2(1);

	gl_Position = vec4(pos.x, -pos.y, 0, 1);

    colour = unpackUnorm4x8(obj.colour).abgr;
    // Rec. 709 weights on the sRGB-encoded colour. Picks the coverage curve in xvg_text_coverage(), once per glyph
    text_luma = dot(colour.rgb, vec3(0.2126, 0.7152, 0.0722));
    text_gamma = u_text_gamma;
}
@end

// Our render targets are UNORM, so blending happens on sRGB-encoded values, not linear light. That makes light text
// on dark too thin and dark text on light too heavy, and leaves LCD colour fringes. We can't blend in linear space
// without knowing the background, so reshape the coverage instead, so gamma-space blending lands where linear
// blending would have:
//   light text on dark: cov' = cov^(1/gamma)           (exact for white on black)
//   dark text on light: cov' = 1 - (1 - cov)^(1/gamma) (exact for black on white)
// and mix the two by the text's luminance. Assumes the background contrasts with the text.
// 'gamma' is (XVG::text_gamma_light, XVG::text_gamma_dark): the first curve's and the second's. 1.0 leaves coverage
// as it is
@block xvg_text_gamma
vec3 xvg_text_coverage(vec3 cov, float text_luma, vec2 gamma)
{
    vec3 light = pow(cov, vec3(1.0 / gamma.x));
    vec3 dark  = vec3(1.0) - pow(vec3(1.0) - cov, vec3(1.0 / gamma.y));
    return mix(dark, light, text_luma);
}
@end

@fs fs_xvg_text_singlechannel
@include_block xvg_text_gamma
layout(binding=0) uniform sampler fs_xvg_text_smp;
layout(binding=1) uniform texture2D fs_xvg_text_atlas1;
layout(binding=2) uniform texture2D fs_xvg_text_atlas2;
layout(binding=3) uniform texture2D fs_xvg_text_atlas3;
layout(binding=4) uniform texture2D fs_xvg_text_atlas4;
layout(binding=5) uniform texture2D fs_xvg_text_atlas5;
layout(binding=6) uniform texture2D fs_xvg_text_atlas6;
layout(binding=7) uniform texture2D fs_xvg_text_atlas7;
layout(binding=8) uniform texture2D fs_xvg_text_atlas8;

in vec2 texcoord;
in flat uint atlas_idx;
in flat vec4 colour;
in flat float text_luma;
in flat vec2 text_gamma;

out vec4 frag_colour;

void main() {
    ivec2 itexcoord = ivec2(texcoord);
    float alpha;

    if (atlas_idx == 1)
        alpha = texelFetch(sampler2D(fs_xvg_text_atlas1, fs_xvg_text_smp), itexcoord, 0).r;
    if (atlas_idx == 2)
        alpha = texelFetch(sampler2D(fs_xvg_text_atlas2, fs_xvg_text_smp), itexcoord, 0).r;
    if (atlas_idx == 3)
        alpha = texelFetch(sampler2D(fs_xvg_text_atlas3, fs_xvg_text_smp), itexcoord, 0).r;
    if (atlas_idx == 4)
        alpha = texelFetch(sampler2D(fs_xvg_text_atlas4, fs_xvg_text_smp), itexcoord, 0).r;
    if (atlas_idx == 5)
        alpha = texelFetch(sampler2D(fs_xvg_text_atlas5, fs_xvg_text_smp), itexcoord, 0).r;
    if (atlas_idx == 6)
        alpha = texelFetch(sampler2D(fs_xvg_text_atlas6, fs_xvg_text_smp), itexcoord, 0).r;
    if (atlas_idx == 7)
        alpha = texelFetch(sampler2D(fs_xvg_text_atlas7, fs_xvg_text_smp), itexcoord, 0).r;
    if (atlas_idx == 8)
        alpha = texelFetch(sampler2D(fs_xvg_text_atlas8, fs_xvg_text_smp), itexcoord, 0).r;

    alpha = xvg_text_coverage(vec3(alpha), text_luma, text_gamma).r;

    frag_colour = vec4(colour.rgb, colour.a * alpha);
}
@end

@fs fs_xvg_text_multichannel
@include_block xvg_text_gamma
layout(binding=0) uniform sampler fs_xvg_text_smp;
layout(binding=1) uniform texture2D fs_xvg_text_atlas1;
layout(binding=2) uniform texture2D fs_xvg_text_atlas2;
layout(binding=3) uniform texture2D fs_xvg_text_atlas3;
layout(binding=4) uniform texture2D fs_xvg_text_atlas4;
layout(binding=5) uniform texture2D fs_xvg_text_atlas5;
layout(binding=6) uniform texture2D fs_xvg_text_atlas6;
layout(binding=7) uniform texture2D fs_xvg_text_atlas7;
layout(binding=8) uniform texture2D fs_xvg_text_atlas8;

in vec2 texcoord;
in flat uint atlas_idx;
in flat vec4 colour;
in flat float text_luma;
in flat vec2 text_gamma;

layout(location=0, index=0) out vec4 src;
layout(location=0, index=1) out vec4 src1;

void main() {
    // Normalised coords are too unreliable, even if the texture atlas is very small and when we're using
    // 'nearest neighbour' samplers, they really aren't great at finding the sample we want...
    ivec2 itexcoord = ivec2(texcoord);

    // NOTE: if we start atlas_idx from 1, then its really obvious when we haven't initialised it
    vec4 pixel_coverages = vec4(0);
    if (atlas_idx == 1)
        pixel_coverages = texelFetch(sampler2D(fs_xvg_text_atlas1, fs_xvg_text_smp), itexcoord, 0);
    if (atlas_idx == 2)
        pixel_coverages = texelFetch(sampler2D(fs_xvg_text_atlas2, fs_xvg_text_smp), itexcoord, 0);
    if (atlas_idx == 3)
        pixel_coverages = texelFetch(sampler2D(fs_xvg_text_atlas3, fs_xvg_text_smp), itexcoord, 0);
    if (atlas_idx == 4)
        pixel_coverages = texelFetch(sampler2D(fs_xvg_text_atlas4, fs_xvg_text_smp), itexcoord, 0);
    if (atlas_idx == 5)
        pixel_coverages = texelFetch(sampler2D(fs_xvg_text_atlas5, fs_xvg_text_smp), itexcoord, 0);
    if (atlas_idx == 6)
        pixel_coverages = texelFetch(sampler2D(fs_xvg_text_atlas6, fs_xvg_text_smp), itexcoord, 0);
    if (atlas_idx == 7)
        pixel_coverages = texelFetch(sampler2D(fs_xvg_text_atlas7, fs_xvg_text_smp), itexcoord, 0);
    if (atlas_idx == 8)
        pixel_coverages = texelFetch(sampler2D(fs_xvg_text_atlas8, fs_xvg_text_smp), itexcoord, 0);

    pixel_coverages.rgb = xvg_text_coverage(pixel_coverages.rgb, text_luma, text_gamma);

    // Premultiplied alpha
    src = vec4(colour.rgb * colour.a, colour.a) * vec4(pixel_coverages.rgb, 1);
	src1 = vec4(colour.a * pixel_coverages.rgb, colour.a);
}
@end

@program _xvg_text_singlechannel vs_xvg_text fs_xvg_text_singlechannel
@program _xvg_text_multichannel  vs_xvg_text fs_xvg_text_multichannel

// Clears the viewport to transparent: one triangle covering it, drawn with blending off. Clears one effect's region
// of the effects texture without touching the others
@vs vs_xvg_clear
void main()
{
    vec2 p      = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
@end

@fs fs_xvg_clear
out vec4 frag_color;
void main()
{
    frag_color = vec4(0.0);
}
@end

@program _xvg_clear vs_xvg_clear fs_xvg_clear

// Debug overlay of the compute painter, drawn over the presented image so the scene itself is never touched. One
// instance per tile: dirty tile k gets a translucent tint (paint flashing). One more instance draws the dirty tile
// count out of the total, read straight from tile_counts so nothing comes back to the CPU. Triangle strip, 4 vertices
@vs vs_xvg_paint_overlay
struct xvg_overlay_u32 {
    uint v;
};

// tile_counts layout: see xvg_bin_common
layout(binding=0) readonly buffer vs_xvg_paint_overlay_counts { xvg_overlay_u32 tile_counts[]; };

layout(binding=0) uniform vs_xvg_paint_overlay_uniforms {
    ivec2 u_target_size;   // device px of the scene, which the pass's viewport covers
    int   u_tiles_x;
    int   u_flash;         // 0: no tint. Else the tint index, changed every frame so back to back repaints show
    ivec2 u_counter_pos;   // device px top left of the counter. x < 0: no counter
};

out vec2 local_px;
out flat int mode; // 0 tint, 1 counter
out flat vec4 tint;
out flat ivec2 counts; // dirty, total

void main()
{
    uint n     = uint(u_tiles_x * ((u_target_size.y + 15) / 16));
    uint dirty = tile_counts[4u + n].v;
    uint i     = uint(gl_InstanceIndex);

    // Zero size quads rasterise nothing
    vec4 r = vec4(0.0); // x0, y0, x1, y1 device px
    mode   = 0;
    if (i < n)
    {
        if (u_flash != 0 && i < dirty)
        {
            uint e  = tile_counts[5u + n + i].v;
            vec2 t0 = vec2(float(e & 0xffffu), float(e >> 16)) * 16.0;
            r       = vec4(t0, min(t0 + vec2(16.0), vec2(u_target_size)));
        }
    }
    else if (u_counter_pos.x >= 0)
    {
        mode = 1;
        r    = vec4(vec2(u_counter_pos), vec2(u_counter_pos) + vec2(96.0, 20.0)); // 11 cells of 8x12 + 4 px padding
    }

    // Six hues, one per frame
    vec3 hues[6] = vec3[6](vec3(1.0, 0.2, 0.2), vec3(1.0, 0.8, 0.0), vec3(0.2, 1.0, 0.2), vec3(0.0, 0.9, 1.0),
                           vec3(0.3, 0.3, 1.0), vec3(1.0, 0.2, 1.0));
    tint         = vec4(hues[u_flash % 6], 0.3);
    counts = ivec2(int(dirty), int(n));

    vec2 corner = vec2(float(gl_VertexIndex & 1), float((gl_VertexIndex >> 1) & 1));
    vec2 p      = mix(r.xy, r.zw, corner);
    local_px    = p - r.xy;
    p           = (p + p) / vec2(u_target_size) - vec2(1.0);
    gl_Position = vec4(p.x, -p.y, 0.0, 1.0);
}
@end

@fs fs_xvg_paint_overlay
in vec2 local_px;
in flat int mode;
in flat vec4 tint;
in flat ivec2 counts;
out vec4 frag_color;

void main()
{
    if (mode == 0)
    {
        frag_color = tint;
        return;
    }

    // "ddddd/ttttt" in a 3x5 pixel font at 2 px per font pixel, cells 8x12, right aligned numbers
    ivec2 q      = ivec2(local_px) - ivec2(4);
    int   cell   = q.x >> 3;
    int   fx     = (q.x & 7) >> 1;
    int   fy     = q.y >> 1;
    bool  inside = q.x >= 0 && q.y >= 0 && cell < 11 && fx < 3 && fy < 5;

    // Glyph bits, top row first, bit 14 = top left. 0-9, then '/'
    uint glyph = 0u;
    if (inside)
    {
        if (cell == 5)
        {
            glyph = 0x12A4u;
        }
        else
        {
            int v     = cell < 5 ? counts.x : counts.y;
            int place = cell < 5 ? 4 - cell : 10 - cell;
            int div   = 1;
            for (int k = 0; k < place; k++)
                div *= 10;
            int d = (v / div) % 10;
            if (v >= div || place == 0)
            {
                uint font[10] = uint[10](0x7B6Fu, 0x2C97u, 0x73E7u, 0x73CFu, 0x5BC9u, 0x79CFu, 0x79EFu, 0x7249u,
                                         0x7BEFu, 0x7BCFu);
                glyph = font[d];
            }
        }
    }
    bool on    = inside && ((glyph >> uint(14 - (fy * 3 + fx))) & 1u) != 0u;
    frag_color = on ? vec4(1.0, 0.85, 0.3, 1.0) : vec4(0.0, 0.0, 0.0, 0.85);
}
@end

@program _xvg_paint_overlay vs_xvg_paint_overlay fs_xvg_paint_overlay

// ██████╗  █████╗ ██╗███╗   ██╗████████╗███████╗██████╗
// ██╔══██╗██╔══██╗██║████╗  ██║╚══██╔══╝██╔════╝██╔══██╗
// ██████╔╝███████║██║██╔██╗ ██║   ██║   █████╗  ██████╔╝
// ██╔═══╝ ██╔══██║██║██║╚██╗██║   ██║   ██╔══╝  ██╔══██╗
// ██║     ██║  ██║██║██║ ╚████║   ██║   ███████╗██║  ██║
// ╚═╝     ╚═╝  ╚═╝╚═╝╚═╝  ╚═══╝   ╚═╝   ╚══════╝╚═╝  ╚═╝

// Compute painter (PARTIAL_REDRAW_PLAN.md §3, "Painter interfaces"). One 8x8 workgroup per 16x16 tile, 2x2 pixels
// per thread. Each pixel walks its tile's items front to back with the under operator and writes the tile whole

@cs cs_xvg_paint
@include_block xvg_text_gamma

layout(local_size_x=8, local_size_y=8, local_size_z=1) in;

#define XVG_PAINT_SHAPE        0
#define XVG_PAINT_GLYPH        1
#define XVG_PAINT_EFFECT       2
#define XVG_PAINT_FLAG_NEAREST (1u << 8)
#define XVG_PAINT_TILE         16
#define XVG_PAINT_TILE_ITEMS   128

// Same as xvg_shape in vs_xvg_shapes
struct xvg_shape
{
    vec2 topleft;
    vec2 bottomright;
    uint sdf_data;
    uint borderradius_arcpie;
    uint texcoords_xy;
    uint texcoords_wh;
    uint buffer_idx_range;
    uint _unused;
    uint colour1;
    uint colour2;
    vec2 gradient_a;
    vec2 gradient_b;
};

// Same as xvg_text in vs_xvg_text
struct xvg_text
{
    uint topleft;
    uint atlas_coords;
    uint atlas_idx;
    uint colour;
};

struct xvg_line_segment {
    float y;
};

// XVGPaintDraw
struct xvg_paint_draw
{
    uint  item_start;
    uint  item_count;
    uint  kind_flags;
    uint  first_index;
    uint  clip_idx;
    uint  tex_map;
    uint  _pad0;
    uint  _pad1;
    vec2  scale;
    ivec2 effect_src;
    ivec4 effect_dst;
};

// XVGPaintItem
struct xvg_paint_item
{
    uint  kind_flags;
    uint  index;
    uint  draw_idx;
    uint  clip_idx;
    ivec4 bounds;
};

// XVGPaintTexture
struct xvg_paint_texture
{
    int  width;
    int  height;
    uint view_id;
    uint generation;
};

struct xvg_paint_u32 {
    uint v;
};

layout(binding=0) readonly buffer cs_xvg_paint_shapes_buffer { xvg_shape shapes[]; };
layout(binding=1) readonly buffer cs_xvg_paint_line_buffer { xvg_line_segment line_buffer[]; };
layout(binding=2) readonly buffer cs_xvg_paint_text_buffer { xvg_text text[]; };
layout(binding=3) readonly buffer cs_xvg_paint_draws_buffer { xvg_paint_draw draws[]; };
layout(binding=4) readonly buffer cs_xvg_paint_items_buffer { xvg_paint_item items[]; };
layout(binding=5) readonly buffer cs_xvg_paint_textures_buffer { xvg_paint_texture textures[]; };
layout(binding=6) readonly buffer cs_xvg_paint_tile_items_buffer { xvg_paint_u32 tile_items[]; };
layout(binding=7) readonly buffer cs_xvg_paint_tile_counts_buffer { xvg_paint_u32 tile_counts[]; };
layout(binding=8, rgba8) uniform writeonly image2D cs_xvg_paint_scene;

// Texture table entries 1-14 (view = 8 + entry)
layout(binding=9)  uniform texture2D cs_xvg_paint_tex1;
layout(binding=10) uniform texture2D cs_xvg_paint_tex2;
layout(binding=11) uniform texture2D cs_xvg_paint_tex3;
layout(binding=12) uniform texture2D cs_xvg_paint_tex4;
layout(binding=13) uniform texture2D cs_xvg_paint_tex5;
layout(binding=14) uniform texture2D cs_xvg_paint_tex6;
layout(binding=15) uniform texture2D cs_xvg_paint_tex7;
layout(binding=16) uniform texture2D cs_xvg_paint_tex8;
layout(binding=17) uniform texture2D cs_xvg_paint_tex9;
layout(binding=18) uniform texture2D cs_xvg_paint_tex10;
layout(binding=19) uniform texture2D cs_xvg_paint_tex11;
layout(binding=20) uniform texture2D cs_xvg_paint_tex12;
layout(binding=21) uniform texture2D cs_xvg_paint_tex13;
layout(binding=22) uniform texture2D cs_xvg_paint_tex14;
// Glyph atlases 1-8 (texture table entries 15-22)
layout(binding=23) uniform texture2D cs_xvg_paint_atlas1;
layout(binding=24) uniform texture2D cs_xvg_paint_atlas2;
layout(binding=25) uniform texture2D cs_xvg_paint_atlas3;
layout(binding=26) uniform texture2D cs_xvg_paint_atlas4;
layout(binding=27) uniform texture2D cs_xvg_paint_atlas5;
layout(binding=28) uniform texture2D cs_xvg_paint_atlas6;
layout(binding=29) uniform texture2D cs_xvg_paint_atlas7;
layout(binding=30) uniform texture2D cs_xvg_paint_atlas8;

layout(binding=0) uniform sampler cs_xvg_paint_smp_linear;
layout(binding=1) uniform sampler cs_xvg_paint_smp_nearest;

layout(binding=0) uniform cs_xvg_paint_uniforms {
    ivec2 u_target_size;
    int   u_tiles_x;
    int   u_item_cutoff; // uint bits: sokol-shdc uniform blocks take only float and int. 0xffffffff for none
    vec2  u_text_gamma;
    int   u_text_raster;
    int   u_num_draws;   // uint bits, as u_item_cutoff
};

@include_block xvg_shape_eval

// Linear sample of texture table entry 1-14. Compute has no derivatives, so level 0 explicitly
vec4 xvg_paint_sample_linear(uint e, vec2 uv)
{
    switch (e)
    {
    case 1u:  return textureLod(sampler2D(cs_xvg_paint_tex1,  cs_xvg_paint_smp_linear), uv, 0.0);
    case 2u:  return textureLod(sampler2D(cs_xvg_paint_tex2,  cs_xvg_paint_smp_linear), uv, 0.0);
    case 3u:  return textureLod(sampler2D(cs_xvg_paint_tex3,  cs_xvg_paint_smp_linear), uv, 0.0);
    case 4u:  return textureLod(sampler2D(cs_xvg_paint_tex4,  cs_xvg_paint_smp_linear), uv, 0.0);
    case 5u:  return textureLod(sampler2D(cs_xvg_paint_tex5,  cs_xvg_paint_smp_linear), uv, 0.0);
    case 6u:  return textureLod(sampler2D(cs_xvg_paint_tex6,  cs_xvg_paint_smp_linear), uv, 0.0);
    case 7u:  return textureLod(sampler2D(cs_xvg_paint_tex7,  cs_xvg_paint_smp_linear), uv, 0.0);
    case 8u:  return textureLod(sampler2D(cs_xvg_paint_tex8,  cs_xvg_paint_smp_linear), uv, 0.0);
    case 9u:  return textureLod(sampler2D(cs_xvg_paint_tex9,  cs_xvg_paint_smp_linear), uv, 0.0);
    case 10u: return textureLod(sampler2D(cs_xvg_paint_tex10, cs_xvg_paint_smp_linear), uv, 0.0);
    case 11u: return textureLod(sampler2D(cs_xvg_paint_tex11, cs_xvg_paint_smp_linear), uv, 0.0);
    case 12u: return textureLod(sampler2D(cs_xvg_paint_tex12, cs_xvg_paint_smp_linear), uv, 0.0);
    case 13u: return textureLod(sampler2D(cs_xvg_paint_tex13, cs_xvg_paint_smp_linear), uv, 0.0);
    case 14u: return textureLod(sampler2D(cs_xvg_paint_tex14, cs_xvg_paint_smp_linear), uv, 0.0);
    default:  return vec4(1.0);
    }
}

// Texel fetch of texture table entry 1-14. Nearest sampling is done with this, so each table texture pairs with one
// sampler only: 14 linear + 8 atlas pairs stay under SG_MAX_TEXTURE_SAMPLER_PAIRS (32)
vec4 xvg_paint_fetch(uint e, ivec2 xy)
{
    switch (e)
    {
    case 1u:  return texelFetch(sampler2D(cs_xvg_paint_tex1,  cs_xvg_paint_smp_linear), xy, 0);
    case 2u:  return texelFetch(sampler2D(cs_xvg_paint_tex2,  cs_xvg_paint_smp_linear), xy, 0);
    case 3u:  return texelFetch(sampler2D(cs_xvg_paint_tex3,  cs_xvg_paint_smp_linear), xy, 0);
    case 4u:  return texelFetch(sampler2D(cs_xvg_paint_tex4,  cs_xvg_paint_smp_linear), xy, 0);
    case 5u:  return texelFetch(sampler2D(cs_xvg_paint_tex5,  cs_xvg_paint_smp_linear), xy, 0);
    case 6u:  return texelFetch(sampler2D(cs_xvg_paint_tex6,  cs_xvg_paint_smp_linear), xy, 0);
    case 7u:  return texelFetch(sampler2D(cs_xvg_paint_tex7,  cs_xvg_paint_smp_linear), xy, 0);
    case 8u:  return texelFetch(sampler2D(cs_xvg_paint_tex8,  cs_xvg_paint_smp_linear), xy, 0);
    case 9u:  return texelFetch(sampler2D(cs_xvg_paint_tex9,  cs_xvg_paint_smp_linear), xy, 0);
    case 10u: return texelFetch(sampler2D(cs_xvg_paint_tex10, cs_xvg_paint_smp_linear), xy, 0);
    case 11u: return texelFetch(sampler2D(cs_xvg_paint_tex11, cs_xvg_paint_smp_linear), xy, 0);
    case 12u: return texelFetch(sampler2D(cs_xvg_paint_tex12, cs_xvg_paint_smp_linear), xy, 0);
    case 13u: return texelFetch(sampler2D(cs_xvg_paint_tex13, cs_xvg_paint_smp_linear), xy, 0);
    case 14u: return texelFetch(sampler2D(cs_xvg_paint_tex14, cs_xvg_paint_smp_linear), xy, 0);
    default:  return vec4(1.0);
    }
}

// Glyph atlas 1-8. Atlases pair with the nearest sampler, which texelFetch ignores
vec4 xvg_paint_fetch_atlas(uint atlas_idx, ivec2 xy)
{
    switch (atlas_idx)
    {
    case 1u: return texelFetch(sampler2D(cs_xvg_paint_atlas1, cs_xvg_paint_smp_nearest), xy, 0);
    case 2u: return texelFetch(sampler2D(cs_xvg_paint_atlas2, cs_xvg_paint_smp_nearest), xy, 0);
    case 3u: return texelFetch(sampler2D(cs_xvg_paint_atlas3, cs_xvg_paint_smp_nearest), xy, 0);
    case 4u: return texelFetch(sampler2D(cs_xvg_paint_atlas4, cs_xvg_paint_smp_nearest), xy, 0);
    case 5u: return texelFetch(sampler2D(cs_xvg_paint_atlas5, cs_xvg_paint_smp_nearest), xy, 0);
    case 6u: return texelFetch(sampler2D(cs_xvg_paint_atlas6, cs_xvg_paint_smp_nearest), xy, 0);
    case 7u: return texelFetch(sampler2D(cs_xvg_paint_atlas7, cs_xvg_paint_smp_nearest), xy, 0);
    case 8u: return texelFetch(sampler2D(cs_xvg_paint_atlas8, cs_xvg_paint_smp_nearest), xy, 0);
    default: return vec4(0.0);
    }
}

// The tile's items, loaded once per workgroup
shared uint  s_kind_flags[XVG_PAINT_TILE_ITEMS];
shared uint  s_index[XVG_PAINT_TILE_ITEMS];
shared uint  s_draw_idx[XVG_PAINT_TILE_ITEMS];
shared ivec4 s_bounds[XVG_PAINT_TILE_ITEMS];

void main()
{
    // Dispatched indirectly over the dirty tile list, rows of 256 (XVG_PAINT_DISPATCH_X); see tile_counts[] in
    // xvg_bin_common. The last row's spare workgroups leave before any barrier
    uint num_tiles = uint(u_tiles_x * ((u_target_size.y + XVG_PAINT_TILE - 1) / XVG_PAINT_TILE));
    uint k         = gl_WorkGroupID.y * 256u + gl_WorkGroupID.x;
    if (k >= tile_counts[4u + num_tiles].v)
        return;
    uint  e    = tile_counts[5u + num_tiles + k].v;
    ivec2 txy  = ivec2(int(e & 0xffffu), int(e >> 16));
    uint tile  = uint(txy.y * u_tiles_x + txy.x);
    uint lane  = gl_LocalInvocationIndex;
    uint count = min(tile_counts[4u + tile].v, uint(XVG_PAINT_TILE_ITEMS));

    // Load the list. Items at or after the cutoff are dropped here; the list is in draw order, so the rest are a prefix
    {
        for (uint j = lane; j < count; j += 64u)
        {
            uint w  = tile_items[tile * 64u + j / 2u].v;
            uint it = (w >> (16u * (j & 1u))) & 0xffffu;
            xvg_paint_item item = items[it];
            s_kind_flags[j] = item.kind_flags;
            s_index[j]      = item.index;
            s_draw_idx[j]   = item.draw_idx;
            // An item past the cutoff gets empty bounds, so no pixel takes it
            s_bounds[j]     = it < uint(u_item_cutoff) ? item.bounds : ivec4(0);
        }
        barrier();
    }

    ivec2 tile_xy = txy * XVG_PAINT_TILE;
    ivec2 base_xy = tile_xy + ivec2(gl_LocalInvocationID.xy) * 2;

    // Premultiplied colour and per channel transmittance of each of this thread's 2x2 pixels
    vec3 acc[4];
    vec3 trans[4];
    for (int k = 0; k < 4; k++)
    {
        acc[k]   = vec3(0.0);
        trans[k] = vec3(1.0);
    }
    const float stop_trans = 1.0 / 512.0;
    bool done = false;

    for (int j = int(count) - 1; j >= 0 && !done; j--)
    {
        ivec4 bounds = s_bounds[j];
        // Skip items that touch none of this thread's pixels
        if (base_xy.x + 1 < bounds.x || base_xy.x >= bounds.z || base_xy.y + 1 < bounds.y || base_xy.y >= bounds.w)
            continue;

        uint           kind_flags = s_kind_flags[j];
        uint           kind       = kind_flags & 0xffu;
        xvg_paint_draw draw       = draws[s_draw_idx[j]];

        if (kind == uint(XVG_PAINT_SHAPE))
        {
            xvg_shape vert = shapes[s_index[j]];

            // Per shape setup, as vs_xvg_shapes does per vertex
            float vw = vert.bottomright.x - vert.topleft.x;
            float vh = vert.bottomright.y - vert.topleft.y;

            float px_scale = vw / vh;
            vec4  sdf_data = unpackUnorm4x8(vert.sdf_data);

            uint  tex_idx   = (vert.sdf_data >> 0) & 0xffu;
            uint  sdf_type  = (vert.sdf_data >> 8) & 0x0fu;
            uint  grad_type = (vert.sdf_data >> 12) & 0x0fu;
            float feather   = 2.0 / vh;

            float stroke_width_px = sdf_data.w * (255.0 / 16.0);
            float stroke_width    = px_scale * 2.0 * stroke_width_px / vw;

            uint tex_entry = tex_idx == 0u ? 0u : (draw.tex_map >> (8u * (tex_idx - 1u))) & 0xffu;
            vec2 texture_size = vec2(textures[tex_entry].width, textures[tex_entry].height);

            vec2 texcoords_xy = unpackUnorm2x16(vert.texcoords_xy) * vec2(65535) - vec2(32767);
            vec2 texcoords_rb = unpackUnorm2x16(vert.texcoords_wh) * vec2(65535) + texcoords_xy;
            texcoords_xy = texcoords_xy / texture_size;
            texcoords_rb = texcoords_rb / texture_size;

            vec4 borderradius_arcpie = vec4(0);
            if (sdf_type == uint(XVG_SHAPE_RECTANGLE_FILL)
            ||  sdf_type == uint(XVG_SHAPE_RECTANGLE_STROKE)
            ||  sdf_type == uint(XVG_SHAPE_LINE_PLOT)
            ||  sdf_type == uint(XVG_SHAPE_LINE_PLOT_FILL_TOP)
            ||  sdf_type == uint(XVG_SHAPE_LINE_PLOT_FILL_BOTTOM))
            {
                borderradius_arcpie = (unpackUnorm4x8(vert.borderradius_arcpie) * 255.0) / vec4(vh * 0.5);
            }
            if (sdf_type == uint(XVG_SHAPE_TRIANGLE_FILL)
            ||  sdf_type == uint(XVG_SHAPE_TRIANGLE_STROKE)
            ||  sdf_type == uint(XVG_SHAPE_PIE_FILL)
            ||  sdf_type == uint(XVG_SHAPE_PIE_STROKE)
            ||  sdf_type == uint(XVG_SHAPE_ARC_ROUND_STROKE)
            ||  sdf_type == uint(XVG_SHAPE_ARC_BUTT_STROKE))
            {
                vec2 arcpie = 2.0 * PI * unpackUnorm2x16(vert.borderradius_arcpie);
                borderradius_arcpie.xy = vec2(cos(arcpie.x), sin(arcpie.x));
                borderradius_arcpie.zw = vec2(sin(arcpie.y), cos(arcpie.y));
            }
            // Round trip through snorm as the varyings do, so results match the raster path
            uint br1 = packSnorm2x16(borderradius_arcpie.xy);
            uint br2 = packSnorm2x16(borderradius_arcpie.zw);

            uint  buffer_idx_range = 0u;
            float px_inc           = 0.0;
            if (sdf_type == uint(XVG_SHAPE_LINE_PLOT)
            ||  sdf_type == uint(XVG_SHAPE_LINE_ROUND)
            ||  sdf_type == uint(XVG_SHAPE_LINE_PLOT_FILL_TOP)
            ||  sdf_type == uint(XVG_SHAPE_LINE_PLOT_FILL_BOTTOM))
            {
                vec2 range       = unpackUnorm2x16(vert.buffer_idx_range) * vec2(65535);
                buffer_idx_range = vert.buffer_idx_range;
                px_inc           = 2.0 / max(range.y - range.x, 1.0);
            }

            vec2 gradient_a = vec2(0);
            vec2 gradient_b = vec2(0);
            if (grad_type == uint(XVG_COLOUR_LINEAR_GRADIENT))
            {
                gradient_a = (vert.gradient_a - vert.topleft) / vec2(vw, vh);
                gradient_b = (vert.gradient_b - vert.topleft) / vec2(vw, vh);
            }
            if (grad_type == uint(XVG_COLOUR_RADIAL_GRADIENT))
            {
                gradient_a = (vert.gradient_a - vert.topleft) / vec2(vw, vh);
                gradient_b = vec2(vw, vh) / vert.gradient_b;
            }
            if (grad_type == uint(XVG_COLOUR_CONIC_GRADIENT))
            {
                float rotation = vert.gradient_a.x * 2.0 * PI;
                gradient_a = vec2(cos(rotation), sin(rotation));
                gradient_b = vert.gradient_b;
            }
            if (grad_type == uint(XVG_COLOUR_DROP_SHADOW) || grad_type == uint(XVG_COLOUR_INNER_SHADOW))
            {
                gradient_a = vert.gradient_a / vec2(-vw, vh);
                gradient_b = vert.gradient_b / vh;
            }

            bool nearest = (kind_flags & XVG_PAINT_FLAG_NEAREST) != 0u;

            for (int k = 0; k < 4; k++)
            {
                ivec2 pix = base_xy + ivec2(k & 1, k >> 1);
                if (pix.x < bounds.x || pix.x >= bounds.z || pix.y < bounds.y || pix.y >= bounds.w)
                    continue;
                if (max(trans[k].r, max(trans[k].g, trans[k].b)) < stop_trans)
                    continue;

                // Pixel centre in the pass's logical px, then where it lands in the quad. The rasteriser covers a pixel
                // when its centre is inside the quad
                vec2 lp = (vec2(pix) + vec2(0.5)) / draw.scale;
                vec2 uv = (lp - vert.topleft) / vec2(vw, vh);
                if (uv.x < 0.0 || uv.x >= 1.0 || uv.y < 0.0 || uv.y >= 1.0)
                    continue;

                vec2 p        = vec2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
                vec2 texcoord = mix(texcoords_xy, texcoords_rb, uv);

                vec4 col = vec4(1);
                if (tex_idx != 0u)
                {
                    if (nearest)
                    {
                        ivec2 tsize = ivec2(texture_size);
                        ivec2 txy   = clamp(ivec2(floor(texcoord * texture_size)), ivec2(0), tsize - ivec2(1));
                        col         = xvg_paint_fetch(tex_entry, txy);
                    }
                    else
                    {
                        col = xvg_paint_sample_linear(tex_entry, texcoord);
                    }
                }

                col = xvg_shape_eval(col, p, sdf_type, grad_type, buffer_idx_range, px_scale, px_inc, feather,
                    stroke_width, br1, br2, vert.colour1, vert.colour2, gradient_a, gradient_b);

                // Straight alpha, as BLEND_DEFAULT: src * a + dst * (1 - a)
                acc[k]   += trans[k] * col.rgb * col.a;
                trans[k] *= vec3(1.0 - col.a);
            }
        }
        else if (kind == uint(XVG_PAINT_GLYPH))
        {
            xvg_text obj = text[s_index[j]];

            // Per glyph setup, as vs_xvg_text does per vertex
            vec4 atlas_coords = unpackUnorm4x8(obj.atlas_coords) * 255.0;
            atlas_coords.xy  *= 2.0; // XVG_ATLAS_CELL: x and y are in 2x2 px cells, w and h in pixels
            vec2 topleft      = unpackUnorm2x16(obj.topleft) * vec2(65535) - vec2(32767);
            vec4 colour       = unpackUnorm4x8(obj.colour).abgr;
            float text_luma   = dot(colour.rgb, vec3(0.2126, 0.7152, 0.0722));

            for (int k = 0; k < 4; k++)
            {
                ivec2 pix = base_xy + ivec2(k & 1, k >> 1);
                if (pix.x < bounds.x || pix.x >= bounds.z || pix.y < bounds.y || pix.y >= bounds.w)
                    continue;
                if (max(trans[k].r, max(trans[k].g, trans[k].b)) < stop_trans)
                    continue;

                vec2 gp = (vec2(pix) + vec2(0.5)) / draw.scale - topleft;
                if (gp.x < 0.0 || gp.x >= atlas_coords.z || gp.y < 0.0 || gp.y >= atlas_coords.w)
                    continue;

                ivec2 itexcoord = ivec2(atlas_coords.xy + gp);
                vec4  texel     = xvg_paint_fetch_atlas(obj.atlas_idx, itexcoord);

                // Grey and LCD share this path: the raster type only picks the atlas channels
                vec3 cov = u_text_raster == 0 ? vec3(texel.r) : texel.rgb;
                cov      = xvg_text_coverage(cov, text_luma, u_text_gamma);

                // As fs_xvg_text_multichannel's dual-source blend: src = rgb * a * cov, src1 = a * cov
                acc[k]   += trans[k] * colour.rgb * colour.a * cov;
                trans[k] *= vec3(1.0) - colour.a * cov;
            }
        }
        else if (kind == uint(XVG_PAINT_EFFECT))
        {
            uint tex_entry = draw.tex_map & 0xffu;
            for (int k = 0; k < 4; k++)
            {
                ivec2 pix = base_xy + ivec2(k & 1, k >> 1);
                if (pix.x < bounds.x || pix.x >= bounds.z || pix.y < bounds.y || pix.y >= bounds.w)
                    continue;
                if (pix.x < draw.effect_dst.x || pix.x >= draw.effect_dst.z || pix.y < draw.effect_dst.y || pix.y >= draw.effect_dst.w)
                    continue;
                if (max(trans[k].r, max(trans[k].g, trans[k].b)) < stop_trans)
                    continue;

                // Premultiplied
                vec4 col  = xvg_paint_fetch(tex_entry, draw.effect_src + pix - draw.effect_dst.xy);
                acc[k]   += trans[k] * col.rgb;
                trans[k] *= vec3(1.0 - col.a);
            }
        }

        bool all_done = true;
        for (int k = 0; k < 4; k++)
            all_done = all_done && max(trans[k].r, max(trans[k].g, trans[k].b)) < stop_trans;
        done = all_done;
    }

    // What's left shows the clear colour, opaque black, which adds nothing to acc
    for (int k = 0; k < 4; k++)
    {
        ivec2 pix = base_xy + ivec2(k & 1, k >> 1);
        if (pix.x < u_target_size.x && pix.y < u_target_size.y)
            imageStore(cs_xvg_paint_scene, pix, vec4(acc[k], 1.0));
    }
}
@end

@program _xvg_paint cs_xvg_paint

// GPU binning (PARTIAL_REDRAW_PLAN.md §4 steps 0-5, §7 gate). Dispatches before the paint, in one compute pass:
//   cs_xvg_bin_clear  zeroes the coarse bitsets and the tile overflow counter, seeds the gate word
//   cs_xvg_bin_items  one thread per item: expands draw records into items, computes bounds, hashes the item, sets coarse bits
//   cs_xvg_bin_tiles  one 8x8 workgroup per tile: scans its region's bitset in order and writes the tile's list, its
//                     hash and changed flag, and opens the gate if it changed under a watch rect
//   cs_xvg_bin_mark   one thread per tile: appends the dirty tiles, forcing the gate rects only while the gate is open
//   cs_xvg_bin_args   the painter's indirect args and the gated capture-paint args
//   cs_xvg_gate_args  the final gate word and the gated args registered with xvg_command_list_gate_args()
// Each binds only what it reads, in its own slots

@block xvg_bin_common
#define XVG_PAINT_TILE       16
#define XVG_PAINT_TILE_ITEMS 128
#define XVG_PAINT_REGION     128

struct xvg_bin_u32 {
    uint v;
};

#define XVG_HASH_SEED 2166136261u // as in xvg.h

// Shared by all three binning shaders
layout(binding=0) uniform cs_xvg_bin_uniforms {
    ivec2 u_target_size;      // device px
    int   u_num_items;
    int   u_num_draws;
    int   u_regions_x;        // ceil(width / 128)
    int   u_words_per_region; // ceil(num_items / 32)
    int   u_tiles_x;          // ceil(width / 16)
    int   u_num_words;        // coarse bitset words: regions_x * regions_y * words_per_region
    int   u_num_line_segments; // length of line_segments[], for the item hashes
    int   u_num_generations;   // length of generations[], for the item hashes
    int   u_frame_seed;        // uint bits: tile hash seed, FNV-1a of the frame-wide inputs
    int   u_invalidate;        // nonzero: every tile is dirty
    int   u_num_dirty_rects;   // forced-dirty rects in u_dirty_rects
    int   u_gate_open;         // nonzero: the CPU opened the gate. cs_xvg_bin_clear seeds the gate word with it
    int   u_gate_all;          // nonzero: frame drawn raster, cs_xvg_gate_args opens the gate whatever the word says
    int   u_num_watch_rects;   // in u_watch_rects
    int   u_num_gate_rects;    // in u_gate_rects
    int   u_num_gate_args;     // in u_gate_args
    ivec4 u_dirty_rects[16];   // XVG_PAINT_DIRTY_RECTS_CAPACITY. x0, y0, x1, y1 device px, half-open
    ivec4 u_watch_rects[16];   // XVG_GATE_CAPACITY. Gated passes' watch rects: a changed tile meeting one opens the gate
    ivec4 u_gate_rects[16];    // XVG_GATE_RECTS_CAPACITY. Forced dirty only while the gate is open, as are the watch rects
    ivec4 u_gate_args[32];     // XVG_GATE_ARGS_CAPACITY. xyz: base dispatch args, written gate-masked to the gate buffer
};

// tile_counts[] words, N tiles (also read by cs_xvg_paint):
//   0           tiles that overflowed their 128 items this frame
//   1-3         the painter's sg_dispatch_indirect args (x, y, z), XVG_PAINT_DISPATCH_X dirty tiles per row
//   4 + t       tile t's item count
//   4 + N       dirty tile count
//   5 + N + k   dirty tile k: tx | ty << 16
//   5 + 2N + t  tile t's hash, from the last binned frame until fine binning replaces it
//   5 + 3N + t  nonzero: tile t changed this frame (hash differs or u_invalidate). Fine binning to cs_xvg_bin_mark
//
// gate[] words (XVGCommandList gate buffer, also indirect args; plan §7):
//   0           the gate: nonzero is open. Seeded with u_gate_open, ORed by fine binning, final after cs_xvg_gate_args
//   1-3         the capture paints' args: tile_counts[1-3] when open, else 0
//   4 + 3i      gated args i (x, y, z): u_gate_args[i].xyz when open, else 0
#define XVG_PAINT_DISPATCH_X 256u

bool xvg_rect_meets(ivec4 a, ivec4 b)
{
    return a.x < b.z && a.z > b.x && a.y < b.w && a.w > b.y;
}
uint xvg_bin_num_tiles()
{
    return uint(u_tiles_x * ((u_target_size.y + XVG_PAINT_TILE - 1) / XVG_PAINT_TILE));
}

// 32-bit FNV-1a over one 32-bit word, as xvg_hash_words()
uint xvg_hash(uint h, uint w)
{
    return (h ^ w) * 16777619u;
}
@end

@cs cs_xvg_bin_clear
@include_block xvg_bin_common
layout(local_size_x=64, local_size_y=1, local_size_z=1) in;

layout(binding=0) buffer cs_xvg_bin_clear_coarse_buffer { xvg_bin_u32 coarse_bits[]; };
layout(binding=1) buffer cs_xvg_bin_clear_counts_buffer { xvg_bin_u32 tile_counts[]; };
layout(binding=2) buffer cs_xvg_bin_clear_gate_buffer { xvg_bin_u32 gate[]; };

void main()
{
    uint i = gl_GlobalInvocationID.x;
    if (i < uint(u_num_words))
        coarse_bits[i].v = 0u;
    if (i == 0u)
    {
        tile_counts[0].v                       = 0u;
        tile_counts[4u + xvg_bin_num_tiles()].v = 0u;
        gate[0].v                               = u_gate_open != 0 ? 1u : 0u;
    }
}
@end

@cs cs_xvg_bin_items
@include_block xvg_bin_common
layout(local_size_x=64, local_size_y=1, local_size_z=1) in;

#define XVG_PAINT_SHAPE  0u
#define XVG_PAINT_GLYPH  1u
#define XVG_PAINT_EFFECT 2u

// Same as xvg_shape in vs_xvg_shapes
struct xvg_shape
{
    vec2 topleft;
    vec2 bottomright;
    uint sdf_data;
    uint borderradius_arcpie;
    uint texcoords_xy;
    uint texcoords_wh;
    uint buffer_idx_range;
    uint _unused;
    uint colour1;
    uint colour2;
    vec2 gradient_a;
    vec2 gradient_b;
};

// Same as xvg_text in vs_xvg_text
struct xvg_text
{
    uint topleft;
    uint atlas_coords;
    uint atlas_idx;
    uint colour;
};

// XVGPaintDraw
struct xvg_paint_draw
{
    uint  item_start;
    uint  item_count;
    uint  kind_flags;
    uint  first_index;
    uint  clip_idx;
    uint  tex_map;
    uint  _pad0;
    uint  _pad1;
    vec2  scale;
    ivec2 effect_src;
    ivec4 effect_dst;
};

// XVGPaintItem
struct xvg_paint_item
{
    uint  kind_flags;
    uint  index;
    uint  draw_idx;
    uint  clip_idx;
    ivec4 bounds;
};

struct xvg_bin_clip {
    ivec4 r;
};

// XVGPaintTexture
struct xvg_paint_texture
{
    int  width;
    int  height;
    uint view_id;
    uint generation;
};

struct xvg_line_segment {
    float y;
};

#define XVG_SHAPE_LINE_PLOT             12u
#define XVG_SHAPE_LINE_PLOT_FILL_TOP    13u
#define XVG_SHAPE_LINE_PLOT_FILL_BOTTOM 14u

layout(binding=0) readonly buffer cs_xvg_bin_items_shapes_buffer { xvg_shape shapes[]; };
layout(binding=1) readonly buffer cs_xvg_bin_items_text_buffer { xvg_text text[]; };
layout(binding=2) readonly buffer cs_xvg_bin_items_draws_buffer { xvg_paint_draw draws[]; };
layout(binding=3) readonly buffer cs_xvg_bin_items_clips_buffer { xvg_bin_clip clips[]; };
layout(binding=4) buffer cs_xvg_bin_items_items_buffer { xvg_paint_item items[]; };
layout(binding=5) buffer cs_xvg_bin_items_coarse_buffer { xvg_bin_u32 coarse_bits[]; };
layout(binding=6) readonly buffer cs_xvg_bin_items_lines_buffer { xvg_line_segment line_segments[]; };
layout(binding=7) readonly buffer cs_xvg_bin_items_textures_buffer { xvg_paint_texture textures[]; };
layout(binding=8) readonly buffer cs_xvg_bin_items_generations_buffer { xvg_bin_u32 generations[]; };
layout(binding=9) buffer cs_xvg_bin_items_hashes_buffer { xvg_bin_u32 item_hashes[]; };

// Folds a texture table entry's view id and its generation. The generation comes from generations[], keyed by the
// view's slot as xvg_texture_slot()
uint xvg_hash_texture(uint h, uint entry)
{
    uint view_id = textures[entry].view_id;
    uint slot    = view_id & 0xffffu;
    uint gen     = slot < uint(u_num_generations) ? generations[slot].v : 0u;
    h = xvg_hash(h, view_id);
    h = xvg_hash(h, gen);
    return h;
}

void main()
{
    uint i = gl_GlobalInvocationID.x;
    if (i >= uint(u_num_items))
        return;

    // The draw record with the largest item_start <= i. draws[0].item_start is 0
    uint lo = 0u;
    uint hi = uint(u_num_draws) - 1u;
    while (lo < hi)
    {
        uint mid = (lo + hi + 1u) >> 1;
        if (draws[mid].item_start <= i)
            lo = mid;
        else
            hi = mid - 1u;
    }
    xvg_paint_draw d = draws[lo];
    uint kind  = d.kind_flags & 0xffu;
    uint index = kind == XVG_PAINT_EFFECT ? 0u : d.first_index + (i - d.item_start);

    // Device px rect the item can touch, mirroring the vertex shaders: round outward plus a 1px margin
    ivec4 b;
    if (kind == XVG_PAINT_SHAPE)
    {
        xvg_shape s = shapes[index];
        vec2 p0 = s.topleft * d.scale;
        vec2 p1 = s.bottomright * d.scale;
        b = ivec4(ivec2(floor(p0)) - ivec2(1), ivec2(ceil(p1)) + ivec2(1));
    }
    else if (kind == XVG_PAINT_GLYPH)
    {
        xvg_text t      = text[index];
        vec2 topleft    = unpackUnorm2x16(t.topleft) * vec2(65535) - vec2(32767);
        vec2 wh         = (unpackUnorm4x8(t.atlas_coords) * 255).zw;
        vec2 p0         = topleft * d.scale;
        vec2 p1         = (topleft + wh) * d.scale;
        b = ivec4(ivec2(floor(p0)) - ivec2(1), ivec2(ceil(p1)) + ivec2(1));
    }
    else
    {
        b = d.effect_dst; // Already whole device px
    }

    // Intersect with the clip rect, then clamp to the target. Half-open
    ivec4 c = clips[d.clip_idx].r;
    b.xy = max(b.xy, max(c.xy, ivec2(0)));
    b.zw = min(b.zw, min(c.zw, u_target_size));

    xvg_paint_item item;
    item.kind_flags = d.kind_flags;
    item.index      = index;
    item.draw_idx   = lo;
    item.clip_idx   = d.clip_idx;
    item.bounds     = b;
    items[i] = item;

    // Item hash (plan §4 step 1). Only what changes the item's pixels: never its index, draw or clip index, so an
    // insertion earlier in the frame leaves the hashes of later items alone. Bounds follow from what's hashed
    {
        uint h = XVG_HASH_SEED;
        h = xvg_hash(h, d.kind_flags); // kind and the sampler flag
        h = xvg_hash(h, uint(u_target_size.x));
        h = xvg_hash(h, uint(u_target_size.y));
        h = xvg_hash(h, floatBitsToUint(d.scale.x));
        h = xvg_hash(h, floatBitsToUint(d.scale.y));
        h = xvg_hash(h, uint(c.x));
        h = xvg_hash(h, uint(c.y));
        h = xvg_hash(h, uint(c.z));
        h = xvg_hash(h, uint(c.w));
        if (kind == XVG_PAINT_SHAPE)
        {
            xvg_shape s = shapes[index];
            h = xvg_hash(h, floatBitsToUint(s.topleft.x));
            h = xvg_hash(h, floatBitsToUint(s.topleft.y));
            h = xvg_hash(h, floatBitsToUint(s.bottomright.x));
            h = xvg_hash(h, floatBitsToUint(s.bottomright.y));
            h = xvg_hash(h, s.sdf_data);
            h = xvg_hash(h, s.borderradius_arcpie);
            h = xvg_hash(h, s.texcoords_xy);
            h = xvg_hash(h, s.texcoords_wh);
            h = xvg_hash(h, s.buffer_idx_range);
            h = xvg_hash(h, s._unused);
            h = xvg_hash(h, s.colour1);
            h = xvg_hash(h, s.colour2);
            h = xvg_hash(h, floatBitsToUint(s.gradient_a.x));
            h = xvg_hash(h, floatBitsToUint(s.gradient_a.y));
            h = xvg_hash(h, floatBitsToUint(s.gradient_b.x));
            h = xvg_hash(h, floatBitsToUint(s.gradient_b.y));

            uint tex_idx = s.sdf_data & 0xffu;
            if (tex_idx != 0u)
                h = xvg_hash_texture(h, (d.tex_map >> (8u * (tex_idx - 1u))) & 0xffu);

            // Line plots read line_segments[range.x, range.y). LINE_ROUND's buffer_idx_range is a direction flag
            uint sdf_type = (s.sdf_data >> 8) & 0x0fu;
            if (sdf_type == XVG_SHAPE_LINE_PLOT
            ||  sdf_type == XVG_SHAPE_LINE_PLOT_FILL_TOP
            ||  sdf_type == XVG_SHAPE_LINE_PLOT_FILL_BOTTOM)
            {
                uint l0 = s.buffer_idx_range & 0xffffu;
                uint l1 = min(s.buffer_idx_range >> 16, uint(u_num_line_segments));
                for (uint l = l0; l < l1; l++)
                    h = xvg_hash(h, floatBitsToUint(line_segments[l].y));
            }
        }
        else if (kind == XVG_PAINT_GLYPH)
        {
            xvg_text t = text[index];
            h = xvg_hash(h, t.topleft);
            h = xvg_hash(h, t.atlas_coords);
            h = xvg_hash(h, t.atlas_idx);
            h = xvg_hash(h, t.colour);
            // Atlases are texture table entries 15-22 for atlas_idx 1-8
            uint a = t.atlas_idx;
            if (a >= 1u && a <= 8u)
                h = xvg_hash_texture(h, 14u + a);
        }
        else
        {
            h = xvg_hash(h, uint(d.effect_src.x));
            h = xvg_hash(h, uint(d.effect_src.y));
            h = xvg_hash(h, uint(d.effect_dst.x));
            h = xvg_hash(h, uint(d.effect_dst.y));
            h = xvg_hash(h, uint(d.effect_dst.z));
            h = xvg_hash(h, uint(d.effect_dst.w));
            h = xvg_hash_texture(h, d.tex_map & 0xffu);
        }
        item_hashes[i].v = h;
    }

    // Coarse binning. Empty items are never binned
    if (b.x >= b.z || b.y >= b.w)
        return;
    ivec2 r0  = b.xy / XVG_PAINT_REGION;
    ivec2 r1  = (b.zw - ivec2(1)) / XVG_PAINT_REGION;
    uint  bit = 1u << (i & 31u);
    uint  w   = i >> 5;
    for (int ry = r0.y; ry <= r1.y; ry++)
    {
        for (int rx = r0.x; rx <= r1.x; rx++)
        {
            uint r = uint(ry * u_regions_x + rx);
            atomicOr(coarse_bits[r * uint(u_words_per_region) + w].v, bit);
        }
    }
}
@end

@cs cs_xvg_bin_tiles
@include_block xvg_bin_common
layout(local_size_x=8, local_size_y=8, local_size_z=1) in;

// XVGPaintItem
struct xvg_paint_item
{
    uint  kind_flags;
    uint  index;
    uint  draw_idx;
    uint  clip_idx;
    ivec4 bounds;
};

layout(binding=0) readonly buffer cs_xvg_bin_tiles_items_buffer { xvg_paint_item items[]; };
layout(binding=1) readonly buffer cs_xvg_bin_tiles_coarse_buffer { xvg_bin_u32 coarse_bits[]; };
layout(binding=2) buffer cs_xvg_bin_tiles_tile_items_buffer { xvg_bin_u32 tile_items[]; };
layout(binding=3) buffer cs_xvg_bin_tiles_tile_counts_buffer { xvg_bin_u32 tile_counts[]; };
layout(binding=4) readonly buffer cs_xvg_bin_tiles_hashes_buffer { xvg_bin_u32 item_hashes[]; };
layout(binding=5) buffer cs_xvg_bin_tiles_gate_buffer { xvg_bin_u32 gate[]; };

shared uint s_list[XVG_PAINT_TILE_ITEMS];   // item indices in draw order, packed in pairs at the end
shared uint s_hashes[XVG_PAINT_TILE_ITEMS]; // their item hashes
shared uint s_count[64];                    // per thread kept count, then its exclusive prefix
shared uint s_total;                        // items kept so far, may exceed XVG_PAINT_TILE_ITEMS

// Dispatched as (tiles_x, tiles_y). 64 threads each take one bitset word (32 items) per round. Each keeps the
// items that overlap the tile, a prefix sum over the threads gives each its place, so the list stays in draw order.
// Then the tile hash (plan §4 steps 3-4): the kept items' hashes folded in draw order onto the frame seed, compared
// with last frame's to append the tile to the dirty list
void main()
{
    uint  lid  = gl_LocalInvocationIndex;
    ivec2 txy  = ivec2(gl_WorkGroupID.xy);
    uint  tile = uint(txy.y * u_tiles_x + txy.x);
    ivec4 tb   = ivec4(txy * XVG_PAINT_TILE, txy * XVG_PAINT_TILE + ivec2(XVG_PAINT_TILE));
    ivec2 rxy  = txy / (XVG_PAINT_REGION / XVG_PAINT_TILE);
    uint  base = uint(rxy.y * u_regions_x + rxy.x) * uint(u_words_per_region);

    if (lid == 0u)
        s_total = 0u;
    barrier();

    for (int w0 = 0; w0 < u_words_per_region; w0 += 64)
    {
        // Keep mask of this thread's word
        uint keep = 0u;
        uint w    = uint(w0) + lid;
        if (w < uint(u_words_per_region))
        {
            uint bits = coarse_bits[base + w].v;
            while (bits != 0u)
            {
                int   b  = findLSB(bits);
                bits    &= bits - 1u;
                ivec4 ib = items[w * 32u + uint(b)].bounds;
                if (ib.x < tb.z && ib.z > tb.x && ib.y < tb.w && ib.w > tb.y)
                    keep |= 1u << uint(b);
            }
        }
        s_count[lid] = uint(bitCount(keep));
        barrier();

        // Exclusive prefix over the 64 threads. Serial: it's 64 adds, against up to 32 item reads per thread
        if (lid == 0u)
        {
            uint sum = s_total;
            for (int t = 0; t < 64; t++)
            {
                uint n     = s_count[t];
                s_count[t] = sum;
                sum       += n;
            }
            s_total = sum;
        }
        barrier();

        uint at = s_count[lid];
        while (keep != 0u && at < uint(XVG_PAINT_TILE_ITEMS))
        {
            int b  = findLSB(keep);
            keep  &= keep - 1u;
            s_list[at] = w * 32u + uint(b);
            at++;
        }
        barrier(); // s_count and s_total are rewritten next round
    }

    // One packed word per thread: entry j is bits 16 * (j & 1) of word j / 2
    uint total = s_total;
    uint count = min(total, uint(XVG_PAINT_TILE_ITEMS));
    uint j0    = lid * 2u;
    uint lo16  = j0 < count ? s_list[j0] : 0u;
    uint hi16  = j0 + 1u < count ? s_list[j0 + 1u] : 0u;
    tile_items[tile * 64u + lid].v = lo16 | (hi16 << 16);
    if (j0 < count)
        s_hashes[j0] = item_hashes[lo16].v;
    if (j0 + 1u < count)
        s_hashes[j0 + 1u] = item_hashes[hi16].v;
    barrier();

    if (lid == 0u)
    {
        tile_counts[4u + tile].v = count;
        if (total > uint(XVG_PAINT_TILE_ITEMS))
            atomicAdd(tile_counts[0].v, 1u);

        // Only the kept items: an overflowed tile paints its first 128, so that's what its pixels depend on
        uint h = uint(u_frame_seed);
        h      = xvg_hash(h, count);
        for (uint j = 0u; j < count; j++)
            h = xvg_hash(h, s_hashes[j]);

        // An idle frame gives every tile the hash it had last frame, so with no invalidate nothing changed.
        // cs_xvg_bin_mark appends the dirty tiles once the gate is decided (plan §7)
        uint num_tiles = xvg_bin_num_tiles();
        uint prev      = tile_counts[5u + 2u * num_tiles + tile].v;
        bool changed   = u_invalidate != 0 || h != prev;
        tile_counts[5u + 2u * num_tiles + tile].v = h;
        tile_counts[5u + 3u * num_tiles + tile].v = changed ? 1u : 0u;

        // A changed tile under a gated pass's watch rect opens the gate
        bool watched = false;
        for (int r = 0; r < u_num_watch_rects; r++)
            watched = watched || xvg_rect_meets(u_watch_rects[r], tb);
        if (changed && watched)
            atomicOr(gate[0].v, 1u);
    }
}
@end

// One workgroup, one working thread (shdc wants multiples of 32), after fine binning: the painter's indirect dispatch args from the dirty tile count. Rows of
// XVG_PAINT_DISPATCH_X keep both dimensions under sokol's 65535 limit. No dirty tiles: 0 groups, the paint is skipped
@cs cs_xvg_bin_args
@include_block xvg_bin_common
layout(local_size_x=32, local_size_y=1, local_size_z=1) in;

layout(binding=0) buffer cs_xvg_bin_args_counts_buffer { xvg_bin_u32 tile_counts[]; };
layout(binding=1) buffer cs_xvg_bin_args_gate_buffer { xvg_bin_u32 gate[]; };

void main()
{
    if (gl_LocalInvocationIndex != 0u)
        return;
    uint n = tile_counts[4u + xvg_bin_num_tiles()].v;
    uint x = min(n, XVG_PAINT_DISPATCH_X);
    uint y = (n + XVG_PAINT_DISPATCH_X - 1u) / XVG_PAINT_DISPATCH_X;
    tile_counts[1].v = x;
    tile_counts[2].v = y;
    tile_counts[3].v = 1u;

    // Capture paints: a closed gate runs no workgroups
    bool open = gate[0].v != 0u;
    gate[1].v = open ? x : 0u;
    gate[2].v = open ? y : 0u;
    gate[3].v = open ? 1u : 0u;
}
@end

// One thread per tile, after fine binning has decided the gate (plan §7 step 2). Dirty: the tile changed, lies in an
// ungated forced rect, or the gate is open and it lies in a watch rect or gate rect. A closed gate forces nothing
@cs cs_xvg_bin_mark
@include_block xvg_bin_common
layout(local_size_x=64, local_size_y=1, local_size_z=1) in;

layout(binding=0) buffer cs_xvg_bin_mark_counts_buffer { xvg_bin_u32 tile_counts[]; };
layout(binding=1) readonly buffer cs_xvg_bin_mark_gate_buffer { xvg_bin_u32 gate[]; };

void main()
{
    uint num_tiles = xvg_bin_num_tiles();
    uint tile      = gl_GlobalInvocationID.x;
    if (tile >= num_tiles)
        return;
    ivec2 txy = ivec2(int(tile % uint(u_tiles_x)), int(tile / uint(u_tiles_x)));
    ivec4 tb  = ivec4(txy * XVG_PAINT_TILE, txy * XVG_PAINT_TILE + ivec2(XVG_PAINT_TILE));

    bool dirty = tile_counts[5u + 3u * num_tiles + tile].v != 0u;
    for (int r = 0; r < u_num_dirty_rects; r++)
        dirty = dirty || xvg_rect_meets(u_dirty_rects[r], tb);

    bool open = gate[0].v != 0u;
    if (open)
    {
        for (int r = 0; r < u_num_watch_rects; r++)
            dirty = dirty || xvg_rect_meets(u_watch_rects[r], tb);
        for (int r = 0; r < u_num_gate_rects; r++)
            dirty = dirty || xvg_rect_meets(u_gate_rects[r], tb);
    }

    if (dirty)
    {
        uint k = atomicAdd(tile_counts[4u + num_tiles].v, 1u);
        tile_counts[5u + num_tiles + k].v = uint(txy.x) | (uint(txy.y) << 16);
    }
}
@end

// One working thread: the final gate word and the gated args of u_gate_args. Runs after cs_xvg_bin_args on painted
// frames, and on its own on raster frames with u_gate_all set (the whole scene is drawn, so whatever samples a gated
// texture needs it current)
@cs cs_xvg_gate_args
@include_block xvg_bin_common
layout(local_size_x=32, local_size_y=1, local_size_z=1) in;

layout(binding=0) buffer cs_xvg_gate_args_gate_buffer { xvg_bin_u32 gate[]; };

void main()
{
    if (gl_LocalInvocationIndex != 0u)
        return;
    bool open = u_gate_all != 0 || gate[0].v != 0u;
    gate[0].v = open ? 1u : 0u;
    for (int i = 0; i < u_num_gate_args; i++)
    {
        uint  o = 4u + 3u * uint(i);
        ivec4 a = u_gate_args[i];
        gate[o].v      = open ? uint(a.x) : 0u;
        gate[o + 1u].v = open ? uint(a.y) : 0u;
        gate[o + 2u].v = open ? uint(a.z) : 0u;
    }
}
@end

@program _xvg_bin_clear cs_xvg_bin_clear
@program _xvg_bin_items cs_xvg_bin_items
@program _xvg_bin_tiles cs_xvg_bin_tiles
@program _xvg_bin_mark cs_xvg_bin_mark
@program _xvg_bin_args cs_xvg_bin_args
@program _xvg_gate_args cs_xvg_gate_args

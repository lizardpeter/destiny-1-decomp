#version 450
// The ambient occlusion, for the game's own program (own_programs.h), with the same result.
// Compiled into ambient_occlusion.inc:
//   glslangValidator -V --target-env vulkan1.3 -x -o ambient_occlusion.inc ambient_occlusion.frag
//
// Twelve places around the pixel, each taken on both sides of it, each a texel that holds the depths of four pixels:
// how much of the space between the two sides is filled.
#extension GL_EXT_samplerless_texture_functions : require
layout(set = 0, binding = 0) uniform texture2D views[16384];
layout(push_constant) uniform Slots { uvec4 words[8]; };  // (the pixel shader's from the fifth)
layout(set = 1, binding = 16, std140) uniform Pass { vec4 c[29]; };
layout(set = 1, binding = 28, std140) uniform View { vec4 screen[13]; };  // [12].zw: one over the target's size
layout(location = 0) out vec4 color;

const vec2 kPlaces[12] = {
    {-0.326212, -0.40581}, {-0.840144, -0.07358}, {-0.695914, 0.457137}, {-0.203345, 0.620716}, {0.96234, -0.194983},  {0.473434, -0.480026},
    {0.519456, 0.767022},  {0.185461, -0.893124}, {0.507431, 0.064425},  {0.89642, 0.412458},   {-0.32194, -0.932615}, {-0.791559, -0.59771}};

vec4 depths(vec2 at) { return texelFetch(views[words[4].y & 16383u], ivec2(at), 0); }

float place(int i, vec2 at, float near, float middle) {
    const vec2 off = c[25].x * kPlaces[i];
    const vec4 a = depths(fma(c[2].xy, at, -off)), b = depths(fma(c[2].xy, at, off));
    const vec4 both = clamp(fma(a, vec4(near), c[14].xxxx), 0.0, 1.0) * clamp(fma(b, vec4(near), c[14].xxxx), 0.0, 1.0);
    const vec4 filled = clamp(fma(vec4(middle), a + b, c[16].xxxx), 0.0, 1.0);
    return fma(both.x, filled.x, fma(both.y, filled.y, fma(both.z, filled.z, both.w * filled.w)));
}

void main() {
    const vec2 at = screen[12].zw * gl_FragCoord.xy;
    const float depth = texelFetch(views[words[4].x & 16383u], ivec2(c[3].xy * at), 0).x;
    const float over = fma(c[4].y, depth, c[4].x), distance = 1.0 / over;
    // It fades out with distance: from there on (the sky, half the screen outdoors) nothing is occluded whatever lies around.
    const float here = clamp(fma(distance, c[21].x, c[22].x), 0.0, 1.0), there = clamp(fma(distance, c[23].x, c[24].x), 0.0, 1.0);
    float light = 1.0;
    if (here * there > 0.0 || c[19].x > 0.0) {
        const float back = 1.0 / distance, near = c[13].x * back, middle = c[15].x * back;
        float sum = 0.0;
        sum += place(0, at, near, middle);
        sum += place(1, at, near, middle);
        sum += place(2, at, near, middle);
        sum += place(3, at, near, middle);
        sum += place(4, at, near, middle);
        sum += place(5, at, near, middle);
        sum += place(6, at, near, middle);
        sum += place(7, at, near, middle);
        sum += place(8, at, near, middle);
        sum += place(9, at, near, middle);
        sum += place(10, at, near, middle);
        sum += place(11, at, near, middle);
        light = max(fma(-here, there, 1.0), exp2(sum * (c[19].x * sum)));
    }
    const vec2 most = vec2(65504.0);  // (what its half-float export holds)
    color = vec4(0.0, clamp(fma(c[28].xw, vec2(light), c[27].xw), -most, most), 0.0);
}

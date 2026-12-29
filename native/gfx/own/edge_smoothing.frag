#version 450
// The last filter over the finished picture, for the game's own program (own_programs.h), with the same result: it
// smooths edges (FXAA 3.11, quality 12, the brightness in alpha) and adds the film grain. Compiled into
// edge_smoothing.inc:
//   glslangValidator -V --target-env vulkan1.3 -x -o edge_smoothing.inc edge_smoothing.frag
//
// The console's works on 64 pixels at a time and goes on for all of them while one needs it. Here each pixel stops when it
// is done, and each side of its edge's search.
layout(set = 0, binding = 0) uniform texture2D views[16384];
layout(set = 0, binding = 12) uniform sampler samplers[1024];
layout(push_constant) uniform Slots { uvec4 words[8]; };  // (the pixel shader's from the fifth)
layout(set = 1, binding = 16, std140) uniform Pass { vec4 c[15]; };
layout(set = 1, binding = 28, std140) uniform View { vec4 screen[13]; };  // [12].zw: one over the target's size
layout(location = 0) out vec4 color;

#define PICTURE sampler2D(views[words[4].x & 16383u], samplers[(words[4].y >> 16u) & 1023u])
const float kSteps[4] = {1.5, 2.0, 4.0, 12.0};  // (after the first, in pixels)

float brightness(vec2 at) { return textureLod(PICTURE, at, 0.0).w; }

vec3 smoothed(vec2 at) {
    const vec4 middle = textureLod(PICTURE, at, 0.0);
    const vec4 below = textureGather(PICTURE, at, 3), above = textureGatherOffset(PICTURE, at, ivec2(-1, -1), 3);
    const float m = middle.w, s = below.x, e = below.z, w = above.x, n = above.z;
    const float most = max(n, max(e, max(m, max(s, w)))), range = most - min(n, min(e, min(m, min(s, w))));
    if (max(c[5].x, c[4].x * most) > range) return middle.rgb;  // no edge

    // Which way the edge runs, and on which side of the pixel it is.
    const float se = below.y, nw = above.w;
    const float ne = textureLodOffset(PICTURE, at, 0.0, ivec2(1, -1)).w, sw = textureLodOffset(PICTURE, at, 0.0, ivec2(-1, 1)).w;
    const float across = abs(fma(m, -2.0, s + n)), along = abs(fma(m, -2.0, e + w));
    const bool level = fma(across, 2.0, abs(fma(e, -2.0, se + ne)) + abs(fma(w, -2.0, nw + sw))) >=
                       fma(along, 2.0, abs(fma(n, -2.0, nw + ne)) + abs(fma(s, -2.0, se + sw)));
    const float around = fma(fma((s + n) + (e + w), 2.0, (se + ne) + (nw + sw)), uintBitsToFloat(0x3daaaaabu), -m);
    const float one = level ? n : w, other = level ? s : e;
    const bool first = abs(one - m) >= abs(other - m);
    const vec2 pixel = screen[12].zw;
    const float side = first ? -(level ? pixel.y : pixel.x) : (level ? pixel.y : pixel.x);
    const float edge = (m + (first ? one : other)) * 0.5, enough = 0.25 * max(abs(other - m), abs(one - m));

    // Along it both ways until it ends.
    const vec2 step = level ? vec2(pixel.x, 0.0) : vec2(0.0, pixel.y);
    const vec2 on = level ? vec2(at.x, fma(side, 0.5, at.y)) : vec2(fma(pixel.x, gl_FragCoord.x, side * 0.5), at.y);
    vec2 back = on - step, ahead = on + step;
    float back_end = brightness(back) - edge, ahead_end = brightness(ahead) - edge;
    for (int i = 0; i < 4; ++i) {
        const bool more_back = !(abs(back_end) >= enough), more_ahead = !(abs(ahead_end) >= enough);
        if (!more_back && !more_ahead) break;
        if (more_back) {
            back = fma(step, vec2(-kSteps[i]), back);
            if (i < 3) back_end = brightness(back) - edge;
        }
        if (more_ahead) {
            ahead = fma(step, vec2(kSteps[i]), ahead);
            if (i < 3) ahead_end = brightness(ahead) - edge;
        }
    }

    // The nearer end says how far the pixel's place moves over the edge; a lone pixel's own contrast can ask for more.
    const float to_back = level ? fma(gl_FragCoord.x, pixel.x, -back.x) : fma(gl_FragCoord.y, pixel.y, -back.y);
    const float to_ahead = level ? fma(-gl_FragCoord.x, pixel.x, ahead.x) : fma(-gl_FragCoord.y, pixel.y, ahead.y);
    const bool dark = m - edge < 0.0, good = to_ahead > to_back ? dark != (back_end < 0.0) : dark != (ahead_end < 0.0);
    const float by_edge = good ? fma(1.0 / -(to_back + to_ahead), min(to_back, to_ahead), 0.5) : 0.0;
    const float lone = clamp((1.0 / range) * abs(around), 0.0, 1.0), eased = lone * lone * fma(-2.0, lone, 3.0);
    const float move = max(eased * (c[3].x * eased), by_edge);
    return textureLod(PICTURE, level ? vec2(at.x, fma(side, move, at.y)) : vec2(fma(gl_FragCoord.x, pixel.x, side * move), at.y), 0.0).rgb;
}

float part(float v) { return min(v - floor(v), uintBitsToFloat(0x3f7fffffu)); }

void main() {
    const vec2 at = screen[12].zw * gl_FragCoord.xy;
    const vec3 picture = smoothed(at);
    const float down = at.y * (c[13].x + 30.0), right = at.x * (c[13].x + 40.0);
    const float p = part(fma(down, uintBitsToFloat(0x4013f030u), at.x)), q = part(fma(right, uintBitsToFloat(0x410ca03fu), at.y));
    const float r = part(fma(down, uintBitsToFloat(0x3fa11d0eu), at.x)), t = part(fma(right, uintBitsToFloat(0x3f7553f7u), at.y));
    const float grain = part(fma(t * t, 251.0, fma(r * r, 251.0, fma(q * q, 251.0, 251.0 * (p * p)))));
    const float scale = clamp(fma(grain, c[14].z, c[14].w), 0.0, 1.0), lift = clamp(fma(grain, c[14].x, c[14].y), 0.0, 1.0);
    color = vec4(clamp(fma(vec3(scale), picture, vec3(lift)), -65504.0, 65504.0), 1.0);
}

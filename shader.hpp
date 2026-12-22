#pragma once
// Hyprland keeps window pictures with premultiplied alpha.

inline constexpr const char* VERTEX = R"(#version 300 es
void main() {
    gl_Position = vec4(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0, 0.0, 1.0);
})";

inline constexpr const char* SAMPLE = R"(#version 300 es
precision highp float;
uniform sampler2D tex;
uniform vec2 stride;
out vec4 color;
void main() {
    vec4 c = texelFetch(tex, ivec2(gl_FragCoord.xy * stride), 0);
    color = c.a > 0.0 ? vec4(c.rgb / c.a, c.a) : vec4(0.0);
})";

inline constexpr const char* DRAW = R"(#version 300 es
precision highp float;
uniform sampler2D tex;
uniform vec3 keys[4];
uniform int keyCount;
uniform float fade;
out vec4 color;

vec4 at(ivec2 p) {
    vec4 c = texelFetch(tex, clamp(p, ivec2(0), textureSize(tex, 0) - 1), 0);
    return c.a > 0.0 ? vec4(c.rgb / c.a, c.a) : vec4(0.0);
}

// 0 = a background color, 1 = something drawn on it; key = the background color it is closest to
float ink(vec4 c, out vec3 key) {
    float best = 9.0;
    key = keys[0];
    for (int i = 0; i < keyCount; i++) {
        vec3 d = abs(c.rgb - keys[i]);
        float far = max(d.r, max(d.g, d.b));
        if (far < best) { best = far; key = keys[i]; }
    }
    return c.a < 0.5 ? 0.0 : smoothstep(0.004, 0.05, best);
}

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec4 c = at(p);
    if (c.a <= 0.0) { color = vec4(0.0); return; }
    vec3 key;
    float here = ink(c, key);

    // Look around in three rings: is there text near this background, or background near this text?
    float around = 0.0, inked = 0.0, paper = 0.0;
    vec3 paperKey = key;
    for (int ring = 0; ring < 3; ring++) {
        float radius = 1.5 + 2.5 * float(ring);
        float weight = 1.0 - 0.3 * float(ring);
        for (int i = 0; i < 8; i++) {
            float turn = 0.7854 * float(i) + 0.39 * float(ring);
            vec3 k;
            float n = ink(at(p + ivec2(round(radius * vec2(cos(turn), sin(turn))))), k);
            around += n * weight;
            inked += n / 24.0;
            if (1.0 - n > paper) { paper = 1.0 - n; paperKey = k; }
        }
    }
    around = smoothstep(0.0, 5.0, around);

    // The more the background fades, the stronger the edge of page color kept around the letters...
    // A page-colored letter inside a colored button is text too: it has color on every side.
    float solid = max(max(here, around * fade * 0.85), smoothstep(0.5, 0.7, inked));
    float alpha = mix(1.0 - fade, 1.0, solid);
    // ...and the further the letters move away from the page color. Only thin strokes, with page on most
    // sides: pictures, buttons and their edges stay as they are.
    paper *= smoothstep(0.45, 0.65, 1.0 - inked);
    vec3 clear = clamp(paperKey + (c.rgb - paperKey) * (1.0 + 0.6 * fade), 0.0, 1.0);
    vec3 rgb = mix(c.rgb, clear, here * paper);
    alpha *= c.a;
    color = vec4(rgb * alpha, alpha);
})";

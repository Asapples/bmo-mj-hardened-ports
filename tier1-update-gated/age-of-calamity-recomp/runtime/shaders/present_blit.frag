#version 450
// The present's picture into the swapchain image (runtime/vk_blit.c vk_blit_record), with hdr_fullscreen.vert over the
// viewport, which is the picture's rectangle in the window. The source is read through the view the present picked (an
// sRGB window texture through its UNORM twin: the bytes the game wrote). Each pixel centre maps to the source position
// vkCmdBlitImage with VK_FILTER_LINEAR samples (crop corner + offset * crop size / rectangle size, texel centres at
// +0.5) and is filtered bilinearly; with the sizes equal it takes its texel as it is.
// fill: a 16:9 picture or movie sits in the middle of a wider source (or a taller one, 16:10); where the sides (the top
// and bottom bands) are dark they show the middle enlarged to the full size, blurred and darker (the UI drawn there
// stays over it).
layout(location = 0) out vec4 color;
layout(binding = 0) uniform sampler2D src;
layout(push_constant) uniform P {
    vec4 crop;      // x, y, w, h of the source rectangle, in texels
    vec4 rect;      // x, y, w, h of the picture's rectangle in the swapchain image, in pixels
    vec2 inv_size;  // 1 / the source's size
    int fetch;      // 1: the two sizes are equal, texel for texel
    int fill;       // 1: fill around the middle 16:9
} pc;

// The middle 16:9 of the source (its size mid)
vec2 middle() { return min(pc.crop.zw, vec2(pc.crop.w * 16.0 / 9.0, pc.crop.z * 9.0 / 16.0)); }

// The middle enlarged to the full size around s, blurred over r texels: a golden-angle spiral of n taps, kept inside
// the middle.
vec3 blurred(vec2 s, float r, int n) {
    vec2 mid = middle();
    vec2 c = pc.crop.xy + 0.5 * pc.crop.zw;
    vec2 m = c + (s - c) * (mid / pc.crop.zw);
    vec2 lo = c - 0.5 * mid + 1.0, hi = c + 0.5 * mid - 1.0;
    vec3 sum = vec3(0.0);
    for (int i = 0; i < n; i++) {
        float t = (float(i) + 0.5) / float(n);
        float a = float(i) * 2.39996;
        sum += texture(src, clamp(m + vec2(cos(a), sin(a)) * r * sqrt(t), lo, hi) * pc.inv_size).rgb;
    }
    return sum / float(n);
}

void main() {
    vec2 p = gl_FragCoord.xy - pc.rect.xy;   // the pixel centre inside the rectangle (x + 0.5, y + 0.5)
    if (pc.fetch != 0) {
        color = vec4(texelFetch(src, ivec2(pc.crop.xy + floor(p)), 0).rgb, 1.0);
    } else {
        vec2 s = pc.crop.xy + p * pc.crop.zw / pc.rect.zw;
        color = vec4(texture(src, s * pc.inv_size).rgb, 1.0);
    }
    if (pc.fill == 0) return;
    vec2 s = pc.crop.xy + p * pc.crop.zw / pc.rect.zw;
    vec2 mid = middle();
    vec2 d = abs(s - (pc.crop.xy + 0.5 * pc.crop.zw)) - 0.5 * mid;   // > 0 outside the middle: how far from its edge
    float l = max(color.r, max(color.g, color.b));   // a movie or a picture: its enlarged blur, half as bright
    if (max(d.x, d.y) > 0.0) color.rgb = mix(blurred(s, mid.y * 0.035, 32) * 0.5, color.rgb, smoothstep(0.02, 0.08, l));
}

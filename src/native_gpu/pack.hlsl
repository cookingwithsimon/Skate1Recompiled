// Final native pass. Reuse the resolve pipeline layout and its descriptor heap.
struct PackOptions {
    uint source;
    uint aa;
    float brightness;
    int lastX;
    int lastY;
    uint ramp;
};
[[vk::push_constant]] ConstantBuffer<PackOptions> options;
[[vk::binding(0, 0)]] Texture2D<float4> colors[];
[[vk::binding(0, 0)]] Texture2D<uint4> tables[];

float3 readColor(int2 p) {
    return saturate(colors[options.source].Load(int3(clamp(p, 0, int2(options.lastX, options.lastY)), 0)).bgr);
}

float luma(float3 rgb) {
    return dot(rgb, float3(0.299, 0.587, 0.114));
}

// Estimate coverage across a stair step. A straight horizontal or vertical
// edge has no variation along its tangent and stays sharp (including text).
float3 smoothEdge(int2 p, float3 center) {
    const int2 x = int2(1, 0), y = int2(0, 1);
    float3 left = readColor(p-x), right = readColor(p+x);
    float3 up = readColor(p-y), down = readColor(p+y);
    float c = luma(center), l = luma(left), r = luma(right);
    float u = luma(up), d = luma(down);
    float hi = max(c, max(max(l,r), max(u,d)));
    float lo = min(c, min(min(l,r), min(u,d)));
    float range = hi-lo;
    if (range < max(0.035, 0.12*hi)) return center;

    // Blend only towards neighbours on the other side of a corner.
    float2 dx = abs(float2(l,r)-c), dy = abs(float2(u,d)-c);
    float acrossX = max(dx.x,dx.y), acrossY = max(dy.x,dy.y);
    float corner = smoothstep(0.2, 0.85, min(acrossX,acrossY)/range);
    float3 horizontal = dx.x > dx.y ? left : right;
    float3 vertical = dy.x > dy.y ? up : down;
    float3 adjacent = (horizontal*acrossX + vertical*acrossY) / (acrossX+acrossY);
    // Protect one-pixel strokes surrounded by the opposite colour.
    float stroke = max(min(dx.x,dx.y),min(dy.x,dy.y))/range;
    float amount = options.aa == 1 ? 0.22 : 0.38;
    return lerp(center, adjacent, amount * corner * (1.0-0.7*stroke));
}

uint PSPack(float4 pos : SV_Position) : SV_Target {
    int2 p = int2(pos.xy);
    float3 rgb = readColor(p);
    if (options.aa != 0) rgb = smoothEdge(p, rgb);
    if (options.ramp != 0) {
        uint3 i = uint3(rgb*255.0 + 0.5);
        uint r = tables[options.ramp].Load(int3(i.r,0,0)).x;
        uint g = tables[options.ramp].Load(int3(i.g,0,0)).x;
        uint b = tables[options.ramp].Load(int3(i.b,0,0)).x;
        rgb = float3(uint3(r >> 20, g >> 10, b) & 1023u) / 1023.0;
    }
    uint3 ten = uint3(saturate(rgb*options.brightness)*1023.0 + 0.5);
    return ten.r | (ten.g << 10) | (ten.b << 20) | (3u << 30);
}

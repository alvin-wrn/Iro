// One quad for each command. The formulas are those of render/cpu/cpu_draw.c.
// Compiled when Iro is built (tools/mkshader.c): the program only carries the result.

struct Cmd {
    float4 r, clip, uv;
    uint4 color;
    float radius, a, b;
    uint kind, tex, rev, pad0, pad1;
};

StructuredBuffer<Cmd> cmds : register(t0);
Texture2D<float> atlas : register(t1);
Texture2D image : register(t2);
SamplerState smooth_s : register(s0);
SamplerState hard_s : register(s1);
cbuffer View : register(b0) { float2 size; uint first; uint unused; };

struct V { float4 pos : SV_Position; nointerpolation uint i : I; };

V vs(uint v : SV_VertexID, uint inst : SV_InstanceID)
{
    V o;
    o.i = first + inst;
    Cmd c = cmds[o.i];
    float2 lo = max(floor(c.r.xy), c.clip.xy), hi = max(lo, min(ceil(c.r.zw), c.clip.zw));
    float2 p = float2(v & 1 ? hi.x : lo.x, v & 2 ? hi.y : lo.y);
    o.pos = float4(p.x / size.x * 2 - 1, 1 - p.y / size.y * 2, 0, 1);
    return o;
}

float4 premul(uint c)
{
    float4 k = float4(c >> 16 & 255, c >> 8 & 255, c & 255, c >> 24) / 255;
    return float4(k.rgb * k.a, k.a);
}

float box_distance(float2 p, float2 h, float r)
{
    float2 q = abs(p) - h + r;
    return length(max(q, 0)) + min(max(q.x, q.y), 0) - r;
}

float ramp(float h, float shift)
{
    float t = h * 6 + shift;
    t -= 6 * floor(t / 6);
    return saturate(abs(t - 3) - 1);
}

float4 ps(V i) : SV_Target
{
    Cmd c = cmds[i.i];
    float2 p = i.pos.xy, size_px = c.r.zw - c.r.xy, mid = (c.r.xy + c.r.zw) / 2, t = (p - c.r.xy) / size_px;
    float2 uv = lerp(c.uv.xy, c.uv.zw, t), dx = ddx(uv), dy = ddy(uv);
    [branch] switch (c.kind) {
    case 0: {
        t = saturate(t);
        float4 k = lerp(lerp(premul(c.color.x), premul(c.color.y), t.x), lerp(premul(c.color.z), premul(c.color.w), t.x), t.y);
        return k * saturate(.5 - box_distance(p - mid, size_px / 2, min(c.radius, min(size_px.x, size_px.y) / 2)));
    }
    case 1:
        return premul(c.color.x) * atlas.Load(int3(int2(p - c.r.xy) + int2(c.uv.xy), 0));
    case 2:
        if (c.a != 0) return image.SampleLevel(hard_s, uv, 0);
        return image.SampleGrad(smooth_s, uv, dx, dy);
    case 3: {
        float s = saturate(1 - box_distance(p - mid, size_px / 2 - c.a, c.radius) / c.a);
        return premul(c.color.x) * s * s;
    }
    case 4: case 5: {
        float2 q = p - mid;
        float half_w = c.radius / 2, r = size_px.x / 2 - half_w, d = abs(length(q) - r);
        if (c.kind == 4 && c.b < 6.2821853) {
            float2 m, h;
            sincos(c.a + c.b / 2, m.y, m.x);
            sincos(c.b / 2, h.y, h.x);
            float2 w = float2(abs(q.x * m.x + q.y * m.y), q.x * m.y - q.y * m.x);
            if (h.x * w.x > h.y * w.y && d <= half_w + .5) d = length(w - h.yx * r);
        }
        float4 k = premul(c.color.x);
        if (c.kind == 5) {
            float h = atan2(q.x, -q.y) / 6.2831853;
            k = float4(ramp(h, 0), ramp(h, 4), ramp(h, 2), 1);
        }
        return k * saturate(half_w + .5 - d);
    }
    case 7: {
        float2 q = p - c.uv.xy, d = c.uv.zw - c.uv.xy;
        float n = dot(d, d);
        return premul(c.color.x) * saturate(c.radius / 2 + .5 - length(q - d * (n > 0 ? saturate(dot(q, d) / n) : 0)));
    }
    default: {
        int2 cell = int2(floor((p - c.r.xy) / c.a));
        return premul(((cell.x + cell.y) & 1) ? c.color.y : c.color.x);
    }
    }
}

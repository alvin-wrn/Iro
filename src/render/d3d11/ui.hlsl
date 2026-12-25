// One quad for each command. The formulas are those of render/cpu/cpu_draw.c.
// Compiled when Iro is built (tools/mkshader.c): the program only carries the result.

struct Cmd {
    float4 r, clip, uv;
    uint4 color;
    float radius, a, b;
    uint kind, tex, rev;
    float part_u, part_v;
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
    if (c.kind >= 7) {                  /* only along it: what is around would be most of the work. ps leaves out what is clipped */
        float2 at = c.uv.xy, along = float2(c.radius, c.b), box = c.uv.zw;
        float m = c.kind == 10 ? c.a + 1 : 1;
        if (c.kind == 7) {
            float2 d = c.uv.zw - at;
            float n = length(d);
            along = n > 0 ? d / max(n, 1e-6) : float2(1, 0);
            box = float2(n, 0);
            m = c.radius / 2 + 1;
        }
        float2 q = float2(v & 1 ? box.x + m : -m, v & 2 ? box.y + m : -m);
        p = at + float2(q.x * along.x - q.y * along.y, q.x * along.y + q.y * along.x);
    }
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
    /* where it is in what is turned */
    float2 off = p - c.uv.xy, at = float2(off.x * c.radius + off.y * c.b, off.y * c.radius - off.x * c.b), box = max(c.uv.zw, 1e-3), part = float2(c.part_u, c.part_v);
    float2 tuv = at / box * part, tdx = ddx(tuv), tdy = ddy(tuv);
    if (c.kind >= 7 && (any(p < c.clip.xy) || any(p > c.clip.zw))) return 0;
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
    case 8: {
        float4 d = float4(at, box - at), k = saturate(d + .5), hard = step(-1e-3, d);
        uint4 soft = c.color.x & uint4(1, 2, 4, 8);
        k = float4(soft.x ? k.x : hard.x, soft.y ? k.y : hard.y, soft.z ? k.z : hard.z, soft.w ? k.w : hard.w);
        float all_ = k.x * k.y * k.z * k.w;
        float2 dim;
        image.GetDimensions(dim.x, dim.y);
        tuv = (clamp(tuv, 0, part) * (dim - 2 * (float)c.color.y) + (float)c.color.y) / dim;
        if (c.a != 0) return image.SampleLevel(hard_s, tuv, 0) * all_;
        return image.SampleGrad(smooth_s, tuv, tdx, tdy) * all_;
    }
    case 9: {
        int2 cell = c.a != 0 ? int2(floor(at / max(c.a, 1))) : int2(0, 0);
        return premul(((cell.x + cell.y) & 1) ? c.color.y : c.color.x) * saturate(.5 - box_distance(at - box / 2, box / 2, 0));
    }
    case 10: {
        float s = saturate(1 - box_distance(at - box / 2, box / 2, 0) / max(c.a, 1e-3));
        return premul(c.color.x) * s * s;
    }
    default: {
        int2 cell = int2(floor((p - c.r.xy) / c.a));
        return premul(((cell.x + cell.y) & 1) ? c.color.y : c.color.x);
    }
    }
}

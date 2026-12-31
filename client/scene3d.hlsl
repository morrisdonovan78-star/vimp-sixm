// scene3d.hlsl: the solid things a resource puts into the world (scene3d.h). Compile (Windows SDK):
//   fxc /nologo /T vs_5_1 /E vs /O3 /Qstrip_reflect /Qstrip_debug /Vn kScene3dVs /Fh vs.h scene3d.hlsl   (ps: ps_5_1, /E ps, kScene3dPs)
cbuffer Frame : register(b0) {
    float4x4 vp;        // place (from the scene's origin) to clip space
    float4 eye;         // the camera, from the origin; w: how many capsules
    float4 ambUp, ambDown;  // light from above and below
    float4 dep;         // x: 1 = the picture's own depth is there; y, z: how it is made (y / far + z); w: 1 = there is a last frame
    float4 dep2;        // from a place in the window to one in the depth: scale, then start
    float4x4 past;      // the last frame's, from the same origin
    float4 past2;       // where the picture lies in the window, in shares of it: start, size
    float4 lightPos[8]; // xyz, reach
    float4 lightCol[8]; // rgb; w of the first: how many
    float4 capA[96];    // xyz, radius
    float4 capB[96];
};
cbuffer Draw : register(b1) { uint first; };
struct Inst { float4 r0, r1, r2, tint, mat; };
StructuredBuffer<Inst> insts : register(t1);
Texture2D tex : register(t0);
Texture2D<float> deep : register(t2);
Texture2D<float2> was : register(t3);
SamplerState soft : register(s1);
SamplerState smp : register(s0);
struct V { float3 p : POSITION; float3 n : NORMAL; float2 uv : TEXCOORD; float4 c : COLOR; uint i : SV_InstanceID; };
struct P { float4 h : SV_Position; float3 w : W; float3 n : N; float2 uv : T; float4 c : C; nointerpolation float4 m : M; float far : F; };
P vs(V v) {
    Inst k = insts[first + v.i];
    P o;
    float4 p = float4(v.p, 1);
    o.w = float3(dot(k.r0, p), dot(k.r1, p), dot(k.r2, p));
    o.n = float3(dot(k.r0.xyz, v.n), dot(k.r1.xyz, v.n), dot(k.r2.xyz, v.n));
    float4 h = mul(vp, float4(o.w, 1));
    o.h = float4(h.xy, 0.05, h.w);  // depth of our own: 0.05 m in front of the eye is 1, far away is 0
    o.far = h.w;
    o.uv = v.uv;
    o.c = v.c * k.tint;
    o.m = k.mat;
    return o;
}
// The nearest way along the look (unit) to a capsule, or a big number.
float capsule(float3 ro, float3 rd, float3 a, float3 b, float r) {
    float3 ba = b - a, oa = ro - a;
    float baba = dot(ba, ba), bard = dot(ba, rd), baoa = dot(ba, oa), rdoa = dot(rd, oa), oaoa = dot(oa, oa);
    float qa = baba - bard * bard, qb = baba * rdoa - baoa * bard, qc = baba * oaoa - baoa * baoa - r * r * baba, h = qb * qb - qa * qc;
    float t = (-qb - sqrt(max(h, 0))) / max(qa, 1e-6), y = baoa + t * bard;
    float3 oc = y <= 0 ? oa : ro - b;
    float eb = dot(rd, oc), ec = dot(oc, oc) - r * r, eh = eb * eb - ec, et = -eb - sqrt(max(eh, 0));
    float side = (h >= 0 && y > 0 && y < baba) ? t : (h >= 0 && eh >= 0) ? et : 1e9;
    return side > 0 ? side : 1e9;
}
// How much of a place is not behind something of the game: the nine nearest places of its depth, weighed.
// What it comes to is steadied over time: the depth is coarser than the picture and moves under it, so that one frame alone
// makes edges tremble. Carried on from where the place was in the last frame, no further than what is seen here now allows.
float open(float2 at, float far, float3 w3, out float keep) {
    float2 q = at * dep2.xy + dep2.zw - 0.5, b = floor(q + 0.5);
    float near = far - (0.012 + far * 0.006), s = 0, sum = 0, n = 0;
    [unroll] for (int i = 0; i < 9; i++) {
        float2 o = float2(i % 3 - 1, i / 3 - 1), e = b + o - q;
        float w = exp(-dot(e, e) * 1.7);
        float v = dep.y / max(deep.Load(int3(int2(b + o), 0)) - dep.z, 1e-7) >= near ? 1 : 0;
        s += v * w;
        n += v;
        sum += w;
    }
    s /= sum;
    if (dep.w > 0.5) {
        float4 h = mul(past, float4(w3, 1));
        float2 uv = past2.xy + (float2(h.x, -h.y) / max(h.w, 0.01) * 0.5 + 0.5) * past2.zw;
        float2 old = was.SampleLevel(soft, uv, 0);
        if (h.w > 0.01 && old.y > 0.5 && all(uv > past2.xy) && all(uv < past2.xy + past2.zw)) {
            // Only what trembles is steadied. Well inside or outside a shape there is nothing to steady, and a big change
            // is somebody moving: both count at once, or a walking body would be seen through and drag a smear.
            float last = old.x / old.y, now = n > 0.5 && n < 8.5 ? ambUp.w : 1;
            s = lerp(last, s, max(now, smoothstep(0.60, 0.85, abs(s - last))));
        }
    }
    keep = s;
    // A little past the edge: the game's own dots there are half what lies behind, which would show as a dark line round it.
    return saturate((s - 0.10) * 1.45);
}
// A room to be mirrored: dark below, a warm ceiling with bright lamps.
float3 room(float3 d, float rough) {
    float3 c = lerp(ambDown.rgb, ambUp.rgb, smoothstep(-0.3, 0.7, d.z));
    float s = lerp(60, 6, rough);
    c += pow(saturate(dot(d, normalize(float3(0.35, 0.25, 0.9)))), s) * float3(1.0, 0.93, 0.82) * lerp(3.2, 0.5, rough);
    c += pow(saturate(dot(d, normalize(float3(-0.6, -0.2, 0.76)))), s) * float3(0.75, 0.7, 1.0) * lerp(1.8, 0.35, rough);
    return c;
}
struct O { float4 c : SV_Target0; float2 seen : SV_Target1; };
O ps(P i, bool front : SV_IsFrontFace) {
    O o;
    o.c = 0, o.seen = float2(1, 1);
    float3 look = i.w - eye.xyz;
    float dist = length(look);
    look /= dist;
    float seen = 1;
    if (dep.x > 0.5) {
        seen = open(i.h.xy, i.far, i.w, o.seen.x);
        if (seen < 0.004) return o;
    } else {
    uint caps = (uint)eye.w;
    float near = 1e9;
    [loop] for (uint k = 0; k < caps; k++) near = min(near, capsule(eye.xyz, look, capA[k].xyz, capB[k].xyz, capA[k].w));
    if (near < dist - 0.004) discard;
    }
    float4 t = tex.Sample(smp, i.uv) * i.c;
    if (t.a < 0.004) discard;
    // mat: gloss, metal, own light, 1 = not lit at all
    float3 base = pow(abs(t.rgb), 2.2), col;
    // Cloth: fine threads, seen from near only.
    if (i.m.x <= 0 && i.m.w < 0.5) {
        float2 g = i.w.xy * 1400;
        float thread = sin(g.x + sin(g.y * 0.13)) * sin(g.y + sin(g.x * 0.11)) * 0.5 + (frac(sin(dot(floor(g * 0.5), float2(12.9898, 78.233))) * 43758.5) - 0.5) * 0.7;
        base *= 1 + thread * 0.16 * saturate(1.6 - dist * 0.8);
    }
    if (i.m.w > 0.5) col = base;
    else {
        float3 n = normalize(i.n);
        if (dot(n, look) > 0) n = -n;
        float gloss = i.m.x, metal = i.m.y;
        float3 f0 = lerp(0.04, base, metal), amb = lerp(ambDown.rgb, ambUp.rgb, n.z * 0.5 + 0.5);
        float3 diff = base * (1 - metal);
        col = diff * amb;
        float power = exp2(2 + gloss * 8);
        for (uint l = 0; l < (uint)lightCol[0].w; l++) {
            float3 to = lightPos[l].xyz - i.w;
            float d2 = dot(to, to);
            to /= sqrt(d2);
            float reach = lightPos[l].w, fall = saturate(1 - d2 / (reach * reach));
            float3 e = lightCol[l].rgb * fall * fall * saturate(dot(n, to));
            float3 hv = normalize(to - look);
            col += e * (diff + f0 * (power + 8) * 0.04 * pow(saturate(dot(n, hv)), power) * gloss);
        }
        float fr = pow(1 - saturate(dot(n, -look)), 5);
        col += room(reflect(look, n), 1 - gloss) * (f0 + (1 - f0) * fr * gloss) * gloss;
    }
    col += base * i.m.z;
    // Bright things roll off softly instead of being cut.
    col = col / (1 + max(col - 0.75, 0) * 0.55);
    col = pow(saturate(col), 1 / 2.2);
    t.a *= seen;
    o.c = float4(col * t.a, t.a);
    return o;
}

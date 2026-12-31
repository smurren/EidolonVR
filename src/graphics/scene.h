#pragma once
#include <windows.h>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cmath>

// Matrix storage for the existing stereo math. OpenXR supplies the view poses.
namespace vr {
struct Transform { float m[3][4]; };
struct Projection { float m[4][4]; };
}

struct Vec {
    float x, y, z;
    Vec operator+(Vec v) const { return {x+v.x, y+v.y, z+v.z}; }
    Vec operator-(Vec v) const { return {x-v.x, y-v.y, z-v.z}; }
    Vec operator*(float s) const { return {x*s, y*s, z*s}; }
    float dot(Vec v) const { return x*v.x + y*v.y + z*v.z; }
};
inline Vec column(const vr::Transform& t, int i) {
    return {t.m[0][i], t.m[1][i], t.m[2][i]};
}
inline Vec rotate(const vr::Transform& t, Vec v) {
    return column(t,0)*v.x + column(t,1)*v.y + column(t,2)*v.z;
}
inline bool rigid(const vr::Transform& t) {
    for (int i=0; i<4; ++i) {
        const Vec v = column(t,i);
        if (!std::isfinite(v.dot(v))) return false;
        if (i == 3) break;
        if (std::abs(v.dot(v)-1) > 0.01f) return false;
        for (int j=0; j<i; ++j)
            if (std::abs(v.dot(column(t,j))) > 0.01f) return false;
    }
    return true;
}

struct Eye {
    vr::Transform eyeToHead;
    vr::Projection projection;

    bool valid() const {
        const auto& p = projection.m;
        return rigid(eyeToHead) && std::isfinite(p[0][0]) && std::isfinite(p[1][1]) &&
               p[0][0] > 0 && p[1][1] > 0 && std::isfinite(p[0][2]) && std::isfinite(p[1][2]) &&
               std::abs(p[3][2]+1) < 0.001f;
    }
};

// The scene is level and fixed at the first valid head position and yaw.
// Subsequent translations, pitch, yaw and roll all move the view in that space.
struct Anchor {
    Vec origin{}, right{}, back{};
    bool ready = false;

    bool set(const vr::Transform& head) {
        Vec horizontal = column(head,2);
        horizontal.y = 0;
        const float length = std::sqrt(horizontal.dot(horizontal));
        if (length < 0.01f) return false;
        back = horizontal*(1/length);
        right = {back.z, 0, -back.x};
        origin = column(head,3);
        ready = true;
        return true;
    }
    Vec local(Vec v) const { return {v.dot(right), v.y, v.dot(back)}; }
};

// One constant buffer, four HLSL float4 registers.
struct Rays {
    Vec origin;
    float eye;
    Vec center;
    float pad0;
    Vec dx;
    float pad1;
    Vec dy;
    float pad2;
};
static_assert(sizeof(Rays) == 64);

inline Rays view(const Anchor& anchor, const vr::Transform& head, const Eye& optics, int eye) {
    const auto& p = optics.projection.m;
    auto direction = [&](Vec v) {
        return anchor.local(rotate(head, rotate(optics.eyeToHead, v)));
    };
    const Vec position = column(head,3) + rotate(head, column(optics.eyeToHead,3));
    // Unproject NDC at eye z=-1. Preserve the off-axis terms of both frusta.
    return {anchor.local(position-anchor.origin), float(eye),
            direction({p[0][2]/p[0][0], p[1][2]/p[1][1], -1}), 0,
            direction({1/p[0][0], 0, 0}), 0, direction({0, 1/p[1][1], 0}), 0};
}

constexpr char shader[] = R"hlsl(
#ifdef SCENE_D3D9
float4 eyePosition : register(c0);
float4 centerRay : register(c1);
float4 deltaX : register(c2);
float4 deltaY : register(c3);
#define origin eyePosition.xyz
#define eye eyePosition.w
#else
cbuffer Camera : register(b0) {
    float3 origin; float eye;
    float3 center; float pad0;
    float3 dx; float pad1;
    float3 dy; float pad2;
};
struct Vertex { float4 position : SV_Position; float3 ray : TEXCOORD; };
Vertex vs(uint id : SV_VertexID) {
    float2 ndc = float2(id == 1 ? 3 : -1, id == 2 ? -3 : 1);
    Vertex v;
    v.position = float4(ndc,0,1);
    v.ray = center + dx*ndc.x + dy*ndc.y;
    return v;
}
#endif
float rectangle(float2 p, float2 halfSize) {
    float2 edge = abs(p)-halfSize;
    return max(edge.x,edge.y);
}
float letter(float2 p) {
    float spine = rectangle(p+float2(.067,0),float2(.014,.115));
    if (eye == 0) return min(spine,rectangle(p+float2(0,.101),float2(.081,.014)));
    float bars = rectangle(float2(p.x,abs(p.y-.052)-.049),float2(.064,.014));
    float side = rectangle(p-float2(.057,.052),float2(.014,.048));
    float leg = rectangle(float2(p.x+.74*p.y,p.y+.054),float2(.018,.054));
    return min(min(spine,bars),min(side,leg));
}
#ifdef SCENE_D3D9
float4 ps9(float2 ndc : TEXCOORD0) : COLOR0 {
    float3 ray = normalize(centerRay.xyz + deltaX.xyz*ndc.x + deltaY.xyz*ndc.y);
#else
float4 ps(Vertex v) : SV_Target {
    float3 ray = normalize(v.ray);
#endif
    float3 color = lerp(float3(.12,.21,.29),float3(.026,.045,.11),saturate(ray.y*1.6+.13));
    float ground = (-1.3-origin.y)/min(ray.y,-.0001);
    float2 tile = (origin.xz+ground*ray.xz)*2;
    float2 footprint = max(fwidth(tile),.0001);
    float2 grid = abs(frac(tile+.5)-.5)/footprint;
    if (ray.y < 0) {
        float lines = saturate(1.3-min(grid.x,grid.y));
        color = lerp(float3(.035,.075,.13)+lines*float3(.09,.28,.32),
                     float3(.12,.21,.29),saturate(ground*.055));
    }
    // Fixed reference frame at 3 m, monocular markers beside it.
    float distance = (-3-origin.z)/min(ray.z,-.0001);
    float2 p = origin.xy + ray.xy*distance;
    float frame = abs(rectangle(p,float2(1.22,.8)));
    float glyph = letter(p-float2(eye==0 ? -.65 : .65,.39));
    float aa = max(.0005, fwidth(glyph));
    if (ray.z < 0 && distance > 0 && p.y > -1.3) {
        color = lerp(color,float3(.48,.76,.82),saturate((.012-frame)/aa+.5));
        float3 ink = eye==0 ? float3(.08,.92,.98) : float3(1,.32,.24);
        color = lerp(color,ink,saturate(.5-glyph/aa));
    }
    // A near gold sphere gives a strong disparity and head-translation cue.
    float3 offset = origin-float3(0,0,-1.55);
    float b = dot(offset,ray);
    float d = b*b-dot(offset,offset)+.18*.18;
    if (d>0 && b<0) {
        float3 normal = (offset+ray*(-b-sqrt(d)))/.18;
        float light = saturate(dot(normal,normalize(float3(-.5,.7,.5))));
        color = lerp(float3(.60,.24,.045),float3(1,.86,.34),light);
    }
    return float4(color,1);
}
)hlsl";

#ifndef H_MATH_UTILS_H
#define H_MATH_UTILS_H

#include "Utils/Constants.h"
#include "Utils/SharedUtils.h"

float3 NormalizeSafe(float3 v, float3 fallback)
{
    float len2 = dot(v, v);

    if (len2 <= 1e-20f || !isfinite(len2))
        return fallback;

    return v / sqrt(len2);
}

bool CheckTIR(float n1, float n2, float cosTi)
{
    float sin2Ti = 1.0f - cosTi * cosTi;
    float sinTi = sqrt(max(0.0f, sin2Ti));
    return (n1 > n2) && (sinTi > n2 / n1);
}

// https://www.shadertoy.com/view/7sKSRh
float erf_fast(float x) {
    return sign(x) * sqrt(1.0 - exp2(-1.787776 * x * x));
}

// https://gpuopen.com/download/Accurate_Diffuse_Lighting_from_Spherical_Gaussian_Lights_(supplemental).pdf
float erf(float x)
{
    // Early return for large |x|.
    if (abs(x) >= 4.0)
    {
        return float((int(x) & 0x80000000) ^ int(1));
    }

    // Polynomial approximation based on https://forums.developer.nvidia.com/t/optimized -version -of-single -precision -error -function -erff/40977
    if (abs(x) > 1.0)
    {
        float A1 = 1.628459513;
        float A2 = 9.15674746e-1;
        float A3 = 1.54329389e-1;
        float A4 = -3.51759829e-2;
        float A5 = 5.66795561e-3;
        float A6 = -5.64874616e-4;
        float A7 = 2.58907676e-5;
        float a = abs(x);
        float y = 1.0 - exp2 ( -((((((( A7 * a + A6) * a + A5) * a + A4) * a + A3) * a + A2) * a + A1) * a));
        return float (( int(x) & 0x80000000 ) ^ int(y));
    }
    else
    {
        float A1 = 1.128379121;
        float A2 = -3.76123011e-1;
        float A3 = 1.12799220e-1;
        float A4 = -2.67030653e-2;
        float A5 = 4.90735564e-3;
        float A6 = -5.58853149e-4;
        float x2 = x * x;
        return ((((( A6 * x2 + A5) * x2 + A4) * x2 + A3) * x2 + A2) * x2 + A1) * x;
    }
}

float cot(float x)
{
    return cos(x) / sin(x);
}

bool Approx(float2 a, float2 b, float epsilon = 1e-5f)
{
    float2 d = a - b;
    return dot(d, d) <= epsilon * epsilon;
}

float LengthSquared(float v) { return dot(v, v); }
float LengthSquared(float2 v) { return dot(v, v); }
float LengthSquared(float3 v) { return dot(v, v); }
float LengthSquared(float4 v) { return dot(v, v); }

float3 Normal2To3(float2 normal)
{
    float z = sqrt(max(0.0f, 1.0f - normal.x * normal.x - normal.y * normal.y));
    return normalize(float3(normal, z));
}

float2 EncodeNormalOctahedral(float3 n_snorm)
{
    float2 f;
    f.x = atan2(n_snorm.y, n_snorm.x) / PI;
    f.y = n_snorm.z;

    return RemapStoU(f);
}

float3 DecodeNormalOctahedral(float2 oct_unorm)
{
    float2 ang = RemapUtoS(oct_unorm);

    float2 scth;
    sincos(ang.x * PI, scth.x, scth.y);
    float2 scphi = float2(sqrt(1.0 - ang.y * ang.y), ang.y);

    float3 n;
    n.x = scth.y * scphi.x;
    n.y = scth.x * scphi.x;
    n.z = scphi.y;
    return n;
}

float LinearizeDepthForward(float depth, float nearPlane, float farPlane)
{
    return (nearPlane * farPlane) / (farPlane - depth * (farPlane - nearPlane));
}

float LinearizeDepthReversed(float depth, float nearPlane, float farPlane)
{
    return (nearPlane * farPlane) / (nearPlane + depth * (farPlane - nearPlane));
}

float LinearizeDepthReversedInfiniteFar(float depth, float nearPlane, float farPlane)
{
    return NAN; // TODO
}

float LinearizeDepth(float depth, float nearPlane, float farPlane)
{
#ifdef USING_REVERSED_Z
    return LinearizeDepthReversed(depth, nearPlane, farPlane);
#else
    return LinearizeDepthForward(depth, nearPlane, farPlane);
#endif
}

float UnlinearizeDepthForward(float depth, float nearPlane, float farPlane)
{
    return (farPlane - (nearPlane * farPlane) / depth) / (farPlane - nearPlane);
}

float UnlinearizeDepthReversed(float depth, float nearPlane, float farPlane)
{
    return ((nearPlane * farPlane) / depth - nearPlane) / (farPlane - nearPlane);
}

float UnlinearizeDepth(float depth, float nearPlane, float farPlane)
{
#ifdef USING_REVERSED_Z
    return UnlinearizeDepthReversed(depth, nearPlane, farPlane);
#else
    return UnlinearizeDepthForward(depth, nearPlane, farPlane);
#endif
}

template <typename T>
T max3(T a, T b, T c)
{
    return max(a, max(b,c));
}

#define INIT0(Type) (Type)0

float2 ComputeMotionVectors(float4 clipPos, float4 prevClipPos, float2 texelSize)
{
    //if (clipPos.w < 1e-6f || prevClipPos.w < 1e-6f)
    if (prevClipPos.w < 1e-6f)
    {
        return float2(MOTION_VECTOR_OFFSCREEN, MOTION_VECTOR_OFFSCREEN);
    }

    if (prevClipPos.z < 0.0f || prevClipPos.z > prevClipPos.w)
    {
        return float2(MOTION_VECTOR_OFFSCREEN, MOTION_VECTOR_OFFSCREEN);
    }

    //float2 ndc = clipPos.xy / clipPos.w;
    float2 uvCurr = clipPos.xy * texelSize;

    float2 ndcPrev = prevClipPos.xy / prevClipPos.w;
    ndcPrev.y = -ndcPrev.y;
    float2 uvPrev = RemapStoU(ndcPrev);

    if (uvPrev.x < 0.0f || uvPrev.x > 1.0f || uvPrev.y < 0.0f || uvPrev.y > 1.0f)
        return float2(MOTION_VECTOR_OFFSCREEN, MOTION_VECTOR_OFFSCREEN);

    return uvCurr - uvPrev;
}

int2 MotionVectorToPixelCoord(int2 pixelCoord, float2 mv, float2 dimensions)
{
    float2 currUV = (float2(pixelCoord) + 0.5f) / dimensions;
    float2 prevUV = currUV - mv;
    return int2(prevUV * dimensions);
}

float3 WorldSpaceToCameraSpace(float3 pos, float4x4 V)
{
    return mul(V, float4(pos, 1.0f)).xyz;
}

float3 CameraSpaceToUVDepth(float3 pos, float4x4 P)
{
    float4 proj = mul(P, float4(pos, 1.0f));
    proj /= proj.w;
    proj.y *= -1.0f;
    proj.xy = proj.xy * 0.5f + 0.5f;
    return proj.xyz;
}

float3 WorldSpaceToUVDepth(float3 pos, float4x4 V, float4x4 P)
{
    float4 proj = mul(V, float4(pos, 1.0f));
    proj = mul(P, proj);
    proj /= proj.w;
    proj.y *= -1.0f;
    proj.xy = proj.xy * 0.5f + 0.5f;
    return proj.xyz;
}

float3 DepthToCamera(float2 pixelUV, float depth, float4x4 invP)
{
    float4 ndc = float4(
        pixelUV * 2.0 - 1.0,
        depth,
        1.0
    );
    ndc.y = -ndc.y;

    float4 viewPos = mul(invP, ndc);
    viewPos /= viewPos.w;

    return viewPos.xyz;
}

float3 DepthToWorldPos(float2 pixelUV, float depth, float4x4 invV, float4x4 invP)
{
    float4 ndc = float4(
        pixelUV * 2.0 - 1.0,
        depth,
        1.0
    );
    ndc.y = -ndc.y;

    float4 viewPos = mul(invP, ndc);
    viewPos /= viewPos.w;

    float4 worldPos = mul(invV, float4(viewPos.xyz, 1.0));
    return worldPos.xyz;
}

bool IsDepthNonLinearMax(float depthNonLinear)
{
#ifdef USING_REVERSED_Z
    return depthNonLinear <= 0.0f;
#else
    return depthNonLinear >= 1.0f;
#endif
}

bool IsCloserToCamera(float d1, float d2)
{
#ifdef USING_REVERSED_Z
    return d1 > d2;
#else
    return d1 < d2;
#endif
}

bool RayBoxIntersect(
    float3 rayOrigin,
    float3 rayDir,
    float3 boxMin,
    float3 boxMax,
    out float tEnter,
    out float tExit)
{
    float3 invDir = 1.0 / rayDir;

    float3 t0 = (boxMin - rayOrigin) * invDir;
    float3 t1 = (boxMax - rayOrigin) * invDir;

    float3 tMin = min(t0, t1);
    float3 tMax = max(t0, t1);

    tEnter = max(max(tMin.x, tMin.y), tMin.z);
    tExit  = min(min(tMax.x, tMax.y), tMax.z);

    return tExit >= max(tEnter, 0.0);
}

float OverlappingRectangleArea(float2 aMin, float2 aMax, float2 bMin, float2 bMax)
{
    float w = max(0.0f, min(aMax.x, bMax.x) - max(aMin.x, bMin.x));
    float h = max(0.0f, min(aMax.y, bMax.y) - max(aMin.y, bMin.y));
    return w * h;
}

float OverlappingSquareArea(float2 aMin, float aWidth, float2 bMin, float bWidth)
{
    float2 aMax = aMin + aWidth;
    float2 bMax = bMin + bWidth;
    return OverlappingRectangleArea(aMin, aMax, bMin, bMax);
}

float OverlappingSquareArea(float2 aMin, float2 aMax, float2 bMin, float bWidth)
{
    float2 bMax = bMin + bWidth;
    return OverlappingRectangleArea(aMin, aMax, bMin, bMax);
}

#endif
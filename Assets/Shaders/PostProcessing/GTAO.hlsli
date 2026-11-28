#ifndef H_GTAO_H
#define H_GTAO_H

#include "Utils/HlslUtils.hlsli"
#include "Utils/Random.h"

// https://www.activision.com/cdn/research/PracticalRealtimeStrategiesTRfinal.pdf

void gtaoUpdateThetas(
    inout float thetaMax,
    inout float thetaMin,

    Texture2D texDepth,
    float4x4 invV,
    float4x4 invP,
    float hemiRadius,
    float hemi,

    float2 pixelUV,
    float2 dim,
    float3 worldPos,
    float3 Ns,

    float sign,
    float2 ssDir)
{
    float2 range = hemi * hemiRadius / dim;
    float2 offset = sign * ssDir * range;

    float2 uv = pixelUV + offset;
    uint2 coord = uv * dim;

    float depthNonLinear = texDepth[coord].r;
    if (IsDepthNonLinearMax(depthNonLinear))
        return;

    float3 pos = DepthToWorldPos(uv, depthNonLinear, invV, invP);
    float3 vec = normalize(pos - worldPos);

    float theta = sign * acos(dot(vec, Ns));

    if (sign == 1.0f)
        thetaMax = min(thetaMax, theta);
    else
        thetaMin = max(thetaMin, theta);
}

float aoIntegral(float a, float b)
{
    return 0.5 * ((cos(a) * cos(a)) - (cos(b) * cos(b)));
}

float GTAO(
    uint2 pixelCoord,
    uint frameIdx,
    Texture2D texDepth,
    Texture2D texNormals,
    float4x4 invV,
    float4x4 invP,
    uint numPhiSamples,
    uint numHemiSamples,
    float hemiRadius)
{
    float depthNonLinear = texDepth[pixelCoord].r;
    float2 Ns_oct = texNormals[pixelCoord].xy;
    float3 Ns = DecodeNormalOctahedral(Ns_oct);

    uint2 dim;
    texDepth.GetDimensions(dim.x, dim.y);

    float2 pixelUV = (pixelCoord + 0.5f) / float2(dim);

    float3 worldPos = DepthToWorldPos(pixelUV, depthNonLinear, invV, invP);

    float AO = 0.0f;

    RngInfo rngInfo = InitializeRngInfo(pixelCoord, 0, frameIdx, 919);
    float randomRotation = PI * Rand01(rngInfo);

    // TODO: Attentuation

    for (uint i = 0; i < numPhiSamples; i++)
    {
        float phi = randomRotation + PI * float(i) / float(numPhiSamples);
        float2 ssDir = float2(cos(phi), sin(phi));

        float thetaMax = PI/2;
        float thetaMin = -PI/2;

        // TODO: minus cache
        for (uint hemi = 1; hemi < numHemiSamples; hemi++)
        {
            gtaoUpdateThetas(thetaMax, thetaMin, texDepth, invV, invP, hemiRadius, hemi, pixelUV, dim, worldPos, Ns, 1, ssDir);
            gtaoUpdateThetas(thetaMax, thetaMin, texDepth, invV, invP, hemiRadius, hemi, pixelUV, dim, worldPos, Ns, -1, ssDir);
        }

        float t0 = min(0, thetaMax);
        float t1 = max(0, thetaMin);

        if (thetaMin < 0)
            AO -= aoIntegral(thetaMin, t0);

        if (thetaMax > 0)
            AO += aoIntegral(t1, thetaMax);
    }

    return AO / float(numPhiSamples);
}

#endif
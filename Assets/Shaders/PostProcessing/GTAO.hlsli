#ifndef H_GTAO_H
#define H_GTAO_H

#include "Utils/HlslUtils.hlsli"
#include "Utils/Random.h"
#include "Utils/RandomDirection.h"
#include "Utils/Math/ShadingFrame.h"

// https://www.activision.com/cdn/research/PracticalRealtimeStrategiesTRfinal.pdf

//#define RAYMARCH_AO

float raymarchAo(
    uint2 pixelCoord,
    uint frameIdx,
    Texture2D texDepth,
    Texture2D texNormals,
    float4x4 invV,
    float4x4 invP,
    float4x4 V,
    float4x4 P)
{
#define N_SAMPLES 128
#define N_STEPS 16
#define RADIUS 1.0f
#define CAMERA_SPACE

    float ao = 0.0f;
    float depthNonLinear = texDepth[pixelCoord].r;
    float2 Ns_oct = texNormals[pixelCoord].xy;
    float3 Ns = DecodeNormalOctahedral(Ns_oct);

    uint2 dim;
    texDepth.GetDimensions(dim.x, dim.y);

    float2 pixelUV = (pixelCoord + 0.5f) / float2(dim);
    RngInfo rngInfo = InitializeRngInfo(pixelCoord, 0, frameIdx, 919);

#ifdef CAMERA_SPACE
    float3 base_pos = DepthToCamera(pixelUV, depthNonLinear, invP);
    float3 Ns_camSpace = mul(V, float4(Ns, 0.0f)).xyz;
    ShadingFrame frame = CreateShadingFrame(Ns_camSpace);
#else
    float3 base_pos = DepthToWorldPos(pixelUV, depthNonLinear, invV, invP);
    ShadingFrame frame = CreateShadingFrame(Ns);
#endif

    float step = RADIUS / N_STEPS;
    for(int i = 0; i < N_SAMPLES; i++)
    {
        float3 dir = RandHemisphereCosineWorld(Rand01(rngInfo), Rand01(rngInfo), frame);
        bool hit = false;
        for(int j = 1; j <= N_STEPS; j++)
        {
            float3 p = base_pos + j * step * dir;
#ifdef CAMERA_SPACE
            float cam_depth = p.z;
            float3 uvd = CameraSpaceToUVDepth(p, P);
#else
            float cam_depth = mul(V, float4(p,1.0f)).z;
            float3 uvd = WorldSpaceToUVDepth(p, V,P);
#endif

            uvd.xy = saturate(uvd.xy);

            float2 pxCoord = uvd.xy * dim;
            float depth = texDepth[pxCoord].r;
            if(IsCloserToCamera(depth, uvd.z))
            {
                hit = true;
                break;
            }

            if(IsDepthNonLinearMax(depth))
                continue;

            float cam_depth2 = DepthToCamera(uvd.xy, depth, invP).z;
            if(cam_depth2 < cam_depth - 0.01f)
            {
                hit = true;
                break;
            }
        }

        if(!hit)
        {
            ao += 1.0f / N_SAMPLES;
        }
    }
    return ao;
}

//#define REL_VIEW_VECTOR

void gtaoUpdateThetas(
    inout float maxCos,
    inout float prevCos,

    Texture2D texDepth,
    float4x4 invV,
    float4x4 invP,
    float hemiRadius,
    float hemi,

    float2 pixelUV,
    float2 dim,
    float3 cameraPos,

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

    float3 pos = DepthToCamera(uv, depthNonLinear, invP);
    float3 vec = normalize(pos - cameraPos);

#ifdef REL_VIEW_VECTOR
    float newCos = (dot(vec, -normalize(cameraPos)));
#else
    float newCos = (-vec.z);
#endif

#define GTAO_ATTENUATION 0.9f

    if (newCos >= prevCos)
    {
        maxCos = max(newCos, maxCos);
    }
    else
    {
        maxCos = lerp(prevCos, newCos, GTAO_ATTENUATION);
    }

    prevCos = newCos;
}

float aoIntegral(float a, float b,float gamma)
{
    float cosG = cos(gamma);
    float sinG = sin(gamma);
    return 0.25 * (-cos(2.0f * a - gamma) + 2.0f * cosG + 2.0f * (a + b) * sinG - cos(2.0f * b - gamma));
}

float GTAO(
    uint2 pixelCoord,
    uint frameIdx,
    Texture2D texDepth,
    Texture2D texNormals,
    float4x4 invV,
    float4x4 invP,
    float4x4 V,
    float4x4 P,
    uint numPhiSamples,
    uint numHemiSamples,
    float hemiRadius)
{
#ifdef RAYMARCH_AO
    return raymarchAo(pixelCoord, frameIdx, texDepth, texNormals, invV, invP, V, P);
#else

    float depthNonLinear = texDepth[pixelCoord].r;
    float2 Ns_oct = texNormals[pixelCoord].xy;
    float3 Ns = DecodeNormalOctahedral(Ns_oct);
    float3 Ns_camSpace = mul(V, float4(Ns, 0.0f)).xyz;

    uint2 dim;
    texDepth.GetDimensions(dim.x, dim.y);

    float2 pixelUV = (pixelCoord + 0.5f) / float2(dim);

    float3 cameraPos = DepthToCamera(pixelUV, depthNonLinear, invP);

    float AO = 0.0f;

    RngInfo rngInfo = InitializeRngInfo(pixelCoord, 0, frameIdx, 919);
    float randomRotation = PI * Rand01(rngInfo);
    float randomRadius = hemiRadius + (0.5f * hemiRadius * (Rand01(rngInfo) - 0.5f));

    for (uint i = 0; i < numPhiSamples; i++)
    {
        float phi = randomRotation + PI * float(i) / float(numPhiSamples);
        float2 ssDir = float2(cos(phi), sin(phi));

        float maxCos1 = -1.0f;
        float maxCos2 = -1.0f;

        float prevCos1 = 0.0f;
        float prevCos2 = 0.0f;

        // TODO: minus cache
        for (uint hemi = 1; hemi < numHemiSamples; hemi++)
        {
            gtaoUpdateThetas(maxCos1, prevCos1, texDepth, invV, invP, randomRadius, hemi, pixelUV, dim, cameraPos, 1, ssDir);
            gtaoUpdateThetas(maxCos2, prevCos2, texDepth, invV, invP, randomRadius, hemi, pixelUV, dim, cameraPos, -1, ssDir);
        }

        float theta1 = acos(maxCos1);
        float theta2 = -acos(maxCos2);

        float3 searchDir = normalize(float3(ssDir.x, -ssDir.y, 0.0f));
        float3 wo = -normalize(cameraPos);

#ifdef REL_VIEW_VECTOR
        float3 ortho = normalize(cross(wo, searchDir));
#else
        float3 ortho = cross(float3(0.0f, 0.0f, -1.0f), searchDir);
#endif
        float3 Ns_camProjected = (Ns_camSpace - ortho * dot(ortho, Ns_camSpace));
        float lpn = length(Ns_camProjected);
        Ns_camProjected /= lpn;

#ifdef REL_VIEW_VECTOR
        float gamma = acos(dot(wo, Ns_camProjected)) * sign(dot(Ns_camProjected, searchDir));
#else
        float gamma = acos(-Ns_camProjected.z) * sign(dot(Ns_camProjected, searchDir));
#endif
        theta1 = gamma + min(theta1 - gamma, PI * 0.5);
        theta2 = gamma + max(theta2 - gamma, -PI * 0.5);

        float a = aoIntegral(theta1,theta2,gamma);
        AO += a * lpn;
    }

    return max(0.0f, AO / float(numPhiSamples));
#endif
}

#endif
#include "Utils/CBVs.h"
#include "Utils/HlslUtils.hlsli"

// https://jo.dreggn.org/home/2010_atrous.pdf

ConstantBuffer<CbvFilterATrous> gCBV : register(b0);

Texture2D<float4> gSource            : register(t0);
Texture2D<float4> gGBufferNormalsUV : register(t1);
Texture2D<float> gGBufferDepth      : register(t2);

RWTexture2D<float4> gDest           : register(u0);

float3 sampleWorldPos(uint2 pixelCoord, float2 pixelUV)
{
	float depthNonLinear = gGBufferDepth[pixelCoord].r;
	return DepthToWorldPos(pixelUV, depthNonLinear, gCBV.InvV, gCBV.InvP);
}

float3 sampleNormal(uint2 pixelCoord)
{
    float2 Ns_oct = gGBufferNormalsUV[pixelCoord].xy;
    return DecodeNormalOctahedral(Ns_oct);
}

[numthreads(16, 16, 1)]
void CSMain(uint3 DTid : SV_DispatchThreadID)
{
    uint2 pixelCoord = DTid.xy;

    uint2 dim;
    gDest.GetDimensions(dim.x, dim.y);

    if (any(pixelCoord >= dim))
        return;

    float2 texelSize = 1.0f / float2(dim);
    float2 pixelUV = (pixelCoord + 0.5f) * texelSize;

#define NUM_KERNEL_ELEMENTS 25
    static const float B3_KERNEL[NUM_KERNEL_ELEMENTS] = {
        0.00391, 0.01563, 0.02344, 0.01563, 0.00391,
        0.01563, 0.06250, 0.09375, 0.06250, 0.01563,
        0.02344, 0.09375, 0.14063, 0.09375, 0.02344,
        0.01563, 0.06250, 0.09375, 0.06250, 0.01563,
        0.00391, 0.01563, 0.02344, 0.01563, 0.00391
    };

    static const int2 OFFSETS[NUM_KERNEL_ELEMENTS] = {
        int2(-2,-2), int2(-1,-2), int2(0,-2), int2(1,-2), int2(2,-2),
        int2(-2,-1), int2(-1,-1), int2(0,-1), int2(1,-1), int2(2,-1),
        int2(-2, 0), int2(-1, 0), int2(0, 0), int2(1, 0), int2(2, 0),
        int2(-2, 1), int2(-1, 1), int2(0, 1), int2(1, 1), int2(2, 1),
        int2(-2, 2), int2(-1, 2), int2(0, 2), int2(1, 2), int2(2, 2)
    };

    float3 valC = gSource[pixelCoord].rgb;
    float3 valN = sampleNormal(pixelCoord);
    float3 valP = sampleWorldPos(pixelCoord, pixelUV);

    // TODO: Still accurate?
    bool isMiss = all(abs(valN+1) < 1e-4);
	if (isMiss)
    {
        gDest[pixelCoord].rgb = valC;
	    return;
    }

    float cumW = 0.0f;
    float3 sum = 0.0f;

	float stepWidth2 = gCBV.StepWidth * gCBV.StepWidth;

    [unroll]
    for (int i = 0; i < NUM_KERNEL_ELEMENTS; i++)
    {
		float2 offset = OFFSETS[i] * gCBV.StepWidth;
        int2 coord = int2(pixelCoord) + offset;
        float2 uv = (coord + 0.5f) * texelSize;

        if (any(coord < 0) || any(coord >= dim))
            continue;

        float depthNonLinear = gGBufferDepth[pixelCoord].r;
        if (depthNonLinear <= 0.0f)
            continue;

        float3 sampleC = gSource[coord].rgb;
		float3 sampleN = sampleNormal(coord);
        float3 sampleP = sampleWorldPos(coord, uv);

        bool isMiss = all(abs(sampleN+1) < 1e-4);
		if (isMiss)
			continue;

        float3 tN = valN - sampleN;
        float distN2 = dot(tN, tN);
        float wN = min(1.0f, exp(-distN2 / gCBV.PhiN));

        float3 tC = valC - sampleC;
        float distC2 = dot(tC, tC);
        float wC = min(1.0f, exp(-distC2 / gCBV.PhiC));

        float3 tP = valP - sampleP;
        float distP2 = max(0.0f, dot(tP, tP) / stepWidth2);
        float wP = min(1.0f, exp(-distP2 / gCBV.PhiP));

        float weight = wC * wN * wP;
        sum += sampleC * weight * B3_KERNEL[i];
        cumW += weight * B3_KERNEL[i];
    }

	if (cumW < 1e-6)
    {
	    gDest[pixelCoord].rgb = valC;
	    return;
    }

    gDest[pixelCoord].rgb = sum / cumW;
}
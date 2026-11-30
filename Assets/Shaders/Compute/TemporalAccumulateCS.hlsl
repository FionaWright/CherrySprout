#include "Utils/HlslUtils.hlsli"
#include "Utils/SharedUtils.h"

Texture2D<float4> gSource : register(t0);
Texture2D<float2> gMVs : register(t1);
Texture2D<uint> gMaterialIdx : register(t2);
Texture2D<uint> gMaterialIdxPrev : register(t3);
Texture2D<float> gDepth : register(t4);
Texture2D<float> gDepthPrev : register(t5);
Texture2D<float4> gPrevAccum : register(t6);

RWTexture2D<float4> gAccum : register(u0);

[numthreads(16, 16, 1)]
void CSMain(uint3 DTid : SV_DispatchThreadID)
{
    int2 pixelCoord = DTid.xy;

    int2 dim;
    gAccum.GetDimensions(dim.x, dim.y);

    if (any(pixelCoord >= dim))
        return;

    float3 src = gSource[pixelCoord].rgb;

    float2 mv = gMVs[pixelCoord].xy;

    bool prevWasOffscreen = any(mv >= MOTION_VECTOR_OFFSCREEN);
    if (prevWasOffscreen)
    {
        gAccum[pixelCoord].rgb = src;
        return;
    }

    int2 prevCoord = MotionVectorToPixelCoord(pixelCoord, mv, dim);

    bool validPrevPixel = all(prevCoord >= 0) && all(prevCoord < dim);
    if (!validPrevPixel)
    {
        gAccum[pixelCoord].rgb = src;
        return;
    }

    float depth = gDepth[pixelCoord].r;
    float depthPrev = gDepthPrev[prevCoord].r;
    uint matIdx = gMaterialIdx[pixelCoord];
    uint matIdxPrev = gMaterialIdxPrev[prevCoord];
    if (abs(depth - depthPrev) >= 1.0f || matIdx != matIdxPrev)
    {
        gAccum[pixelCoord].rgb = src;
        return;
    }

#define FIREFLY_THRESHOLD 2.0f
    float src_lum = Luminance(src);
    if (src_lum > FIREFLY_THRESHOLD)
        src *= FIREFLY_THRESHOLD / src_lum;

    float3 accum = gPrevAccum[prevCoord].rgb;
    float alpha = 0.05f;

    gAccum[pixelCoord].rgb = lerp(accum, src, alpha);
}
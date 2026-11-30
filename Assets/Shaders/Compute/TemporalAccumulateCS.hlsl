#include "Utils/HlslUtils.hlsli"

Texture2D<float4> gSource : register(t0);
Texture2D<float2> gMVs : register(t1);
Texture2D<float4> gPrevAccum : register(t2);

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

    float3 accum = gPrevAccum[prevCoord].rgb;
    float alpha = 0.05f;

    gAccum[pixelCoord].rgb = lerp(accum, src, alpha);
    //gAccum[pixelCoord].rgb = accum;
    //gAccum[pixelCoord].rgb = float3((pixelCoord - prevCoord) / float2(dim), 0);
    //gAccum[pixelCoord].rgb = float3((pixelCoord - prevCoord) == 0, 0);
    //gAccum[pixelCoord].rgb = float3(abs(mv) * 10, 0);
    //gAccum[pixelCoord].rgb = float3(mv == 0, 0);
    //gAccum[pixelCoord].rgb = float3((prevCoord) / float2(dim), 0);
    //gAccum[pixelCoord].rgb = float3((pixelCoord) / float2(dim), 0);
}
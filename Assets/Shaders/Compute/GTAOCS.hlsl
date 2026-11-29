#include "Utils/SharedUtils.h"
#include "Utils/CBVs.h"

#include "PostProcessing/GTAO.hlsli"

Texture2D<float4> gGBufferDepth : register(t0);
Texture2D<float4> gGBufferNormalsUV : register(t1);

RWTexture2D<float> gAO : register(u0);

ConstantBuffer<CbvAO> gCBV : register(b0);

[numthreads(16,16,1)]
void CSMain(uint3 DTid : SV_DispatchThreadID)
{
    uint2 pixelCoord = DTid.xy;

    uint2 dim;
    gGBufferDepth.GetDimensions(dim.x, dim.y);

    if (pixelCoord.x >= dim.x || pixelCoord.y >= dim.y)
        return;

    gAO[pixelCoord] = GTAO(pixelCoord, gCBV.FrameIdx, gGBufferDepth, gGBufferNormalsUV, gCBV.InvV, gCBV.InvP, gCBV.V, gCBV.P, gCBV.NumPhiSamples, gCBV.NumHemiSamples, gCBV.HemiRadius);
}

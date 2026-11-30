#include "Utils/SharedUtils.h"
#include "Utils/CBVs.h"
#include "PathTracing/Structs.h"

#include "PathTracing/Buffers.hlsli"
#include "PathTracing/ReSTIR/ReservoirBuffer.hlsli"

#include "Compute/ReSTIR/Contexts/SSPoint.hlsli"

[numthreads(16,16,1)]
void CSMain(uint3 DTid : SV_DispatchThreadID)
{
    uint2 pixelCoord = DTid.xy;

    if (pixelCoord.x >= gSettings.FrameDimensions.x || pixelCoord.y >= gSettings.FrameDimensions.y)
        return;

    ContextSSPoint context;
    InitContext(pixelCoord, context);

    uint contextIdx = GetContextBufferIndex(gSettings.FrameDimensions, pixelCoord);
    gContextsPrimaryRay[contextIdx] = context;
}

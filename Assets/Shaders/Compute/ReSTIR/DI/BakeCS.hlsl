#include "Utils/SharedUtils.h"
#include "Utils/CBVs.h"
#include "PathTracing/Structs.h"

#include "PathTracing/Buffers.hlsli"
#include "PathTracing/ReSTIR/DI.hlsli"

#if FEAT_ADV_D(AreaRestir)
#	include "Compute/ReSTIR/Contexts/SSArea.hlsli"
#else
#	include "Compute/ReSTIR/Contexts/SSPoint.hlsli"
#endif

RWTexture2D<float4> gBake : register(u0, SPACE_U_RESTIR_BAKE);

[numthreads(16,16,1)]
void CSMain(uint3 DTid : SV_DispatchThreadID)
{
    uint2 pixelCoord = DTid.xy;

    if (pixelCoord.x >= gSettings.FrameDimensions.x || pixelCoord.y >= gSettings.FrameDimensions.y)
        return;

    HitInfo hitInfo;
    float3 wo;
    bool isMiss;

#if FEAT_ADV_D(AreaRestir)
    uint reservoirIdx = GetReservoirBufferIndex_Final(gSettings.FrameDimensions, pixelCoord, gRestirSettings.TemporalEnabled, gRestirSettings.SpatialEnabled);
    TReservoir reservoir = gReservoirBufferDI[reservoirIdx];
    hitInfo = reservoir.PreCandidate.HitInfo;
    wo = -reservoir.PreCandidate.CenterRayDirection;
    isMiss = reservoir.PreCandidate.IsMiss;
#else
    uint contextIdx = GetContextBufferIndex(gSettings.FrameDimensions, pixelCoord);
    ContextSSPoint context = gContextsPrimaryRay[contextIdx];
    hitInfo = context.HitInfo;
    wo = -context.CenterRayDirection;
    isMiss = context.IsMiss;
#endif

    if (isMiss)
    {
        gBake[pixelCoord] = 0.0f;
        return;
    }

    CandidateDI Y;
    float lightDistance;
    float3 E_direct;
    if (!TrySampleReservoirDI<ReservoirDI>(hitInfo, pixelCoord, wo, true, Y, lightDistance, E_direct))
    {
        gBake[pixelCoord] = 0.0f;
        return;
    }

    gBake[pixelCoord].rgb = E_direct;
}

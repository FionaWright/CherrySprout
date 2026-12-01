#include "Utils/SharedUtils.h"
#include "Utils/CBVs.h"
#include "PathTracing/Structs.h"

#include "PathTracing/Buffers.hlsli"
#include "PathTracing/ReSTIR/GI.hlsli"

#if FEAT_ADV_D(AreaRestir)
#	include "Compute/ReSTIR/Contexts/SSArea.hlsli"
#else
#	include "Compute/ReSTIR/Contexts/SSPoint.hlsli"
#endif

// TODO: This is messy
RWTexture2D<float4> gBake : register(u1 , SPACE_U_RESTIR_BAKE);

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

    float3 beta = 1.0f;

    CandidateGI Y;
    float3 E_indirect;
    if (!TrySampleReservoirGI<ReservoirGI>(hitInfo, beta, pixelCoord, wo, Y, E_indirect))
    {
        gBake[pixelCoord] = 0.0f;
        return;
    }

    gBake[pixelCoord].rgb = E_indirect;
}

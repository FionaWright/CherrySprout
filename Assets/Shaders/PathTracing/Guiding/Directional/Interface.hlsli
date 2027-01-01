#ifndef H_GUIDING_DIR_INTERFACE_H
#define H_GUIDING_DIR_INTERFACE_H

#include "PathTracing/Guiding/Structs.h"
#include "PathTracing/FeatFlags/FeatFlags.hlsli"

#if FEAT_ADV_D(PathGuiding)

#include "Utils/Random.h"
#include "PathTracing/Guiding/Allocate.hlsli"
#include "PathTracing/Debug/Internal/OutputColorMacros.hlsli"
#include "Utils/HlslUtils.hlsli"
#include "Utils/Debug/NaNTests.hlsli"

#define MAX_STACK_SIZE 512
#include "Utils/Stack.hlsli"

#if FEAT_ADV_D(PathGuidingVMM)
#include "PathTracing/Guiding/Directional/VMM/Propagate.hlsli"
#include "PathTracing/Guiding/Directional/VMM/Rebuild.hlsli"
#include "PathTracing/Guiding/Directional/VMM/Sample.hlsli"
#else
#include "PathTracing/Guiding/Directional/QuadTree/Propagate.hlsli"
#include "PathTracing/Guiding/Directional/QuadTree/Rebuild.hlsli"
#include "PathTracing/Guiding/Directional/QuadTree/Sample.hlsli"
#endif

template <typename TDist>
void GuidingDirectional_Sample(
        TDist dist,
        inout RngInfo rngInfo,
        float2 leafRng,
        out float3 wi,
        out float flux,
        out float pdf)
{
#if FEAT_ADV_D(PathGuidingVMM)
    GuidingDirectional_VMM_Sample(dist, rngInfo, leafRng, wi, flux, pdf);
#else
    GuidingDirectional_QuadTree_Sample(gQuadTreeHeap, dist, rngInfo, leafRng, wi, flux, pdf);
#endif
}

template <typename TDist>
void GuidingDirectional_Evaluate(
    TDist dist,
    float3 wi,
    out float flux,
    out float pdf,
    out uint depth)
{
#if FEAT_ADV_D(PathGuidingVMM)
    GuidingDirectional_VMM_Evaluate(dist, wi, flux, pdf);
#else
    GuidingDirectional_QuadTree_Evaluate(gQuadTreeHeap, dist, wi, flux, pdf, depth);
#endif
}

template <typename TDist>
void GuidingDirectional_Write(
    StructuredBuffer<TDist> dists,
    RWStructuredBuffer<DirDistUpdate> quadUpdateList,

    uint dirIdx,
    float3 wi,
    float flux)
{
#if FEAT_ADV_D(PathGuidingVMM)
    GuidingDirectional_VMM_Write(quadUpdateList, dirIdx, wi, flux);
#else
    GuidingDirectional_QuadTree_Write(gQuadTreeHeap, dists, quadUpdateList, dirIdx, wi, flux);
#endif
}

#else

#endif

#endif
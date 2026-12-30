#ifndef H_GUIDING_SPATIAL_INTERFACE_H
#define H_GUIDING_SPATIAL_INTERFACE_H

#include "PathTracing/Guiding/Directional/Interface.hlsli"

#if FEAT_ADV_D(PathGuidingHashGrid)
#else
#include "PathTracing/Guiding/Spatial/KdTree/Sample.hlsli"
#endif

template <typename TDistSpatial, typename THeap, typename TDistDir>
bool Guiding_Sample(
    StructuredBuffer<TDistSpatial> distSpatial,
    THeap heap,
    StructuredBuffer<TDistDir> distDirectional,

    inout RngInfo rngInfo,
    float2 leafRng,
    float3 hitPos,

    out float3 wi,
    out float pdf)
{
#if FEAT_ADV_D(PathGuidingHashGrid)
#else
    return Guiding_KD_Tree_Sample(distSpatial, heap, distDirectional, rngInfo, leafRng, hitPos, wi, pdf);
#endif
}

template <typename TDistSpatial, typename THeap, typename TDistDir>
float Guiding_Evaluate(
    StructuredBuffer<TDistSpatial> distSpatial,
    THeap heap,
    StructuredBuffer<TDistDir> distDirectional,

    float3 hitPos,
    float3 wi)
{
#if FEAT_ADV_D(PathGuidingHashGrid)
#else
    return Guiding_KD_Tree_Evaluate(distSpatial, heap, distDirectional, hitPos, wi);
#endif
}

#endif
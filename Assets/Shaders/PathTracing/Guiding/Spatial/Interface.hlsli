#ifndef H_GUIDING_SPATIAL_INTERFACE_H
#define H_GUIDING_SPATIAL_INTERFACE_H

#include "PathTracing/Guiding/Directional/Interface.hlsli"

#if FEAT_ADV_D(PathGuidingHashGrid)
#else
#include "PathTracing/Guiding/Spatial/KdTree/Sample.hlsli"
#endif

template <typename TDistSpatial>
void GuidingSpatial_Sample(
    inout RngInfo rngInfo,
    StructuredBuffer<TDistSpatial> distSpatial,
    float3 hitPos,
    bool throwOobException,
    out uint dirIdx)
{
#if FEAT_ADV_D(PathGuidingHashGrid)
#else
    return GuidingSpatial_KD_Tree_Sample(rngInfo, distSpatial, hitPos, throwOobException, dirIdx);
#endif
}

template <typename TDistSpatial>
void GuidingSpatial_Evaluate(
    StructuredBuffer<TDistSpatial> distSpatial,
    float3 hitPos,
    bool throwOobException,
    out uint dirIdx)
{
#if FEAT_ADV_D(PathGuidingHashGrid)
#else
    return GuidingSpatial_KD_Tree_Evaluate(distSpatial, hitPos, throwOobException, dirIdx);
#endif
}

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
    wi = NAN;
    pdf = NAN;

    if (IsExceptionThrown(gLinearAllocator))
        return false;

    uint dirIdx;
    GuidingSpatial_Evaluate(distSpatial, hitPos, true, dirIdx);

    DBG_OUTPUT1(dirIdx, GUIDING_QuadTreeIdx);

    if (dirIdx < gLinearAllocator[0].CurrentDirDistIdx)
    {
        TDistDir quadTree = distDirectional[dirIdx];

        float flux;
        GuidingDirectional_Sample(heap, quadTree, rngInfo, leafRng, wi, flux, pdf);

        //DBG_OUTPUT1(rootNode.Flux,        GUIDING_DirRootFlux);
        //DBG_OUTPUT1(flux / rootNode.Flux, GUIDING_DirRelFlux);

        return flux > 0.0f;
    }

    {
        ThrowException(gLinearAllocator, AllocatorErrorCodes::eNO_QUAD_TREE_FOUND);
        return false;
    }
}

template <typename TDistSpatial, typename THeap, typename TDistDir>
float Guiding_Evaluate(
    StructuredBuffer<TDistSpatial> distSpatial,
    THeap heap,
    StructuredBuffer<TDistDir> distDirectional,

    float3 hitPos,
    float3 wi)
{
    if (IsExceptionThrown(gLinearAllocator))
        return NAN;

    uint dirIdx;
    GuidingSpatial_Evaluate(distSpatial, hitPos, true, dirIdx);

    DBG_OUTPUT1(dirIdx, GUIDING_QuadTreeIdx);

    if (dirIdx != UINT_MAX)
    {
        TDistDir quadTree = distDirectional[dirIdx];

        float flux;
        float pdf;
        uint depth;
        GuidingDirectional_Evaluate(heap, quadTree, wi, flux, pdf, depth);

        return pdf;
    }

    {
        ThrowException(gLinearAllocator, AllocatorErrorCodes::eNO_QUAD_TREE_FOUND);
        return NAN;
    }
}

#endif
#ifndef H_GUIDING_QUAD_TREE_PROPAGATE_H
#define H_GUIDING_QUAD_TREE_PROPAGATE_H

#include "PathTracing/Guiding/Directional/QuadTree/Sample.hlsli"

void writeQuadUpdate(
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    uint quadTreeIdx,
    float3 wi,
    float flux)
{
    if (IsExceptionThrown(gLinearAllocator))
        return;

    float2 cylinder = SphereToCylinder(wi);

    QuadTreeUpdate update = INIT0(QuadTreeUpdate);
    update.QuadTreeIdx = quadTreeIdx;
    update.UV_or_MinFootprint = CylinderToSquare(cylinder.x, cylinder.y);
    update.Irradiance = flux;

	uint idx = AllocateUpdate(gLinearAllocator);
    quadUpdateList[idx] = update;
}

void writeQuadUpdateFiltered(
    StructuredBuffer<QuadTree> quadTrees,
    StructuredBuffer<QuadTreeNode> quadHeap,
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    uint quadTreeIdx,
    float3 wi,
    float flux)
{
    if (IsExceptionThrown(gLinearAllocator))
        return;

    float2 cylinder = SphereToCylinder(wi);
    float2 uv = CylinderToSquare(cylinder.x, cylinder.y);

    QuadTree quadTree = quadTrees[quadTreeIdx];
    QuadTreeNode rootNode = quadHeap[quadTree.RootNodeIdx];

    QuadTreeNode leafNode;
    float pdf;
    uint depth;
    EvaluateQuadTreeNode(quadHeap, rootNode, wi, leafNode, pdf, depth);

    // Note: No clipping (Why?)
    float2 minFootprint = uv - leafNode.Width * 0.5f;
    float2 maxFootprint = uv + leafNode.Width * 0.5f;

    float2 footprintSize = maxFootprint - minFootprint;
    float footPrintArea = footprintSize.x * footprintSize.x;
    if (footPrintArea < 1e-8f)
        return;

    bool nonSquareFootprint = abs(footprintSize.x - footprintSize.y) > 1e-3f;
    if (nonSquareFootprint)
    {
        ThrowException(gLinearAllocator, AllocatorErrorCodes::eINVALID_FOOTPRINT);
        return;
    }

    QuadTreeUpdate update = INIT0(QuadTreeUpdate);
    update.QuadTreeIdx = quadTreeIdx;
    update.UV_or_MinFootprint = minFootprint;
    update.FootprintWidth = footprintSize.x;
    update.Irradiance = flux / footPrintArea;

    uint idx = AllocateUpdate(gLinearAllocator);
    quadUpdateList[idx] = update;
}

void GuidingDirectional_QuadTree_Write(
    StructuredBuffer<QuadTreeNode> quadHeap,
    StructuredBuffer<QuadTree> quadTrees,
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,

    uint quadTreeIdx,
    float3 wi,
    float flux)
{
    if (FEAT_ADV(GuidingDirFilter))
        writeQuadUpdateFiltered(quadTrees, quadHeap, quadUpdateList, quadTreeIdx, wi, flux);
    else
        writeQuadUpdate(quadUpdateList, quadTreeIdx, wi, flux);
}

void PropagateAllFluxIntoNode(
    StructuredBuffer<QuadTreeUpdate> quadUpdateListSorted,
    StructuredBuffer<BucketInfo> bucketInfo,
    StructuredBuffer<SdTreeUpdate> sdUpdateList,
    RWStructuredBuffer<QuadTree> quadTrees,
    RWStructuredBuffer<QuadTreeNode> quadHeap,

    uint treeIdx,
    uint nodeIdx)
{
    if (IsExceptionThrown(gLinearAllocator))
        return;

    uint start = bucketInfo[treeIdx].Offset;
    uint end = start + sdUpdateList[treeIdx].NumQuadTreeUpdates;

    if (start == end)
        return;

    end = min(end, start + MAX_UPDATES_PER_TREE_SEARCHED);

    float2 minBounds = quadHeap[nodeIdx].MinBounds;
    float2 maxBounds = quadHeap[nodeIdx].MinBounds + quadHeap[nodeIdx].Width;

    for (uint i = start; i < end; i++)
    {
        QuadTreeUpdate update = quadUpdateListSorted[i];

        if (FEAT_ADV(GuidingDirFilter))
        {
            float2 minFootprint = update.UV_or_MinFootprint;
            float2 maxFootprint = update.UV_or_MinFootprint + update.FootprintWidth;
            float area = OverlappingRectangleArea(minFootprint, maxFootprint, minBounds, maxBounds);
            quadHeap[nodeIdx].Flux += update.Irradiance * area;
        }
        else
        {
            float2 uv = update.UV_or_MinFootprint;
            if (all(uv >= minBounds) && all(uv < maxBounds))
                quadHeap[nodeIdx].Flux += update.Irradiance; // Delta point, no area -> Irradiance == Flux
        }
    }
}

#endif
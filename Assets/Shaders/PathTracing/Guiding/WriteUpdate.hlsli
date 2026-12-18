#ifndef H_GUIDING_WRITE_UPDATE_H
#define H_GUIDING_WRITE_UPDATE_H

#include "PathTracing/Guiding/Structs.h"
#include "PathTracing/Shift/Structs.h"

#include "PathTracing/FeatFlags/FeatFlags.hlsli"

#if FEAT_ADV_D(PathGuiding)

#include "PathTracing/Guiding/Allocate.hlsli"
#include "PathTracing/Guiding/Tree.hlsli"
#include "Utils/HlslUtils.hlsli"
#include "Utils/Debug/NaNTests.hlsli"
#include "PathTracing/NEE/SampleLight.hlsli"

#define MAX_STACK_SIZE 512
#include "Utils/Stack.hlsli"

void WriteQuadUpdate(
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    RWStructuredBuffer<SdTreeUpdate> sdUpdateList,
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

    uint _;
    InterlockedAdd(sdUpdateList[quadTreeIdx].NumQuadTreeUpdates, 1, _);
}

void WriteQuadUpdateFiltered(
    StructuredBuffer<QuadTree> quadTrees,
    StructuredBuffer<QuadTreeNode> quadHeap,
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    RWStructuredBuffer<SdTreeUpdate> sdUpdateList,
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

    uint _;
    InterlockedAdd(sdUpdateList[quadTreeIdx].NumQuadTreeUpdates, 1, _);
}

void WriteUpdate(
    inout RngInfo rngInfo,
    StructuredBuffer<SdTreeNode> sdTree,
    StructuredBuffer<QuadTree> quadTrees,
    StructuredBuffer<QuadTreeNode> quadHeap,
    RWStructuredBuffer<SdTreeUpdate> sdUpdateList,
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    float3 hitPos,
    float3 wi,
    float flux,
    float3 neeWi,
    float neeFlux)
{
    if (IsExceptionThrown(gLinearAllocator))
        return;

    uint quadTreeIdx;
    if (FEAT_ADV(GuidingSpatialStochasticFilter))
        EvaluateSpatialTreeStochasticFiltered(rngInfo, sdTree, hitPos, true, quadTreeIdx);
    else
        EvaluateSpatialTree(sdTree, hitPos, true, quadTreeIdx);

    if (quadTreeIdx != UINT_MAX)
    {
		uint _;
        InterlockedAdd(sdUpdateList[quadTreeIdx].NumVerticesOverIteration, 1, _);
        InterlockedAdd(sdUpdateList[quadTreeIdx].NumVerticesOverSample, 1, _);

        if (flux > 0.0f)
        {
            if (FEAT_ADV(GuidingDirFilter))
                WriteQuadUpdateFiltered(quadTrees, quadHeap, quadUpdateList, sdUpdateList, quadTreeIdx, wi, flux);
            else
                WriteQuadUpdate(quadUpdateList, sdUpdateList, quadTreeIdx, wi, flux);
        }

        if (FEAT_CORE(NEE) && neeFlux > 0.0f)
        {
            if (FEAT_ADV(GuidingDirFilter))
                WriteQuadUpdateFiltered(quadTrees, quadHeap, quadUpdateList, sdUpdateList, quadTreeIdx, neeWi, neeFlux);
            else
                WriteQuadUpdate(quadUpdateList, sdUpdateList, quadTreeIdx, neeWi, neeFlux);
        }
        return;
    }

	{
		ThrowException(gLinearAllocator, AllocatorErrorCodes::eNO_QUAD_TREE_FOUND);
		return;
	}
}

// TODO: Russian roulette messes this up
void WriteAllUpdates(
    inout RngInfo rngInfo,
    StructuredBuffer<SdTreeNode> sdTree,
    StructuredBuffer<QuadTree> quadTrees,
    StructuredBuffer<QuadTreeNode> quadHeap,
    RWStructuredBuffer<SdTreeUpdate> sdUpdateList,
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    PathVertexList vList)
{
    if (IsExceptionThrown(gLinearAllocator))
        return;

    if (vList.NumVertices >= MAX_RAY_DEPTH)
    {
        ThrowException(gLinearAllocator, AllocatorErrorCodes::eTOO_MANY_VERTICES);
        return;
    }

    float3 radiance = vList.Array[vList.NumVertices - 1].DirectContribution;

    if (FEAT_CORE(NEE))
        radiance *= vList.Array[vList.NumVertices - 1].MIS_NEE;

    for (int i = vList.NumVertices - 2; i >= 0; i--)
    {
        DBG_SET_CURRENT_RAY_DEPTH(i);
        DBG_PATH_DUMP_MARK_EXPLORED();

        PathVertexInfo vInfo = vList.Array[i];

        float neeFlux = NAN;
        float3 neeWi = NAN;
        if (FEAT_CORE(NEE))
        {
            float3 neeRadiance = vInfo.ShadowFactor * vInfo.DirectContribution;
            neeRadiance /= max(1e-6f, vInfo.PDF_NEE);
            neeRadiance *= vInfo.MIS_NEE;

            neeFlux = Luminance(neeRadiance);
            neeWi = vInfo.NeeDirection;
        }

        radiance /= max(1e-6f, vInfo.PDF_BXDF);

        float flux = Luminance(radiance);
        WriteUpdate(rngInfo, sdTree, quadTrees, quadHeap, sdUpdateList, quadUpdateList, vInfo.Position, vInfo.Wi, flux, neeWi, neeFlux);

        radiance *= vInfo.IndirectContribution; // TODO: Multiply indirect before? Could also be valid?
    }
}

#else

void WriteQuadUpdate(
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    uint quadTreeIdx,
    float3 wi,
    float flux) { }
void WriteQuadUpdateFiltered(
    StructuredBuffer<QuadTree> quadTrees,
    StructuredBuffer<QuadTreeNode> quadHeap,
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    RWStructuredBuffer<SdTreeUpdate> sdUpdateList,
    uint quadTreeIdx,
    float3 wi,
    float flux) { }
void WriteUpdate(
    inout RngInfo rngInfo,
    StructuredBuffer<SdTreeNode> sdTree,
    StructuredBuffer<QuadTree> quadTrees,
    StructuredBuffer<QuadTreeNode> quadHeap,
    RWStructuredBuffer<SdTreeUpdate> sdUpdateList,
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    float3 hitPos,
    float3 wi,
    float flux,
    float3 neeWi,
    float neeFlux) { }
void WriteAllUpdates(
    inout RngInfo rngInfo,
    StructuredBuffer<SdTreeNode> sdTree,
    StructuredBuffer<QuadTree> quadTrees,
    StructuredBuffer<QuadTreeNode> quadHeap,
    RWStructuredBuffer<SdTreeUpdate> sdUpdateList,
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    PathVertexList vList) { }

#endif

#endif
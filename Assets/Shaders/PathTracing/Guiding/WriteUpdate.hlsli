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
    update.UV = CylinderToSquare(cylinder.x, cylinder.y);
    update.FluxSample = flux;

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

    float2 minFootPrint = saturate(uv - leafNode.Width * 0.5f);
    float2 maxFootPrint = saturate(uv + leafNode.Width * 0.5f);

    float footPrintArea = (maxFootPrint.x - minFootPrint.x) * (maxFootPrint.y - minFootPrint.y);
    if (footPrintArea < 1e-8f)
        return;

    QuadTreeUpdate update = INIT0(QuadTreeUpdate);
    update.QuadTreeIdx = quadTreeIdx;

    // Pushed nodes are confirmed within the footprint, but have had updates yet
    Stack<QuadTreeNode> stack = CreateStack<QuadTreeNode>();
    if (!stack.Push(rootNode))
    {
        ThrowException(gLinearAllocator, AllocatorErrorCodes::eSTACK_OVERFLOW);
        return;
    }

    for (int k = 0; k < WRITE_QUAD_FILTERED_MAX_ITERATIONS; k++)
    {
        if (stack.IsEmpty())
            return;

        QuadTreeNode node = stack.Pop();

        if (node.IsLeafNode)
        {
            float2 psuedoUV = node.MinBounds + node.Width * 0.5f;

            float overlapArea = OverlappingSquareArea(minFootPrint, maxFootPrint, node.MinBounds, node.Width);
            float areaFraction = overlapArea / footPrintArea;

            if (overlapArea <= 0.0f)
            {
                ThrowException(gLinearAllocator, AllocatorErrorCodes::eMISTAKEN_WITHIN_FOOTPRINT);
                return;
            }

            update.UV = psuedoUV;
            update.FluxSample = flux * areaFraction;

            uint idx = AllocateUpdate(gLinearAllocator);
            quadUpdateList[idx] = update;

            uint _;
            InterlockedAdd(sdUpdateList[quadTreeIdx].NumQuadTreeUpdates, 1, _);
            continue;
        }

        if (node.Flux == 0.0f)
            continue;

        [unroll]
        for (uint i = 0; i < 4; i++)
        {
            QuadTreeNode child = quadHeap[node.ChildIdx[i]];

            float2 childMax = child.MinBounds + child.Width;
            bool overlaps = all(child.MinBounds < maxFootPrint) && all(childMax > minFootPrint);

            if (overlaps)
            {
                if (!stack.Push(child))
                {
                    ThrowException(gLinearAllocator, AllocatorErrorCodes::eSTACK_OVERFLOW);
                    return;
                }
            }
        }
    }

    {
        ThrowException(gLinearAllocator, AllocatorErrorCodes::eQUAD_TREE_SEARCH_LIMIT_REACHED);
        return;
    }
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

    uint numNeeUpdateWrites = 0;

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

#ifdef MAX_NEE_UPDATES_PER_FRAME
            if (numNeeUpdateWrites >= MAX_NEE_UPDATES_PER_FRAME)
                neeFlux = 0.0f;
            else
                numNeeUpdateWrites++;
#endif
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
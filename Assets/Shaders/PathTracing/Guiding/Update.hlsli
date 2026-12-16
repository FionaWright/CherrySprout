#ifndef H_GUIDING_UPDATE_H
#define H_GUIDING_UPDATE_H

#include "PathTracing/Guiding/Structs.h"
#include "PathTracing/Shift/Structs.h"

#include "PathTracing/FeatFlags/FeatFlags.hlsli"

#if FEAT_ADV_D(PathGuiding)

#include "PathTracing/Guiding/Allocate.hlsli"
#include "PathTracing/Guiding/Tree.hlsli"
#include "Utils/HlslUtils.hlsli"

#define MAX_STACK_SIZE 512
#include "Utils/Stack.hlsli"

void WriteQuadUpdate(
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
    update.UV = CylinderToSquare(cylinder.x, cylinder.y);
    update.FluxSample = flux;

	uint idx = AllocateUpdate(gLinearAllocator);
    quadUpdateList[idx] = update;
}

void WriteUpdate(
    inout RngInfo rngInfo,
    StructuredBuffer<SdTreeNode> sdTree,
    RWStructuredBuffer<SdTreeUpdate> sdUpdateList,
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    float3 hitPos,
    float3 wi,
    float flux)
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

        WriteQuadUpdate(quadUpdateList, quadTreeIdx, wi, flux);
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
    RWStructuredBuffer<SdTreeUpdate> sdUpdateList,
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    PathVertexList vList)
{
    if (IsExceptionThrown(gLinearAllocator))
        return;

    // TODO: NEE

    if (vList.NumVertices >= MAX_RAY_DEPTH)
    {
        ThrowException(gLinearAllocator, AllocatorErrorCodes::eTOO_MANY_VERTICES);
        return;
    }

    float3 radiance = vList.Array[vList.NumVertices - 1].DirectContribution;

    for (int i = vList.NumVertices - 2; i >= 0; i--)
    {
        DBG_SET_CURRENT_RAY_DEPTH(i);
        DBG_PATH_DUMP_MARK_EXPLORED();

        PathVertexInfo vInfo = vList.Array[i];

        float flux = Luminance(radiance);
        if (flux <= 0.0f)
            break;

        radiance /= max(1e-6f, vInfo.PDF_BXDF);

        WriteUpdate(rngInfo, sdTree, sdUpdateList, quadUpdateList, vInfo.Position, vInfo.Wi, flux);

        radiance *= vInfo.IndirectContribution; // TODO: Multiply indirect before? Could also be valid?
    }
}

bool PropagateFlux(RWStructuredBuffer<QuadTree> quadTrees, RWStructuredBuffer<QuadTreeNode> quadHeap, QuadTreeUpdate update)
{
    uint treeIdx = update.QuadTreeIdx;
    uint nodeIdx = quadTrees[treeIdx].RootNodeIdx;

    for (uint i = 0; i < QUAD_TREE_MAX_SEARCH_DEPTH; i++)
    {
		if (nodeIdx >= QUAD_TREE_HEAP_SIZE)
		{
			ThrowException(gLinearAllocator, AllocatorErrorCodes::eINVALID_NODE_IDX);
			return false;
		}

        quadHeap[nodeIdx].Flux += update.FluxSample;

        if (quadHeap[nodeIdx].IsLeafNode)
            return true;

        nodeIdx = GetChildIdxFromUV(quadHeap[nodeIdx], update.UV);
    }

	{
		ThrowException(gLinearAllocator, AllocatorErrorCodes::eUPDATE_TOO_LARGE);
		return false;
	}
}

void PropagateAllFlux(
    StructuredBuffer<QuadTreeUpdate> quadUpdateListSorted,
    StructuredBuffer<BucketInfo> bucketInfo,
    StructuredBuffer<SdTreeUpdate> sdUpdateList,
    RWStructuredBuffer<QuadTree> quadTrees,
    RWStructuredBuffer<QuadTreeNode> quadHeap,
    uint treeIdx)
{
    if (IsExceptionThrown(gLinearAllocator))
        return;

    uint start = bucketInfo[treeIdx].Offset;
    uint end = start + sdUpdateList[treeIdx].NumVerticesOverSample;

    if (start == end)
        return;

    for (uint i = start; i < end; i++)
    {
        QuadTreeUpdate update = quadUpdateListSorted[i];

        if (treeIdx != update.QuadTreeIdx)
        {
            ThrowException(gLinearAllocator, AllocatorErrorCodes::eTREE_IDX_MISMATCH);
            return;
        }

        if (!PropagateFlux(quadTrees, quadHeap, update))
            return;
    }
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
    uint end = start + sdUpdateList[treeIdx].NumVerticesOverSample;

    if (start == end)
        return;

    float2 minBounds = quadHeap[nodeIdx].MinBounds;
    float2 maxBounds = quadHeap[nodeIdx].MinBounds + quadHeap[nodeIdx].Width;

    for (uint i = start; i < end; i++)
    {
        QuadTreeUpdate update = quadUpdateListSorted[i];

        if (any(update.UV < minBounds) || any(update.UV >= maxBounds))
            continue;

        quadHeap[nodeIdx].Flux += update.FluxSample;
    }
}

void RebuildTree(
    RWStructuredBuffer<QuadTree> quadTrees,
    RWStructuredBuffer<QuadTreeNode> quadHeap,
    RWStructuredBuffer<QuadTreeNode> quadHeapNext,
    uint treeIdx)
{
    if (IsExceptionThrown(gLinearAllocator))
        return;

    const float2 OFFSETS[4] = {
        float2(0, 1), // NW
        float2(0, 0), // SW
        float2(1, 0), // SE
        float2(1, 1)  // NE
    };

    QuadTree tree = quadTrees[treeIdx];

    QuadTreeNode rootNode = quadHeap[tree.RootNodeIdx];
    uint newRootIdx = AllocateNode(gLinearAllocator);
    if (newRootIdx >= QUAD_TREE_HEAP_SIZE)
    {
		ThrowException(gLinearAllocator, AllocatorErrorCodes::eOOB_NODE_ALLOCATE);
		return;
	}

    quadHeapNext[newRootIdx] = rootNode;
    quadTrees[treeIdx].RootNodeIdx = newRootIdx;

    float totalFlux1Percent = rootNode.Flux / 100.0f;

    Stack<HeapIdxPair> stack = CreateStack<HeapIdxPair>();
    if (!stack.Push(CreateHeapIdxPair( tree.RootNodeIdx, newRootIdx )))
    {
		ThrowException(gLinearAllocator, AllocatorErrorCodes::eSTACK_OVERFLOW);
		return;
	}

	for (uint k = 0; k < REBUILD_QUAD_TREE_MAX_NODE_COUNT; k++)
    {
		if (stack.IsEmpty())
			return;

        HeapIdxPair pair = stack.Pop();
        QuadTreeNode node = quadHeapNext[pair.NewIdx];

        if (node.IsLeafNode)
        {
#if SUBDIVISION_ENABLED
            bool splitLeaf =
				totalFlux1Percent > 0.0f &&
				node.Flux >= totalFlux1Percent &&
				node.Width > EPSILON;
#else
			bool splitLeaf = false;
#endif

            if (splitLeaf)
            {
                float halfWidth = node.Width * 0.5f;

                QuadTreeNode newNode = INIT0(QuadTreeNode);
                newNode.QuadTreeIdx = treeIdx;
                newNode.IsLeafNode = true;
                newNode.Width = halfWidth;
                newNode.Flux = node.Flux * 0.25f;

                quadHeapNext[pair.NewIdx].IsLeafNode = false;

                [unroll]
                for (uint i = 0; i < 4; i++)
                {
                    newNode.MinBounds = node.MinBounds + halfWidth * OFFSETS[i];

                    uint newIdx = AllocateNode(gLinearAllocator);
                    if (newIdx >= QUAD_TREE_HEAP_SIZE)
                    {
	                	ThrowException(gLinearAllocator, AllocatorErrorCodes::eOOB_NODE_ALLOCATE);
	                	return;
	                }

                    quadHeapNext[newIdx] = newNode;

                    quadHeapNext[pair.NewIdx].ChildIdx[i] = newIdx;

                    if (!stack.Push(CreateHeapIdxPair( UINT_MAX, newIdx )))
                    {
	                	ThrowException(gLinearAllocator, AllocatorErrorCodes::eSTACK_OVERFLOW);
	                	return;
	                }
                }
            }
            continue;
        }

        if (pair.OldIdx == UINT_MAX)
            continue;

        QuadTreeNode oldNode = quadHeap[pair.OldIdx];

#if PRUNING_ENABLED
        bool pruneChildren = totalFlux1Percent == 0.0f || oldNode.Flux < 0.5f * totalFlux1Percent; // TODO
        if (pruneChildren)
        {
            quadHeapNext[pair.NewIdx].IsLeafNode = true;

            [unroll]
            for (uint i = 0; i < 4; i++)
            {
                quadHeapNext[pair.NewIdx].ChildIdx[i] = UINT_MAX;
            }
            continue;
        }
#endif

        [unroll]
        for (uint i = 0; i < 4; i++)
        {
            uint oldChildIdx = oldNode.ChildIdx[i];
            QuadTreeNode oldChild = quadHeap[oldChildIdx];

            uint newChildIdx = AllocateNode(gLinearAllocator);
            if (newChildIdx >= QUAD_TREE_HEAP_SIZE)
            {
				ThrowException(gLinearAllocator, AllocatorErrorCodes::eOOB_NODE_ALLOCATE);
				return;
			}

            quadHeapNext[newChildIdx] = oldChild;

            quadHeapNext[pair.NewIdx].ChildIdx[i] = newChildIdx;

            if (!stack.Push(CreateHeapIdxPair( oldChildIdx, newChildIdx )))
            {
	            ThrowException(gLinearAllocator, AllocatorErrorCodes::eSTACK_OVERFLOW);
	            return;
	        }
        }
    }

    if (!stack.IsEmpty())
	{
		ThrowException(gLinearAllocator, AllocatorErrorCodes::eREBUILD_TOO_LARGE);
		return;
	}
}

#else

void WriteQuadUpdate(
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    uint quadTreeIdx,
    float3 wi,
    float flux) { }
void WriteUpdate(
    inout RngInfo rngInfo,
    StructuredBuffer<SdTreeNode> sdTree,
    RWStructuredBuffer<SdTreeUpdate> sdUpdateList,
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    float3 hitPos,
    float3 wi,
    float flux) { }
void WriteAllUpdates(
    inout RngInfo rngInfo,
    StructuredBuffer<SdTreeNode> sdTree,
    RWStructuredBuffer<SdTreeUpdate> sdUpdateList,
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    PathVertexList vList) { }
void PropagateFlux(RWStructuredBuffer<QuadTree> quadTrees, RWStructuredBuffer<QuadTreeNode> quadHeap, QuadTreeUpdate update) { }
void RebuildTree(
    RWStructuredBuffer<QuadTree> quadTrees,
    RWStructuredBuffer<QuadTreeNode> quadHeap,
    RWStructuredBuffer<QuadTreeNode> quadHeapNext,
    uint treeIdx) { }
void PropagateAllFlux(
    StructuredBuffer<QuadTreeUpdate> quadUpdateListSorted,
    StructuredBuffer<BucketInfo> bucketInfo,
    StructuredBuffer<SdTreeUpdate> sdUpdateList,
    RWStructuredBuffer<QuadTree> quadTrees,
    RWStructuredBuffer<QuadTreeNode> quadHeap,
    uint treeIdx) { }

#endif

#endif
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

// TODO
/*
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

        quadHeap[nodeIdx].Flux += update.Irradiance;

        if (quadHeap[nodeIdx].IsLeafNode)
            return true;

        nodeIdx = GetChildIdxFromUV(quadHeap[nodeIdx], update.UV_or_MinFootprint);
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
    uint end = start + sdUpdateList[treeIdx].NumQuadTreeUpdates;

    if (start == end)
        return;

    end = min(end, start + MAX_UPDATES_PER_TREE_SEARCHED);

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
*/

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

	for (uint k = 0; k < REBUILD_QUAD_TREE_MAX_ITERATIONS; k++)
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

        // TODO: Pruning condition ?
#if PRUNING_ENABLED
        bool pruneChildren = totalFlux1Percent == 0.0f || oldNode.Flux < 0.5f * totalFlux1Percent;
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
            if (oldChildIdx >= QUAD_TREE_HEAP_SIZE)
            {
                ThrowException(gLinearAllocator, AllocatorErrorCodes::eINVALID_NODE_IDX);
                return;
            }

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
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
    QuadTreeUpdate update = INIT0(QuadTreeUpdate);
    update.QuadTreeIdx = quadTreeIdx;
    update.UV = SphereToCylinder(wi);
    update.FluxSample = flux;

    uint idx = AllocateUpdate(gLinearAllocator);
    quadUpdateList[idx] = update;
}

void WriteUpdate(
    StructuredBuffer<SdTreeNode> sdTree,
    RWStructuredBuffer<SdTreeUpdate> sdUpdateList,
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    float3 hitPos,
    float3 wi,
    float flux)
{
    uint quadTreeIdx;
    SampleSpatialTree(sdTree, hitPos, quadTreeIdx);

    if (quadTreeIdx != UINT_MAX)
    {
        uint _;
        InterlockedAdd(sdUpdateList[quadTreeIdx].NumVertices, 1, _);

        WriteQuadUpdate(quadUpdateList, quadTreeIdx, wi, flux);
    }
}

// TODO: Russian roulette messes this up
void WriteAllUpdates(
    StructuredBuffer<SdTreeNode> sdTree,
    RWStructuredBuffer<SdTreeUpdate> sdUpdateList,
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    float3 Lo,
    PathVertexList vList)
{
    for (uint i = 0; i < vList.NumVertices; i++)
    {
        PathVertexInfo vInfo = vList.Array[i];

        float flux = Luminance(Lo);
        Lo *= vInfo.PDF_BXDF / vInfo.IndirectContribution;

        WriteUpdate(sdTree, sdUpdateList, quadUpdateList, vInfo.Position, vInfo.Wi, flux);
    }
}

void PerformUpdate(RWStructuredBuffer<QuadTree> quadTrees, RWStructuredBuffer<QuadTreeNode> quadHeap, QuadTreeUpdate update)
{
    uint treeIdx = update.QuadTreeIdx;
    uint nodeIdx = quadTrees[treeIdx].RootNodeIdx;

    for (uint i = 0; i < QUAD_TREE_MAX_SEARCH_DEPTH; i++)
    {
        quadHeap[nodeIdx].Flux += update.FluxSample;

        if (quadHeap[nodeIdx].IsLeafNode)
            break;

        nodeIdx = GetChildIdxFromUV(quadHeap[nodeIdx], update.UV);
    }
}

void RebuildTree(
    RWStructuredBuffer<QuadTree> quadTrees,
    RWStructuredBuffer<QuadTreeNode> quadHeap,
    RWStructuredBuffer<QuadTreeNode> quadHeapNext,
    uint treeIdx)
{
    const float2 OFFSETS[4] = {
        float2(1, 1), // NW
        float2(1, 0), // SW
        float2(0, 0), // SE
        float2(0, 1)  // NE
    };

    QuadTree tree = quadTrees[treeIdx];

    QuadTreeNode rootNode = quadHeap[tree.RootNodeIdx];
    uint newRootIdx = AllocateNode(gLinearAllocator);
    quadHeapNext[newRootIdx] = rootNode;

    float totalFlux1Percent = rootNode.Flux / 100.0f;

    quadTrees[treeIdx].RootNodeIdx = newRootIdx;

    Stack<HeapIdxPair> stack = CreateStack<HeapIdxPair>();
    stack.Push(CreateHeapIdxPair( tree.RootNodeIdx, newRootIdx ));

    while (!stack.IsEmpty())
    {
        HeapIdxPair pair = stack.Pop();
        QuadTreeNode node = quadHeapNext[pair.NewIdx];

        if (node.IsLeafNode)
        {
            bool splitLeaf = node.Flux >= totalFlux1Percent;
            if (splitLeaf)
            {
                QuadTreeNode newNode = INIT0(QuadTreeNode);
                newNode.IsLeafNode = true;
                newNode.Width = node.Width * 0.25f;
                newNode.Flux = node.Flux * 0.25f;

                float halfWidth = node.Width * 0.5f;

                quadHeapNext[pair.NewIdx].IsLeafNode = false;

                [unroll]
                for (uint i = 0; i < 4; i++)
                {
                    newNode.MinBounds = node.MinBounds + halfWidth * OFFSETS[i];

                    uint newIdx = AllocateNode(gLinearAllocator);
                    quadHeapNext[newIdx] = newNode;

                    quadHeapNext[pair.NewIdx].ChildIdx[i] = newIdx;
                    quadHeapNext[pair.NewIdx].ChildFlux[i] = newNode.Flux;

                    stack.Push(CreateHeapIdxPair( UINT_MAX, newIdx ));
                }
            }
            continue;
        }

        if (pair.OldIdx == UINT_MAX)
            continue;

        QuadTreeNode oldNode = quadHeap[pair.OldIdx];

        bool pruneChildren = oldNode.Flux < totalFlux1Percent;
        if (pruneChildren)
            continue;

        [unroll]
        for (uint i = 0; i < 4; i++)
        {
            uint oldChildIdx = oldNode.ChildIdx[i];
            QuadTreeNode oldChild = quadHeap[oldChildIdx];

            uint newChildIdx = AllocateNode(gLinearAllocator);
            quadHeapNext[newChildIdx] = oldChild;

            quadHeapNext[pair.NewIdx].ChildIdx[i] = newChildIdx;
            quadHeapNext[pair.NewIdx].ChildFlux[i] = oldChild.Flux;

            stack.Push(CreateHeapIdxPair( oldChildIdx, newChildIdx ));
        }
    }
}

void PerformAllUpdates(
    StructuredBuffer<QuadTreeUpdate> quadUpdateListSorted,
    StructuredBuffer<BucketInfo> bucketInfo,
    RWStructuredBuffer<QuadTree> quadTrees,
    RWStructuredBuffer<QuadTreeNode> quadHeap,
    RWStructuredBuffer<QuadTreeNode> quadHeapNext,
    uint treeIdx)
{
    uint start = bucketInfo[treeIdx].Offset;
    uint end = start + bucketInfo[treeIdx].UpdateCount;

    for (uint i = start; i < end; i++)
    {
        QuadTreeUpdate update = quadUpdateListSorted[i]; // TODO: Assert tree idx matches update
        PerformUpdate(quadTrees, quadHeap, update);
    }

    RebuildTree(quadTrees, quadHeap, quadHeapNext, treeIdx);
}

#else

void WriteQuadUpdate(
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    uint quadTreeIdx,
    float3 wi,
    float flux) { }

void WriteUpdate(
    StructuredBuffer<SdTreeNode> sdTree,
    RWStructuredBuffer<SdTreeUpdate> sdUpdateList,
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    float3 hitPos,
    float3 wi,
    float flux) { }

// TODO: Russian roulette messes this up
void WriteAllUpdates(
    StructuredBuffer<SdTreeNode> sdTree,
    RWStructuredBuffer<SdTreeUpdate> sdUpdateList,
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    float3 Lo,
    PathVertexList vList) { }

void PerformUpdate(RWStructuredBuffer<QuadTree> quadTrees, RWStructuredBuffer<QuadTreeNode> quadHeap, QuadTreeUpdate update) { }

void RebuildTree(
    RWStructuredBuffer<QuadTree> quadTrees,
    RWStructuredBuffer<QuadTreeNode> quadHeap,
    RWStructuredBuffer<QuadTreeNode> quadHeapNext,
    uint treeIdx) { }

void PerformAllUpdates(
    StructuredBuffer<QuadTreeUpdate> quadUpdateListSorted,
    StructuredBuffer<BucketInfo> bucketInfo,
    RWStructuredBuffer<QuadTree> quadTrees,
    RWStructuredBuffer<QuadTreeNode> quadHeap,
    RWStructuredBuffer<QuadTreeNode> quadHeapNext,
    uint treeIdx) { }

#endif

#endif
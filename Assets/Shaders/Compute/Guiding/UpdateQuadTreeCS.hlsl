#include "Utils/SharedUtils.h"
#include "Utils/CBVs.h"

#include "PathTracing/Guiding/Structs.h"

StructuredBuffer<QuadTreeUpdate> gQuadTreeUpdateListSorted : register(t0);
StructuredBuffer<BucketInfo> gBucketInfo : register(t2);

RWStructuredBuffer<LinearAllocator> gLinearAllocator : register(u0);
RWStructuredBuffer<QuadTreeNode> gQuadTreeHeap : register(u0);
RWStructuredBuffer<QuadTreeNode> gQuadTreeHeapNext : register(u0);
RWStructuredBuffer<QuadTree> gQuadTrees : register(u3);

#include "PathTracing/Guiding/BucketSort.hlsli"

[numthreads(64,1,1)]
void CSMain(uint3 DTid : SV_DispatchThreadID)
{
    uint treeIdx = DTid.x;

    uint treeCount = gLinearAllocator.CurrentTreeIdx;

    if (treeIdx >= treeCount)
        return;

    PerformAllUpdates(treeIdx);
}

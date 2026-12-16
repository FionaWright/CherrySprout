#include "Utils/SharedUtils.h"
#include "Utils/CBVs.h"

#include "PathTracing/Guiding/Structs.h"

StructuredBuffer<QuadTreeUpdate> gQuadTreeUpdateListSorted : register(t0);
StructuredBuffer<BucketInfo> gBucketInfo : register(t1);
StructuredBuffer<SdTreeUpdate> gSdUpdateList : register(t2);

RWStructuredBuffer<LinearAllocator> gLinearAllocator : register(u0);
RWStructuredBuffer<QuadTreeNode> gQuadTreeHeap : register(u1);
RWStructuredBuffer<QuadTreeNode> gQuadTreeHeapNext : register(u2);
RWStructuredBuffer<QuadTree> gQuadTrees : register(u3);

ConstantBuffer<CbvQuadTree> gCBV : register(b0);

#include "PathTracing/Guiding/Propagate.hlsli"

[numthreads(64,1,1)]
void CSMain(uint3 DTid : SV_DispatchThreadID)
{
    uint treeIdx = DTid.x;

    uint treeCount = gLinearAllocator[0].CurrentTreeIdx;

    if (treeIdx >= treeCount)
        return;

    PropagateAllFlux(gQuadTreeUpdateListSorted, gBucketInfo, gSdUpdateList, gQuadTrees, gQuadTreeHeap, treeIdx);
    RebuildTree(gQuadTrees, gQuadTreeHeap, gQuadTreeHeapNext, treeIdx);
}

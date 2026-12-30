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

#include "PathTracing/Guiding/Directional/Interface.hlsli"

[numthreads(256,1,1)]
void CSMain(uint3 DTid : SV_DispatchThreadID)
{
    uint nodeIdx = DTid.x;
    if (nodeIdx >= gCBV.HeapNodeCount)
        return;

    uint treeCount = gLinearAllocator[0].CurrentTreeIdx;

    uint treeIdx = gQuadTreeHeap[nodeIdx].QuadTreeIdx;
    if (treeIdx >= treeCount)
        return;

    PropagateAllFluxIntoNode(
        gQuadTreeUpdateListSorted,
        gBucketInfo,
        gSdUpdateList,
        gQuadTrees,
        gQuadTreeHeap,
        treeIdx,
        nodeIdx);
}

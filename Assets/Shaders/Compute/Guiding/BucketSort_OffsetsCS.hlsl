#include "Utils/SharedUtils.h"
#include "Utils/CBVs.h"

#include "PathTracing/Guiding/Structs.h"

StructuredBuffer<QuadTreeUpdate> gQuadTreeUpdateList : register(t0);
StructuredBuffer<LinearAllocator> gLinearAllocator : register(t1);
StructuredBuffer<SdTreeUpdate> gSdUpdateList : register(t2);

RWStructuredBuffer<BucketInfo> gBucketInfo : register(u0);
RWStructuredBuffer<QuadTreeUpdate> gQuadTreeUpdateListSorted : register(u1);

#include "Compute/Guiding/BucketSort.hlsli"

[numthreads(1,1,1)]
void CSMain(uint3 DTid : SV_DispatchThreadID)
{
    BuildBucketOffsets();
}

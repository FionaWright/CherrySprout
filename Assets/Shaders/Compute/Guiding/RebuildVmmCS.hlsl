#include "Utils/SharedUtils.h"
#include "Utils/CBVs.h"

#include "PathTracing/Guiding/Structs.h"

StructuredBuffer<DirDistUpdate> gDirDistUpdateListSorted : register(t0);
StructuredBuffer<BucketInfo> gBucketInfo : register(t1);
StructuredBuffer<SdTreeUpdate> gSdUpdateList : register(t2);

RWStructuredBuffer<LinearAllocator> gLinearAllocator : register(u0);
RWStructuredBuffer<VMM> gVMMs : register(u1);
RWStructuredBuffer<VmmUpdateScratch> gVmmUpdateScratch : register(u2);

#include "PathTracing/Guiding/Directional/Interface.hlsli"

[numthreads(64,1,1)]
void CSMain(uint3 DTid : SV_DispatchThreadID)
{
    uint vmmIdx = DTid.x;
    uint vmmCount = gLinearAllocator[0].CurrentDirDistIdx;

    if (vmmIdx >= vmmCount)
        return;

    RebuildVMM(gVMMs, vmmIdx);

#if PRUNING_ENABLED
    MergeVMM(gVMMs, vmmIdx);
#endif

#if SUBDIVISION_ENABLED
    SplitVMM(gDirDistUpdateListSorted, gBucketInfo, gSdUpdateList, gVMMs, vmmIdx);
#endif
}

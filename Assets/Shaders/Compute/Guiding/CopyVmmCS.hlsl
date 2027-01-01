#include "Utils/SharedUtils.h"
#include "Utils/CBVs.h"

#include "PathTracing/Guiding/Structs.h"
#include "PathTracing/Guiding/Allocate.hlsli"

RWStructuredBuffer<VMM> gVMMs : register(u0);
RWStructuredBuffer<LinearAllocator> gLinearAllocator : register(u1);

ConstantBuffer<CbvDirDist> gCBV : register(b0);

[numthreads(1,1,1)]
void CSMain(uint3 DTid : SV_DispatchThreadID)
{
    if (IsExceptionThrown(gLinearAllocator))
        return;

    VMM vmm = gVMMs[gCBV.QuadTreeIdx];

    uint newVmmIdx = AllocateDirDist(gLinearAllocator);
    if (newVmmIdx >= MAX_DIR_DIST_COUNT)
    {
	    ThrowException(gLinearAllocator, AllocatorErrorCodes::eOOB_TREE_ALLOCATE);
	    return;
	}

    VMM newVMM = vmm;

    // TODO: Should this be done for quad trees too?

    newVMM.TotalFlux *= 0.25f;
    newVMM.TotalSampleCount *= 0.25f;
    for (uint i = 0; i < newVMM.NumComponents; i++)
    {
        newVMM.Vmfs[i].SampleMeanDirection *= 0.25f;
        newVMM.Vmfs[i].SampleLength *= 0.25f;
        newVMM.Vmfs[i].C_split *= 0.25f;
    }

    gVMMs[newVmmIdx] = newVMM;
}

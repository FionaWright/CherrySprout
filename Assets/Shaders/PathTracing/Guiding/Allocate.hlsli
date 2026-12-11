#ifndef H_GUIDING_ALLOCATE_H
#define H_GUIDING_ALLOCATE_H

#include "PathTracing/Guiding/ErrorCodes/Processing.h"
#include "PathTracing/FeatFlags/FeatFlags.hlsli"

uint AllocateNode(RWStructuredBuffer<LinearAllocator> linearAllocator)
{
    uint idx;
    InterlockedAdd(linearAllocator[0].CurrentHeapIdx, 1, idx);

    if (FEAT_DBG(PathGuidingExceptions) && idx >= QUAD_TREE_HEAP_SIZE)
    {
        linearAllocator[0].ErrorCode = (uint)AllocatorErrorCodes::eOOB_NODE_ALLOCATE;
        return UINT_MAX;
    }

    return idx;
}

uint AllocateTree(RWStructuredBuffer<LinearAllocator> linearAllocator)
{
    uint idx;
    InterlockedAdd(linearAllocator[0].CurrentTreeIdx, 1, idx);

    if (FEAT_DBG(PathGuidingExceptions) && idx >= MAX_QUAD_TREE_COUNT)
    {
        linearAllocator[0].ErrorCode = (uint)AllocatorErrorCodes::eOOB_TREE_ALLOCATE;
        return UINT_MAX;
    }

    return idx;
}

uint AllocateUpdate(RWStructuredBuffer<LinearAllocator> linearAllocator)
{
    uint idx;
    InterlockedAdd(linearAllocator[0].CurrentUpdateIdx, 1, idx);

    if (FEAT_DBG(PathGuidingExceptions) && idx >= QUAD_TREE_MAX_UPDATES)
    {
        linearAllocator[0].ErrorCode = (uint)AllocatorErrorCodes::eOOB_UPDATE_ALLOCATE;
        return UINT_MAX;
    }

    return idx;
}

template <typename TAnyStructuredBufferOfLinearAllocator>
bool IsExceptionThrown(TAnyStructuredBufferOfLinearAllocator linearAllocator)
{
	if (FEAT_DBG(PathGuidingExceptions))
    	return linearAllocator[0].ErrorCode != (uint)AllocatorErrorCodes::eNoError;
	return false;
}

template <typename TAnyStructuredBufferOfLinearAllocator>
void ThrowException(TAnyStructuredBufferOfLinearAllocator linearAllocator, AllocatorErrorCodes errorCode)
{
	if (FEAT_DBG(PathGuidingExceptions))
    {
		InterlockedCompareStore(linearAllocator[0].ErrorCode, (uint)AllocatorErrorCodes::eNoError, (uint)errorCode);
	}
}

#endif
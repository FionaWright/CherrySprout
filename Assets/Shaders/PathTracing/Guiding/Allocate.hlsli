#ifndef H_GUIDING_ALLOCATE_H
#define H_GUIDING_ALLOCATE_H

#include "PathTracing/Guiding/ErrorCodes/Processing.h"
#include "PathTracing/FeatFlags/FeatFlags.hlsli"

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

uint AllocateNode(RWStructuredBuffer<LinearAllocator> linearAllocator)
{
    uint idx;
    InterlockedAdd(linearAllocator[0].CurrentHeapIdx, 1, idx);

    if (FEAT_DBG(PathGuidingExceptions) && idx >= QUAD_TREE_HEAP_SIZE)
    {
        ThrowException(linearAllocator, AllocatorErrorCodes::eOOB_NODE_ALLOCATE);
        return UINT_MAX;
    }

    return idx;
}

uint AllocateDirDist(RWStructuredBuffer<LinearAllocator> linearAllocator)
{
    uint idx;
    InterlockedAdd(linearAllocator[0].CurrentDirDistIdx, 1, idx);

    if (FEAT_DBG(PathGuidingExceptions) && idx >= MAX_DIR_DIST_COUNT)
    {
        ThrowException(linearAllocator, AllocatorErrorCodes::eOOB_TREE_ALLOCATE);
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
        ThrowException(linearAllocator, AllocatorErrorCodes::eOOB_UPDATE_ALLOCATE);
        return UINT_MAX;
    }

    return idx;
}

#endif
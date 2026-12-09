#ifndef H_GUIDING_ALLOCATE_H
#define H_GUIDING_ALLOCATE_H

uint AllocateNode(RWStructuredBuffer<LinearAllocator> linearAllocator)
{
    uint idx;
    InterlockedAdd(linearAllocator[0].CurrentHeapIdx, 1, idx);

    if (idx >= QUAD_TREE_HEAP_SIZE)
    {
        linearAllocator[0].IsExceptionThrown = true;
        return UINT_MAX;
    }

    return idx;
}

uint AllocateTree(RWStructuredBuffer<LinearAllocator> linearAllocator)
{
    uint idx;
    InterlockedAdd(linearAllocator[0].CurrentTreeIdx, 1, idx);

    if (idx >= MAX_QUAD_TREE_COUNT)
    {
        linearAllocator[0].IsExceptionThrown = true;
        return UINT_MAX;
    }

    return idx;
}

uint AllocateUpdate(RWStructuredBuffer<LinearAllocator> linearAllocator)
{
    uint idx;
    InterlockedAdd(linearAllocator[0].CurrentUpdateIdx, 1, idx);

    if (idx >= QUAD_TREE_MAX_UPDATES)
    {
        linearAllocator[0].IsExceptionThrown = true;
        return UINT_MAX;
    }

    return idx;
}

template <typename TAnyStructuredBufferOfLinearAllocator>
bool IsExceptionThrown(TAnyStructuredBufferOfLinearAllocator linearAllocator)
{
    return linearAllocator[0].IsExceptionThrown;
}

#endif
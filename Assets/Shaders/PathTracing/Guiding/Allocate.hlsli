#ifndef H_GUIDING_ALLOCATE_H
#define H_GUIDING_ALLOCATE_H

uint AllocateNode(RWStructuredBuffer<LinearAllocator> linearAllocator)
{
    uint idx;
    InterlockedAdd(linearAllocator.CurrentHeapIdx, 1, idx);
    return idx;
}

uint AllocateTree(RWStructuredBuffer<LinearAllocator> linearAllocator)
{
    uint idx;
    InterlockedAdd(linearAllocator.CurrentTreeIdx, 1, idx);
    return idx;
}

uint AllocateUpdate(RWStructuredBuffer<LinearAllocator> linearAllocator)
{
    uint idx;
    InterlockedAdd(linearAllocator.CurrentUpdateIdx, 1, idx);
    return idx;
}

#endif
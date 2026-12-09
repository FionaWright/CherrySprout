#ifndef H_GUIDING_ALLOCATE_H
#define H_GUIDING_ALLOCATE_H

uint AllocateNode(RWStructuredBuffer<LinearAllocator> linearAllocator)
{
    uint idx;
    InterlockedAdd(linearAllocator[0].CurrentHeapIdx, 1, idx);
    return idx;
}

uint AllocateTree(RWStructuredBuffer<LinearAllocator> linearAllocator)
{
    uint idx;
    InterlockedAdd(linearAllocator[0].CurrentTreeIdx, 1, idx);
    return idx;
}

uint AllocateUpdate(RWStructuredBuffer<LinearAllocator> linearAllocator)
{
    uint idx;
    InterlockedAdd(linearAllocator[0].CurrentUpdateIdx, 1, idx);
    return idx;
}

#endif
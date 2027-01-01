#include "Utils/SharedUtils.h"
#include "Utils/CBVs.h"

#define MAX_STACK_SIZE 512
#include "Utils/Stack.hlsli"

#include "PathTracing/Guiding/Structs.h"
#include "PathTracing/Guiding/Allocate.hlsli"

RWStructuredBuffer<QuadTreeNode> gQuadTreeHeap : register(u0);
RWStructuredBuffer<LinearAllocator> gLinearAllocator : register(u1);
RWStructuredBuffer<QuadTree> gQuadTrees : register(u2);

ConstantBuffer<CbvDirDist> gCBV : register(b0);

[numthreads(1,1,1)]
void CSMain(uint3 DTid : SV_DispatchThreadID)
{
    // Note: Being on the stack means has been copied, children need handling

    if (IsExceptionThrown(gLinearAllocator))
        return;

    QuadTree tree = gQuadTrees[gCBV.QuadTreeIdx];

    uint newTreeIdx = AllocateDirDist(gLinearAllocator);
    if (newTreeIdx >= MAX_DIR_DIST_COUNT)
    {
	    ThrowException(gLinearAllocator, AllocatorErrorCodes::eOOB_NODE_ALLOCATE);
	    return;
	}

    QuadTreeNode rootNode = gQuadTreeHeap[tree.RootNodeIdx];
    uint newRootIdx = AllocateNode(gLinearAllocator);
    if (newRootIdx >= QUAD_TREE_HEAP_SIZE)
    {
	    ThrowException(gLinearAllocator, AllocatorErrorCodes::eOOB_NODE_ALLOCATE);
	    return;
	}

    rootNode.QuadTreeIdx = newTreeIdx;
    gQuadTreeHeap[newRootIdx] = rootNode;
    gQuadTrees[newTreeIdx].RootNodeIdx = newRootIdx;

    Stack<HeapIdxPair> stack = CreateStack<HeapIdxPair>();
    if (!stack.Push(CreateHeapIdxPair( tree.RootNodeIdx, newRootIdx )))
    {
	    ThrowException(gLinearAllocator, AllocatorErrorCodes::eSTACK_OVERFLOW);
	    return;
	}

    for (uint k = 0; k < COPY_QUAD_TREE_MAX_ITERATIONS; k++)
    {
        if (stack.IsEmpty())
            return;

        HeapIdxPair pair = stack.Pop();
        QuadTreeNode node = gQuadTreeHeap[pair.OldIdx];

        if (node.IsLeafNode)
            continue;

        [unroll]
        for (uint i = 0; i < 4; i++)
        {
            uint oldChildIdx = node.ChildIdx[i];
            uint newChildIdx = AllocateNode(gLinearAllocator);
            if (newChildIdx == UINT_MAX)
            {
	            ThrowException(gLinearAllocator, AllocatorErrorCodes::eOOB_NODE_ALLOCATE);
	            return;
	        }

            gQuadTreeHeap[pair.NewIdx].ChildIdx[i] = newChildIdx;

            QuadTreeNode childNode = gQuadTreeHeap[oldChildIdx];
            childNode.QuadTreeIdx = newTreeIdx;
            gQuadTreeHeap[newChildIdx] = childNode;

            if (!gQuadTreeHeap[newChildIdx].IsLeafNode)
            {
                if (!stack.Push(CreateHeapIdxPair( oldChildIdx, newChildIdx )))
                {
                    ThrowException(gLinearAllocator, AllocatorErrorCodes::eSTACK_OVERFLOW);
                    return;
                }
            }
        }
    }

    {
        ThrowException(gLinearAllocator, AllocatorErrorCodes::eCOPY_TOO_LARGE);
        return;
    }
}

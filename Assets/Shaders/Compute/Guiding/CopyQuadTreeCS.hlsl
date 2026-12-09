#include "Utils/SharedUtils.h"
#include "Utils/CBVs.h"

#define MAX_STACK_SIZE 512
#include "Utils/Stack.hlsli"

#include "PathTracing/Guiding/Structs.h"
#include "PathTracing/Guiding/Allocate.hlsli"

RWStructuredBuffer<QuadTreeNode> gQuadTreeHeap : register(u0);
RWStructuredBuffer<LinearAllocator> gLinearAllocator : register(u1);
RWStructuredBuffer<ShaderReturnTreeIdx> gShaderReturn : register(u2);
RWStructuredBuffer<QuadTree> gQuadTrees : register(u3);

ConstantBuffer<CbvQuadCopy> gCBV : register(b0);

[numthreads(1,1,1)]
void CSMain(uint3 DTid : SV_DispatchThreadID)
{
    // Note: Being on the stack means has been copied, children need handling

    QuadTree tree = gQuadTrees[gCBV.QuadTreeIdx];

    uint newTreeIdx = AllocateTree(gLinearAllocator);
    gShaderReturn[0].NewTreeIdx = newTreeIdx;

    QuadTreeNode rootNode = gQuadTreeHeap[tree.RootNodeIdx];
    uint newRootIdx = AllocateNode(gLinearAllocator);
    gQuadTreeHeap[newRootIdx] = rootNode;

    gQuadTrees[newTreeIdx].RootNodeIdx = newRootIdx;

    Stack<HeapIdxPair> stack = CreateStack<HeapIdxPair>();
    stack.Push(CreateHeapIdxPair( tree.RootNodeIdx, newRootIdx ));

    while (!stack.IsEmpty())
    {
        HeapIdxPair pair = stack.Pop();
        QuadTreeNode node = gQuadTreeHeap[pair.OldIdx];

        if (node.IsLeafNode)
            continue;

        [unroll]
        for (uint i = 0; i < 4; i++)
        {
            uint oldChildIdx = node.ChildIdx[i];
            uint newChildIdx = AllocateNode(gLinearAllocator);
            gQuadTreeHeap[pair.NewIdx].ChildIdx[i] = newChildIdx;

            gQuadTreeHeap[newChildIdx] = gQuadTreeHeap[oldChildIdx];
            stack.Push(CreateHeapIdxPair( oldChildIdx, newChildIdx ));
        }
    }
}

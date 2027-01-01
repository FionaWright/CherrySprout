#ifndef H_GUIDING_QUAD_TREE_REBUILD_H
#define H_GUIDING_QUAD_TREE_REBUILD_H

void RebuildTree(
    RWStructuredBuffer<QuadTreeNode> quadTreeHeap,
    RWStructuredBuffer<QuadTree> quadTrees,
    RWStructuredBuffer<QuadTreeNode> quadHeapNext,
    uint treeIdx)
{
    if (IsExceptionThrown(gLinearAllocator))
        return;

    const float2 OFFSETS[4] = {
        float2(0, 1), // NW
        float2(0, 0), // SW
        float2(1, 0), // SE
        float2(1, 1)  // NE
    };

    QuadTree tree = quadTrees[treeIdx];

    QuadTreeNode rootNode = quadTreeHeap[tree.RootNodeIdx];
    uint newRootIdx = AllocateNode(gLinearAllocator);
    if (newRootIdx >= QUAD_TREE_HEAP_SIZE)
    {
		ThrowException(gLinearAllocator, AllocatorErrorCodes::eOOB_NODE_ALLOCATE);
		return;
	}

    quadHeapNext[newRootIdx] = rootNode;
    quadTrees[treeIdx].RootNodeIdx = newRootIdx;

    float totalFlux1Percent = rootNode.Flux / 100.0f;

    Stack<HeapIdxPair> stack = CreateStack<HeapIdxPair>();
    if (!stack.Push(CreateHeapIdxPair( tree.RootNodeIdx, newRootIdx )))
    {
		ThrowException(gLinearAllocator, AllocatorErrorCodes::eSTACK_OVERFLOW);
		return;
	}

	for (uint k = 0; k < REBUILD_QUAD_TREE_MAX_ITERATIONS; k++)
    {
		if (stack.IsEmpty())
			return;

        HeapIdxPair pair = stack.Pop();
        QuadTreeNode node = quadHeapNext[pair.NewIdx];

        if (node.IsLeafNode)
        {
#if SUBDIVISION_ENABLED
            bool splitLeaf =
				totalFlux1Percent > 0.0f &&
				node.Flux >= totalFlux1Percent &&
				node.Width > EPSILON;
#else
			bool splitLeaf = false;
#endif

            if (splitLeaf)
            {
                float halfWidth = node.Width * 0.5f;

                QuadTreeNode newNode = INIT0(QuadTreeNode);
                newNode.QuadTreeIdx = treeIdx;
                newNode.IsLeafNode = true;
                newNode.Width = halfWidth;
                newNode.Flux = node.Flux * 0.25f;

                quadHeapNext[pair.NewIdx].IsLeafNode = false;

                [unroll]
                for (uint i = 0; i < 4; i++)
                {
                    newNode.MinBounds = node.MinBounds + halfWidth * OFFSETS[i];

                    uint newIdx = AllocateNode(gLinearAllocator);
                    if (newIdx >= QUAD_TREE_HEAP_SIZE)
                    {
	                	ThrowException(gLinearAllocator, AllocatorErrorCodes::eOOB_NODE_ALLOCATE);
	                	return;
	                }

                    quadHeapNext[newIdx] = newNode;

                    quadHeapNext[pair.NewIdx].ChildIdx[i] = newIdx;

                    if (!stack.Push(CreateHeapIdxPair( UINT_MAX, newIdx )))
                    {
	                	ThrowException(gLinearAllocator, AllocatorErrorCodes::eSTACK_OVERFLOW);
	                	return;
	                }
                }
            }
            continue;
        }

        if (pair.OldIdx == UINT_MAX)
            continue;

        QuadTreeNode oldNode = quadTreeHeap[pair.OldIdx];

        // TODO: Pruning condition ?
#if PRUNING_ENABLED
        bool pruneChildren = totalFlux1Percent == 0.0f || oldNode.Flux < 0.5f * totalFlux1Percent;
        if (pruneChildren)
        {
            quadHeapNext[pair.NewIdx].IsLeafNode = true;

            [unroll]
            for (uint i = 0; i < 4; i++)
            {
                quadHeapNext[pair.NewIdx].ChildIdx[i] = UINT_MAX;
            }
            continue;
        }
#endif

        [unroll]
        for (uint i = 0; i < 4; i++)
        {
            uint oldChildIdx = oldNode.ChildIdx[i];
            if (oldChildIdx >= QUAD_TREE_HEAP_SIZE)
            {
                ThrowException(gLinearAllocator, AllocatorErrorCodes::eINVALID_NODE_IDX);
                return;
            }

            QuadTreeNode oldChild = quadTreeHeap[oldChildIdx];

            uint newChildIdx = AllocateNode(gLinearAllocator);
            if (newChildIdx >= QUAD_TREE_HEAP_SIZE)
            {
				ThrowException(gLinearAllocator, AllocatorErrorCodes::eOOB_NODE_ALLOCATE);
				return;
			}

            quadHeapNext[newChildIdx] = oldChild;

            quadHeapNext[pair.NewIdx].ChildIdx[i] = newChildIdx;

            if (!stack.Push(CreateHeapIdxPair( oldChildIdx, newChildIdx )))
            {
	            ThrowException(gLinearAllocator, AllocatorErrorCodes::eSTACK_OVERFLOW);
	            return;
	        }
        }
    }

    if (!stack.IsEmpty())
	{
		ThrowException(gLinearAllocator, AllocatorErrorCodes::eREBUILD_TOO_LARGE);
		return;
	}
}

#endif
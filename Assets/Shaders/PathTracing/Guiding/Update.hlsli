#ifndef H_GUIDING_UPDATE_H
#define H_GUIDING_UPDATE_H

RWStructuredBuffer<QuadTreeUpdate> gQuadTreeUpdateList : register();
RWStructuredBuffer<SdTreeUpdate> gSdTreeUpdateList : register();

void WriteUpdate(uint quadTreeIdx, float3 wi, float flux)
{
    QuadTreeUpdate update;
    update.QuadTreeIdx_Or_UpdateIdx = quadTreeIdx;
    update.UV = SphereToCylinder(wi);
    update.FluxSample = flux;

    // TODO: Make sure initialized to 1 every iteration
    hlsl::uint idx;
    InterlockedAdd(gQuadTreeUpdateList[0].QuadTreeIdx_Or_UpdateIdx, 1, idx);

    gQuadTreeUpdateList[idx] = update;
}

void WriteUpdate(float3 hitPos, float3 wi, float flux)
{
    uint quadTreeIdx;
    SampleSdTree(hitPos, quadTreeIdx);
    if (quadTreeIdx != UINT_MAX)
        WriteUpdate(quadTreeIdx, wi, flux);
}

void WriteAllUpdates(PathVertexList vList)
{
    // TODO
}

// TODO: Bucket sort updates

void PerformUpdate(QuadTreeUpdate update)
{
    uint nodeIdx = update.QuadTreeIdx_Or_UpdateIdx; // TODO: Outdated

    for (uint i = 0; i < QUAD_TREE_MAX_DEPTH; i++)
    {
        gQuadTreeHeap[nodeIdx].Flux += update.FluxSample;

        if (gQuadTreeHeap[nodeIdx].IsLeafNode)
            break;

        nodeIdx = GetChildIdxFromUV(quadTree[nodeIdx], update.UV);
    }
}

void PerformAllUpdates(uint updateBaseIdx)
{
    // TODO: Get Updates

    uint quadTreeNodeCount = 1;
    // TODO: Perform all updates

    RebuildTree();
}

void RebuildTree(uint treeIdx)
{
    const float2 OFFSETS[4] = {
        float2(1, 1), // NW
        float2(1, 0), // SW
        float2(0, 0), // SE
        float2(0, 1)  // NE
    };

    QuadTree tree = gQuadTrees[treeIdx];

    QuadTreeNode rootNode = gQuadTreeHeap[tree.RootNodeIdx];
    uint newRootIdx = AllocateNode(gLinearAllocator);
    gQuadTreeHeapNext[newRootIdx] = rootNode;

    float totalFlux1Percent = rootNode.Flux / 100.0f;

    gQuadTrees[treeIdx].RootNodeIdx = newRootIdx;

    Stack<HeapIdxPair> stack = CreateStack<HeapIdxPair>();
    stack.Push({ tree.RootNodeIdx, newRootIdx });

    while (!stack.IsEmpty())
    {
        HeapIdxPair pair = stack.Pop();
        QuadTreeNode node = gQuadTreeHeapNext[pair.NewIdx];

        if (node.IsLeafNode)
        {
            bool splitLeaf = node.Flux >= totalFlux1Percent;
            if (splitLeaf)
            {
                QuadTreeNode newNode;
                newNode.IsLeafNode = true;
                newNode.Width = node.Width * 0.25f;
                newNode.Flux = node.Flux * 0.25f;

                float halfWidth = node.Width * 0.5f;

                gQuadTreeHeapNext[pair.NewIdx].IsLeafNode = false;

                [unroll]
                for (uint i = 0; i < 4; i++)
                {
                    newNode.MinBounds = node.MinBounds + halfWidth * OFFSETS[i];

                    uint newIdx = AllocateNode(gLinearAllocator);
                    gQuadTreeHeapNext[newIdx] = newNode;

                    gQuadTreeHeapNext[pair.NewIdx].ChildIdx[i] = newIdx;
                    gQuadTreeHeapNext[pair.NewIdx].ChildFlux[i] = newNode.Flux;

                    stack.Push({ UINT_MAX, newIdx });
                }
            }
            continue;
        }

        if (pair.OldIdx == UINT_MAX)
            continue;

        QuadTreeNode oldNode = gQuadTreeHeap[pair.OldIdx];

        bool pruneChildren = oldNode.Flux < totalFlux1Percent;
        if (pruneChildren)
            continue;

        [unroll]
        for (uint i = 0; i < 4; i++)
        {
            uint oldChildIdx = oldNode.ChildIdx[i];
            QuadTreeNode oldChild = gQuadTreeHeap[oldChildIdx];

            uint newChildIdx = AllocateNode(gLinearAllocator);
            gQuadTreeHeapNext[newChildIdx] = oldChild;

            gQuadTreeHeapNext[pair.NewIdx].ChildIdx[i] = newChildIdx;
            gQuadTreeHeapNext[pair.NewIdx].ChildFlux[i] = oldChild.Flux;

            stack.Push({ oldChildIdx, newChildIdx });
        }
    }
}

#endif
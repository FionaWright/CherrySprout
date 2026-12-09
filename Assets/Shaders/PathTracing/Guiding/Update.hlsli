#ifndef H_GUIDING_UPDATE_H
#define H_GUIDING_UPDATE_H

RWStructuredBuffer<QuadTreeUpdate> gQuadTreeUpdateList : register();
RWStructuredBuffer<SdTreeUpdate> gSdTreeUpdateList : register();

void WriteQuadUpdate(uint quadTreeIdx, float3 wi, float flux)
{
    QuadTreeUpdate update;
    update.QuadTreeIdx = quadTreeIdx;
    update.UV = SphereToCylinder(wi);
    update.FluxSample = flux;

    uint idx = AllocateUpdate(gLinearAllocator);
    gQuadTreeUpdateList[idx] = update;
}

void WriteUpdate(float3 hitPos, float3 wi, float flux)
{
    uint quadTreeIdx;
    SampleSdTree(hitPos, quadTreeIdx);

    if (quadTreeIdx != UINT_MAX)
    {
        uint _;
        InterlockedAdd(gSdTreeUpdateList[quadTreeIdx].NumVertices, 1, _);

        WriteQuadUpdate(quadTreeIdx, wi, flux);
    }
}

// TODO: Russian roulette messes this up
void WriteAllUpdates(float3 Lo, PathVertexList vList)
{
    for (uint i = 0; i < vList.NumVertices; i++)
    {
        PathVertexInfo vInfo = vList.Array[i];

        float flux = Luminance(Lo);
        Lo *= vInfo.PDF_BXDF / vInfo.IndirectContribution;

        WriteUpdate(vInfo.Position, vInfo.Wi, flux);
    }
}

void PerformUpdate(QuadTreeUpdate update)
{
    uint treeIdx = update.QuadTreeIdx;
    uint nodeIdx = gQuadTrees[treeIdx].RootNodeIdx;

    for (uint i = 0; i < QUAD_TREE_MAX_DEPTH; i++)
    {
        gQuadTreeHeap[nodeIdx].Flux += update.FluxSample;

        if (gQuadTreeHeap[nodeIdx].IsLeafNode)
            break;

        nodeIdx = GetChildIdxFromUV(gQuadTreeHeap[nodeIdx], update.UV);
    }
}

void PerformAllUpdates(uint treeIdx)
{
    uint start = gBucketOffsets[treeIdx];
    uint end = start + gBucketCounts[treeIdx];

    for (uint i = start; i < end; i++)
    {
        PerformUpdate(gQuadTreeUpdateListSorted[i]); // TODO: Assert tree idx matches update
    }

    RebuildTree(treeIdx);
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
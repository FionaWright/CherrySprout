#ifndef H_GUIDING_UPDATE_H
#define H_GUIDING_UPDATE_H

RWStructuredBuffer<QuadTreeUpdate> gQuadTreeUpdateList : register();
RWStructuredBuffer<SdTreeUpdate> gSdTreeUpdateList : register();

RWByteAddressBuffer gGuidingHeap : register();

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

void ClearQuadTree(uint quadTreeIdx)
{
    gQuadTrees[quadTreeIdx][0].IsLeafNode = true;
    gQuadTrees[quadTreeIdx][0].Flux = 0.0f;
    gQuadTrees[quadTreeIdx][0].SampleCount = 0;
    gQuadTrees[quadTreeIdx][0].MinBounds = float2(0,0);
    gQuadTrees[quadTreeIdx][0].Width = 1.0f;
}

void PerformUpdate(QuadTreeUpdate update, inout uint quadTreeNodeCount)
{
    RWStructuredBuffer<QuadTreeNode> quadTree = gQuadTrees[update.QuadTreeIdx_Or_UpdateIdx];

    float totalFlux1Percent = quadTree[0].Flux / 100.0f;

    uint nodeIdx = 0;

    for (uint i = 0; i < QUAD_TREE_MAX_DEPTH; i++)
    {
        quadTree[nodeIdx].Flux += update.FluxSample;
        quadTree[nodeIdx].SampleCount++;

        if (quadTree[nodeIdx].IsLeafNode)
        {
            bool splitLeaf = quadTree[nodeIdx].Flux >= totalFlux1Percent;
            if (splitLeaf)
            {
                QuadTreeNode newNode;
                newNode.IsLeafNode = true;
                newNode.Width = quadTree[nodeIdx].Width * 0.25f;
                newNode.Flux = quadTree[nodeIdx].Flux * 0.25f;
                newNode.SampleCount = 0; // TODO

                float halfWidth = quadTree[nodeIdx].Width * 0.5f;

                quadTree[nodeIdx].ChildIdx[QUAD_TREE_CHILD_NW] = quadTreeNodeCount;
                quadTree[nodeIdx].ChildFlux[QUAD_TREE_CHILD_NW] = newNode.Flux;
                newNode.MinBounds = quadTree[nodeIdx].MinBounds + float2(halfWidth, halfWidth);
                quadTree[quadTreeNodeCount] = newNode;
                quadTreeNodeCount++;

                quadTree[nodeIdx].ChildIdx[QUAD_TREE_CHILD_SW] = quadTreeNodeCount;
                quadTree[nodeIdx].ChildFlux[QUAD_TREE_CHILD_SW] = newNode.Flux;
                newNode.MinBounds = quadTree[nodeIdx].MinBounds + float2(halfWidth, 0);
                quadTree[quadTreeNodeCount] = newNode;
                quadTreeNodeCount++;

                quadTree[nodeIdx].ChildIdx[QUAD_TREE_CHILD_SE] = quadTreeNodeCount;
                quadTree[nodeIdx].ChildFlux[QUAD_TREE_CHILD_SE] = newNode.Flux;
                newNode.MinBounds = quadTree[nodeIdx].MinBounds + float2(0, 0);
                quadTree[quadTreeNodeCount] = newNode;
                quadTreeNodeCount++;

                quadTree[nodeIdx].ChildIdx[QUAD_TREE_CHILD_NE] = quadTreeNodeCount;
                quadTree[nodeIdx].ChildFlux[QUAD_TREE_CHILD_NE] = newNode.Flux;
                newNode.MinBounds = quadTree[nodeIdx].MinBounds + float2(0, halfWidth);
                quadTree[quadTreeNodeCount] = newNode;
                quadTreeNodeCount++;

                quadTree[nodeIdx].IsLeafNode = false;
            }

            break;
        }

        nodeIdx = GetChildIdxFromUV(quadTree[nodeIdx], update.UV);
    }
}

void PerformAllUpdates(uint updateBaseIdx)
{
    // TODO: Get Updates

    ClearQuadTree(update.QuadTreeIdx_Or_UpdateIdx);

    uint quadTreeNodeCount = 1;
    // TODO: Perform all updates
}

#endif
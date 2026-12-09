#ifndef H_GUIDING_TREE_H
#define H_GUIDING_TREE_H

#include "PathTracing/Guiding/Structs.h"
#include "Utils/Random.h"

void SampleQuadTree(
    RWStructuredBuffer<QuadTreeNode> quadHeap,
    inout RngInfo rngInfo, 
    QuadTreeNode node, 
    out float3 wi)
{
    if (node.IsLeafNode)
    {
        float2 r = float2(Rand01(rngInfo), Rand01(rngInfo));
        float2 uv = node.MinBounds + r * node.Width;
        wi = CylinderToSphere(uv.x, uv.y);
        return;
    }

    float totalFlux = 0.0f;
    float cdf = 0.0f;

    float randSelect = Rand01(rngInfo);

    [unroll]
    for (uint i = 0; i < 4; i++)
        totalFlux += node.ChildFlux[i];

    [unroll]
    for (uint i = 0; i < 4; i++)
    {
        cdf += node.ChildFlux[i] / totalFlux;
        if (randSelect <= cdf)
        {
            QuadTreeNode child = quadHeap[node.ChildIdx[i]];
            SampleQuadTree(quadHeap, rngInfo, child, wi);
            return;
        }
    }
}

uint GetChildIdxFromUV(QuadTreeNode node, float2 uv)
{
    //DBG_ASSERT_GEQ(uv.x, node.MinBounds.x, TODO);
    //DBG_ASSERT_GEQ(uv.y, node.MinBounds.y, TODO);
    //DBG_ASSERT_LEQ(uv.x, node.MinBounds.x + node.Width, TODO);
    //DBG_ASSERT_LEQ(uv.y, node.MinBounds.y + node.Width, TODO);

    bool leftX = uv.x < node.MinBounds.x + node.Width * 0.5f;
    bool bottomY = uv.y < node.MinBounds.y + node.Width * 0.5f;

    if (!leftX && !bottomY)
        return node.ChildIdx[QUAD_TREE_CHILD_NW];
    if (!leftX && bottomY)
        return node.ChildIdx[QUAD_TREE_CHILD_SW];
    if (leftX && bottomY)
        return node.ChildIdx[QUAD_TREE_CHILD_SE];
    if (leftX && !bottomY)
        return node.ChildIdx[QUAD_TREE_CHILD_NE];
    return UINT_MAX;
}

float EvaluateQuadTree(RWStructuredBuffer<QuadTreeNode> quadHeap, QuadTreeNode node, float3 wi)
{
    if (node.IsLeafNode)
        return 1.0f / (4.0f * PI);

    float2 uv = SphereToCylinder(wi);
    uint childIdx = GetChildIdxFromUV(node, uv);
    QuadTreeNode child = quadHeap[childIdx];

    float beta = 4.0f * child.Flux / node.Flux;
    return beta * EvaluateQuadTree(quadHeap, child, wi);
}

void SampleSpatialTree(StructuredBuffer<SdTreeNode> sdTree, float3 hitPos, out uint quadTreeIdx)
{
    SdTreeNode node = sdTree[0];

    for (uint i = 0; i < SD_TREE_MAX_DEPTH; i++)
    {
        if (node.QuadTreeIdx != UINT_MAX)
        {
            quadTreeIdx = node.QuadTreeIdx;
            return;
        }

        uint channel = i % 3;

        float mid = node.MinBounds[channel] + node.Width * 0.5f;
        uint childIdx = hitPos[channel] < mid ? node.ChildIdx[0] : node.ChildIdx[1];
        node = sdTree[childIdx];
    }

    quadTreeIdx = UINT_MAX;
}

void SampleFullTree(
    StructuredBuffer<SdTreeNode> sdTree,
    RWStructuredBuffer<QuadTreeNode> quadHeap,
    RWStructuredBuffer<QuadTree> quadTrees,
    inout RngInfo rngInfo,
    float3 hitPos,
    out float3 wi)
{
    uint quadTreeIdx;
    SampleSpatialTree(sdTree, hitPos, quadTreeIdx);

    if (quadTreeIdx != UINT_MAX)
    {
        QuadTree quadTree = quadTrees[quadTreeIdx];
        QuadTreeNode rootNode = quadHeap[quadTree.RootNodeIdx];
        return SampleQuadTree(quadHeap, rngInfo, rootNode, wi);
    }

    wi = NAN;
}

#endif
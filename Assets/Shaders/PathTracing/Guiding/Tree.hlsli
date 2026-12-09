#ifndef H_GUIDING_TREE_H
#define H_GUIDING_TREE_H

#include "PathTracing/Guiding/Structs.h"

#include "PathTracing/FeatFlags/FeatFlags.hlsli"

#if FEAT_ADV_D(PathGuiding)

#include "Utils/Random.h"
#include "PathTracing/Guiding/Allocate.hlsli"

void SampleQuadTree(
    StructuredBuffer<QuadTreeNode> quadHeap,
    inout RngInfo rngInfo,
    float2 leafRng,
    QuadTreeNode node,
    float pdfBeta,
    out float3 wi,
    out float pdf)
{
    wi = NAN;
    pdf = NAN;

    if (IsExceptionThrown(gLinearAllocator))
        return;

    for (int k = 0; k < QUAD_TREE_MAX_SEARCH_DEPTH; k++)
    {
        if (node.IsLeafNode)
        {
            float2 uv = node.MinBounds + leafRng * node.Width;
            wi = CylinderToSphere(uv.x, uv.y);
            pdf = pdfBeta * (1.0f / (4.0f * PI));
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
            if (i == 3 || randSelect <= cdf)
            {
                QuadTreeNode child = quadHeap[node.ChildIdx[i]];
                pdfBeta *= 4.0f * child.Flux / node.Flux;
                node = child;
                break;
            }
        }
    }
}

uint GetChildIdxFromUV(QuadTreeNode node, float2 uv)
{
    if (IsExceptionThrown(gLinearAllocator))
        return UINT_MAX;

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

float EvaluateQuadTree(StructuredBuffer<QuadTreeNode> quadHeap, QuadTreeNode node, float3 wi)
{
    if (IsExceptionThrown(gLinearAllocator))
        return NAN;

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
    quadTreeIdx = UINT_MAX;

    if (IsExceptionThrown(gLinearAllocator))
        return;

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
}

void SampleFullTree(
    StructuredBuffer<SdTreeNode> sdTree,
    StructuredBuffer<QuadTreeNode> quadHeap,
    StructuredBuffer<QuadTree> quadTrees,
    inout RngInfo rngInfo,
    float2 leafRng,
    float3 hitPos,

    out float3 wi,
    out float pdf)
{
    wi = NAN;
    pdf = NAN;

    if (IsExceptionThrown(gLinearAllocator))
        return;

    uint quadTreeIdx;
    SampleSpatialTree(sdTree, hitPos, quadTreeIdx);

    if (quadTreeIdx != UINT_MAX)
    {
        float pdfBeta = 1.0f;

        QuadTree quadTree = quadTrees[quadTreeIdx];
        QuadTreeNode rootNode = quadHeap[quadTree.RootNodeIdx];

        SampleQuadTree(quadHeap, rngInfo, leafRng, rootNode, pdfBeta, wi, pdf);
        return;
    }
}

#else

void SampleQuadTree(
    RWStructuredBuffer<QuadTreeNode> quadHeap,
    inout RngInfo rngInfo,
    float2 leafRng,
    QuadTreeNode node,
    out float3 wi,
    out float pdf) { wi = NAN; pdf = NAN; }
uint GetChildIdxFromUV(QuadTreeNode node, float2 uv) { return UINT_MAX; }
float EvaluateQuadTree(RWStructuredBuffer<QuadTreeNode> quadHeap, QuadTreeNode node, float3 wi) { return NAN; }
void SampleSpatialTree(StructuredBuffer<SdTreeNode> sdTree, float3 hitPos, out uint quadTreeIdx) { quadTreeIdx = UINT_MAX; }
void SampleFullTree(
    StructuredBuffer<SdTreeNode> sdTree,
    RWStructuredBuffer<QuadTreeNode> quadHeap,
    RWStructuredBuffer<QuadTree> quadTrees,
    inout RngInfo rngInfo,
    float2 leafRng,
    float3 hitPos,
    out float3 wi,
    out float pdf) { wi = NAN; pdf = NAN; }

#endif

#endif
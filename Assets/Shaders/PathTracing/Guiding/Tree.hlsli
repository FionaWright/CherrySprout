#ifndef H_GUIDING_TREE_H
#define H_GUIDING_TREE_H

#include "PathTracing/Guiding/Structs.h"

#include "PathTracing/FeatFlags/FeatFlags.hlsli"

#if FEAT_ADV_D(PathGuiding)

#include "Utils/Random.h"
#include "PathTracing/Guiding/Allocate.hlsli"
#include "PathTracing/Debug/Internal/OutputColorMacros.hlsli"
#include "Utils/HlslUtils.hlsli"
#include "Utils/Debug/NaNTests.hlsli"

void SampleQuadTree(
    StructuredBuffer<QuadTreeNode> quadHeap,
    inout RngInfo rngInfo,
    float2 leafRng,
    QuadTreeNode node,
    float pdfBeta,
    out float3 wi,
    out float flux,
    out float pdf)
{
    wi = NAN;
    flux = NAN;
    pdf = NAN;

    if (IsExceptionThrown(gLinearAllocator))
        return;

    for (int k = 0; k < QUAD_TREE_MAX_SEARCH_DEPTH; k++)
    {
        if (node.IsLeafNode)
        {
            float2 uv = node.MinBounds + leafRng * node.Width;
            float2 cylinder = SquareToCylinder(uv);
            wi = CylinderToSphere(cylinder.x, cylinder.y);
            flux = node.Flux;
            pdf = pdfBeta * (1.0f / (4.0f * PI));

			DBG_OUTPUT2(uv, 									GUIDING_DirUV);
			DBG_OUTPUT2(node.MinBounds, 						GUIDING_DirMinBounds);
			DBG_OUTPUT1(node.Width, 							GUIDING_DirWidth);
			DBG_OUTPUT1(k / float(QUAD_TREE_MAX_SEARCH_DEPTH), 	GUIDING_DirDepth);
			DBG_OUTPUT3(wi, 	                                GUIDING_DirWi);
			DBG_OUTPUT1(node.Flux,  							GUIDING_DirLeafFlux);
			DBG_OUTPUT1(pdf, 	                                GUIDING_PDF);
            return;
        }

        float childFlux[4];
        float totalChildFlux = 0.0f;

        [unroll]
        for (uint i = 0; i < 4; i++)
        {
            childFlux[i] = quadHeap[node.ChildIdx[i]].Flux;
            totalChildFlux += childFlux[i];
        }

        if (QUAD_TREE_CHILD_FLUX_CHECK_ENABLED)
        {
            float error = abs(node.Flux - totalChildFlux);
            float tolerance = max(1e-6f, abs(node.Flux) * QUAD_TREE_CHILD_FLUX_CHECK_THRESHOLD);

            if (error > tolerance)
            {
                ThrowException(gLinearAllocator, AllocatorErrorCodes::eINACCURATE_CHILD_FLUX);
                return;
            }
        }

        float cdf = 0.0f;

        float randSelect = Rand01(rngInfo);

        [unroll]
        for (uint i = 0; i < 4; i++)
        {
            cdf += childFlux[i] / totalChildFlux;
            if (i == 3 || randSelect <= cdf)
            {
                QuadTreeNode child = quadHeap[node.ChildIdx[i]];
                pdfBeta *= 4.0f * child.Flux / node.Flux;
                node = child;
                break;
            }
        }
    }

	{
		ThrowException(gLinearAllocator, AllocatorErrorCodes::eQUAD_TREE_SEARCH_LIMIT_REACHED);
		return;
	}
}

uint GetChildIdxFromUV(QuadTreeNode node, float2 uv)
{
    if (node.Flux == 0.0f) // TODO: Select child uniformly
        return UINT_MAX;

    // Note: Disabled for performance
	//if (any(uv < node.MinBounds - EPSILON) || any(uv > node.MinBounds + node.Width + EPSILON))
	//{
	//	ThrowException(gLinearAllocator, AllocatorErrorCodes::eINVALID_SEARCH_UV);
	//	return UINT_MAX;
	//}

    bool leftX = uv.x < node.MinBounds.x + node.Width * 0.5f;
    bool bottomY = uv.y < node.MinBounds.y + node.Width * 0.5f;

    if (leftX && !bottomY)
        return node.ChildIdx[QUAD_TREE_CHILD_NW];

    if (leftX && bottomY)
        return node.ChildIdx[QUAD_TREE_CHILD_SW];

    if (!leftX && bottomY)
        return node.ChildIdx[QUAD_TREE_CHILD_SE];

    if (!leftX && !bottomY)
        return node.ChildIdx[QUAD_TREE_CHILD_NE];

    return UINT_MAX;
}

void EvaluateQuadTreeNode(StructuredBuffer<QuadTreeNode> quadHeap, QuadTreeNode node, float3 wi, out QuadTreeNode leafNode, out float pdf, out uint depth)
{
    leafNode = INIT0(QuadTreeNode);
    pdf = NAN;
    depth = 0;

    if (IsExceptionThrown(gLinearAllocator))
        return;

    float2 cylinder = SphereToCylinder(wi);
    float2 uv = CylinderToSquare(cylinder.x, cylinder.y);

	float beta = 1.0f;

	for (int k = 0; k < QUAD_TREE_MAX_SEARCH_DEPTH; k++)
	{
		if (node.IsLeafNode)
        {
            leafNode = node;
            pdf = beta * (1.0f / (4.0f * PI));
            depth = k;
            return;
        }

        if (node.Flux == 0.0f) // TODO
            return;

        float childFlux[4];
        float totalChildFlux = 0.0f;

        [unroll]
        for (uint i = 0; i < 4; i++)
        {
            childFlux[i] = quadHeap[node.ChildIdx[i]].Flux;
            totalChildFlux += childFlux[i];
        }

        if (QUAD_TREE_CHILD_FLUX_CHECK_ENABLED)
        {
            float error = abs(node.Flux - totalChildFlux);
            float tolerance = max(1e-6f, abs(node.Flux) * QUAD_TREE_CHILD_FLUX_CHECK_THRESHOLD);

            if (error > tolerance)
            {
                ThrowException(gLinearAllocator, AllocatorErrorCodes::eINACCURATE_CHILD_FLUX);
                return;
            }
        }

        uint childIdx = GetChildIdxFromUV(node, uv);

		if (childIdx == UINT_MAX)
			return;

        QuadTreeNode child = quadHeap[childIdx];

        beta *= 4.0f * child.Flux / node.Flux;
        node = child;
	}

	{
		ThrowException(gLinearAllocator, AllocatorErrorCodes::eQUAD_TREE_SEARCH_LIMIT_REACHED);
		return;
	}
}

void EvaluateQuadTree(StructuredBuffer<QuadTreeNode> quadHeap, QuadTreeNode rootNode, float3 wi, out float flux, out float pdf, out uint depth)
{
    flux = NAN;
    pdf = NAN;
    depth = 0;

    if (IsExceptionThrown(gLinearAllocator))
        return;

    QuadTreeNode leafNode;
    EvaluateQuadTreeNode(quadHeap, rootNode, wi, leafNode, pdf, depth);

    if (!leafNode.IsLeafNode || IsNaN(pdf))
    {
		ThrowException(gLinearAllocator, AllocatorErrorCodes::eINVALID_QUAD_TREE_LEAF);
		return;
	}

	flux = leafNode.Flux;
}

void EvaluateSpatialTree(StructuredBuffer<SdTreeNode> sdTree, float3 hitPos, bool throwOobException, out uint quadTreeIdx)
{
    quadTreeIdx = UINT_MAX;

    if (IsExceptionThrown(gLinearAllocator))
        return;

    SdTreeNode node = sdTree[0];

	if (throwOobException && (any(hitPos < node.MinBounds) || any(hitPos > node.MaxBounds)))
	{
		ThrowException(gLinearAllocator, AllocatorErrorCodes::eHIT_POS_OOB);
		return;
	}

    for (uint i = 0; i < SD_TREE_MAX_DEPTH; i++)
    {
        if (node.QuadTreeIdx != UINT_MAX)
        {
            quadTreeIdx = node.QuadTreeIdx;

			DBG_OUTPUT3(node.MinBounds, GUIDING_SpatialMinBounds);
			DBG_OUTPUT3(node.MaxBounds, GUIDING_SpatialMaxBounds);
			DBG_OUTPUT1(i / (float)SD_TREE_MAX_DEPTH, GUIDING_SpatialDepth);
            return;
        }

        uint channel = i % 3;
        float3 range = node.MaxBounds - node.MinBounds;
        float3 mid = node.MinBounds + InputChannel(channel) * range * 0.5f;

        uint childIdx = hitPos[channel] < mid[channel] ? node.ChildIdx[0] : node.ChildIdx[1];
        node = sdTree[childIdx];
    }

	{
		ThrowException(gLinearAllocator, AllocatorErrorCodes::eNO_QUAD_TREE_FOUND);
		return;
	}
}

void EvaluateSpatialTreeStochasticFiltered(
    inout RngInfo rngInfo,
    StructuredBuffer<SdTreeNode> sdTree,
    float3 hitPos,
    bool throwOobException,
    out uint quadTreeIdx)
{
    quadTreeIdx = UINT_MAX;

    if (IsExceptionThrown(gLinearAllocator))
        return;

    SdTreeNode node = sdTree[0];

    float3 sceneMinBounds = node.MinBounds;
    float3 sceneMaxBounds = node.MaxBounds;

	if (throwOobException && (any(hitPos < node.MinBounds) || any(hitPos > node.MaxBounds)))
	{
		ThrowException(gLinearAllocator, AllocatorErrorCodes::eHIT_POS_OOB);
		return;
	}

    for (uint i = 0; i < SD_TREE_MAX_DEPTH; i++)
    {
        if (node.QuadTreeIdx != UINT_MAX)
        {
			DBG_OUTPUT3(node.MinBounds, GUIDING_SpatialMinBounds);
			DBG_OUTPUT3(node.MaxBounds, GUIDING_SpatialMaxBounds);
			DBG_OUTPUT1(i / (float)SD_TREE_MAX_DEPTH, GUIDING_SpatialDepth);
            break;
        }

        uint channel = i % 3;
        float3 range = node.MaxBounds - node.MinBounds;
        float3 mid = node.MinBounds + InputChannel(channel) * range * 0.5f;

        uint childIdx = hitPos[channel] < mid[channel] ? node.ChildIdx[0] : node.ChildIdx[1];
        node = sdTree[childIdx];
    }

    if (node.QuadTreeIdx == UINT_MAX)
	{
		ThrowException(gLinearAllocator, AllocatorErrorCodes::eNO_QUAD_TREE_FOUND);
		return;
	}

    float3 width = node.MaxBounds - node.MinBounds;

    float3 minFootPrint = hitPos - width * 0.5f;
    float3 maxFootPrint = hitPos + width * 0.5f;
    float3 rUnif = float3(Rand01(rngInfo), Rand01(rngInfo), Rand01(rngInfo));
    float3 jittered = lerp(minFootPrint, maxFootPrint, rUnif);

    // Clamp to scene bounds?
    jittered = max(sceneMinBounds, min(sceneMaxBounds, jittered));

    if (any(jittered < node.MinBounds) || any(jittered > node.MaxBounds))
    {
        EvaluateSpatialTree(sdTree, jittered, throwOobException, quadTreeIdx);
        return;
    }

    quadTreeIdx = node.QuadTreeIdx;
}

bool SampleFullTree(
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
        return false;

    uint quadTreeIdx;
    EvaluateSpatialTree(sdTree, hitPos, true, quadTreeIdx);

	DBG_OUTPUT1(quadTreeIdx, GUIDING_QuadTreeIdx);

    if (quadTreeIdx < gLinearAllocator[0].CurrentTreeIdx)
    {
        float pdfBeta = 1.0f;

        QuadTree quadTree = quadTrees[quadTreeIdx];
        QuadTreeNode rootNode = quadHeap[quadTree.RootNodeIdx];

        float flux;
        SampleQuadTree(quadHeap, rngInfo, leafRng, rootNode, pdfBeta, wi, flux, pdf);

        DBG_OUTPUT1(rootNode.Flux,        GUIDING_DirRootFlux);
        DBG_OUTPUT1(flux / rootNode.Flux, GUIDING_DirRelFlux);

        return flux > 0.0f;
    }

	{
		ThrowException(gLinearAllocator, AllocatorErrorCodes::eNO_QUAD_TREE_FOUND);
		return false;
	}
}

float EvaluateFullTree(
    StructuredBuffer<SdTreeNode> sdTree,
    StructuredBuffer<QuadTreeNode> quadHeap,
    StructuredBuffer<QuadTree> quadTrees,
    float3 hitPos,
	float3 wi)
{
    if (IsExceptionThrown(gLinearAllocator))
        return NAN;

    uint quadTreeIdx;
    EvaluateSpatialTree(sdTree, hitPos, true, quadTreeIdx);

	DBG_OUTPUT1(quadTreeIdx, GUIDING_QuadTreeIdx);

    if (quadTreeIdx != UINT_MAX)
    {
        QuadTree quadTree = quadTrees[quadTreeIdx];
        QuadTreeNode rootNode = quadHeap[quadTree.RootNodeIdx];

        float flux;
        float pdf;
        uint depth;
        EvaluateQuadTree(quadHeap, rootNode, wi, flux, pdf, depth);

        return pdf;
    }

	{
		ThrowException(gLinearAllocator, AllocatorErrorCodes::eNO_QUAD_TREE_FOUND);
		return NAN;
	}
}

#else

void SampleQuadTree(StructuredBuffer<QuadTreeNode> quadHeap, inout RngInfo rngInfo, float2 leafRng, QuadTreeNode node, float pdfBeta, out float3 wi, out float flux, out float pdf) { wi = NAN; flux = NAN; pdf = NAN; }
uint GetChildIdxFromUV(QuadTreeNode node, float2 uv) { return UINT_MAX; }
void EvaluateQuadTree(StructuredBuffer<QuadTreeNode> quadHeap, QuadTreeNode node, float3 wi, out float flux, out float pdf, out uint depth) { flux = NAN; pdf = NAN; depth = UINT_MAX; }
void EvaluateSpatialTree(StructuredBuffer<SdTreeNode> sdTree, float3 hitPos, bool throwOobException, out uint quadTreeIdx) { quadTreeIdx = UINT_MAX; }
void EvaluateSpatialTreeStochasticFiltered(inout RngInfo rngInfo, StructuredBuffer<SdTreeNode> sdTree, float3 hitPos, bool throwOobException, out uint quadTreeIdx) { quadTreeIdx = UINT_MAX; }
bool SampleFullTree(StructuredBuffer<SdTreeNode> sdTree, StructuredBuffer<QuadTreeNode> quadHeap, StructuredBuffer<QuadTree> quadTrees, inout RngInfo rngInfo, float2 leafRng, float3 hitPos, out float3 wi, out float pdf) { wi = NAN; pdf = NAN; return false; }
float EvaluateFullTree(StructuredBuffer<SdTreeNode> sdTree, StructuredBuffer<QuadTreeNode> quadHeap, StructuredBuffer<QuadTree> quadTrees, float3 hitPos, float3 wi) { return NAN; }

#endif

#endif
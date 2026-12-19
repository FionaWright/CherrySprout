#ifndef H_GUIDING_WRITE_UPDATE_H
#define H_GUIDING_WRITE_UPDATE_H

#include "PathTracing/Guiding/Structs.h"
#include "PathTracing/Shift/Structs.h"

#include "PathTracing/FeatFlags/FeatFlags.hlsli"

#if FEAT_ADV_D(PathGuiding)

#include "PathTracing/Debug/Internal/OutputColorMacros.hlsli"
#include "PathTracing/Guiding/Allocate.hlsli"
#include "PathTracing/Guiding/Tree.hlsli"
#include "Utils/HlslUtils.hlsli"
#include "Utils/Debug/NaNTests.hlsli"
#include "PathTracing/NEE/SampleLight.hlsli"

#define MAX_STACK_SIZE 512
#include "Utils/Stack.hlsli"

void WriteQuadUpdate(
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    RWStructuredBuffer<SdTreeUpdate> sdUpdateList,
    uint quadTreeIdx,
    float3 wi,
    float flux)
{
    if (IsExceptionThrown(gLinearAllocator))
        return;

    float2 cylinder = SphereToCylinder(wi);

    QuadTreeUpdate update = INIT0(QuadTreeUpdate);
    update.QuadTreeIdx = quadTreeIdx;
    update.UV_or_MinFootprint = CylinderToSquare(cylinder.x, cylinder.y);
    update.Irradiance = flux;

	uint idx = AllocateUpdate(gLinearAllocator);
    quadUpdateList[idx] = update;

    uint _;
    InterlockedAdd(sdUpdateList[quadTreeIdx].NumQuadTreeUpdates, 1, _);
}

void WriteQuadUpdateFiltered(
    StructuredBuffer<QuadTree> quadTrees,
    StructuredBuffer<QuadTreeNode> quadHeap,
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    RWStructuredBuffer<SdTreeUpdate> sdUpdateList,
    uint quadTreeIdx,
    float3 wi,
    float flux)
{
    if (IsExceptionThrown(gLinearAllocator))
        return;

    float2 cylinder = SphereToCylinder(wi);
    float2 uv = CylinderToSquare(cylinder.x, cylinder.y);

    QuadTree quadTree = quadTrees[quadTreeIdx];
    QuadTreeNode rootNode = quadHeap[quadTree.RootNodeIdx];

    QuadTreeNode leafNode;
    float pdf;
    uint depth;
    EvaluateQuadTreeNode(quadHeap, rootNode, wi, leafNode, pdf, depth);

    // Note: No clipping (Why?)
    float2 minFootprint = uv - leafNode.Width * 0.5f;
    float2 maxFootprint = uv + leafNode.Width * 0.5f;

    float2 footprintSize = maxFootprint - minFootprint;
    float footPrintArea = footprintSize.x * footprintSize.x;
    if (footPrintArea < 1e-8f)
        return;

    bool nonSquareFootprint = abs(footprintSize.x - footprintSize.y) > 1e-3f;
    if (nonSquareFootprint)
    {
        ThrowException(gLinearAllocator, AllocatorErrorCodes::eINVALID_FOOTPRINT);
        return;
    }

    QuadTreeUpdate update = INIT0(QuadTreeUpdate);
    update.QuadTreeIdx = quadTreeIdx;
    update.UV_or_MinFootprint = minFootprint;
    update.FootprintWidth = footprintSize.x;
    update.Irradiance = flux / footPrintArea;

    uint idx = AllocateUpdate(gLinearAllocator);
    quadUpdateList[idx] = update;

    uint _;
    InterlockedAdd(sdUpdateList[quadTreeIdx].NumQuadTreeUpdates, 1, _);
}

void WriteUpdate(
    inout RngInfo rngInfo,
    StructuredBuffer<SdTreeNode> sdTree,
    StructuredBuffer<QuadTree> quadTrees,
    StructuredBuffer<QuadTreeNode> quadHeap,
    RWStructuredBuffer<SdTreeUpdate> sdUpdateList,
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    float3 hitPos,
    float3 wi,
    float flux[MAX_RAY_DEPTH],
    uint numFlux)
{
    if (IsExceptionThrown(gLinearAllocator))
        return;

    uint quadTreeIdx;
    if (FEAT_ADV(GuidingSpatialStochasticFilter))
        EvaluateSpatialTreeStochasticFiltered(rngInfo, sdTree, hitPos, true, quadTreeIdx);
    else
        EvaluateSpatialTree(sdTree, hitPos, true, quadTreeIdx);

    if (quadTreeIdx != UINT_MAX)
    {
		uint _;
        InterlockedAdd(sdUpdateList[quadTreeIdx].NumVerticesOverIteration, 1, _);
        InterlockedAdd(sdUpdateList[quadTreeIdx].NumVerticesOverSample, 1, _);

        for (uint i = 0; i < numFlux; i++)
        {
            if (flux[i] <= 0.0f)
                continue;

            if (FEAT_ADV(GuidingDirFilter))
                WriteQuadUpdateFiltered(quadTrees, quadHeap, quadUpdateList, sdUpdateList, quadTreeIdx, wi, flux[i]);
            else
                WriteQuadUpdate(quadUpdateList, sdUpdateList, quadTreeIdx, wi, flux[i]);
        }
        return;
    }

	{
		ThrowException(gLinearAllocator, AllocatorErrorCodes::eNO_QUAD_TREE_FOUND);
		return;
	}
}

// TODO: Russian roulette messes this up
void WriteAllUpdates(
    inout RngInfo rngInfo,
    StructuredBuffer<SdTreeNode> sdTree,
    StructuredBuffer<QuadTree> quadTrees,
    StructuredBuffer<QuadTreeNode> quadHeap,
    RWStructuredBuffer<SdTreeUpdate> sdUpdateList,
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    PathVertexList vList)
{
    if (IsExceptionThrown(gLinearAllocator))
        return;

    if (vList.NumVertices >= MAX_RAY_DEPTH)
    {
        ThrowException(gLinearAllocator, AllocatorErrorCodes::eTOO_MANY_VERTICES);
        return;
    }

    float3 pathRadiances[MAX_RAY_DEPTH];
    uint numRadiances = 0;

    {
        PathVertexInfo terminalVInfo = vList.Array[vList.NumVertices - 1];

        float3 radiance = terminalVInfo.DirectContribution;
        if (FEAT_CORE(NEE))
        {
            radiance *= terminalVInfo.MIS_NEE;

            if (terminalVInfo.Type == VertexType::eStandard || CoversLobe(terminalVInfo.Lobe, LobeTag::eNEE))
            {
                radiance *= terminalVInfo.ShadowFactor;
                radiance /= terminalVInfo.PDF_NEE;
            }
        }

        if (any(radiance > 0.0f))
        {
            pathRadiances[numRadiances] = radiance;
            numRadiances++;

            DBG_OUTPUT3(radiance, GUIDING_WriteBaseRadiance);
        }
    }

    for (int i = vList.NumVertices - 2; i >= 0; i--)
    {
        DBG_SET_CURRENT_RAY_DEPTH(i);
        DBG_PATH_DUMP_MARK_EXPLORED();

        PathVertexInfo vInfo = vList.Array[i];

        DBG_ASSERT_NEQ((uint)vInfo.Type, (uint)VertexType::eUninitialized, INVALID_VERTEX_TYPE);

        float flux[MAX_RAY_DEPTH];

        for (uint j = 0; j < numRadiances; j++)
        {
            pathRadiances[j] /= max(1e-6f, vInfo.PDF_BXDF);

            flux[j] = Luminance(pathRadiances[j]);

            pathRadiances[j] *= vInfo.IndirectContribution; // TODO: Before or after?
        }

        if (!MaterialIsDirac(vInfo.Roughness))
            WriteUpdate(rngInfo, sdTree, quadTrees, quadHeap, sdUpdateList, quadUpdateList, vInfo.Position, vInfo.Wi, flux, numRadiances);

        if (FEAT_CORE(NEE) && numRadiances < MAX_RAY_DEPTH)
        {
            float3 neeRadiance = vInfo.ShadowFactor * vInfo.DirectContribution;
            neeRadiance /= max(1e-6f, vInfo.PDF_NEE);
            neeRadiance *= vInfo.MIS_NEE;

            if (any(neeRadiance > 0.0f))
            {
                pathRadiances[numRadiances] = neeRadiance;
                numRadiances++;

                DBG_OUTPUT3(neeRadiance, GUIDING_WriteNewRadiance);
            }
        }

        if (numRadiances >= 1)
            DBG_OUTPUT1(flux[0],            GUIDING_WriteFlux0);
        if (numRadiances >= 2)
            DBG_OUTPUT1(flux[1],            GUIDING_WriteFlux1);
        DBG_OUTPUT3(vInfo.Wi,           GUIDING_WriteWi);
        DBG_OUTPUT1(vInfo.PDF_BXDF,     GUIDING_WritePdfBxdf);
        DBG_OUTPUT1(vInfo.PDF_NEE,      GUIDING_WritePdfNee);
        DBG_OUTPUT1(vInfo.MIS_NEE,      GUIDING_WriteMIS);
    }

    DBG_OUTPUT1(numRadiances,      GUIDING_WriteNumRad);
}

#else

void WriteQuadUpdate(
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    uint quadTreeIdx,
    float3 wi,
    float flux) { }
void WriteQuadUpdateFiltered(
    StructuredBuffer<QuadTree> quadTrees,
    StructuredBuffer<QuadTreeNode> quadHeap,
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    RWStructuredBuffer<SdTreeUpdate> sdUpdateList,
    uint quadTreeIdx,
    float3 wi,
    float flux) { }
void WriteUpdate(
    inout RngInfo rngInfo,
    StructuredBuffer<SdTreeNode> sdTree,
    StructuredBuffer<QuadTree> quadTrees,
    StructuredBuffer<QuadTreeNode> quadHeap,
    RWStructuredBuffer<SdTreeUpdate> sdUpdateList,
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    float3 hitPos,
    float3 wi,
    float flux[MAX_RAY_DEPTH],
    uint numFlux) { }
void WriteAllUpdates(
    inout RngInfo rngInfo,
    StructuredBuffer<SdTreeNode> sdTree,
    StructuredBuffer<QuadTree> quadTrees,
    StructuredBuffer<QuadTreeNode> quadHeap,
    RWStructuredBuffer<SdTreeUpdate> sdUpdateList,
    RWStructuredBuffer<QuadTreeUpdate> quadUpdateList,
    PathVertexList vList) { }

#endif

#endif
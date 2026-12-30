#ifndef H_GUIDING_KD_TREE_EVAL_H
#define H_GUIDING_KD_TREE_EVAL_H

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

bool Guiding_KD_Tree_Sample(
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

        float flux;
        GuidingDirectional_Sample(quadHeap, quadTree, rngInfo, leafRng, wi, flux, pdf);

        //DBG_OUTPUT1(rootNode.Flux,        GUIDING_DirRootFlux);
        //DBG_OUTPUT1(flux / rootNode.Flux, GUIDING_DirRelFlux);

        return flux > 0.0f;
    }

	{
		ThrowException(gLinearAllocator, AllocatorErrorCodes::eNO_QUAD_TREE_FOUND);
		return false;
	}
}

float Guiding_KD_Tree_Evaluate(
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

        float flux;
        float pdf;
        uint depth;
        GuidingDirectional_Evaluate(quadHeap, quadTree, wi, flux, pdf, depth);

        return pdf;
    }

	{
		ThrowException(gLinearAllocator, AllocatorErrorCodes::eNO_QUAD_TREE_FOUND);
		return NAN;
	}
}

#endif
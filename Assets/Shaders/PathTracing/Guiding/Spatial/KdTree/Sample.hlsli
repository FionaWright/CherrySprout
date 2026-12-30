#ifndef H_GUIDING_KD_TREE_EVAL_H
#define H_GUIDING_KD_TREE_EVAL_H

void evaluateSpatialTree(StructuredBuffer<SdTreeNode> sdTree, float3 hitPos, bool throwOobException, out uint dirDistIdx)
{
    dirDistIdx = UINT_MAX;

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
            dirDistIdx = node.QuadTreeIdx;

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

void evaluateSpatialTreeStochasticFiltered(
    inout RngInfo rngInfo,
    StructuredBuffer<SdTreeNode> sdTree,
    float3 hitPos,
    bool throwOobException,
    out uint dirDistIdx)
{
    dirDistIdx = UINT_MAX;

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
        evaluateSpatialTree(sdTree, jittered, throwOobException, dirDistIdx);
        return;
    }

    dirDistIdx = node.QuadTreeIdx;
}

void GuidingSpatial_KD_Tree_Sample(
    inout RngInfo rngInfo,
    StructuredBuffer<SdTreeNode> sdTree,
    float3 hitPos,
    bool throwOobException,
    out uint dirDistIdx)
{
    if (FEAT_ADV(GuidingSpatialStochasticFilter))
        evaluateSpatialTreeStochasticFiltered(rngInfo, sdTree, hitPos, throwOobException, dirDistIdx);
    else
        evaluateSpatialTree(sdTree, hitPos, throwOobException, dirDistIdx);
}

void GuidingSpatial_KD_Tree_Evaluate(
    StructuredBuffer<SdTreeNode> sdTree,
    float3 hitPos,
    bool throwOobException,
    out uint dirDistIdx)
{
    evaluateSpatialTree(sdTree, hitPos, throwOobException, dirDistIdx);
}

#endif
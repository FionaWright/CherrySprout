#ifndef H_GUIDING_QUAD_TREE_SAMPLE_H
#define H_GUIDING_QUAD_TREE_SAMPLE_H

void GuidingDirectional_QuadTree_Sample(
    StructuredBuffer<QuadTreeNode> quadTreeHeap,
    QuadTree quadTree,
    inout RngInfo rngInfo,
    float2 leafRng,
    out float3 wi,
    out float flux,
    out float pdf)
{
    wi = NAN;
    flux = NAN;
    pdf = NAN;

    if (IsExceptionThrown(gLinearAllocator))
        return;

    QuadTreeNode node = quadTreeHeap[quadTree.RootNodeIdx];

    float pdfBeta = 1.0f;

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
			DBG_OUTPUT1(k / float(100), 	                    GUIDING_DirDepth);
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
            childFlux[i] = quadTreeHeap[node.ChildIdx[i]].Flux;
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
                QuadTreeNode child = quadTreeHeap[node.ChildIdx[i]];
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

uint getChildIdxFromUV(QuadTreeNode node, float2 uv)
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

void EvaluateQuadTreeNode(StructuredBuffer<QuadTreeNode> quadTreeHeap, QuadTreeNode node, float3 wi, out QuadTreeNode leafNode, out float pdf, out uint depth)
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
            childFlux[i] = quadTreeHeap[node.ChildIdx[i]].Flux;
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

        uint childIdx = getChildIdxFromUV(node, uv);

		if (childIdx == UINT_MAX)
			return;

        QuadTreeNode child = quadTreeHeap[childIdx];

        beta *= 4.0f * child.Flux / node.Flux;
        node = child;
	}

	{
		ThrowException(gLinearAllocator, AllocatorErrorCodes::eQUAD_TREE_SEARCH_LIMIT_REACHED);
		return;
	}
}

void GuidingDirectional_QuadTree_Evaluate(StructuredBuffer<QuadTreeNode> quadTreeHeap, QuadTree quadTree, float3 wi, out float flux, out float pdf, out uint depth)
{
    flux = NAN;
    pdf = NAN;
    depth = 0;

    if (IsExceptionThrown(gLinearAllocator))
        return;

    QuadTreeNode rootNode = quadTreeHeap[quadTree.RootNodeIdx];

    QuadTreeNode leafNode;
    EvaluateQuadTreeNode(quadTreeHeap, rootNode, wi, leafNode, pdf, depth);

    if (!leafNode.IsLeafNode || IsNaN(pdf))
    {
		ThrowException(gLinearAllocator, AllocatorErrorCodes::eINVALID_QUAD_TREE_LEAF);
		return;
	}

	flux = leafNode.Flux;
}

#endif
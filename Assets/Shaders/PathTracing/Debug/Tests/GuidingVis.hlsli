#ifndef H_GUIDING_VIS_H
#define H_GUIDING_VIS_H

#include "PathTracing/RandomSample.hlsli"
#include "PathTracing/3_GetPrimaryRay.hlsli"

#include "PathTracing/Guiding/Spatial/Interface.hlsli"

void GuidingVis(uint2 pixelCoord)
{
    RngInfo rngInfo = InitializeRngInfo(pixelCoord, 0, gSettings.FrameIdx, gSettings.Seed);
    RngValuesPrimary rngPrimary = SampleRngPrimary(rngInfo);

    float3 rayOrigin;
    float3 rayDirection;
    GetPrimaryRay(
        rngPrimary, gSettings.CameraPositionWorld, gSettings.TexelSize,
        pixelCoord, gSettings.InvV, gSettings.InvP,
        gSettings.DofFocalDist, gSettings.DofLensRadius,
        rayOrigin, rayDirection);

    float3 minBounds = gSdTree[0].MinBounds + EPSILON;
    float3 maxBounds = gSdTree[0].MaxBounds - EPSILON;

    float rayTEnter, rayTExit;
    if (RayBoxIntersect(rayOrigin, rayDirection, minBounds, maxBounds, rayTEnter, rayTExit))
    {
        rayTEnter = max(0.0f, rayTEnter);
        float3 hitPos = rayOrigin + rayDirection * (rayTEnter + EPSILON);

        // TODO
/*
        uint quadTreeIdx;
        EvaluateSpatialTree(gSdTree, hitPos, false, quadTreeIdx);

        if (quadTreeIdx != UINT_MAX)
        {
            QuadTree quadTree = gQuadTrees[quadTreeIdx];
            QuadTreeNode rootNode = gQuadTreeHeap[quadTree.RootNodeIdx];

            float flux;
            float pdf;
            uint depth;
            EvaluateQuadTree(gQuadTreeHeap, rootNode, rayDirection, flux, pdf, depth);

            float normalizedFlux = flux / rootNode.Flux;
            //gTexPrimal[pixelCoord].rgb = float3(normalizedFlux, pdf, 0);
            //gTexPrimal[pixelCoord].rgb = float3(normalizedFlux, 0, 0);
            gTexPrimal[pixelCoord].rgb = depth / 50.0f;
            return;
        }

*/
        gTexPrimal[pixelCoord].rgb = Guiding_Evaluate(gSdTree, gQuadTreeHeap, gQuadTrees, hitPos, rayDirection);
        return;
    }

    gTexPrimal[pixelCoord].rgb = float3(0, 0, 1);
}
#endif
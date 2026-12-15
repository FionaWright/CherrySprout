#ifndef H_GUIDING_VIS_H
#define H_GUIDING_VIS_H

#include "PathTracing/RandomSample.hlsli"
#include "PathTracing/3_GetPrimaryRay.hlsli"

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

        uint quadTreeIdx;
        EvaluateSpatialTree(gSdTree, hitPos, false, quadTreeIdx);

        if (quadTreeIdx != UINT_MAX)
        {
            QuadTree quadTree = gQuadTrees[quadTreeIdx];
            QuadTreeNode rootNode = gQuadTreeHeap[quadTree.RootNodeIdx];

            float flux;
            float pdf;
            EvaluateQuadTree(gQuadTreeHeap, rootNode, rayDirection, flux, pdf);

            float normalizedFlux = flux / rootNode.Flux;
            float normalizedFlux2 = sqrt(normalizedFlux);
            gTexPrimal[pixelCoord].rgb = float3(normalizedFlux2, pdf, 0);
            return;
        }
    }

    gTexPrimal[pixelCoord].rgb = float3(0, 0, 1);
}
#endif
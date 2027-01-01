#ifndef H_GUIDING_BUCKET_SORT_H
#define H_GUIDING_BUCKET_SORT_H

#include "PathTracing/Guiding/Allocate.hlsli"

void BuildBucketOffsets()
{
    if (IsExceptionThrown(gLinearAllocator))
        return;

    uint treeCount = gLinearAllocator[0].CurrentDirDistIdx;

    uint cdf = 0;

    for (uint treeIdx = 0; treeIdx < treeCount; treeIdx++)
    {
        gBucketInfo[treeIdx].Offset = cdf;
        gBucketInfo[treeIdx].Cursor = 0;

		cdf += gSdUpdateList[treeIdx].NumDirDistUpdates;
    }
}

void ScatterUpdate(uint updateIdx)
{
    if (IsExceptionThrown(gLinearAllocator))
        return;

    DirDistUpdate update = gDirDistUpdateList[updateIdx];

    uint treeIdx = update.QuadTreeIdx;

    uint localIdx;
    InterlockedAdd(gBucketInfo[treeIdx].Cursor, 1, localIdx);

    uint globalIdx = gBucketInfo[treeIdx].Offset + localIdx;
    gQuadTreeUpdateListSorted[globalIdx] = update;
}

#endif
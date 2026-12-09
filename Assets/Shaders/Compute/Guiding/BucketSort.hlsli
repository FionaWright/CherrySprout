#ifndef H_GUIDING_BUCKET_SORT_H
#define H_GUIDING_BUCKET_SORT_H

void CountUpdates(uint treeIdx)
{
    uint updateCount = gLinearAllocator.CurrentUpdateIdx;

    uint count = 0;

    for (uint i = 0; i < updateCount; i++)
    {
        if (gQuadTreeUpdateList[i].QuadTreeIdx == treeIdx)
            count++;
    }

    gBucketInfo[treeIdx].UpdateCount = count;
}

void BuildBucketOffsets()
{
    uint treeCount = gLinearAllocator.CurrentTreeIdx;

    uint cdf = 0;

    for (uint i = 0; i < treeCount; i++)
    {
        cdf += gBucketInfo[i].UpdateCount;
        gBucketInfo[i].Offset = cdf;
    }
}

void ScatterUpdate(uint updateIdx)
{
    QuadTreeUpdate update = gQuadTreeUpdateList[updateIdx];

    uint treeIdx = update.QuadTreeIdx;

    uint localIdx;
    InterlockedAdd(gBucketInfo[treeIdx].Cursor, 1, localIdx);

    uint globalIdx = gBucketInfo[treeIdx].Offset + localIdx;
    gQuadTreeUpdateListSorted[globalIdx] = update;
}

#endif
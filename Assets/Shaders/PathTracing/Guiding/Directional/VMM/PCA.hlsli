#ifndef H_VMM_PCA_H
#define H_VMM_PCA_H

// TODO: Currently ignoring all previously learned information. Splitting based only on current update list

void CalculateWeightedCovariance(
    StructuredBuffer<DirDistUpdate> dirDistUpdateListSorted,
    StructuredBuffer<BucketInfo> bucketInfo,
    StructuredBuffer<SdTreeUpdate> sdUpdateList,
    VMF vmf,
    uint vmmIdx,
    out float3x3 covariance)
{
    covariance = float3x3(
        0, 0, 0,
        0, 0, 0,
        0, 0, 0
    );

    uint start = bucketInfo[vmmIdx].Offset;
    uint end = start + sdUpdateList[vmmIdx].NumDirDistUpdates;

    if (start == end)
        return;

    float N = end - start;

    float totalWeight = 0.0f;

    for (uint u = start; u < end; u++)
    {
        DirDistUpdate update = dirDistUpdateListSorted[u];

        float3 wi = CylinderToSphere(update.UV_or_MinFootprint);

        float3 d = wi - vmf.Mu;
        float w = update.Irradiance;

        totalWeight += w;

        covariance[0][0] += w * d.x * d.x;
        covariance[0][1] += w * d.x * d.y;
        covariance[0][2] += w * d.x * d.z;

        covariance[1][1] += w * d.y * d.y;
        covariance[1][2] += w * d.y * d.z;

        covariance[2][2] += w * d.z * d.z;
    }

    covariance[0][0] /= max(totalWeight, 1e-8);
    covariance[0][1] /= max(totalWeight, 1e-8);
    covariance[0][2] /= max(totalWeight, 1e-8);

    covariance[1][1] /= max(totalWeight, 1e-8);
    covariance[1][2] /= max(totalWeight, 1e-8);
    covariance[2][2] /= max(totalWeight, 1e-8);

    // Enforce symmetry
    covariance[1][0] = covariance[0][1];
    covariance[2][0] = covariance[0][2];
    covariance[2][1] = covariance[1][2];
}

#define MAX_PCA_POWER_ITERATIONS 500

float3 PowerIteration(VMF vmf, float3x3 covariance)
{
    // Initial guess
    float3 v = normalize(vmf.Mu);

    for (int i = 0; i < MAX_PCA_POWER_ITERATIONS; i++)
    {
        float3 next = mul(covariance, v);

        float lenSq = dot(next, next);

        if (lenSq < 1e-12)
            break;

        v = next * rsqrt(lenSq);
    }

    return v;
}

float PrincipalEigenvalue(float3x3 covariance, float3 principalDirection)
{
    return dot(principalDirection, mul(covariance, principalDirection));
}

void PrincipalComponentAnalysis(
    StructuredBuffer<DirDistUpdate> dirDistUpdateListSorted,
    StructuredBuffer<BucketInfo> bucketInfo,
    StructuredBuffer<SdTreeUpdate> sdUpdateList,
    VMF vmf,
    uint vmmIdx,
    out float3 principalDirection,
    out float principalEigenvalue)
{
    float3x3 covariance;
    CalculateWeightedCovariance(dirDistUpdateListSorted, bucketInfo, sdUpdateList, vmf, vmmIdx, covariance);

    principalDirection = PowerIteration(vmf, covariance);

    principalEigenvalue = PrincipalEigenvalue(covariance, principalDirection);
}

#endif
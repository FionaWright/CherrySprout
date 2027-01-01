#ifndef H_GUIDING_VMM_PROPAGATE_H
#define H_GUIDING_VMM_PROPAGATE_H

void GuidingDirectional_VMM_Write(
    RWStructuredBuffer<DirDistUpdate> dirDistUpdateList,

    uint dirDistIdx,
    float3 wi,
    float flux)
{
    if (IsExceptionThrown(gLinearAllocator))
        return;

    DirDistUpdate update = INIT0(DirDistUpdate);
    update.QuadTreeIdx = dirDistIdx;
    update.UV_or_MinFootprint = SphereToCylinder(wi);
    update.Irradiance = flux;

    uint idx = AllocateUpdate(gLinearAllocator);
    dirDistUpdateList[idx] = update;
}

void PropagateAllFluxIntoVMM(
    StructuredBuffer<DirDistUpdate> dirDistUpdateListSorted,
    StructuredBuffer<BucketInfo> bucketInfo,
    StructuredBuffer<SdTreeUpdate> sdUpdateList,
    RWStructuredBuffer<VmmUpdateScratch> vmmUpdateScratch,
    RWStructuredBuffer<VMM> vmms,

    uint vmmIdx)
{
    if (IsExceptionThrown(gLinearAllocator))
        return;

    uint start = bucketInfo[treeIdx].Offset;
    uint end = start + sdUpdateList[treeIdx].NumDirDistUpdates;

    if (start == end)
        return;

    float N = end - start;

    VMM vmm = vmms[vmmIdx];

    // Store v and V for each update (omega_n)
    for (uint u = start; u < end; u++)
    {
        VmmUpdate update = vmmUpdateScratch[u];

        vmm.TotalFlux += update.Irradiance;
        vmm.TotalSampleCount++;

        float3 wi = CylinderToSphere(update.UV_or_MinFootprint);

        float v[MAX_VMM_COMPONENTS];
        float V = 0.0f;
        for (uint k = 0; k < vmm.NumComponents; k++)
        {
            float kappa = vmm.Vmf[k].Kappa;
            float3 mu = vmm.Vmf[k].Mu;

            float MdW = dot(mu, wi);
            v[k] = kappa * exp(kappa * (MdW - 1)) / (2 * PI * (1 - exp(-2 * kappa)));

            V += vmm.Vmf[k].Weight * v[k];
        }

        vmmUpdateScratch[u].v = v;
        vmmUpdateScratch[u].V = V;
    }

    for (uint k = 0; k < vmm.NumComponents; k++)
    {
        float3 r_k = 0.0f;
        float r_sum = 0.0f;
        float C_split = 0.0f;

        for (uint u = start; u < end; u++)
        {
            VmmUpdate update = vmmUpdateScratch[u];

            float3 wi = CylinderToSphere(update.UV_or_MinFootprint);

            float v = vmmUpdateScratch[u].v;
            float V = vmmUpdateScratch[u].V;
            float upsilon_k = vmm.Vmf[k].Weight * v / V;

            r_k += update.Irradiance * upsilon_k * wi;
            r_sum += update.Irradiance * upsilon_k;

            // TODO: Need (flux * flux) / pdf. Separate PDF from flux? Only should be divided once
            if (FEAT_ADV(GuidingSplit))
                C_split += (v * update.Irradiance * update.Irradiance / (V * V)) - 1.0f;
        }

        vmm.Vmf[k].SampleMeanDirection += r_k;
        vmm.Vmf[k].SampleLength += r_sum;
        vmm.Vmf[k].C_split += C_split;
    }

    vmms[vmmIdx] = vmm;
}

#endif
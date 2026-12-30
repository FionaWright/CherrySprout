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

    float2 cylinder = SphereToCylinder(wi);

    DirDistUpdate update = INIT0(DirDistUpdate);
    update.QuadTreeIdx = dirDistIdx;
    update.UV_or_MinFootprint = CylinderToSquare(cylinder.x, cylinder.y); // TODO
    update.Irradiance = flux;

    uint idx = AllocateUpdate(gLinearAllocator);
    dirDistUpdateList[idx] = update;
}

void PropagateAllFluxIntoVMM(
    StructuredBuffer<DirDistUpdate> dirDistUpdateListSorted,
    StructuredBuffer<BucketInfo> bucketInfo,
    StructuredBuffer<SdTreeUpdate> sdUpdateList,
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

    // TODO: Currently ignoring all previous data (Maybe that's fine? Flux samples are not preserved like in QuadTrees but maybe quadtrees are wrong?)

    // Store v and V for each update (omega_n)
    for (uint u = start; u < end; u++)
    {
        VmmUpdate update = gVmmUpdateScratch[u];

        vmm.TotalFlux += update.Flux;
        vmm.TotalSampleCount++;

        float v[MAX_VMM_COMPONENTS];
        float V = 0.0f;
        for (uint k = 0; k < vmm.NumComponents; k++)
        {
            float kappa = vmm.Vmf[k].Kappa;
            float3 mu = vmm.Vmf[k].Mu;

            float MdW = dot(mu, update.Wi);
            v[k] = kappa * exp(kappa * (MdW - 1)) / (2 * PI * (1 - exp(-2 * kappa)));

            V += vmm.Vmf[k].Weight * v[k];
        }

        gVmmUpdateScratch[u].v = v;
        gVmmUpdateScratch[u].V = V;
    }

    for (uint k = 0; k < vmm.NumComponents; k++)
    {
        float3 r_k = 0.0f;
        float r_sum = 0.0f;
        float C_split = 0.0f;

        for (uint u = start; u < end; u++)
        {
            VmmUpdate update = gVmmUpdateScratch[u];

            float v = gVmmUpdateScratch[u].v;
            float V = gVmmUpdateScratch[u].V;
            float upsilon_k = vmm.Vmf[k].Weight * v / V;

            r_k += update.Flux * upsilon_k * update.Wi;
            r_sum += update.Flux * upsilon_k;

            // TODO: Need (flux * flux) / pdf. Separate PDF from flux? Only should be divided once
            if (FEAT_ADV(GuidingSplit))
                C_split += (v * update.Flux * update.Flux / (V * V)) - 1.0f;
        }

        vmm.Vmf[k].SampleMeanDirection += r_k;
        vmm.Vmf[k].SampleLength += r_sum;
        vmm.Vmf[k].C_split += C_split;
    }

    vmms[vmmIdx] = vmm;
}

#endif
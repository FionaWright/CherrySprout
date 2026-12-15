//
// Created by fiona on 01/06/2026.
//

#include "System/pch.h"
#include "Deferred.h"

#include <numeric>

#include "Greenhouse.h"
#include "Debug/GPUEventScoped.h"
#include "HWI/Heap.h"
#include "PathTracing/Spaces.h"
#include "Raster/Utils/ShadowMapPuncInfo.h"
#include "Scene/Scene.h"
#include "System/FileHelper.h"
#include "System/HighResolutionClock.h"
#include "System/TextureLoader.h"
#include "Utils/D3DUtils.h"
#include "Utils/Random.h"

// TODO:
// AO Attenuation
// Alias tables

#define RESTIR_TARGET_VISIBILITY_ENABLED 1

void Deferred::Init(D3D* d3d, Heap* heap, UploadHeap* uploadHeapCBV)
{
    IRenderBackend::Init(d3d, heap, uploadHeapCBV);

    m_texPrimal.Init_Tex2D("Tex Primal", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    m_texPing.Init_Tex2D("Tex Ping", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    m_texPong.Init_Tex2D("Tex Pong", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    m_texOutputRgba8Unorm.Init_Tex2D("Tex Output", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);

    m_compileArgs.clear();
    if (Config::GetRender().DepthBufferType == DepthBufferType::eReversed)
        m_compileArgs.emplace_back("-DUSING_REVERSED_Z");

    m_compileArgs.emplace_back("-DBXDF_MODE=" + std::to_string(static_cast<uint32_t>(BxdfMode::ePBR)));
    //m_compileArgs.emplace_back("-DBXDF_MODE=" + std::to_string(static_cast<uint32_t>(BxdfMode::eLambertian)));
    m_compileArgs.emplace_back("-DMICROFACET_MODEL_TYPE=" + std::to_string(static_cast<uint32_t>(MicrofacetModelType::eGGX_Smith_VNDF)));

    // TODO: Jitter, Alias Tables, Area ReSTIR
    m_featFlagsCore = static_cast<FeatFlagsCORE>(eCORE_NEE | eCORE_EnvironmentMap | eCORE_Emission | eCORE_Punctuals | eCORE_NormalMaps);
    m_featFlagsAdv = static_cast<FeatFlagsADV>(eADV_RestirDI | eADV_RestirGI | eADV_GdptShiftHalf | eADV_GdptShiftRec | eADV_GdptShiftRecEnv | eADV_HybridShift);
#if RESTIR_TARGET_VISIBILITY_ENABLED
    SetFeatFlag(m_featFlagsAdv, eADV_RestirTargetVisibility, true);
#endif
    AddFeatFlagCompileArgs(m_compileArgs, m_featFlagsCore, m_featFlagsAdv);

    // Lighting Pass
    {
        D3D12_STATIC_SAMPLER_DESC samplers[2] = {};
        InitializeSamplerLinearWrap(&samplers[0], 0);
        InitializeSamplerPointClamp(&samplers[1], 1);

        m_rootSigLighting.AddCbvRange(0, 2);
        m_rootSigLighting.AddSrvRange(0, 14);
        m_rootSigLighting.AddUavRange(0, 1);
        m_rootSigLighting.AddSrvRangeBindless(1);
        m_rootSigLighting.AddSrvRangeBindless(2);
        m_rootSigLighting.AddSrvRangeBindless(3);
        m_rootSigLighting.Init(d3d->GetDevice(), samplers, _countof(samplers));

        m_setLighting.Init(heap);
        m_setLighting.AddBindlessSrv(1);
        m_setLighting.AddCBV(d3d->GetDevice(), 0, sizeof(CbvForward), uploadHeapCBV);
        m_setLighting.AddCBV(d3d->GetDevice(), 0, sizeof(CbvShadowMapSample), uploadHeapCBV);

        V(m_pipelineLighting.InitCompute(d3d->GetDevice(), "Raster/DeferredLightingCS.hlsl", m_rootSigLighting.Get(), m_compileArgs));
    }

    // Bloom
    {
        D3D12_STATIC_SAMPLER_DESC samplers[1] = {};
        InitializeSamplerLinearClamp(&samplers[0], 0);

        m_rootConstantsBloom.Init(0, 0, sizeof(CbvFilterBloom));
        m_rootSigBloom.AddRootConstants(&m_rootConstantsBloom);
        m_rootSigBloom.AddSrvRange(0, 1);
        m_rootSigBloom.AddUavRange(0, 1);
        m_rootSigBloom.Init(d3d->GetDevice(), samplers, _countof(samplers));

        m_setBloomH.Init(heap);
        m_setBloomH.SetHasRootConstants();
        m_setBloomV.Init(heap);
        m_setBloomV.SetHasRootConstants();
        m_setBloomExtract.Init(heap);
        m_setBloomExtract.SetHasRootConstants();

        uint32_t width = Config::GetSystem().RtvWidth;
        uint32_t height = Config::GetSystem().RtvHeight;
        for (uint32_t i = 0; i < MAX_BLOOM_DEPTH; i++)
        {
            m_texBloom[i].Init_Tex2D("Tex Bloom", d3d->GetDevice(), width, height, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);

            m_setBloomDown[i].Init(heap);
            m_setBloomDown[i].SetHasRootConstants();
            m_setBloomUp[i].Init(heap);
            m_setBloomUp[i].SetHasRootConstants();

            width /= 2;
            height /= 2;
        }

        V(m_pipelineBloomDownsample.InitCompute(d3d->GetDevice(), "Filters/BloomDownsampleCS.hlsl", m_rootSigBloom.Get(), m_compileArgs));
        V(m_pipelineBloomUpsample.InitCompute(d3d->GetDevice(), "Filters/BloomUpsampleCS.hlsl", m_rootSigBloom.Get(), m_compileArgs));
    }

    // AO
    {
        m_rootSigGTAO.AddCbvRange(0, 1);
        m_rootSigGTAO.AddSrvRange(0, 2);
        m_rootSigGTAO.AddUavRange(0, 1);
        m_rootSigGTAO.Init(d3d->GetDevice());

        m_setGTAO.Init(heap);
        m_setGTAO.AddCBV(d3d->GetDevice(), 0, sizeof(CbvAO), uploadHeapCBV);

        V(m_pipelineGTAO.InitCompute(d3d->GetDevice(), "Compute/GTAOCS.hlsl", m_rootSigGTAO.Get(), m_compileArgs));

        m_texAO.Init_Tex2D("AO", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    }

    // ReSTIR
    {
        D3D12_STATIC_SAMPLER_DESC samplers[2] = {};
        InitializeSamplerLinearClamp(&samplers[0], 0);
        InitializeSamplerLinearWrap(&samplers[1], 1);
        m_rootSigPT.AddCbvRange(SPACE_B_DEFAULT, 2);
        m_rootSigPT.AddSrvRange(SPACE_T_DEFAULT, 17);
        m_rootSigPT.AddUavRange(SPACE_U_DEFAULT, 9);
        m_rootSigPT.AddUavRange(SPACE_U_RESTIR_BAKE, 2);
        m_rootSigPT.AddSrvRangeBindless(SPACE_T_SCENE_TEXTURES);
        m_rootSigPT.Init(d3d->GetDevice(), samplers, _countof(samplers));

        m_setPT.Init(heap);
        m_setPT.AddBindlessSrv(SPACE_T_SCENE_TEXTURES);
        m_setPT.AddCBV       (d3d->GetDevice(), SPACE_B_DEFAULT, sizeof(CbvPathTracingSettings), uploadHeapCBV);
        m_setPT.AddCBV       (d3d->GetDevice(), SPACE_B_DEFAULT, sizeof(CbvRestirSettings), uploadHeapCBV);

        m_texDummy.Init_Tex2D("Dummy Tex (Unused)", d3d->GetDevice(), 1, 1, 1, DXGI_FORMAT_R8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        m_texRestirDiBake.Init_Tex2D("ReSTIR DI (Baked)", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        m_texRestirGiBake.Init_Tex2D("ReSTIR GI (Baked)", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);

        m_restirManager.Init(d3d->GetDevice(), false);
    }

    // Accum
    {
        m_rootSigAccum.AddSrvRange(0, 7);
        m_rootSigAccum.AddUavRange(0, 1);
        m_rootSigAccum.Init(d3d->GetDevice());

        m_setAccumDI.Init(heap);
        m_setAccumGI.Init(heap);

        V(m_pipelineAccum.InitCompute(d3d->GetDevice(), "Compute/TemporalAccumulateCS.hlsl", m_rootSigAccum.Get(), m_compileArgs));

        m_texRestirDiAccumPrev.Init_Tex2D("ReSTIR DI (Accum Prev)", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        m_texRestirDiAccum.Init_Tex2D("ReSTIR DI (Accum)", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        m_texRestirGiAccumPrev.Init_Tex2D("ReSTIR GI (Accum Prev)", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        m_texRestirGiAccum.Init_Tex2D("ReSTIR GI (Accum)", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        m_texGBufferMatIdxPrev.Init_Tex2D("GBuffer Material Idx (Prev)", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, GBUFFER_FORMAT_MAT_IDX);
        m_texGBufferDepthPrev.Init_Tex2D("GBuffer Depth (Prev)", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, GBUFFER_FORMAT_DEPTH_SRV);
    }

    // A-Trous
    {
        m_rootConstantsATrous.Init(0, 0, sizeof(CbvFilterATrous));
        m_rootSigATrous.AddRootConstants(&m_rootConstantsATrous);
        m_rootSigATrous.AddSrvRange(0, 3);
        m_rootSigATrous.AddUavRange(0, 1);
        m_rootSigATrous.Init(d3d->GetDevice());

        m_setATrousFirstDI.Init(heap);
        m_setATrousFirstDI.SetHasRootConstants();
        m_setATrousFirstGI.Init(heap);
        m_setATrousFirstGI.SetHasRootConstants();

        for (uint32_t i = 1; i < MAX_A_TROUS_ITERATIONS; i++)
        {
            m_setATrousAncillary[i].Init(heap);
            m_setATrousAncillary[i].SetHasRootConstants();
        }

        V(m_pipelineATrous.InitCompute(d3d->GetDevice(), "Filters/ATrousCS.hlsl", m_rootSigATrous.Get(), m_compileArgs));
    }

    // Post-Processing
    {
        m_rootSigPostProcess.AddCbvRange(0, 1);
        m_rootSigPostProcess.AddSrvRange(0, 2);
        m_rootSigPostProcess.AddUavRange(0, 1);
        m_rootSigPostProcess.Init(d3d->GetDevice());

        m_setPostProcess.Init(heap);
        m_setPostProcess.AddCBV(d3d->GetDevice(), 0, sizeof(CbvPostProcessing), uploadHeapCBV);
        m_setPostProcess.SetUAV_Tex2D(d3d->GetDevice(), 0, 0, &m_texOutputRgba8Unorm, m_texOutputRgba8Unorm.GetDesc().Format);

        V(m_pipelinePostProcess.InitCompute(d3d->GetDevice(), "Raster/PostProcessCS.hlsl", m_rootSigPostProcess.Get(), m_compileArgs));
    }

    UploadHeap uploadHeap;

    const auto cmdListPtr = d3d->GetAvailableCmdList(D3D12_COMMAND_LIST_TYPE_DIRECT);
    const auto cmdList = cmdListPtr.Get();
    {
        const std::wstring brdfIntPath = FileHelper::GetAssetTextureFullPath(L"BrdfIntMap.dds");

        ScratchImage scratch;
        m_brdfIntMap = TextureLoader::LoadTexture2D(d3d->GetDevice(), brdfIntPath.c_str(), scratch, D3D12_RESOURCE_FLAG_NONE, false);
        uploadHeap.Init(d3d->GetDevice(), m_brdfIntMap.GetIntermediateSize());

        TextureLoader::UploadTexture(cmdList, &uploadHeap, scratch, &m_brdfIntMap);
    }
    V(cmdList->Close());
    d3d->ExecuteCommandList(cmdList);
    d3d->Flush();

    m_shadowMapManager.Init(d3d->GetDevice(), heap, uploadHeapCBV);
    m_shadowMapManager.GeneratePoissonSamples(16);

    m_skybox.Init(d3d, CUBEMAP_RESO, CUBEMAP_RESO);
}

void Deferred::LoadSceneData(D3D* d3d, UploadHeap* uploadHeapCBV, GreenHouseRenderInfo& renderInfo)
{
    IRenderBackend::LoadSceneData(d3d, uploadHeapCBV, renderInfo);

    Scene* scene = renderInfo.Scene;
    Heap* heap = renderInfo.Heap;
    GBufferPrePass* gbuffer = renderInfo.GBufferPrePass;

    {
        m_rtasBuilder.FlushAndBuild(d3d, scene, renderInfo.IsAnimationEnabled);
    }

    if (!renderInfo.EnvironmentMap->GetCubemap()->IsInitialized() || m_currentPanoFilepath != renderInfo.EnvironmentMap->GetCurrentPanoFilepath())
    {
        renderInfo.EnvironmentMap->InitCubemap(d3d, heap);
        m_skybox.UpdateDescriptorSet(d3d->GetDevice(), renderInfo.EnvironmentMap->GetCubemap(), heap, uploadHeapCBV);
        m_skybox.GenerateIrradianceMap(d3d, heap);

        m_currentPanoFilepath = renderInfo.EnvironmentMap->GetCurrentPanoFilepath();
    }

    m_shadowMapManager.LoadSceneData(d3d, heap, scene);

    m_setLighting.SetUAV_Tex2D  (d3d->GetDevice(), 0, 0, &m_texPrimal, m_texPrimal.GetDesc().Format);

    m_setGTAO.SetSRV_Tex2D(d3d->GetDevice(), 0, 0, gbuffer->GetGBufferDepth(), GBUFFER_FORMAT_DEPTH_SRV);
    m_setGTAO.SetSRV_Tex2D(d3d->GetDevice(), 0, 1, gbuffer->GetGBufferNormalsUv(), GBUFFER_FORMAT_NORMALS_UV);
    m_setGTAO.SetUAV_Tex2D(d3d->GetDevice(), 0, 0, &m_texAO, m_texAO.GetDesc().Format);

    m_setAccumDI.SetSRV_Tex2D(d3d->GetDevice(), 0, 0, &m_texRestirDiBake, m_texRestirDiBake.GetDesc().Format);
    m_setAccumDI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 1, gbuffer->GetGBufferMv(), GBUFFER_FORMAT_MV);
    m_setAccumDI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 2, gbuffer->GetGBufferMaterialIdx(), GBUFFER_FORMAT_MAT_IDX);
    m_setAccumDI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 3, &m_texGBufferMatIdxPrev, m_texGBufferMatIdxPrev.GetDesc().Format);
    m_setAccumDI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 4, gbuffer->GetGBufferDepth(), GBUFFER_FORMAT_DEPTH_SRV);
    m_setAccumDI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 5, &m_texGBufferDepthPrev, m_texGBufferDepthPrev.GetDesc().Format);
    m_setAccumDI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 6, &m_texRestirDiAccumPrev, m_texRestirDiAccumPrev.GetDesc().Format);
    m_setAccumDI.SetUAV_Tex2D  (d3d->GetDevice(), 0, 0, &m_texRestirDiAccum, m_texRestirDiAccum.GetDesc().Format);

    m_setAccumGI.SetSRV_Tex2D(d3d->GetDevice(), 0, 0, &m_texRestirGiBake, m_texRestirGiBake.GetDesc().Format);
    m_setAccumGI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 1, gbuffer->GetGBufferMv(), GBUFFER_FORMAT_MV);
    m_setAccumGI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 2, gbuffer->GetGBufferMaterialIdx(), GBUFFER_FORMAT_MAT_IDX);
    m_setAccumGI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 3, &m_texGBufferMatIdxPrev, m_texGBufferMatIdxPrev.GetDesc().Format);
    m_setAccumGI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 4, gbuffer->GetGBufferDepth(), GBUFFER_FORMAT_DEPTH_SRV);
    m_setAccumGI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 5, &m_texGBufferDepthPrev, m_texGBufferDepthPrev.GetDesc().Format);
    m_setAccumGI.SetSRV_Tex2D  (d3d->GetDevice(), 0, 6, &m_texRestirGiAccumPrev, m_texRestirGiAccumPrev.GetDesc().Format);
    m_setAccumGI.SetUAV_Tex2D  (d3d->GetDevice(), 0, 0, &m_texRestirGiAccum, m_texRestirGiAccum.GetDesc().Format);

    m_setATrousFirstDI.SetSRV_Tex2D(d3d->GetDevice(), 0, 0, &m_texRestirDiAccum, m_texRestirDiAccum.GetDesc().Format);
    m_setATrousFirstDI.SetSRV_Tex2D(d3d->GetDevice(), 0, 1, gbuffer->GetGBufferNormalsUv(), GBUFFER_FORMAT_NORMALS_UV);
    m_setATrousFirstDI.SetSRV_Tex2D(d3d->GetDevice(), 0, 2, gbuffer->GetGBufferDepth(), GBUFFER_FORMAT_DEPTH_SRV);
    m_setATrousFirstDI.SetUAV_Tex2D(d3d->GetDevice(), 0, 0, &m_texPong, m_texPong.GetDesc().Format);

    m_setATrousFirstGI.SetSRV_Tex2D(d3d->GetDevice(), 0, 0, &m_texRestirGiAccum, m_texRestirGiAccum.GetDesc().Format);
    m_setATrousFirstGI.SetSRV_Tex2D(d3d->GetDevice(), 0, 1, gbuffer->GetGBufferNormalsUv(), GBUFFER_FORMAT_NORMALS_UV);
    m_setATrousFirstGI.SetSRV_Tex2D(d3d->GetDevice(), 0, 2, gbuffer->GetGBufferDepth(), GBUFFER_FORMAT_DEPTH_SRV);
    m_setATrousFirstGI.SetUAV_Tex2D(d3d->GetDevice(), 0, 0, &m_texPong, m_texPong.GetDesc().Format);

    for (uint32_t i = 1; i < MAX_A_TROUS_ITERATIONS; i++)
    {
        D12Resource* src = i % 2 == 0 ? &m_texPing : &m_texPong;
        D12Resource* dst = i % 2 == 0 ? &m_texPong : &m_texPing;

        m_setATrousAncillary[i].SetSRV_Tex2D(d3d->GetDevice(), 0, 0, src, src->GetDesc().Format);
        m_setATrousAncillary[i].SetSRV_Tex2D(d3d->GetDevice(), 0, 1, gbuffer->GetGBufferNormalsUv(), GBUFFER_FORMAT_NORMALS_UV);
        m_setATrousAncillary[i].SetSRV_Tex2D(d3d->GetDevice(), 0, 2, gbuffer->GetGBufferDepth(), GBUFFER_FORMAT_DEPTH_SRV);

        m_setATrousAncillary[i].SetUAV_Tex2D(d3d->GetDevice(), 0, 0, dst, dst->GetDesc().Format);
    }

    // PT
    {
        m_setPT.SetUAV_Tex2D (d3d->GetDevice(), SPACE_U_DEFAULT, 0, &m_texDummy, m_texDummy.GetDesc().Format);
        m_setPT.SetUAV_Tex2D (d3d->GetDevice(), SPACE_U_DEFAULT, 1, &m_texDummy, m_texDummy.GetDesc().Format);
        m_setPT.SetUAV_Tex2D (d3d->GetDevice(), SPACE_U_DEFAULT, 2, &m_texDummy, m_texDummy.GetDesc().Format);
        m_setPT.SetUAV_Tex2D (d3d->GetDevice(), SPACE_U_DEFAULT, 3, &m_texDummy, m_texDummy.GetDesc().Format);
        m_setPT.SetUAV_Tex2D (d3d->GetDevice(), SPACE_U_DEFAULT, 4, &m_texDummy, m_texDummy.GetDesc().Format);
        m_setPT.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEFAULT, 5, m_restirManager.GetReservoirBufferDI(), m_restirManager.GetNumReservoirsDI(), sizeof(ReservoirDI));
        m_setPT.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEFAULT, 6, m_restirManager.GetReservoirBufferGI(), m_restirManager.GetNumReservoirsGI(), sizeof(ReservoirGI));
        m_setPT.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEFAULT, 7, m_restirManager.GetReservoirBufferPT(), m_restirManager.GetNumReservoirsPT(), sizeof(ReservoirPT));
        m_setPT.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEFAULT, 8, m_restirManager.GetContextsBuffer(), m_restirManager.GetNumContexts(), sizeof(ContextSSPoint));
        m_setPT.SetUAV_Tex2D(d3d->GetDevice(), SPACE_U_RESTIR_BAKE, 0, &m_texRestirDiBake, m_texRestirDiBake.GetDesc().Format);
        m_setPT.SetUAV_Tex2D(d3d->GetDevice(), SPACE_U_RESTIR_BAKE, 1, &m_texRestirGiBake, m_texRestirGiBake.GetDesc().Format);

        D12Resource* vertexBuffer = renderInfo.IsAnimationEnabled ? &scene->GPU.MegaBufferVertexSkinned : &scene->GPU.MegaBufferVertexBind;

        m_setPT.SetSRV_RTAS  (d3d->GetDevice(), SPACE_T_DEFAULT, 0, m_rtasBuilder.GetRtasResource());
        m_setPT.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 1, vertexBuffer, scene->CPU.MegaBufferVertexCount, sizeof(Vertex));
        m_setPT.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 2, &scene->GPU.MegaBufferIndex, scene->CPU.MegaBufferIndexCount / 3, sizeof(uint32_t) * 3);
        m_setPT.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 3, &scene->GPU.MegaBufferInstanceData, scene->CPU.ObjectCount, sizeof(InstanceData));
        m_setPT.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 4, &scene->GPU.MegaBufferMaterials, scene->CPU.MegaBufferMaterialsCount, sizeof(Material));
        m_setPT.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 5, &scene->GPU.MegaBufferPunctualLights, scene->CPU.MegaBufferPunctualLightsCount, sizeof(PunctualLight));

        m_setPT.SetSRV_Tex2D (d3d->GetDevice(), SPACE_T_DEFAULT, 6, renderInfo.EnvironmentMap->GetEA(), renderInfo.EnvironmentMap->GetEA()->GetDesc().Format);

        if (renderInfo.LightImportanceSampler->IsInitialized()) // TODO: Make sure updates in deferred mode
        {
            const size_t lsdStride = renderInfo.LightImportanceSampler->IsLsdAliasTable() ? sizeof(AliasEntry) : sizeof(ProbabilityDistributionSample);

            m_setPT.SetSRV_Tex2D(d3d->GetDevice(), SPACE_T_DEFAULT, 7, renderInfo.LightImportanceSampler->GetEnvMapPdf(), renderInfo.LightImportanceSampler->GetEnvMapPdf()->GetDesc().Format);
            m_setPT.SetSRV_Tex2D(d3d->GetDevice(), SPACE_T_DEFAULT, 8, renderInfo.LightImportanceSampler->GetEnvMapCdfConditional(), renderInfo.LightImportanceSampler->GetEnvMapCdfConditional()->GetDesc().Format);
            m_setPT.SetSRV_Tex1D(d3d->GetDevice(), SPACE_T_DEFAULT, 9, renderInfo.LightImportanceSampler->GetEnvMapCdfMarginal(), renderInfo.LightImportanceSampler->GetEnvMapCdfMarginal()->GetDesc().Format);
            m_setPT.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 10, renderInfo.LightImportanceSampler->GetEmissiveToInstanceMap(), renderInfo.LightImportanceSampler->GetMaxEmissiveCount(), sizeof(uint32_t));
            m_setPT.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 11, renderInfo.LightImportanceSampler->GetInstanceToEmissiveMap(), scene->CPU.ObjectCount, sizeof(int32_t));
            m_setPT.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 12, renderInfo.LightImportanceSampler->GetLightsCdf(), renderInfo.LightImportanceSampler->GetMaxLsdCount(), lsdStride);
        }

        m_setPT.SetSRV_Tex2D(d3d->GetDevice(), SPACE_T_DEFAULT, 13, gbuffer->GetGBufferMaterialIdx(), gbuffer->GetGBufferMaterialIdx()->GetDesc().Format);
        m_setPT.SetSRV_Tex2D(d3d->GetDevice(), SPACE_T_DEFAULT, 14, gbuffer->GetGBufferNormalsUv(), gbuffer->GetGBufferNormalsUv()->GetDesc().Format);
        m_setPT.SetSRV_Tex2D(d3d->GetDevice(), SPACE_T_DEFAULT, 15, gbuffer->GetGBufferDepth(), GBUFFER_FORMAT_DEPTH_SRV);
        m_setPT.SetSRV_Tex2D(d3d->GetDevice(), SPACE_T_DEFAULT, 16, gbuffer->GetGBufferMv(), gbuffer->GetGBufferMv()->GetDesc().Format);
    }

    m_setLighting.SetSRV_Buffer (d3d->GetDevice(), 0, 0, &scene->GPU.MegaBufferMaterials, scene->CPU.MegaBufferMaterialsCount, sizeof(Material));
    m_setLighting.SetSRV_Buffer (d3d->GetDevice(), 0, 1, &scene->GPU.MegaBufferPunctualLights, scene->CPU.MegaBufferPunctualLightsCount, sizeof(PunctualLight));
    m_setLighting.SetSRV_Buffer (d3d->GetDevice(), 0, 2, m_shadowMapManager.GetShadowMapPuncInfo(), scene->CPU.MegaBufferPunctualLightsCount, sizeof(ShadowMapPuncInfo));
    m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 3, &m_brdfIntMap, m_brdfIntMap.GetDesc().Format);
    m_setLighting.SetSRV_Cubemap(d3d->GetDevice(), 0, 4, renderInfo.EnvironmentMap->GetCubemap(), renderInfo.EnvironmentMap->GetCubemap()->GetDesc().Format);
    m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 5, m_shadowMapManager.GetShadowMapDir(), SHADOW_MAP_FORMAT_DEPTH_SRV);
    m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 6, gbuffer->GetGBufferMaterialIdx(), GBUFFER_FORMAT_MAT_IDX);
    m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 7, gbuffer->GetGBufferNormalsUv(), GBUFFER_FORMAT_NORMALS_UV);
    m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 8, gbuffer->GetGBufferDepth(), GBUFFER_FORMAT_DEPTH_SRV);
    m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 9, gbuffer->GetGBufferMv(), GBUFFER_FORMAT_MV);
    m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 10, &m_texAO, m_texAO.GetDesc().Format);
    m_setLighting.SetSRV_Cubemap(d3d->GetDevice(), 0, 11, m_skybox.GetIrradianceMap(), m_skybox.GetIrradianceMap()->GetDesc().Format);
    m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 12, &m_texRestirDiAccum, m_texRestirDiAccum.GetDesc().Format);
    m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 13, &m_texRestirGiAccum, m_texRestirGiAccum.GetDesc().Format);
}

void Deferred::Update(D3D* d3d, Heap* heap, TimeArgs timeArgs)
{
}

void Deferred::PostUpdate(D3D* d3d, const GreenHouseRenderInfo& renderInfo)
{
    m_restirManager.PostUpdate(d3d);
}

void Deferred::Render(D3D* d3d, ID3D12GraphicsCommandList* cmdList, const GreenHouseRenderInfo& renderInfo, D12Resource* RTV, D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle)
{
    GPU_SCOPE(cmdList, "Deferred Backend");

    Scene* scene = renderInfo.Scene;
    Heap* heap = renderInfo.Heap;

    heap->Bind(cmdList);

    XMMATRIX P = renderInfo.P;

    D12Resource* vertexBuffer = renderInfo.IsAnimationEnabled ? &scene->GPU.MegaBufferVertexSkinned : &scene->GPU.MegaBufferVertexBind;

    D3D12_VERTEX_BUFFER_VIEW viewV;
    D3D12_INDEX_BUFFER_VIEW viewI;
    VertexIndexBuffersToViews(vertexBuffer, &scene->GPU.MegaBufferIndex,
                              scene->CPU.MegaBufferVertexCount, sizeof(Vertex), scene->CPU.MegaBufferIndexCount,
                              viewV, viewI);

    vertexBuffer->Transition(cmdList, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
    scene->GPU.MegaBufferIndex.Transition(cmdList, D3D12_RESOURCE_STATE_INDEX_BUFFER);

    cmdList->IASetVertexBuffers(0, 1, &viewV);
    cmdList->IASetIndexBuffer(&viewI);
    cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    const bool isRayTracingEnabledDI = d3d->GetRayTracingSupported() && renderInfo.RasterConfig->FlagEnabledRayTracedDI;
    const bool isRayTracingEnabledGI = d3d->GetRayTracingSupported() && renderInfo.RasterConfig->FlagEnabledRayTracedGI;
    const bool isRayTracingEnabled = isRayTracingEnabledDI || isRayTracingEnabledGI;

    // Update RTAS
    if (renderInfo.IsAnimationEnabled)
    {
        ComPtr<ID3D12GraphicsCommandList4> cmdList4;
        V(cmdList->QueryInterface(IID_PPV_ARGS(&cmdList4)));
        m_rtasBuilder.Update(cmdList4.Get(), scene);
    }

    // Jitter
    XMFLOAT2 frameJitter = XMFLOAT2(0,0);
    if (false) // TODO
    {
        RngInfo rngInfo = InitializeRngInfo(hlsl::uint2(0,0), 0, renderInfo.FrameIndex, renderInfo.PathTracerConfig->Seed);
        frameJitter = XMFLOAT2(Rand01(rngInfo) - 0.5f, Rand01(rngInfo) - 0.5f);

        P = ApplyProjectionJitter(P, frameJitter, Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight);
    }

    // Sort objects and frustum cull
    {
        if (m_renderOrder.size() == 0)
        {
            m_renderOrder.resize(scene->CPU.ObjectCount);
            std::iota(m_renderOrder.begin(), m_renderOrder.end(), 0);
        }

        const XMFLOAT3 cameraPos = renderInfo.Camera->GetPosition();

        std::ranges::sort(m_renderOrder,
                          [&](const int a, const int b)
                          {
                              const XMFLOAT3& pa = renderInfo.ObjectTransforms[a].Position;
                              const XMFLOAT3& pb = renderInfo.ObjectTransforms[b].Position;

                              const XMFLOAT3 da = {
                                  pa.x - cameraPos.x,
                                  pa.y - cameraPos.y,
                                  pa.z - cameraPos.z
                              };

                              const XMFLOAT3 db = {
                                  pb.x - cameraPos.x,
                                  pb.y - cameraPos.y,
                                  pb.z - cameraPos.z
                              };

                              const float distA = da.x * da.x + da.y * da.y + da.z * da.z;
                              const float distB = db.x * db.x + db.y * db.y + db.z * db.z;

                              return distA < distB;
                          });
    }

    // Shadow Map
    if (renderInfo.RasterConfig->FlagEnabledShadowMaps && !isRayTracingEnabledDI)
    {
        ShadowMapConfig config;
        config.Width = renderInfo.RasterConfig->SmWidth;
        config.Height = renderInfo.RasterConfig->SmHeight;
        config.CascadeCount = renderInfo.RasterConfig->SmCascadeCount;
        config.Near = renderInfo.RasterConfig->SmNear;
        config.Far = renderInfo.RasterConfig->SmFar;
        config.DirDist = renderInfo.RasterConfig->SmDirDist;
        config.DirLightDir = renderInfo.BackendConfig->DirLightDirection;
        config.IsAnimationEnabled = renderInfo.IsAnimationEnabled;
        m_shadowMapManager.Render(d3d, cmdList, heap, scene, config);
    }

    // AO Pass
    if (renderInfo.RasterConfig->FlagEnabledAmbientOcclusion && !isRayTracingEnabledGI)
    {
        cmdList->SetComputeRootSignature(m_rootSigGTAO.Get());
        cmdList->SetPipelineState(m_pipelineGTAO.GetPSO());

        CbvAO cbv{};
        XMStoreFloat4x4(&cbv.InvV, renderInfo.InvV);
        XMStoreFloat4x4(&cbv.InvP, renderInfo.InvP);
        XMStoreFloat4x4(&cbv.V, renderInfo.V);
        XMStoreFloat4x4(&cbv.P, P);
        cbv.NumPhiSamples = renderInfo.RasterConfig->AoPhiSamples;
        cbv.NumHemiSamples = renderInfo.RasterConfig->AoHemiSamples;
        cbv.HemiRadius = renderInfo.RasterConfig->AoHemiRadius;
        cbv.FrameIdx = renderInfo.FrameIndex;
        m_setGTAO.UpdateCBV(0, 0, &cbv);

        m_texAO.Transition(cmdList, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        m_setGTAO.TransitionAllSRVToShaderResource(cmdList);
        m_setGTAO.SetDescriptorTables_Compute(cmdList);

        DispatchOverRegion(cmdList, 16, m_texAO.GetDesc().Width, m_texAO.GetDesc().Height);
    }

    // ReSTIR Pass
    if (isRayTracingEnabled)
    {
        RestirConfig config{};
        config.EnabledDI = isRayTracingEnabledDI;
        config.EnabledGI = isRayTracingEnabledGI;
        config.EnabledSpatial = renderInfo.RasterConfig->RestirSpatialEnabled;
        config.EnabledTemporal = renderInfo.RasterConfig->RestirTemporalEnabled;
        config.ClearBuffers = renderInfo.RasterConfig->RestirClearBuffers;

        renderInfo.RasterConfig->RestirClearBuffers = false;

        m_restirBuffersDirty |= m_prevRestirDiEnabled != isRayTracingEnabledDI;
        m_restirBuffersDirty |= m_prevRestirGiEnabled != isRayTracingEnabledGI;
        m_prevRestirDiEnabled = isRayTracingEnabledDI;
        m_prevRestirGiEnabled = isRayTracingEnabledGI;

        if (m_restirBuffersDirty)
        {
            d3d->Flush();

            m_restirManager.UpdateBuffersAndPipelines(d3d->GetDevice(), &m_rootSigPT, m_compileArgs, config);

            m_setPT.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEFAULT, 5, m_restirManager.GetReservoirBufferDI(), m_restirManager.GetNumReservoirsDI(), sizeof(ReservoirDI));
            m_setPT.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEFAULT, 6, m_restirManager.GetReservoirBufferGI(), m_restirManager.GetNumReservoirsGI(), sizeof(ReservoirGI));
            m_setPT.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEFAULT, 7, m_restirManager.GetReservoirBufferPT(), m_restirManager.GetNumReservoirsPT(), sizeof(ReservoirPT));
            m_setPT.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEFAULT, 8, m_restirManager.GetContextsBuffer(), m_restirManager.GetNumContexts(), sizeof(ContextSSPoint));

            m_restirBuffersDirty = false;
        }

        {
            CbvPathTracingSettings settings{};
            settings.FrameIdx = renderInfo.FrameIndex;
            settings.CameraPositionWorld = renderInfo.Camera->GetPosition();
            XMStoreFloat4x4(&settings.InvV, renderInfo.InvV);
            XMStoreFloat4x4(&settings.InvP, renderInfo.InvP);

            if (renderInfo.PathTracerConfig->TrueRandomSeedMode)
                renderInfo.PathTracerConfig->Seed = std::rand();

            settings.Seed = renderInfo.PathTracerConfig->Seed;
            settings.MaxRayDepth = renderInfo.PathTracerConfig->MaxRayDepth;
            settings.MaxShadowRayDepth = renderInfo.PathTracerConfig->MaxShadowRayDepth;
            settings.RussianRouletteMinBounces = renderInfo.PathTracerConfig->RussianRouletteMinBounces;
            settings.SPP = renderInfo.PathTracerConfig->SPP;
            settings.FireflyThreshold = renderInfo.PathTracerConfig->FireFlyThreshold;
            settings.DirectNumSamples = renderInfo.PathTracerConfig->DirectNumSamples;

            float speedOfLight = renderInfo.PathTracerConfig->TransientSpeedOfLight;
            settings.TransientLightIdx = renderInfo.PathTracerConfig->TransientLightIndex;
            settings.TransientDistanceSinceStart = (renderInfo.PathTracerConfig->TransientTimeSinceStart) * speedOfLight;
            settings.TransientPulseDistance = (renderInfo.PathTracerConfig->TransientPulseDuration) * speedOfLight;

            settings.DirLightDirection = renderInfo.BackendConfig->DirLightDirection;
            settings.DirLightColor = renderInfo.BackendConfig->DirLightColor;
            settings.DirLightCosAngularRadius = 1.0f - renderInfo.BackendConfig->DirLightCosAngularRadius;
            settings.DirLightIntensity = renderInfo.BackendConfig->DirLightIntensity;

            settings.DofFocalDist = renderInfo.PathTracerConfig->DofFocalDist;
            settings.DofLensRadius = renderInfo.PathTracerConfig->DofLensRadius;

            settings.LsdBasePunctuals = renderInfo.LsdBasePunctuals;
            settings.LsdBaseEmissives = renderInfo.LsdBaseEmissives;
            settings.LsdCount = renderInfo.LsdCount;

            settings.NearPlane = Config::GetRender().NearPlane;
            settings.FarPlane = Config::GetRender().FarPlane;

            if (renderInfo.PathTracerConfig->FeatFlagEnabledCore(eCORE_JitterPerFrame)) // TODO
            {
                RngInfo rngInfo = InitializeRngInfo(hlsl::uint2(0,0), 0, renderInfo.FrameIndex, renderInfo.PathTracerConfig->Seed);
                settings.JitterPerFrame = XMFLOAT2(Rand01(rngInfo) - 0.5f, Rand01(rngInfo) - 0.5f);
            }
            else
                settings.JitterPerFrame = XMFLOAT2(0,0);

            settings.FrameDimensions = { Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight };
            settings.TexelSize = XMFLOAT2(1.0f / (float)settings.FrameDimensions.x, 1.0f / (float)settings.FrameDimensions.y);
            m_setPT.UpdateCBV(SPACE_B_DEFAULT, 0, &settings);
        }

        {
            CbvRestirSettings settings{};
            settings.TemporalConfidenceCapDI = renderInfo.PathTracerConfig->RestirTemporalConfidenceCapDI;
            settings.TemporalConfidenceCapGI = renderInfo.PathTracerConfig->RestirTemporalConfidenceCapGI;
            settings.TemporalConfidenceCapPT = renderInfo.PathTracerConfig->RestirTemporalConfidenceCapPT;
            settings.GenCandidatesCount = renderInfo.PathTracerConfig->RestirGenCandidatesCount;
            settings.TemporalNormalDivThreshold = renderInfo.PathTracerConfig->RestirTemporalNormalDivThreshold;
            settings.TemporalDepthDivThreshold = renderInfo.PathTracerConfig->RestirTemporalDepthDivThreshold;
            settings.SpatialNormalDivThreshold = renderInfo.PathTracerConfig->RestirSpatialNormalDivThreshold;
            settings.SpatialDepthDivThreshold = renderInfo.PathTracerConfig->RestirSpatialDepthDivThreshold;
            settings.SpatialNumSamples = renderInfo.PathTracerConfig->RestirSpatialNumSamples;
            settings.SpatialConfidenceCapDI = renderInfo.PathTracerConfig->RestirSpatialConfidenceCapDI;
            settings.SpatialConfidenceCapGI = renderInfo.PathTracerConfig->RestirSpatialConfidenceCapGI;
            settings.SpatialConfidenceCapPT = renderInfo.PathTracerConfig->RestirSpatialConfidenceCapPT;
            settings.SpatialRadius = renderInfo.PathTracerConfig->RestirSpatialRadius;
            settings.TemporalEnabled = renderInfo.RasterConfig->RestirTemporalEnabled;
            settings.SpatialEnabled = renderInfo.RasterConfig->RestirSpatialEnabled;
            m_setPT.UpdateCBV(SPACE_B_DEFAULT, 1, &settings);
        }

        cmdList->SetComputeRootSignature(m_rootSigPT.Get());
        heap->BindSceneTextures_Compute(cmdList, m_rootSigPT.GetParamIndexSrvBindless(0));
        m_setPT.TransitionAllSRVToShaderResource(cmdList);
        m_setPT.SetDescriptorTables_Compute(cmdList);

        m_restirManager.PrePasses(d3d, cmdList, config);
        m_restirManager.Bake(d3d, cmdList, config);
    }

    // Accumulation Pass (DI)
    if (isRayTracingEnabledDI)
    {
        cmdList->SetComputeRootSignature(m_rootSigAccum.Get());
        cmdList->SetPipelineState(m_pipelineAccum.GetPSO());

        m_texRestirDiAccum.Transition(cmdList, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

        m_setAccumDI.TransitionAllSRVToShaderResource(cmdList);
        m_setAccumDI.SetDescriptorTables_Compute(cmdList);

        DispatchOverRegion(cmdList, 16, Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight);

        // Copy Accum (TODO: Ping pong better?)
        {
            m_texRestirDiAccumPrev.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_DEST);
            m_texRestirDiAccum.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_SOURCE);
            m_texRestirDiAccumPrev.CopyTextureInto(cmdList, m_texRestirDiAccum.GetResource());
        }
    }

    if (isRayTracingEnabledGI)
    {
        cmdList->SetComputeRootSignature(m_rootSigAccum.Get());
        cmdList->SetPipelineState(m_pipelineAccum.GetPSO());

        m_texRestirGiAccum.Transition(cmdList, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

        m_setAccumGI.TransitionAllSRVToShaderResource(cmdList);
        m_setAccumGI.SetDescriptorTables_Compute(cmdList);

        DispatchOverRegion(cmdList, 16, Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight);

        // Copy Accum (TODO: Ping pong better?)
        {
            m_texRestirGiAccumPrev.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_DEST);
            m_texRestirGiAccum.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_SOURCE);
            m_texRestirGiAccumPrev.CopyTextureInto(cmdList, m_texRestirGiAccum.GetResource());
        }
    }

    // Copy gbuffer to prev pass
    if (isRayTracingEnabled)
    {
        m_texGBufferMatIdxPrev.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_DEST);
        renderInfo.GBufferPrePass->GetGBufferMaterialIdx()->Transition(cmdList, D3D12_RESOURCE_STATE_COPY_SOURCE);
        m_texGBufferMatIdxPrev.CopyTextureInto(cmdList, renderInfo.GBufferPrePass->GetGBufferMaterialIdx()->GetResource());

        m_texGBufferDepthPrev.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_DEST);
        renderInfo.GBufferPrePass->GetGBufferDepth()->Transition(cmdList, D3D12_RESOURCE_STATE_COPY_SOURCE);
        m_texGBufferDepthPrev.CopyTextureInto(cmdList, renderInfo.GBufferPrePass->GetGBufferDepth()->GetResource());
    }

    // Denoising Pass (DI)
    if (isRayTracingEnabledDI &&
        renderInfo.RasterConfig->ATrousNumIterationsDI > 0 &&
        renderInfo.RasterConfig->ATrousNumIterationsDI <= MAX_A_TROUS_ITERATIONS &&
        renderInfo.RasterConfig->IsATrousEnabled)
    {
        cmdList->SetComputeRootSignature(m_rootSigATrous.Get());
        cmdList->SetPipelineState(m_pipelineATrous.GetPSO());

        CbvFilterATrous cbv{};
        XMStoreFloat4x4(&cbv.InvV, renderInfo.InvV);
        XMStoreFloat4x4(&cbv.InvP, renderInfo.InvP);
        cbv.PhiC = renderInfo.RasterConfig->ATrousPhiCDI;
        cbv.PhiN = renderInfo.RasterConfig->ATrousPhiNDI;
        cbv.PhiP = renderInfo.RasterConfig->ATrousPhiPDI;

        D12Resource* dst = nullptr;

        for (uint32_t i = 0; i < renderInfo.RasterConfig->ATrousNumIterationsDI; i++)
        {
            dst = i % 2 == 0 ? &m_texPong : &m_texPing;

            dst->Transition(cmdList, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

            cbv.StepWidth = (1u << i);
            m_rootConstantsATrous.Bind_Compute(cmdList, &cbv);

            DescriptorSet& set = i == 0 ? m_setATrousFirstDI : m_setATrousAncillary[i];
            set.TransitionAllSRVToShaderResource(cmdList);
            set.SetDescriptorTables_Compute(cmdList);

            DispatchOverRegion(cmdList, 16, Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight);
        }

        if (dst)
        {
            m_texRestirDiAccum.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_DEST);
            dst->Transition(cmdList, D3D12_RESOURCE_STATE_COPY_SOURCE);
            m_texRestirDiAccum.CopyTextureInto(cmdList, dst->GetResource());
        }
    }

    // TODO: Separate params
    // Denoising Pass (GI)
    if (isRayTracingEnabledGI &&
        renderInfo.RasterConfig->ATrousNumIterationsGI > 0 &&
        renderInfo.RasterConfig->ATrousNumIterationsGI <= MAX_A_TROUS_ITERATIONS &&
        renderInfo.RasterConfig->IsATrousEnabled)
    {
        cmdList->SetComputeRootSignature(m_rootSigATrous.Get());
        cmdList->SetPipelineState(m_pipelineATrous.GetPSO());

        CbvFilterATrous cbv{};
        XMStoreFloat4x4(&cbv.InvV, renderInfo.InvV);
        XMStoreFloat4x4(&cbv.InvP, renderInfo.InvP);
        cbv.PhiC = renderInfo.RasterConfig->ATrousPhiCGI;
        cbv.PhiN = renderInfo.RasterConfig->ATrousPhiNGI;
        cbv.PhiP = renderInfo.RasterConfig->ATrousPhiPGI;

        D12Resource* dst = nullptr;

        for (uint32_t i = 0; i < renderInfo.RasterConfig->ATrousNumIterationsGI; i++)
        {
            dst = i % 2 == 0 ? &m_texPong : &m_texPing;

            dst->Transition(cmdList, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

            cbv.StepWidth = (1u << i);
            m_rootConstantsATrous.Bind_Compute(cmdList, &cbv);

            DescriptorSet& set = i == 0 ? m_setATrousFirstGI : m_setATrousAncillary[i];
            set.TransitionAllSRVToShaderResource(cmdList);
            set.SetDescriptorTables_Compute(cmdList);

            DispatchOverRegion(cmdList, 16, Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight);
        }

        if (dst)
        {
            m_texRestirGiAccum.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_DEST);
            dst->Transition(cmdList, D3D12_RESOURCE_STATE_COPY_SOURCE);
            m_texRestirGiAccum.CopyTextureInto(cmdList, dst->GetResource());
        }
    }

    // Lighting Pass
    {
        {
            m_setLighting.TransitionAllSRVToShaderResource(cmdList);

            cmdList->SetComputeRootSignature(m_rootSigLighting.Get());
            cmdList->SetPipelineState(m_pipelineLighting.GetPSO());

            heap->BindSceneTextures_Compute(cmdList, m_rootSigLighting.GetParamIndexSrvBindless(0));
            if (m_shadowMapManager.GetHeapBasePoint() != UINT_MAX)
                heap->BindBindless_Compute(cmdList, m_shadowMapManager.GetHeapBasePoint(), m_rootSigLighting.GetParamIndexSrvBindless(1));
        }

        const XMFLOAT2 frameDimensions = XMFLOAT2(Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight);

        CbvForward settings{};
        settings.CameraPosition = renderInfo.Camera->GetPosition();
        settings.FrameIdx = renderInfo.FrameIndex;
        settings.DirLightDir = renderInfo.BackendConfig->DirLightDirection;
        settings.MaxCubemapMipMaps = renderInfo.EnvironmentMap->GetCubemap()->GetDesc().MipLevels;
        settings.TexelSize = XMFLOAT2(1.0f / frameDimensions.x, 1.0f / frameDimensions.y);
        settings.JitterPerFrame = frameJitter;
        settings.NearPlane = Config::GetRender().NearPlane;
        settings.FarPlane = Config::GetRender().FarPlane;
        XMStoreFloat4x4(&settings.InvV, XMMatrixInverse(nullptr, renderInfo.V));
        XMStoreFloat4x4(&settings.InvP, XMMatrixInverse(nullptr, P));
        settings.Flags = RasterFlags::eNone;
        RasterFlagSet(settings.Flags, RasterFlags::eEnvironmentMap, renderInfo.RasterConfig->FlagEnabledEnvironmentMap);
        RasterFlagSet(settings.Flags, RasterFlags::ePunctualLights, renderInfo.RasterConfig->FlagEnabledPunctualLights);
        RasterFlagSet(settings.Flags, RasterFlags::eDirectionalLight, renderInfo.RasterConfig->FlagEnabledDirectionalLight);
        RasterFlagSet(settings.Flags, RasterFlags::eShadowMaps, renderInfo.RasterConfig->FlagEnabledShadowMaps);
        RasterFlagSet(settings.Flags, RasterFlags::eAmbient, renderInfo.RasterConfig->FlagEnabledAmbient);
        RasterFlagSet(settings.Flags, RasterFlags::eAmbientOcclusion, renderInfo.RasterConfig->FlagEnabledAmbientOcclusion);
        RasterFlagSet(settings.Flags, RasterFlags::eRayTracedDI, isRayTracingEnabledDI);
        RasterFlagSet(settings.Flags, RasterFlags::eRayTracedGI, isRayTracingEnabledGI);
        m_setLighting.UpdateCBV(0, 0, &settings);

        CbvShadowMapSample cbvShadow{};
        XMStoreFloat4x4(&cbvShadow.ShadowMatrices[0], m_shadowMapManager.GetShadowMatrix(0));
        XMFLOAT2 dim = m_shadowMapManager.GetShadowDimensions(0);
        cbvShadow.TexelSize = XMFLOAT2(1.0f / dim.x, 1.0f / dim.y);
        cbvShadow.BiasDepthDistant = renderInfo.RasterConfig->SmBiasDepthDistant;
        cbvShadow.BiasDepthPoint = renderInfo.RasterConfig->SmBiasDepthPoint;
        cbvShadow.CascadeCount = renderInfo.RasterConfig->SmCascadeCount;
        cbvShadow.NormalBiasDistant = renderInfo.RasterConfig->SmBiasNormalDistant;
        cbvShadow.NormalBiasPoint = renderInfo.RasterConfig->SmBiasNormalPoint;
        cbvShadow.PcfSampleCount = renderInfo.RasterConfig->SmPcfCount;
        cbvShadow.PcfRadius = renderInfo.RasterConfig->SmPcfRadius;
        auto poissonDisc = m_shadowMapManager.GetPoissonSamples();
        for (uint32_t i = 0; i < POISSON_DISC_COUNT; i++)
        {
            cbvShadow.PoissonDisc[i].x = poissonDisc[i*2+0].x;
            cbvShadow.PoissonDisc[i].y = poissonDisc[i*2+0].y;
            cbvShadow.PoissonDisc[i].z = poissonDisc[i*2+1].x;
            cbvShadow.PoissonDisc[i].w = poissonDisc[i*2+1].y;
        }
        m_setLighting.UpdateCBV(0, 1, &cbvShadow);

        m_setLighting.SetDescriptorTables_Compute(cmdList);

        DispatchOverRegion(cmdList, 16, m_texPrimal.GetDesc().Width, m_texPrimal.GetDesc().Height);
    }

    D12Resource* finalHdrOutput = &m_texPrimal;

    // Bloom Pass
    if (renderInfo.RasterConfig->IsBloomEnabled)
    {
        cmdList->SetComputeRootSignature(m_rootSigBloom.Get());

        CbvFilterBloom cbv{};
        cbv.Radius = renderInfo.RasterConfig->BloomRadius;

        for (int i = 0; i < renderInfo.RasterConfig->BloomDownsampleCount; i++)
        {
            D12Resource& src = i == 0 ? m_texPrimal : m_texBloom[i];
            D12Resource& dst = m_texBloom[i+1];

            m_rootConstantsBloom.Bind_Compute(cmdList, &cbv);

            m_setBloomDown[i].SetSRV_Tex2D(d3d->GetDevice(), 0, 0, &src, src.GetDesc().Format);
            m_setBloomDown[i].SetUAV_Tex2D(d3d->GetDevice(), 0, 0, &dst, dst.GetDesc().Format);

            cmdList->SetPipelineState(m_pipelineBloomDownsample.GetPSO());
            dst.Transition(cmdList, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            m_setBloomDown[i].TransitionAllSRVToShaderResource(cmdList);
            m_setBloomDown[i].SetDescriptorTables_Compute(cmdList);

            DispatchOverRegion(cmdList, 16, dst.GetDesc().Width, dst.GetDesc().Height);
        }

        for (int i = static_cast<int>(renderInfo.RasterConfig->BloomDownsampleCount); i > 0; i--)
        {
            D12Resource& src = m_texBloom[i];
            D12Resource& dst = m_texBloom[i-1];

            m_rootConstantsBloom.Bind_Compute(cmdList, &cbv);

            m_setBloomUp[i].SetSRV_Tex2D(d3d->GetDevice(), 0, 0, &src, src.GetDesc().Format);
            m_setBloomUp[i].SetUAV_Tex2D(d3d->GetDevice(), 0, 0, &dst, dst.GetDesc().Format);

            cmdList->SetPipelineState(m_pipelineBloomUpsample.GetPSO());
            dst.Transition(cmdList, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            m_setBloomUp[i].TransitionAllSRVToShaderResource(cmdList);
            m_setBloomUp[i].SetDescriptorTables_Compute(cmdList);

            DispatchOverRegion(cmdList, 16, dst.GetDesc().Width, dst.GetDesc().Height);
        }
    }

    // Post-Process
    {
        GPU_SCOPE(cmdList, "Post Process");

        m_texOutputRgba8Unorm.Transition(cmdList, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

        cmdList->SetPipelineState(m_pipelinePostProcess.GetPSO());
        cmdList->SetComputeRootSignature(m_rootSigPostProcess.Get());

        if (m_setPostProcess.GetSRV(0, 0) != finalHdrOutput)
        {
            d3d->Flush();
            m_setPostProcess.SetSRV_Tex2D(d3d->GetDevice(), 0, 0, finalHdrOutput, finalHdrOutput->GetDesc().Format);
            m_setPostProcess.SetSRV_Tex2D(d3d->GetDevice(), 0, 1, &m_texBloom[0], m_texBloom[0].GetDesc().Format);
        }

        CbvPostProcessing cbv{};
        cbv.ToneMapWhitePoint = renderInfo.BackendConfig->PostProcessWhitePoint;
        cbv.Exposure = renderInfo.BackendConfig->PostProcessExposure;
        cbv.BloomBlendFraction = renderInfo.RasterConfig->IsBloomEnabled ? renderInfo.BackendConfig->PostProcessBloomBlendFraction : 0.0f;
        cbv.PostProcessingEnabled = renderInfo.RasterConfig->IsPostProcessingEnabled;
        m_setPostProcess.UpdateCBV(0, 0, &cbv);

        m_setPostProcess.TransitionAllSRVToShaderResource(cmdList);
        m_setPostProcess.SetDescriptorTables_Compute(cmdList);

        DispatchOverRegion(cmdList, 16, Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight);
    }

    // Copy to RTV
    {
        GPU_SCOPE(cmdList, "Copy Output to RTV");

        {
            GPU_SCOPE(cmdList, "Copy to RTV");

            m_texOutputRgba8Unorm.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_SOURCE);
            RTV->Transition(cmdList, D3D12_RESOURCE_STATE_COPY_DEST);

            RTV->CopyTextureInto(cmdList, m_texOutputRgba8Unorm.GetResource(), Config::GetSystem().WindowAppGuiWidth);
        }
    }
}

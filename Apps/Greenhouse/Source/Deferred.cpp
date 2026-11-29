//
// Created by fiona on 01/06/2026.
//

#include "System/pch.h"
#include "Deferred.h"

#include <numeric>

#include "Greenhouse.h"
#include "Debug/GPUEventScoped.h"
#include "HWI/Heap.h"
#include "Raster/Utils/ShadowMapPuncInfo.h"
#include "Scene/Scene.h"
#include "System/FileHelper.h"
#include "System/HighResolutionClock.h"
#include "System/TextureLoader.h"
#include "Utils/D3DUtils.h"
#include "Utils/Random.h"

void Deferred::Init(D3D* d3d, Heap* heap, UploadHeap* uploadHeapCBV)
{
    IRenderBackend::Init(d3d, heap, uploadHeapCBV);

    m_texPrimal.Init_Tex2D("Tex Primal", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    m_texPing.Init_Tex2D("Tex Ping", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    m_texPong.Init_Tex2D("Tex Pong", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    m_texOutputRgba8Unorm.Init_Tex2D("Tex Output", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);

    m_gbufferPrePass.Init(d3d, heap, uploadHeapCBV);

    std::vector<std::string> compileArgs;
    if (Config::GetRender().DepthBufferType == DepthBufferType::eReversed)
        compileArgs.emplace_back("-DUSING_REVERSED_Z");

    constexpr FeatFlagsCORE featFlagsCore = static_cast<FeatFlagsCORE>(eCORE_Transmission);
    constexpr FeatFlagsADV featFlagsAdv = static_cast<FeatFlagsADV>(eADV_None);

    for (int i = 0; i < FEAT_FLAG_COUNT_CORE; i++)
    {
        const FEAT_FLAG_TYPE_CORE flagValue = 1u << i;
        compileArgs.emplace_back("-DFEAT_FLAG_VALUE_CORE_" + std::string(s_featFlagNamesCORE[i]) + "=" + std::to_string(flagValue));

        const bool enabled = (featFlagsCore & flagValue);
        compileArgs.emplace_back("-DFEAT_FLAG_ENABLED_CORE_" + std::string(s_featFlagNamesCORE[i]) + "=" + std::to_string(enabled));
    }
    for (int i = 0; i < FEAT_FLAG_COUNT_ADV; i++)
    {
        const FEAT_FLAG_TYPE_ADV flagValue = 1u << i;
        compileArgs.emplace_back("-DFEAT_FLAG_VALUE_ADV_" + std::string(s_featFlagNamesADV[i]) + "=" + std::to_string(flagValue));

        const bool enabled = (featFlagsAdv & flagValue);
        compileArgs.emplace_back("-DFEAT_FLAG_ENABLED_ADV_" + std::string(s_featFlagNamesADV[i]) + "=" + std::to_string(enabled));
    }
    for (int i = 0; i < FEAT_FLAG_COUNT_DBG; i++)
    {
        const FEAT_FLAG_TYPE_DBG flagValue = 1u << i;
        compileArgs.emplace_back("-DFEAT_FLAG_VALUE_DBG_" + std::string(s_featFlagNamesDBG[i]) + "=" + std::to_string(flagValue));

        compileArgs.emplace_back("-DFEAT_FLAG_ENABLED_DBG_" + std::string(s_featFlagNamesDBG[i]) + "=0");
    }

    compileArgs.emplace_back("-DFEAT_FLAGS_ALL_CORE=" + std::to_string(featFlagsCore));
    compileArgs.emplace_back("-DFEAT_FLAGS_ALL_ADV=" + std::to_string(featFlagsAdv));

    // Lighting Pass
    {
        D3D12_STATIC_SAMPLER_DESC samplers[2] = {};
        InitializeSamplerLinearWrap(&samplers[0], 0);
        InitializeSamplerPointClamp(&samplers[1], 1);

        m_rootSigLighting.AddCbvRange(0, 2);
        m_rootSigLighting.AddSrvRange(0, 12);
        m_rootSigLighting.AddUavRange(0, 1);
        m_rootSigLighting.AddSrvRangeBindless(1);
        m_rootSigLighting.AddSrvRangeBindless(2);
        m_rootSigLighting.AddSrvRangeBindless(3);
        m_rootSigLighting.Init(d3d->GetDevice(), samplers, _countof(samplers));

        m_setLighting.Init(heap);
        m_setLighting.AddBindlessSrv(1);
        m_setLighting.AddCBV(d3d->GetDevice(), 0, sizeof(CbvForward), uploadHeapCBV);
        m_setLighting.AddCBV(d3d->GetDevice(), 0, sizeof(CbvShadowMapSample), uploadHeapCBV);

        V(m_pipelineLighting.InitCompute(d3d->GetDevice(), "Raster/DeferredLightingCS.hlsl", m_rootSigLighting.Get(), compileArgs));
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

        V(m_pipelineBloomDownsample.InitCompute(d3d->GetDevice(), "Filters/BloomDownsampleCS.hlsl", m_rootSigBloom.Get(), compileArgs));
        V(m_pipelineBloomUpsample.InitCompute(d3d->GetDevice(), "Filters/BloomUpsampleCS.hlsl", m_rootSigBloom.Get(), compileArgs));
    }

    // AO
    {
        m_rootSigGTAO.AddCbvRange(0, 1);
        m_rootSigGTAO.AddSrvRange(0, 2);
        m_rootSigGTAO.AddUavRange(0, 1);
        m_rootSigGTAO.Init(d3d->GetDevice());

        m_setGTAO.Init(heap);
        m_setGTAO.AddCBV(d3d->GetDevice(), 0, sizeof(CbvAO), uploadHeapCBV);

        V(m_pipelineGTAO.InitCompute(d3d->GetDevice(), "Compute/GTAOCS.hlsl", m_rootSigGTAO.Get(), compileArgs));

        m_texAO.Init_Tex2D("AO", d3d->GetDevice(), Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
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

        V(m_pipelinePostProcess.InitCompute(d3d->GetDevice(), "Raster/PostProcessCS.hlsl", m_rootSigPostProcess.Get(), compileArgs));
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

void Deferred::LoadSceneData(D3D* d3d, Scene* scene, Heap* heap, UploadHeap* uploadHeapCBV, EnvironmentMap* envMap, LightImportanceSampler* lightImportanceSampler, GBufferPrePass* gbuffer, const bool isAnimationEnabled)
{
    IRenderBackend::LoadSceneData(d3d, scene, heap, uploadHeapCBV, envMap, lightImportanceSampler, gbuffer, isAnimationEnabled);

    {
        m_rtasBuilder.FlushAndBuild(d3d, scene, isAnimationEnabled);
    }

    if (!envMap->GetCubemap()->IsInitialized() || m_currentPanoFilepath != envMap->GetCurrentPanoFilepath())
    {
        envMap->InitCubemap(d3d, heap);
        m_skybox.UpdateDescriptorSet(d3d->GetDevice(), envMap->GetCubemap(), heap, uploadHeapCBV);
        m_skybox.GenerateIrradianceMap(d3d, heap);

        m_currentPanoFilepath = envMap->GetCurrentPanoFilepath();
    }

    m_shadowMapManager.LoadSceneData(d3d, heap, scene);

    m_setLighting.SetSRV_Buffer (d3d->GetDevice(), 0, 0, &scene->GPU.MegaBufferMaterials, scene->CPU.MegaBufferMaterialsCount, sizeof(Material));
    m_setLighting.SetSRV_Buffer (d3d->GetDevice(), 0, 1, &scene->GPU.MegaBufferPunctualLights, scene->CPU.MegaBufferPunctualLightsCount, sizeof(PunctualLight));
    m_setLighting.SetSRV_Buffer (d3d->GetDevice(), 0, 2, m_shadowMapManager.GetShadowMapPuncInfo(), scene->CPU.MegaBufferPunctualLightsCount, sizeof(ShadowMapPuncInfo));
    m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 3, &m_brdfIntMap, m_brdfIntMap.GetDesc().Format);
    m_setLighting.SetSRV_Cubemap(d3d->GetDevice(), 0, 4, envMap->GetCubemap(), envMap->GetCubemap()->GetDesc().Format);
    m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 5, m_shadowMapManager.GetShadowMapDir(), SHADOW_MAP_FORMAT_DEPTH_SRV);
    m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 6, m_gbufferPrePass.GetGBufferMaterialIdx(), GBUFFER_FORMAT_MAT_IDX);
    m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 7, m_gbufferPrePass.GetGBufferNormalsUv(), GBUFFER_FORMAT_NORMALS_UV);
    m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 8, m_gbufferPrePass.GetGBufferDepth(), GBUFFER_FORMAT_DEPTH_SRV);
    m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 9, m_gbufferPrePass.GetGBufferMv(), GBUFFER_FORMAT_MV);
    m_setLighting.SetSRV_Tex2D  (d3d->GetDevice(), 0, 10, &m_texAO, m_texAO.GetDesc().Format);
    m_setLighting.SetSRV_Cubemap(d3d->GetDevice(), 0, 11, m_skybox.GetIrradianceMap(), m_skybox.GetIrradianceMap()->GetDesc().Format);
    m_setLighting.SetUAV_Tex2D  (d3d->GetDevice(), 0, 0, &m_texPrimal, m_texPrimal.GetDesc().Format);

    m_gbufferPrePass.LoadSceneData(d3d, scene);

    m_setGTAO.SetSRV_Tex2D(d3d->GetDevice(), 0, 0, m_gbufferPrePass.GetGBufferDepth(), GBUFFER_FORMAT_DEPTH_SRV);
    m_setGTAO.SetSRV_Tex2D(d3d->GetDevice(), 0, 1, m_gbufferPrePass.GetGBufferNormalsUv(), GBUFFER_FORMAT_NORMALS_UV);
    m_setGTAO.SetUAV_Tex2D(d3d->GetDevice(), 0, 0, &m_texAO, m_texAO.GetDesc().Format);
}

void Deferred::Update(D3D* d3d, Heap* heap, TimeArgs timeArgs)
{
}

void Deferred::PostUpdate(D3D* d3d, const GreenHouseRenderInfo& renderInfo)
{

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

    m_gbufferPrePass.Render(cmdList, scene, renderInfo, &m_renderOrder);

    // AO Pass
    if (renderInfo.RasterConfig->FlagEnabledAmbientOcclusion)
    {
        cmdList->SetComputeRootSignature(m_rootSigGTAO.Get());
        cmdList->SetPipelineState(m_pipelineGTAO.GetPSO());

        CbvAO cbv{};
        XMStoreFloat4x4(&cbv.InvV, XMMatrixInverse(nullptr, renderInfo.V));
        XMStoreFloat4x4(&cbv.InvP, XMMatrixInverse(nullptr, P));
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
    {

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
        settings.Flags = ForwardFlags::eNone;
        settings.TexelSize = XMFLOAT2(1.0f / frameDimensions.x, 1.0f / frameDimensions.y);
        settings.JitterPerFrame = frameJitter;
        settings.NearPlane = Config::GetRender().NearPlane;
        settings.FarPlane = Config::GetRender().FarPlane;
        XMStoreFloat4x4(&settings.InvV, XMMatrixInverse(nullptr, renderInfo.V));
        XMStoreFloat4x4(&settings.InvP, XMMatrixInverse(nullptr, P));
        ForwardFlagSet(settings.Flags, ForwardFlags::eEnvironmentMap, renderInfo.RasterConfig->FlagEnabledEnvironmentMap);
        ForwardFlagSet(settings.Flags, ForwardFlags::ePunctualLights, renderInfo.RasterConfig->FlagEnabledPunctualLights);
        ForwardFlagSet(settings.Flags, ForwardFlags::eDirectionalLight, renderInfo.RasterConfig->FlagEnabledDirectionalLight);
        ForwardFlagSet(settings.Flags, ForwardFlags::eShadowMaps, renderInfo.RasterConfig->FlagEnabledShadowMaps);
        ForwardFlagSet(settings.Flags, ForwardFlags::eAmbient, renderInfo.RasterConfig->FlagEnabledAmbient);
        ForwardFlagSet(settings.Flags, ForwardFlags::eAmbientOcclusion, renderInfo.RasterConfig->FlagEnabledAmbientOcclusion);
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

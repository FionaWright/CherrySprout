//
// Created by fionaw on 01/06/2026.
//

#include "System/pch.h"
#include "PathTracer.h"

#include "Greenhouse.h"
#include "Debug/GPUEventScoped.h"
#include "PathTracing/Spaces.h"
#include "PathTracing/ReSTIR/Structs.h"
#include "Utils/CBVs.h"
#include "Scene/InstanceData.h"
#include "System/HighResolutionClock.h"
#include "Utils/ConstantsCpp.h"
#include "Utils/D3DUtils.h"
#include "Utils/Helper.h"
#include "Utils/Debug/DebugID.h"
#include "Utils/Debug/DebugStructs.h"
#include "Utils/MathUtils.h"
#include "Utils/Random.h"

#if !NDEBUG
#include "Debug/Profiler.h"
#endif

void PathTracer::Init(D3D* d3d, Heap* heap, UploadHeap* uploadHeapCBV)
{
    IRenderBackend::Init(d3d, heap, uploadHeapCBV);

    CherryPrint("Initializing Path-Tracer...");

    {
        D3D12_RESOURCE_DESC desc = {};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        //desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.Format = DXGI_FORMAT_R32G32B32A32_FLOAT; // TODO: Only necessary for GDPT?
        desc.Width = Config::GetSystem().RtvWidth;
        desc.Height = Config::GetSystem().RtvHeight;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.SampleDesc.Count = 1;
        m_primal.Release();
        m_primal.Init("Primal", d3d->GetDevice(), desc, D3D12_RESOURCE_STATE_COMMON);
    }

    {
        D3D12_RESOURCE_DESC desc = {};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.Width = Config::GetSystem().RtvWidth;
        desc.Height = Config::GetSystem().RtvHeight;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.SampleDesc.Count = 1;
        m_outputRgba8Unorm.Release();
        m_outputRgba8Unorm.Init("Output", d3d->GetDevice(), desc, D3D12_RESOURCE_STATE_COMMON);
    }

#if CHERRY_DEBUG_FEATURES_ENABLED
    if (!m_debugManager.IsInitialized())
        m_debugManager.Init(d3d, heap);
#endif

    if (!m_rootSig.Get())
    {
        D3D12_STATIC_SAMPLER_DESC samplers[2] = {};
        InitializeSamplerLinearClamp(&samplers[0], 0);
        InitializeSamplerLinearWrap(&samplers[1], 1);
        m_rootSig.AddCbvRange(SPACE_B_DEFAULT, 2);
        m_rootSig.AddCbvRange(SPACE_B_DEBUG, 1);
        m_rootSig.AddSrvRange(SPACE_T_DEFAULT, 20);
        m_rootSig.AddSrvRange(SPACE_T_PATH_GUIDING, 3);
        m_rootSig.AddUavRange(SPACE_U_DEFAULT, 8);
        m_rootSig.AddUavRange(SPACE_U_DEBUG, 4);
        m_rootSig.AddUavRange(SPACE_U_RESTIR, 4);
        m_rootSig.AddSrvRangeBindless(SPACE_T_SCENE_TEXTURES);
        m_rootSig.Init(d3d->GetDevice(), samplers, _countof(samplers));
    }

    if (!m_rootSigPostProcess.Get())
    {
        m_rootSigPostProcess.AddCbvRange(0, 1);
        m_rootSigPostProcess.AddSrvRange(0, 1);
        m_rootSigPostProcess.AddUavRange(0, 1);
        m_rootSigPostProcess.Init(d3d->GetDevice());
        m_setPostProcess.Init(heap);
        m_setPostProcess.AddCBV(d3d->GetDevice(), 0, sizeof(CbvPostProcessing), uploadHeapCBV);
        m_setPostProcess.SetUAV_Tex2D(d3d->GetDevice(), 0, 0, &m_outputRgba8Unorm, m_outputRgba8Unorm.GetDesc().Format);
    }

    auto featFlagsCore = s_defaultFeatFlagsCORE;
    auto featFlagsAdv = s_defaultFeatFlagsADV;

    PathTracingDebugInfo debugInfo = PathTracingDebugInfo();
#if CHERRY_DEBUG_FEATURES_ENABLED
    Config::SetBoolFromArg(&debugInfo.FeatFlagQuickSwitchEnabled, "--cbvFlagMode");
    debugInfo.FlagsDebug = s_defaultFeatFlagsDBG;
    if (debugInfo.FeatFlagQuickSwitchEnabled)
    {
        featFlagsCore = s_defaultFeatFlagsCOREQS;
        featFlagsAdv = s_defaultFeatFlagsADVQS;
        debugInfo.FlagsDebug = s_defaultFeatFlagsDBGQS;
    }
#endif

    m_gradientManager.Init(d3d);
    m_restirManager.Init(d3d->GetDevice(), GetFeatFlag(featFlagsAdv, eADV_AreaRestir));
    m_guidingManager.Init(d3d, heap);

    bool runGuidingFrame0 = false;
    Config::SetBoolFromArg(&runGuidingFrame0, "--runGuidingFrame0");
    m_guidingState = runGuidingFrame0 ? PathGuidingState::eRunPathTrace : PathGuidingState::eIdle;
    Config::SetBoolFromArg(&m_guidingCrashOnException, "--guidingCrashOnException");
    Config::SetBoolFromArg(&m_isGuidingSpatialUpdateEnabled, "--isGuidingSpatialUpdateEnabled");
    Config::SetBoolFromArg(&m_isGuidingDirUpdateEnabled, "--isGuidingDirUpdateEnabled");

    UpdatePipeline(d3d->GetDevice(),
                   featFlagsCore,
                   featFlagsAdv,
                   debugInfo,
                   s_defaultBxdfMode, s_defaultMMType);

    m_set.Init         (heap);
    m_set.AddBindlessSrv(SPACE_T_SCENE_TEXTURES);
    m_set.AddCBV       (d3d->GetDevice(), SPACE_B_DEFAULT, sizeof(CbvPathTracingSettings), uploadHeapCBV);
    m_set.AddCBV       (d3d->GetDevice(), SPACE_B_DEFAULT, sizeof(CbvRestirSettings), uploadHeapCBV);

#if CHERRY_DEBUG_FEATURES_ENABLED
    m_set.AddCBV       (d3d->GetDevice(), SPACE_B_DEBUG, sizeof(CbvPathTracingDebugSettings), uploadHeapCBV);
#endif

    CherryPrint("Path-Tracer Initialized");
}

void PathTracer::LoadSceneData(D3D* d3d, UploadHeap* uploadHeapCBV, GreenHouseRenderInfo& renderInfo)
{
    IRenderBackend::LoadSceneData(d3d, uploadHeapCBV, renderInfo);

    CherryPrint("PathTracer: LoadSceneData");

    Scene* scene = renderInfo.Scene;

    {
        m_rtasBuilder.FlushAndBuild(d3d, scene, renderInfo.IsAnimationEnabled);
    }

    m_guidingManager.ResetTrees(d3d, renderInfo.Scene);

    m_set.SetUAV_Tex2D (d3d->GetDevice(), SPACE_U_DEFAULT, 0, &m_primal, m_primal.GetDesc().Format);
    m_set.SetUAV_Tex2D (d3d->GetDevice(), SPACE_U_DEFAULT, 1, m_gradientManager.GetGradientXF(), m_gradientManager.GetGradientXF()->GetDesc().Format);
    m_set.SetUAV_Tex2D (d3d->GetDevice(), SPACE_U_DEFAULT, 2, m_gradientManager.GetGradientXB(), m_gradientManager.GetGradientXB()->GetDesc().Format);
    m_set.SetUAV_Tex2D (d3d->GetDevice(), SPACE_U_DEFAULT, 3, m_gradientManager.GetGradientYF(), m_gradientManager.GetGradientYF()->GetDesc().Format);
    m_set.SetUAV_Tex2D (d3d->GetDevice(), SPACE_U_DEFAULT, 4, m_gradientManager.GetGradientYB(), m_gradientManager.GetGradientYB()->GetDesc().Format);
    m_set.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEFAULT, 5, m_guidingManager.GetSdUpdateList(), m_guidingManager.GetDirDistCount(), sizeof(SdTreeUpdate));
    m_set.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEFAULT, 6, m_guidingManager.GetDirDistUpdateList(), DIR_DIST_MAX_UPDATES, sizeof(DirDistUpdate));
    m_set.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEFAULT, 7, m_guidingManager.GetLinearAllocator(), 1, sizeof(LinearAllocator));

    const size_t reservoirSizeDI = renderInfo.PathTracerConfig->FeatFlagEnabledAdv(eADV_AreaRestir) ? sizeof(ReservoirDI_Area) : sizeof(ReservoirDI);
    const size_t reservoirSizeGI = renderInfo.PathTracerConfig->FeatFlagEnabledAdv(eADV_AreaRestir) ? sizeof(ReservoirGI_Area) : sizeof(ReservoirGI);
    const size_t reservoirSizePT = renderInfo.PathTracerConfig->FeatFlagEnabledAdv(eADV_AreaRestir) ? sizeof(ReservoirPT_Area) : sizeof(ReservoirPT);

    m_set.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_RESTIR, 0, m_restirManager.GetReservoirBufferDI(), m_restirManager.GetNumReservoirsDI(), reservoirSizeDI);
    m_set.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_RESTIR, 1, m_restirManager.GetReservoirBufferGI(), m_restirManager.GetNumReservoirsGI(), reservoirSizeGI);
    m_set.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_RESTIR, 2, m_restirManager.GetReservoirBufferPT(), m_restirManager.GetNumReservoirsPT(), reservoirSizePT);
    m_set.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_RESTIR, 3, m_restirManager.GetContextsBuffer(), m_restirManager.GetNumContexts(), sizeof(ContextSSPoint));

#if CHERRY_DEBUG_FEATURES_ENABLED
    m_set.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEBUG, 0, m_debugManager.GetBufferGPUErrorInfoRW(), _countof(s_debugIdList), sizeof(DebugErrorInfo));
    m_set.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEBUG, 1, m_debugManager.GetBufferPathDumpRW(), MAX_RAY_DEPTH, sizeof(RayDump));
    m_set.SetUAV_ByteAddressBuffer(d3d->GetDevice(), SPACE_U_DEBUG, 2, m_debugManager.GetBufferPathDumpOCRW(), MAX_RAY_DEPTH * sizeof(DebugOutputStruct));
    m_set.SetUAV_ByteAddressBuffer(d3d->GetDevice(), SPACE_U_DEBUG, 3, m_debugManager.GetBufferPerPixelMutex(), Config::GetSystem().RtvHeight * Config::GetSystem().RtvWidth * sizeof(uint32_t));
#endif

    D12Resource* vertexBuffer = renderInfo.IsAnimationEnabled ? &scene->GPU.MegaBufferVertexSkinned : &scene->GPU.MegaBufferVertexBind;

    m_set.SetSRV_RTAS  (d3d->GetDevice(), SPACE_T_DEFAULT, 0, m_rtasBuilder.GetRtasResource());
    m_set.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 1, vertexBuffer, scene->CPU.MegaBufferVertexCount, sizeof(Vertex));
    m_set.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 2, &scene->GPU.MegaBufferIndex, scene->CPU.MegaBufferIndexCount / 3, sizeof(uint32_t) * 3);
    m_set.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 3, &scene->GPU.MegaBufferInstanceData, scene->CPU.ObjectCount, sizeof(InstanceData));
    m_set.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 4, &scene->GPU.MegaBufferMaterials, scene->CPU.MegaBufferMaterialsCount, sizeof(Material));
    m_set.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 5, &scene->GPU.MegaBufferPunctualLights, scene->CPU.MegaBufferPunctualLightsCount, sizeof(PunctualLight));

    m_set.SetSRV_Tex2D (d3d->GetDevice(), SPACE_T_DEFAULT, 6, renderInfo.EnvironmentMap->GetEA(), renderInfo.EnvironmentMap->GetEA()->GetDesc().Format);

    if (renderInfo.LightImportanceSampler->IsInitialized())
    {
        const size_t lsdStride = renderInfo.LightImportanceSampler->IsLsdAliasTable() ? sizeof(AliasEntry) : sizeof(ProbabilityDistributionSample);

        m_set.SetSRV_Tex2D(d3d->GetDevice(), SPACE_T_DEFAULT, 7, renderInfo.LightImportanceSampler->GetEnvMapPdf(), renderInfo.LightImportanceSampler->GetEnvMapPdf()->GetDesc().Format);
        m_set.SetSRV_Tex2D(d3d->GetDevice(), SPACE_T_DEFAULT, 8, renderInfo.LightImportanceSampler->GetEnvMapCdfConditional(), renderInfo.LightImportanceSampler->GetEnvMapCdfConditional()->GetDesc().Format);
        m_set.SetSRV_Tex1D(d3d->GetDevice(), SPACE_T_DEFAULT, 9, renderInfo.LightImportanceSampler->GetEnvMapCdfMarginal(), renderInfo.LightImportanceSampler->GetEnvMapCdfMarginal()->GetDesc().Format);
        m_set.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 10, renderInfo.LightImportanceSampler->GetEmissiveToInstanceMap(), renderInfo.LightImportanceSampler->GetMaxEmissiveCount(), sizeof(uint32_t));
        m_set.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 11, renderInfo.LightImportanceSampler->GetInstanceToEmissiveMap(), scene->CPU.ObjectCount, sizeof(int32_t));
        m_set.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_DEFAULT, 12, renderInfo.LightImportanceSampler->GetLightsCdf(), renderInfo.LightImportanceSampler->GetMaxLsdCount(), lsdStride);
    }

    m_set.SetSRV_Tex2D(d3d->GetDevice(), SPACE_T_DEFAULT, 13, renderInfo.GBufferPrePass->GetGBufferMaterialIdx(), renderInfo.GBufferPrePass->GetGBufferMaterialIdx()->GetDesc().Format);
    m_set.SetSRV_Tex2D(d3d->GetDevice(), SPACE_T_DEFAULT, 14, renderInfo.GBufferPrePass->GetGBufferNormalsUv(), renderInfo.GBufferPrePass->GetGBufferNormalsUv()->GetDesc().Format);
    m_set.SetSRV_Tex2D(d3d->GetDevice(), SPACE_T_DEFAULT, 15, renderInfo.GBufferPrePass->GetGBufferDepth(), GBUFFER_FORMAT_DEPTH_SRV);
    m_set.SetSRV_Tex2D(d3d->GetDevice(), SPACE_T_DEFAULT, 16, renderInfo.GBufferPrePass->GetGBufferMv(), renderInfo.GBufferPrePass->GetGBufferMv()->GetDesc().Format);

    m_set.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_PATH_GUIDING, 0, m_guidingManager.GetSdTree(), m_guidingManager.GetSdTreeNumNodes(), sizeof(SdTreeNode));
    m_set.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_PATH_GUIDING, 1, m_guidingManager.GetCurrentQuadTreeHeap(), QUAD_TREE_HEAP_SIZE, sizeof(QuadTreeNode));
    if (renderInfo.PathTracerConfig->FeatFlagEnabledAdv(eADV_PathGuidingVMM))
        m_set.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_PATH_GUIDING, 2, m_guidingManager.GetVMMs(), m_guidingManager.GetDirDistCount(), sizeof(VMM));
    else
        m_set.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_PATH_GUIDING, 2, m_guidingManager.GetQuadTrees(), m_guidingManager.GetDirDistCount(), sizeof(QuadTree));

    m_gradientManager.LoadSceneData(d3d, renderInfo.Heap, &m_primal);
}

void PathTracer::Update(D3D* d3d, Heap* heap, TimeArgs timeArgs)
{
    m_gradientManager.Update(d3d, heap);
}

void PathTracer::PostUpdate(D3D* d3d, const GreenHouseRenderInfo& renderInfo)
{
#if CHERRY_DEBUG_FEATURES_ENABLED
    const bool isMaxFramesReached = renderInfo.PathTracerConfig->MaxFrameCount != 0 && renderInfo.FrameIndex >= renderInfo.PathTracerConfig->MaxFrameCount;
    const uint32_t frameIdx = isMaxFramesReached ? renderInfo.FrameIndex - 1 : renderInfo.FrameIndex;
    m_debugManager.PostUpdate(d3d, renderInfo, frameIdx, &m_outputRgba8Unorm);

    if (renderInfo.PathTracerConfig->FeatFlagEnabledAdv(eADV_RestirDI))
    {
        m_restirManager.PostUpdate(d3d);
    }
#endif

    const bool pathGuidingEnabled = renderInfo.PathTracerConfig->FeatFlagEnabledAdv(eADV_PathGuiding);
    const bool isVmmEnabled = renderInfo.PathTracerConfig->FeatFlagEnabledAdv(eADV_PathGuidingVMM);
    if (pathGuidingEnabled)
    {
#ifndef NDEBUG
        if (m_guidingState != PathGuidingState::eIdle)
        {
            const bool verbose = m_guidingState != PathGuidingState::eFreeRoam;
            m_guidingManager.CheckForException(d3d, verbose, m_guidingCrashOnException);
        }
#endif

        if (m_guidingState == PathGuidingState::eRunPathTraceMultiple)
        {
            const uint32_t numFramesToRender = pow(2, m_guidingManager.GetIterationIndex());
            m_guidingFrameProgress = renderInfo.FrameIndex;

#if DBG_GUIDING_PRINTING_ENABLED
            CherryPrint("Guiding iteration, PT sample: " << renderInfo.FrameIndex << " / " << numFramesToRender);
#endif

            if (renderInfo.FrameIndex + 1 >= numFramesToRender)
            {
#if DBG_GUIDING_PRINTING_ENABLED
                CherryPrint("Guiding iteration Complete!");
#endif
                m_guidingState = PathGuidingState::eUpdateTrees;
            }
            else
            {
                m_guidingManager.PropagateQuadTreeFlux(d3d, renderInfo.Heap, isVmmEnabled, m_isGuidingDirUpdateEnabled, m_guidingCrashOnException);
            }
        }

        if (m_guidingState == PathGuidingState::eUpdateTrees)
        {
            m_guidingManager.UpdateAndRebuildTrees(d3d, renderInfo.Heap, isVmmEnabled, m_isGuidingSpatialUpdateEnabled, m_isGuidingDirUpdateEnabled, m_guidingCrashOnException);

            m_set.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEFAULT, 5, m_guidingManager.GetSdUpdateList(), m_guidingManager.GetDirDistCount(), sizeof(SdTreeUpdate));
            m_set.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEFAULT, 6, m_guidingManager.GetDirDistUpdateList(), DIR_DIST_MAX_UPDATES, sizeof(DirDistUpdate));
            m_set.SetUAV_Buffer(d3d->GetDevice(), SPACE_U_DEFAULT, 7, m_guidingManager.GetLinearAllocator(), 1, sizeof(LinearAllocator));
            m_set.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_PATH_GUIDING, 0, m_guidingManager.GetSdTree(), m_guidingManager.GetSdTreeNumNodes(), sizeof(SdTreeNode));
            m_set.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_PATH_GUIDING, 1, m_guidingManager.GetCurrentQuadTreeHeap(), QUAD_TREE_HEAP_SIZE, sizeof(QuadTreeNode));
            if (renderInfo.PathTracerConfig->FeatFlagEnabledAdv(eADV_PathGuidingVMM))
                m_set.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_PATH_GUIDING, 2, m_guidingManager.GetVMMs(), m_guidingManager.GetDirDistCount(), sizeof(VMM));
            else
                m_set.SetSRV_Buffer(d3d->GetDevice(), SPACE_T_PATH_GUIDING, 2, m_guidingManager.GetQuadTrees(), m_guidingManager.GetDirDistCount(), sizeof(QuadTree));

            m_guidingState = PathGuidingState::eIdle;
        }
    }

    if (renderInfo.IsAnimationEnabled)
    {
        m_rtasAnimationRebuildTimer++;
        if (m_rtasAnimationRebuildTimer >= 30)
        {
            m_rtasBuilder.FlushAndBuild(d3d, renderInfo.Scene, true);
            m_set.SetSRV_RTAS  (d3d->GetDevice(), SPACE_T_DEFAULT, 0, m_rtasBuilder.GetRtasResource());
            m_rtasAnimationRebuildTimer = 0;
        }
    }
}

void PathTracer::Render(D3D* d3d, ID3D12GraphicsCommandList* cmdList, const GreenHouseRenderInfo& renderInfo, D12Resource* RTV, D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle)
{
    GPU_SCOPE(cmdList, "Path-Trace");

    Scene* scene = renderInfo.Scene;
    const Heap* heap = renderInfo.Heap;

    const bool pathGuidingEnabled = renderInfo.PathTracerConfig->FeatFlagEnabledAdv(eADV_PathGuiding);

    if (m_guidingState == PathGuidingState::eReset)
    {
        m_guidingManager.ResetTrees(d3d, renderInfo.Scene);
        m_guidingState = PathGuidingState::eIdle;
    }

    if (renderInfo.IsAnimationEnabled)
    {
        ComPtr<ID3D12GraphicsCommandList4> cmdList4;
        V(cmdList->QueryInterface(IID_PPV_ARGS(&cmdList4)));
        m_rtasBuilder.Update(cmdList4.Get(), scene);
    }

    if (renderInfo.PathTracerConfig->TrueRandomSeedMode)
        renderInfo.PathTracerConfig->Seed = std::rand();

    size_t frameIdx = renderInfo.FrameIndex;
    XMFLOAT3 camPos = renderInfo.Camera->GetPosition();
    XMMATRIX invV = renderInfo.InvV;

#if CHERRY_DEBUG_FEATURES_ENABLED
    const bool dbgRunFrameState = m_debugManager.IsScheduledRunState(ScheduledRunState::eRunFrame);

    if (m_debugManager.IsScheduledRunState(ScheduledRunState::eRecompilePipelineAndRunFrame))
    {
        d3d->Flush();
        UpdatePipeline(d3d->GetDevice(),
                       renderInfo.PathTracerConfig->FlagsCore,
                       renderInfo.PathTracerConfig->FlagsAdv,
                       renderInfo.PathTracerConfig->DebugInfo,
                       renderInfo.PathTracerConfig->BxdfMode, renderInfo.PathTracerConfig->MicrofacetModelType);

        m_debugManager.ScheduledRunTransition(ScheduledRunState::eRunFrame);
    }

    if (m_debugManager.IsScheduledRunState(ScheduledRunState::eRunFrame))
    {
        m_debugManager.SetScheduledRunParameters(frameIdx, renderInfo.PathTracerConfig->Seed, camPos, invV);
        m_debugManager.ScheduledRunTransition(ScheduledRunState::eReadbackPathDump);
    }
#endif

    // Fill Settings
    {
        CbvPathTracingSettings settings{};
        settings.FrameIdx = frameIdx;
        settings.CameraPositionWorld = camPos;
        XMStoreFloat4x4(&settings.InvV, invV);
        XMStoreFloat4x4(&settings.InvP, renderInfo.InvP);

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

        settings.IsPathGuidingUpdatesEnabled = pathGuidingEnabled && m_guidingState != PathGuidingState::eFreeRoam;
        settings.GuidingAlpha = renderInfo.PathTracerConfig->GuidingAlpha;

        if (renderInfo.PathTracerConfig->FeatFlagEnabledCore(eCORE_JitterPerFrame))
        {
            RngInfo rngInfo = InitializeRngInfo(hlsl::uint2(0,0), 0, renderInfo.FrameIndex, renderInfo.PathTracerConfig->Seed);
            settings.JitterPerFrame = XMFLOAT2(Rand01(rngInfo) - 0.5f, Rand01(rngInfo) - 0.5f);
        }
        else
            settings.JitterPerFrame = XMFLOAT2(0,0);

        settings.FrameDimensions = { Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight };
        settings.TexelSize = XMFLOAT2(1.0f / (float)settings.FrameDimensions.x, 1.0f / (float)settings.FrameDimensions.y);
        m_set.UpdateCBV(SPACE_B_DEFAULT, 0, &settings);
    }

#if CHERRY_DEBUG_FEATURES_ENABLED
    if (renderInfo.PathTracerConfig->DebugInfo.FlagsDebug != 0)
    {
        const hlsl::uint2 chosenPixelCoords = dbgRunFrameState ? m_debugManager.GetScheduledRunPixelCoords() : renderInfo.PathTracerConfig->DebugInfo.ChosenPixelCoords;

        CbvPathTracingDebugSettings settings{};
        settings.OutputColorIdx = static_cast<uint32_t>(renderInfo.PathTracerConfig->DebugInfo.OutputColorIdx);
        settings.OutputColorRemapIdx = static_cast<uint32_t>(renderInfo.PathTracerConfig->DebugInfo.OutputColorRemap);
        settings.ChosenRayDepth = renderInfo.PathTracerConfig->DebugInfo.ChosenRayDepth;
        settings.ChosenPixelCoords = chosenPixelCoords;
        settings.ScaleIntensityGlobal = renderInfo.PathTracerConfig->DebugInfo.ScaleIntensityGlobal;
        settings.ScaleIntensityDirect = renderInfo.PathTracerConfig->DebugInfo.ScaleIntensityDirect;
        settings.ScaleIntensityIndirect = renderInfo.PathTracerConfig->DebugInfo.ScaleIntensityIndirect;
        settings.ScaleIntensityPunctual = renderInfo.PathTracerConfig->DebugInfo.ScaleIntensityPunctual;
        settings.ScaleIntensityEmission = renderInfo.PathTracerConfig->DebugInfo.ScaleIntensityEmission;
        settings.ScaleIntensityEnvMap = renderInfo.PathTracerConfig->DebugInfo.ScaleIntensityEnvMap;
        settings.ScaleIntensityPoint = renderInfo.PathTracerConfig->DebugInfo.ScaleIntensityPoint;
        settings.ScaleIntensityDistant = renderInfo.PathTracerConfig->DebugInfo.ScaleIntensityDistant;
        settings.ScaleIntensitySpot = renderInfo.PathTracerConfig->DebugInfo.ScaleIntensitySpot;
        settings.ScaleIntensityRect = renderInfo.PathTracerConfig->DebugInfo.ScaleIntensityRect;
        settings.ScalePointLightRadius = renderInfo.PathTracerConfig->DebugInfo.ScalePointLightRadius;
        settings.ScaleF = renderInfo.PathTracerConfig->DebugInfo.ScaleF;
        settings.ScaleD = renderInfo.PathTracerConfig->DebugInfo.ScaleD;
        settings.ScaleG = renderInfo.PathTracerConfig->DebugInfo.ScaleG;
        settings.ScaleDiffuse = renderInfo.PathTracerConfig->DebugInfo.ScaleDiffuse;
        settings.ScaleSpecular = renderInfo.PathTracerConfig->DebugInfo.ScaleSpecular;
        settings.ScaleReflect = renderInfo.PathTracerConfig->DebugInfo.ScaleReflect;
        settings.ScaleRefract = renderInfo.PathTracerConfig->DebugInfo.ScaleRefract;
        settings.FixedMisNee = renderInfo.PathTracerConfig->DebugInfo.FixedMisNee;
        settings.ForcedLightIndex = renderInfo.PathTracerConfig->DebugInfo.ForcedLightIndex;
        settings.FeatFlagsCoreQS = renderInfo.PathTracerConfig->DebugInfo.FeatFlagsCoreQS;
        settings.FeatFlagsDbgQS = renderInfo.PathTracerConfig->DebugInfo.FeatFlagsDebugQS;
        m_set.UpdateCBV(SPACE_B_DEBUG, 0, &settings);
    }
#endif

    {
        m_primal.Transition                             (cmdList, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

        D12Resource* vertexBuffer = renderInfo.IsAnimationEnabled ? &scene->GPU.MegaBufferVertexSkinned : &scene->GPU.MegaBufferVertexBind;

        vertexBuffer->Transition   (cmdList, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
        scene->GPU.MegaBufferIndex.Transition           (cmdList, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
        scene->GPU.MegaBufferInstanceData.Transition    (cmdList, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
        scene->GPU.MegaBufferMaterials.Transition       (cmdList, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);

        renderInfo.EnvironmentMap->GetEA()->Transition  (cmdList, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
    }

    const bool isMaxFramesReached = renderInfo.PathTracerConfig->MaxFrameCount != 0 && renderInfo.FrameIndex >= renderInfo.PathTracerConfig->MaxFrameCount;
    bool runPT = !isMaxFramesReached;

    if (pathGuidingEnabled)
    {
        if (m_guidingState == PathGuidingState::eScheduleRunPathTraceMultiple)
        {
            m_guidingState = PathGuidingState::eRunPathTraceMultiple;
        }

        runPT &= (m_guidingState == PathGuidingState::eRunPathTrace) || (m_guidingState == PathGuidingState::eRunPathTraceMultiple) || (m_guidingState == PathGuidingState::eFreeRoam);
    }

#if CHERRY_DEBUG_FEATURES_ENABLED
    runPT &= !m_debugManager.IsScheduledRunState(ScheduledRunState::eDisplay);
    runPT |= m_debugManager.IsScheduledRunState(ScheduledRunState::eReadbackPathDump);
#endif

    // Main Pass
    if (runPT)
    {
        const bool restirDiEnabled = renderInfo.PathTracerConfig->FeatFlagEnabledAdv(eADV_RestirDI);
        const bool restirGiEnabled = renderInfo.PathTracerConfig->FeatFlagEnabledAdv(eADV_RestirGI);
        const bool restirPtEnabled = renderInfo.PathTracerConfig->FeatFlagEnabledAdv(eADV_RestirPT);
        if (restirDiEnabled || restirGiEnabled || restirPtEnabled)
        {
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
                settings.TemporalEnabled = renderInfo.PathTracerConfig->RestirTemporalEnabled;
                settings.SpatialEnabled = renderInfo.PathTracerConfig->RestirSpatialEnabled;
                m_set.UpdateCBV(SPACE_B_DEFAULT, 1, &settings);
            }

            cmdList->SetComputeRootSignature(m_rootSig.Get());
            heap->Bind(cmdList);
            heap->BindSceneTextures_Compute(cmdList, m_rootSig.GetParamIndexSrvBindless(0));
            m_set.SetDescriptorTables_Compute(cmdList);

            RestirConfig restirConfig{};
            restirConfig.ClearBuffers = m_restirClearScheduled;
            restirConfig.EnabledDI = restirDiEnabled;
            restirConfig.EnabledGI = restirGiEnabled;
            restirConfig.EnabledPT = restirPtEnabled;
            restirConfig.EnabledTemporal = renderInfo.PathTracerConfig->RestirTemporalEnabled;
            restirConfig.EnabledSpatial = renderInfo.PathTracerConfig->RestirSpatialEnabled;
            restirConfig.EnabledArea = renderInfo.PathTracerConfig->FeatFlagEnabledAdv(eADV_AreaRestir);
            restirConfig.EnabledAreaRobust = renderInfo.PathTracerConfig->FeatFlagEnabledAdv(eADV_AreaRestirRobust);

            m_restirManager.PrePasses(d3d, cmdList, restirConfig);
            m_restirClearScheduled = false;
        }

        cmdList->SetComputeRootSignature(m_rootSig.Get());
        cmdList->SetPipelineState(m_pipeline.GetPSO());
        heap->Bind(cmdList);
        heap->BindSceneTextures_Compute(cmdList, m_rootSig.GetParamIndexSrvBindless(0));
        m_set.TransitionAllSRVToShaderResource(cmdList);
        m_set.SetDescriptorTables_Compute(cmdList);

        DispatchOverRegion(cmdList, 16, Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight);

        if (pathGuidingEnabled && m_guidingState == PathGuidingState::eRunPathTrace)
        {
            m_guidingState = PathGuidingState::eUpdateTrees;
        }
    }

    m_finalHdrOutput = &m_primal;

    if (renderInfo.PathTracerConfig->FeatFlagEnabledAdv(eADV_GradientDomain))
        m_finalHdrOutput = m_gradientManager.Render(d3d, cmdList, renderInfo, &m_primal);

    {
        GPU_SCOPE(cmdList, "Post Process");

        m_finalHdrOutput->Transition(cmdList, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
        m_outputRgba8Unorm.Transition(cmdList, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

        cmdList->SetPipelineState(m_pipelinePostProcess.GetPSO());
        cmdList->SetComputeRootSignature(m_rootSigPostProcess.Get());

        if (m_setPostProcess.GetSRV(0, 0) != m_finalHdrOutput)
        {
            d3d->Flush();
            m_setPostProcess.SetSRV_Tex2D(d3d->GetDevice(), 0, 0, m_finalHdrOutput, m_finalHdrOutput->GetDesc().Format);
        }

        CbvPostProcessing cbv{};
        cbv.ToneMapWhitePoint = renderInfo.BackendConfig->PostProcessWhitePoint;
        cbv.Exposure = renderInfo.BackendConfig->PostProcessExposure;
        m_setPostProcess.UpdateCBV(0, 0, &cbv);

        m_setPostProcess.SetDescriptorTables_Compute(cmdList);

        DispatchOverRegion(cmdList, 16, Config::GetSystem().RtvWidth, Config::GetSystem().RtvHeight);
    }

    // Copy to RTV
    {
        GPU_SCOPE(cmdList, "Copy Output to RTV");

        {
            GPU_SCOPE(cmdList, "Copy to RTV");

            m_outputRgba8Unorm.Transition(cmdList, D3D12_RESOURCE_STATE_COPY_SOURCE);
            RTV->Transition(cmdList, D3D12_RESOURCE_STATE_COPY_DEST);

            RTV->CopyTextureInto(cmdList, m_outputRgba8Unorm.GetResource(), Config::GetSystem().WindowAppGuiWidth);
        }
    }
}

void PathTracer::UnreserveData()
{
    m_primal.Release();
    m_outputRgba8Unorm.Release();
#if CHERRY_DEBUG_FEATURES_ENABLED
    m_debugManager.UnreserveData();
#endif
    m_isInitialized = false;
    m_currentlyLoadedScene = "";
}

void PathTracer::UpdatePipeline(ID3D12Device* device,
    const FeatFlagsCORE& featureFlagsCore,
    const FeatFlagsADV& featureFlagsAdv,
    const PathTracingDebugInfo& debugInfo,
    const BxdfMode& bxdfMode,
    const MicrofacetModelType& microfacetModelType)
{
    std::vector<std::string> compileArgsCommon = {};

    if (Config::GetRender().DepthBufferType == DepthBufferType::eReversed)
        compileArgsCommon.emplace_back("-DUSING_REVERSED_Z");

#if CHERRY_DEBUG_FEATURES_ENABLED
    AddFeatFlagCompileArgs(compileArgsCommon, featureFlagsCore, featureFlagsAdv, debugInfo.FlagsDebug);
#else
    AddFeatFlagCompileArgs(compileArgsCommon, featureFlagsCore, featureFlagsAdv);
#endif

#if CHERRY_DEBUG_FEATURES_ENABLED
    if (debugInfo.FeatFlagQuickSwitchEnabled)
        compileArgsCommon.emplace_back("-DFF_QUICK_SWITCH_ENABLED=1");
#endif

    {
        std::vector<std::string> compileArgs = compileArgsCommon;
        compileArgs.emplace_back("-DBXDF_MODE=" + std::to_string(static_cast<uint32_t>(bxdfMode)));
        compileArgs.emplace_back("-DMICROFACET_MODEL_TYPE=" + std::to_string(static_cast<uint32_t>(microfacetModelType)));

#if !NDEBUG
        Profiler::AddToStack("Path-Tracer Update Pipeline");
#endif

        const HRESULT hr = m_pipeline.InitCompute(device, "PathTracing/Entry/PathTracerCS.hlsl", m_rootSig.Get(), compileArgs);

#if !NDEBUG
        Profiler::PopAndPrint();
#endif

        if (FAILED(hr))
        {
            CherryPrint("[ERROR]: " + HrToString(hr));
            MessageBeep(MB_ICONERROR);
            __debugbreak();
            return;
        }

        RestirConfig restirConfig{};
        restirConfig.EnabledDI = GetFeatFlag(featureFlagsAdv, eADV_RestirDI);
        restirConfig.EnabledGI = GetFeatFlag(featureFlagsAdv, eADV_RestirGI);
        restirConfig.EnabledPT = GetFeatFlag(featureFlagsAdv, eADV_RestirPT);
        restirConfig.EnabledArea = GetFeatFlag(featureFlagsAdv, eADV_AreaRestir);
        restirConfig.EnabledAreaRobust = GetFeatFlag(featureFlagsAdv, eADV_AreaRestirRobust);
        if (restirConfig.EnabledDI ||
            restirConfig.EnabledGI ||
            restirConfig.EnabledPT)
        {
            m_restirManager.UpdateBuffersAndPipelines(device, &m_rootSig, compileArgs, restirConfig);

            if (m_set.GetSRV(0, 0))
            {
                const size_t reservoirSizeDI = restirConfig.EnabledArea ? sizeof(ReservoirDI_Area) : sizeof(ReservoirDI);
                const size_t reservoirSizeGI = restirConfig.EnabledArea ? sizeof(ReservoirGI_Area) : sizeof(ReservoirGI);
                const size_t reservoirSizePT = restirConfig.EnabledArea ? sizeof(ReservoirPT_Area) : sizeof(ReservoirPT);

                m_set.SetUAV_Buffer(device, SPACE_U_RESTIR, 0, m_restirManager.GetReservoirBufferDI(), m_restirManager.GetNumReservoirsDI(), reservoirSizeDI);
                m_set.SetUAV_Buffer(device, SPACE_U_RESTIR, 1, m_restirManager.GetReservoirBufferGI(), m_restirManager.GetNumReservoirsGI(), reservoirSizeGI);
                m_set.SetUAV_Buffer(device, SPACE_U_RESTIR, 2, m_restirManager.GetReservoirBufferPT(), m_restirManager.GetNumReservoirsPT(), reservoirSizePT);
                if (!restirConfig.EnabledArea)
                    m_set.SetUAV_Buffer(device, SPACE_U_RESTIR, 3, m_restirManager.GetContextsBuffer(), m_restirManager.GetNumContexts(), sizeof(ContextSSPoint));
            }
        }

        if (GetFeatFlag(featureFlagsAdv, eADV_PathGuiding))
        {
            m_guidingManager.UpdatePipelines(device, compileArgs, GetFeatFlag(featureFlagsAdv, eADV_PathGuidingVMM));

            if (m_set.GetSRV(SPACE_T_PATH_GUIDING, 0))
            {
                m_set.SetSRV_Buffer(device, SPACE_T_PATH_GUIDING, 0, m_guidingManager.GetSdTree(), m_guidingManager.GetSdTreeNumNodes(), sizeof(SdTreeNode));
                m_set.SetSRV_Buffer(device, SPACE_T_PATH_GUIDING, 1, m_guidingManager.GetCurrentQuadTreeHeap(), QUAD_TREE_HEAP_SIZE, sizeof(QuadTreeNode));
                if (GetFeatFlag(featureFlagsAdv, eADV_PathGuidingVMM))
                    m_set.SetSRV_Buffer(device, SPACE_T_PATH_GUIDING, 2, m_guidingManager.GetVMMs(), m_guidingManager.GetDirDistCount(), sizeof(VMM));
                else
                    m_set.SetSRV_Buffer(device, SPACE_T_PATH_GUIDING, 2, m_guidingManager.GetQuadTrees(), m_guidingManager.GetDirDistCount(), sizeof(QuadTree));
            }
        }
    }

    {
        std::vector<std::string> compileArgs = compileArgsCommon;

        V(m_pipelinePostProcess.InitCompute(device, "PathTracing/Entry/PostProcessCS.hlsl", m_rootSigPostProcess.Get(), compileArgs));
    }

    Reset();
}

void PathTracer::Reset()
{
#if CHERRY_DEBUG_FEATURES_ENABLED
    if (m_debugManager.IsScheduledRunState(ScheduledRunState::eDisplay))
        m_debugManager.ScheduledRunTransition(ScheduledRunState::eIdle);
#endif
}
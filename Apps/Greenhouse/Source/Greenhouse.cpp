#include "System/pch.h"
#include "Greenhouse.h"

#include "Scenes.h"
#include "Debug/GPUEventScoped.h"
#include "HWI/D3D.h"
#include "Scene/SceneManager.h"
#include "System/FileHelper.h"
#include "System/HighResolutionClock.h"
#include "System/Input.h"
#include "Utils/D3DUtils.h"
#include "Utils/Helper.h"

#if !NDEBUG
#   include "Debug/Snapshotter.h"
#endif

void Greenhouse::Init(D3D* d3d)
{
    App::Init(d3d);

    CherryPrint("Initializing Greenhouse...");

    for (int i = static_cast<int>(s_sceneConfigs.size()) - 1; i >= 0; i--)
    {
        const std::string fullpath = FileHelper::GetAssetFullPath(s_sceneConfigs[i].Filepath.c_str());
        if (!std::filesystem::exists(fullpath))
        {
            CherryPrint("[WARNING] Scene not found: " << fullpath);
            s_sceneConfigs.erase(s_sceneConfigs.begin() + i);
        }
    }

    m_currentSceneIdx = 0;
    Config::SetUIntFromArg(&m_currentSceneIdx, "--scene");
    Config::SetUIntFromArg(reinterpret_cast<uint32_t*>(&m_config.RenderBackend), "--backend");

    size_t maxCbvRequiredSize = 0;
    {
        CherryPrint("Total PT      CBV Size: " << m_pathTracer.TotalCbvRequiredSize());
        CherryPrint("Total Forward CBV Size: " << m_forward.TotalCbvRequiredSize());
        CherryPrint("Total Forward CBV Size: " << m_deferred.TotalCbvRequiredSize());
        maxCbvRequiredSize += std::max(std::max(m_pathTracer.TotalCbvRequiredSize(), m_forward.TotalCbvRequiredSize()), m_deferred.TotalCbvRequiredSize());
        maxCbvRequiredSize += EnvironmentMap::GetCbvRequiredSize();
    }

    constexpr size_t numDescriptors = 15000; // TODO: Handle this properly
    constexpr size_t numSceneTextureDescriptors = 5000;
    m_heap.Init("Main Heap", d3d->GetDevice(), numDescriptors, numSceneTextureDescriptors, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    m_uploadHeapCBV.Init(d3d->GetDevice(), maxCbvRequiredSize + 256); // TODO: Test without extra

#if CHERRY_DEBUG_FEATURES_ENABLED
    Config::SetBoolFromArg(&m_config.PathTracerConfig.DebugInfo.FeatFlagQuickSwitchEnabled, "--cbvFlagMode");
    if (m_config.PathTracerConfig.DebugInfo.FeatFlagQuickSwitchEnabled)
    {
        m_config.PathTracerConfig.FlagsCore = s_defaultFeatFlagsCOREQS;
        m_config.PathTracerConfig.DebugInfo.FeatFlagsCoreQS = s_defaultFeatFlagsCORE;

        m_config.PathTracerConfig.FlagsAdv = s_defaultFeatFlagsADV;
        m_config.PathTracerConfig.DebugInfo.FeatFlagsAdvQS = s_defaultFeatFlagsADV;

        m_config.PathTracerConfig.DebugInfo.FlagsDebug = s_defaultFeatFlagsDBGQS;
        m_config.PathTracerConfig.DebugInfo.FeatFlagsDebugQS = s_defaultFeatFlagsDBG;
    }
#endif

    m_renderInfo.P = Config::ComputeProjectionMatrix();
    m_renderInfo.InvP = XMMatrixInverse(nullptr, m_renderInfo.P);
    m_renderInfo.Heap = &m_heap;
    m_renderInfo.Camera = &m_cameraController.GetCamera();
    m_renderInfo.BackendConfig = &m_config.RenderBackendConfig;
    m_renderInfo.PathTracerConfig = &m_config.PathTracerConfig;
    m_renderInfo.RasterConfig = &m_config.RasterConfig;
    m_renderInfo.EnvironmentMap = &m_envMap;
    m_renderInfo.LightImportanceSampler = &m_lightImportanceSampler;
    m_renderInfo.GBufferPrePass = &m_gbufferPrePass;

    if (!d3d->GetRayTracingSupported())
    {
        if (m_config.RenderBackend == RenderBackendMode::ePathTracer)
            m_config.RenderBackend = RenderBackendMode::eForward;
    }

    setRenderBackend(m_config.RenderBackend);
    m_currRenderBackend->Init(d3d, &m_heap, &m_uploadHeapCBV);

    m_gbufferPrePass.Init(d3d, &m_heap, &m_uploadHeapCBV);

    m_animationManager.Init(d3d, &m_heap);

    const std::wstring envMapDir = std::wstring(BUILD_DIR_W) + L"/Assets/Textures/EnvMaps";
    const wchar_t* defaultEnvMap = L"autumn_field_puresky_4k.hdr";
    for (const auto& entry : std::filesystem::directory_iterator(envMapDir))
    {
        if (!entry.is_regular_file())
            continue;

        if (entry.path().extension() != ".hdr" && entry.path().extension() != ".exr")
            continue;

        std::wstring filePath = entry.path().filename().wstring();
        m_environmentMapFiles.emplace_back(filePath);

        if (filePath == defaultEnvMap)
            m_currentEnvMapIdx = m_environmentMapFiles.size() - 1;
    }

    CherryPrint("Greenhouse Initialized");
}

void Greenhouse::setRenderBackend(const RenderBackendMode backend)
{
    switch (backend)
    {
    case RenderBackendMode::ePathTracer:
        m_currRenderBackend = &m_pathTracer;
        break;
    case RenderBackendMode::eForward:
        m_currRenderBackend = &m_forward;
        break;
    case RenderBackendMode::eDeferred:
        m_currRenderBackend = &m_deferred;
        break;
    default:
        CherryAssert(false);
    }
}

void Greenhouse::Update(D3D* d3d, const TimeArgs timeArgs)
{
    const double deltaTime_s = timeArgs.ElapsedTime_ms / 1000.0f;

    if (m_envMapDirty)
    {
        const wchar_t* envMap = m_environmentMapFiles.at(m_currentEnvMapIdx).c_str();
        m_envMap.Init(d3d, &m_heap, envMap, m_envMapRotation);

        m_ptFrameDirty = true;
        m_renderBackendSceneDataDirty = true;
        m_lsdDirty = true;
        m_envMapDirty = false;
    }

    if (m_renderBackendDirty)
    {
        m_uploadHeapCBV.FreeAssignedData();
        m_currRenderBackend->UnreserveData();

        setRenderBackend(m_config.RenderBackend);

        if (!m_currRenderBackend->IsInitialized())
            m_currRenderBackend->Init(d3d, &m_heap, &m_uploadHeapCBV);

        m_renderBackendDirty = false;
    }

    if (m_sceneDirty)
    {
        d3d->Flush();

        const SceneConfig& sceneConfig = s_sceneConfigs.at(m_currentSceneIdx);
        m_sceneManager.LoadScene(sceneConfig.Filepath.c_str(), sceneConfig.SceneScale);

        m_cameraController.GetCamera().SetPosition(sceneConfig.CameraPosition);
        m_cameraController.GetCamera().SetRotation(sceneConfig.CameraPitchYaw);
        m_renderInfo.V = m_cameraController.GetViewMatrix();
        m_renderInfo.InvV = XMMatrixInverse(nullptr, m_renderInfo.V);

        m_renderInfo.Scene = &m_sceneManager.GetScene();

        m_renderInfo.ObjectTransforms.resize(m_renderInfo.Scene->CPU.ObjectCount);
        for (uint32_t i = 0; i < m_renderInfo.Scene->CPU.ObjectCount; ++i)
        {
            const Object& obj = m_renderInfo.Scene->CPU.Objects[i];

            XMVECTOR scale;
            XMVECTOR rotation;
            XMVECTOR translation;

            XMMatrixDecompose(
                &scale,
                &rotation,
                &translation,
                obj.M
            );

            ObjectTransform transform;
            XMStoreFloat3(&transform.Position, translation);
            XMStoreFloat4(&transform.Rotation, rotation);
            XMStoreFloat3(&transform.Scale, scale);
            m_renderInfo.ObjectTransforms[i] = transform;
        }

#if !NDEBUG
        m_gizmosSceneLoaded = false;
#endif

        m_lsdDirty = true;
        m_ptFrameDirty = true;
        m_sceneDirty = false;
    }

#if !NDEBUG
    if (m_gizmosEnabled && !m_gizmosSceneLoaded)
    {
        m_gizmoManager.ClearGizmos();
        for (int i = 0; i < m_sceneManager.GetCPU().MegaBufferPunctualLightsCount; i++)
        {
            if (m_sceneManager.GetCPU().MegaBufferPunctualLights[i].Intensity == 0.0f)
                continue;

            const XMFLOAT3 position = m_sceneManager.GetCPU().MegaBufferPunctualLights[i].Position;
            const XMFLOAT3 color3 = m_sceneManager.GetCPU().MegaBufferPunctualLights[i].Color;
            const XMFLOAT4 color = XMFLOAT4(color3.x, color3.y, color3.z, 1.0f);
            m_gizmoManager.AddGizmo(d3d, &m_heap, position, color, L"Textures/LightGizmo.dds");
        }
        m_gizmosSceneLoaded = true;
    }
#endif

    if (m_sceneManager.IsGpuDataDirty())
    {
        m_sceneManager.UploadScene(d3d);
        m_sceneManager.AddSceneTexturesToHeap(d3d, &m_heap);

        if (m_sceneManager.GetScene().CPU.IsAnimationInScene)
        {
            m_animationManager.LoadSceneData(d3d, &m_sceneManager.GetScene());
        }

        m_lightImportanceSampler.MarkSceneDataDirty();
        m_lsdDirty = true;
        m_gbufferDirty = true;
        m_renderBackendSceneDataDirty = true;
    }

    m_renderInfo.IsAnimationEnabled = m_config.AnimationEnabled && m_sceneManager.GetScene().CPU.IsAnimationInScene;
    if (m_renderInfo.IsAnimationEnabled)
    {
        m_animationManager.Update(deltaTime_s);
    }

    if (m_gbufferDirty && GBufferRequired())
    {
        m_gbufferPrePass.LoadSceneData(d3d, &m_sceneManager.GetScene());
        m_gbufferDirty = false;
    }

    const bool requiresLSD =
        m_config.RenderBackend == RenderBackendMode::eDeferred || m_config.RenderBackend == RenderBackendMode::ePathTracer;
    if (!m_lightImportanceSampler.IsInitialized() || (requiresLSD && m_lsdDirty))
    {
        const bool envMapEnabled = m_config.RenderBackend == RenderBackendMode::eDeferred || m_config.PathTracerConfig.FeatFlagEnabledCore(eCORE_EnvironmentMap);
        const bool emissionEnabled = m_config.RenderBackend == RenderBackendMode::eDeferred || m_config.PathTracerConfig.FeatFlagEnabledCore(eCORE_Emission);
        const bool punctualsEnabled = m_config.RenderBackend == RenderBackendMode::eDeferred || m_config.PathTracerConfig.FeatFlagEnabledCore(eCORE_Punctuals);

        float envMapScale = 1.0f;
        float emissionScale = 1.0f;
        float punctualsScale = 1.0f;
#if CHERRY_DEBUG_FEATURES_ENABLED
        envMapScale = m_config.PathTracerConfig.DebugInfo.ScaleIntensityEnvMap;
        emissionScale = m_config.PathTracerConfig.DebugInfo.ScaleIntensityEmission;
        punctualsScale = m_config.PathTracerConfig.DebugInfo.ScaleIntensityEnvMap;
#endif

        LsdConfig lsdConfig;
        lsdConfig.UseAliasTables = m_config.PathTracerConfig.FeatFlagEnabledCore(eCORE_AliasTables);
        lsdConfig.EnvMapScale = envMapEnabled ? envMapScale : 0.0f;
        lsdConfig.EmissiveScale = emissionEnabled ? emissionScale : 0.0f;
        lsdConfig.PunctualScale = punctualsEnabled ? punctualsScale : 0.0f;
        m_lightImportanceSampler.Build(d3d, &m_heap, m_envMap.GetEA(), &m_sceneManager.GetScene(), lsdConfig);

        m_renderInfo.LsdBasePunctuals = m_lightImportanceSampler.GetLsdBasePunctuals();
        m_renderInfo.LsdBaseEmissives = m_lightImportanceSampler.GetLsdBaseEmissives();
        m_renderInfo.LsdCount = m_lightImportanceSampler.GetLsdCount();

        m_renderBackendSceneDataDirty = true;
        m_lsdDirty = false;
    }

    if (!m_currRenderBackend->IsSceneDataLoaded(m_sceneManager.GetScene().Filepath) || m_renderBackendSceneDataDirty)
    {
        m_currRenderBackend->LoadSceneData(d3d, &m_uploadHeapCBV, m_renderInfo);
        m_renderBackendSceneDataDirty = false;
    }

    if (m_cameraController.UpdateCamera(deltaTime_s))
    {
        m_renderInfo.V = m_cameraController.GetViewMatrix();
        m_renderInfo.InvV = XMMatrixInverse(nullptr, m_renderInfo.V);
        m_ptFrameDirty = true;

        if (!m_config.RasterConfig.IsFrustumCullingFrozen)
        {
            const XMMATRIX VP = m_renderInfo.V * m_renderInfo.P;
            m_cameraController.GetCamera().UpdateFrustum(VP);
        }
    }

    if (m_config.RenderBackend == RenderBackendMode::ePathTracer)
    {
#if CHERRY_DEBUG_FEATURES_ENABLED
        if (GetFeatFlag(m_config.PathTracerConfig.DebugInfo.FlagsDebug, eDBG_PathDumper) && Input::IsMouseLeftDown())
        {
            XMFLOAT2 mousePos = Input::GetMousePos();
            mousePos.x -= static_cast<float>(Config::GetSystem().WindowAppGuiWidth);

            if (mousePos.x > 0 &&
                mousePos.y > 0 &&
                mousePos.x < static_cast<float>(Config::GetSystem().RtvWidth) &&
                mousePos.y < static_cast<float>(Config::GetSystem().RtvHeight))
            {
                m_config.PathTracerConfig.DebugInfo.ChosenPixelCoords.x = static_cast<uint32_t>(mousePos.x);
                m_config.PathTracerConfig.DebugInfo.ChosenPixelCoords.y = static_cast<uint32_t>(mousePos.y);
                m_ptFrameDirty = true;
            }
        }
#endif

        if (m_ptPipelineDirty)
        {
            d3d->Flush();
            m_pathTracer.UpdatePipeline(d3d->GetDevice(),
                                        m_config.PathTracerConfig.FlagsCore,
                                        m_config.PathTracerConfig.FlagsAdv,
                                        m_config.PathTracerConfig.DebugInfo,
                                        m_config.PathTracerConfig.BxdfMode, m_config.PathTracerConfig.MicrofacetModelType);

            m_ptPipelineDirty = false;
            m_ptFrameDirty = true;
        }

        const bool inTextField = ImGui::GetIO().WantCaptureKeyboard;
        if (m_ptFrameDirty || (!inTextField && Input::IsKeyDown(KeyCode::R)))
        {
            m_pathTracer.Reset();
            m_renderInfo.FrameIndex = 0;
            m_ptFrameDirty = false;
        }
    }

    m_currRenderBackend->Update(d3d, &m_heap, timeArgs);
}

void Greenhouse::Render(D3D* d3d, ID3D12GraphicsCommandList* cmdList)
{
    if (m_renderInfo.IsAnimationEnabled)
    {
        m_animationManager.Skin(cmdList, &m_sceneManager.GetScene(), &m_heap, m_config.AnimType);
    }

    // GBuffer Pass
    {
        if (GBufferRequired())
        {
            m_gbufferPrePass.Render(cmdList, &m_sceneManager.GetScene(), m_renderInfo);
        }

        m_gbufferPrePass.GetGBufferMaterialIdx()->Transition(cmdList, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
        m_gbufferPrePass.GetGBufferNormalsUv()->Transition(cmdList, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
        m_gbufferPrePass.GetGBufferDepth()->Transition(cmdList, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
        m_gbufferPrePass.GetGBufferMv()->Transition(cmdList, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
    }

    D12Resource* rtv = d3d->GetRtv();
    D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = d3d->GetRtvHandle();

    // Forward/Path-Tracing Pass
    m_currRenderBackend->Render(d3d, cmdList, m_renderInfo, rtv, rtvHandle);

#if !NDEBUG
    // Gizmos Pass (PT-only)
    if (m_gizmosEnabled && m_config.RenderBackend == RenderBackendMode::ePathTracer)
    {
        rtv->Transition(cmdList, D3D12_RESOURCE_STATE_RENDER_TARGET);
        m_gbufferPrePass.GetGBufferDepth()->Transition(cmdList, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        const auto& dsvHandle = m_gbufferPrePass.GetDsvHandle();
        cmdList->OMSetRenderTargets(1, &rtvHandle, FALSE, &dsvHandle);

        m_gizmoManager.Render(d3d, &m_heap, cmdList, m_renderInfo.V, m_renderInfo.P);
    }
#endif
}

void Greenhouse::PostUpdate(D3D* d3d)
{
    m_currRenderBackend->PostUpdate(d3d, m_renderInfo);

#if !NDEBUG
    if (m_scheduledTransientRenderFrameIdx != -1)
    {
        const bool completedFrame = m_scheduledTransientRenderSampleIdx > m_config.PathTracerConfig.TransientRenderNumSamples;
        if (completedFrame)
        {
            m_scheduledSnapshotPT =
                std::format("{}/Snapshots/TransientRender/Frame_{:04}",
                    BUILD_DIR,
                    m_scheduledTransientRenderFrameIdx);
            m_isSnapshotPtLDR = true;

            m_ptFrameDirty = true;
            m_scheduledTransientRenderSampleIdx = 0;
            m_scheduledTransientRenderFrameIdx++;

            m_config.PathTracerConfig.TransientTimeSinceStart += m_config.PathTracerConfig.TransientRenderTotalTime / static_cast<float>(m_config.PathTracerConfig.TransientRenderNumFrames);
        }
        else
            m_scheduledTransientRenderSampleIdx++;

        const bool completedRender = m_scheduledTransientRenderFrameIdx >= m_config.PathTracerConfig.TransientRenderNumFrames;
        if (completedRender)
        {
            m_scheduledTransientRenderFrameIdx = -1;

            const std::string framePath = std::string(BUILD_DIR) + "/Snapshots/TransientRender/Frame_%04d.png";
            const std::string outputPath = std::string(BUILD_DIR) + "/Snapshots/TransientRender/Video.mp4";

            const std::string command =
                std::string("ffmpeg")
                + " -framerate 30"
                + " -i \"" + framePath + "\""
                + " -start_number 0"
                + " -y"
                + " -c:v libx264"
                + " -pix_fmt yuv420p"
                + " -vf \"pad=ceil(iw/2)*2:ceil(ih/2)*2\""
                + " \"" + outputPath + "\"";

            std::cout << command << std::endl;
            std::system(command.c_str());
        }
    }

    if (!m_scheduledSnapshotPT.empty() && m_pathTracer.GetHdrOutput())
    {
        D12Resource* ptOut = m_pathTracer.GetHdrOutput();

        d3d->Flush();
        const auto cmdListPtr = d3d->GetAvailableCmdList(D3D12_COMMAND_LIST_TYPE_DIRECT);
        const auto cmdList = cmdListPtr.Get();
        {
            ptOut->Transition(cmdList, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
        }
        V(cmdList->Close());
        d3d->ExecuteCommandList(cmdList);
        d3d->Flush();

        uint8_t* data = nullptr;
        size_t dataSize = 0;
        Snapshotter::ResourceToSnapshot(d3d, ptOut, data, dataSize);

        ScratchImage scratch;
        const Image* packed = Snapshotter::PackData(d3d, data, ptOut, scratch);

        ScratchImage rgba8;
        Snapshotter::SnapshotToRgba8(packed, rgba8);
        Snapshotter::Rgba8SnapshotToClipboard(rgba8.GetImage(0,0,0));

        if (m_isSnapshotPtLDR)
            Snapshotter::SnapshotToFile(rgba8.GetImage(0,0,0), m_scheduledSnapshotPT.c_str(), true);
        else
            Snapshotter::SnapshotToFile(packed, m_scheduledSnapshotPT.c_str());

        m_scheduledSnapshotPT = "";
    }
#endif

    const bool pathGuidingEnabled = m_renderInfo.PathTracerConfig->FeatFlagEnabledAdv(eADV_PathGuiding);
    if (pathGuidingEnabled && m_pathTracer.GetPathGuidingState() == PathGuidingState::eIdle || m_pathTracer.GetPathGuidingState() == PathGuidingState::eScheduleRunPathTraceMultiple)
        m_renderInfo.FrameIndex = 0;
    else if (m_renderInfo.PathTracerConfig->MaxFrameCount != 0)
        m_renderInfo.FrameIndex = std::min(m_renderInfo.FrameIndex + 1, m_renderInfo.PathTracerConfig->MaxFrameCount);
    else
        m_renderInfo.FrameIndex++;
}

void Greenhouse::OnResize(uint32_t width, uint32_t height)
{
    m_renderBackendDirty = true;
    m_ptFrameDirty = true;
}

bool Greenhouse::GBufferRequired() const
{
    bool debugNeeds = false;
#if CHERRY_DEBUG_FEATURES_ENABLED
    const bool outputColor = m_config.PathTracerConfig.FeatFlagEnabledDebug(eDBG_OutputColor);
    const bool pathDumper = m_config.PathTracerConfig.FeatFlagEnabledDebug(eDBG_PathDumper);
    const bool debugFlagsNeeds = m_config.RenderBackend == RenderBackendMode::ePathTracer && (outputColor || pathDumper);
    debugNeeds = debugFlagsNeeds;
#   if !NDEBUG
    debugNeeds |= m_gizmosEnabled;
#   endif
#endif

    // TODO: Only required if ReSTIR enabled (Without Area ReSTIR)

    return m_config.RenderBackend == RenderBackendMode::ePathTracer && debugNeeds ||
        m_config.RenderBackend == RenderBackendMode::eDeferred;
}

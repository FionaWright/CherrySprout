//
// Created by fionaw on 01/06/2026.
//

#ifndef CHERRYSPROUT_PATHTRACER_H
#define CHERRYSPROUT_PATHTRACER_H

#include "DebugManager.h"
#include "GBufferPrePass.h"
#include "GradientManager.h"
#include "IRenderBackend.h"
#include "PathTracer.h"
#include "HWI/DescriptorSet.h"
#include "HWI/RootSig.h"
#include "HWI/RtasBuilder.h"
#include "HWI/Pipeline.h"
#include "MicrofacetModels/MMTypes.h"
#include "Render/GuidingManager.h"
#include "Utils/CBVs.h"
#include "Render/RestirManager.h"

class Camera;
struct PathTracingDebugInfo;
struct PathTracerConfig;
enum class BxdfMode : hlsl::uint;
enum class DebugOutputIndex : hlsl::uint;
struct TimeArgs;

class PathTracer final : public IRenderBackend
{
public:
    void Init(D3D* d3d, Heap* heap, UploadHeap* uploadHeapCBV) override;
    void LoadSceneData(D3D* d3d, UploadHeap* uploadHeapCBV, GreenHouseRenderInfo& renderInfo) override;
    void Update(D3D* d3d, Heap* heap, TimeArgs timeArgs) override;
    void PostUpdate(D3D* d3d, const GreenHouseRenderInfo& renderInfo) override;
    void Render(D3D* d3d, ID3D12GraphicsCommandList* cmdList, const GreenHouseRenderInfo& renderInfo, D12Resource* RTV, D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle) override;
    void UnreserveData() override;
    void UpdatePipeline(ID3D12Device* device, const FeatFlagsCORE& featureFlagsCore, const FeatFlagsADV& featureFlagsAdv, const
                        PathTracingDebugInfo& debugInfo, const BxdfMode& bxdfMode, const MicrofacetModelType& microfacetModelType);
    void Reset();

    size_t TotalCbvRequiredSize() override
    {
        return Align(sizeof(CbvPathTracingSettings), 256) +
            Align(sizeof(CbvPathTracingDebugSettings), 256) +
            Align(sizeof(CbvRestirSettings), 256) +
            Align(sizeof(CbvPostProcessing), 256) +
            RestirManager::TotalCbvRequiredSize();
    }

    [[nodiscard]] D12Resource* GetTexPrimal() { return &m_primal; }
    [[nodiscard]] D12Resource* GetHdrOutput() const { return m_finalHdrOutput; }

    PathGuidingState GetPathGuidingState() const { return m_guidingState; }

    void ScheduleRestirClear() { m_restirClearScheduled = true; }

    void GUI(GreenhouseConfig* config, bool& frameDirty) override;

private:
    RtasBuilder m_rtasBuilder;
    RestirManager m_restirManager;
    GradientManager m_gradientManager;
    GuidingManager m_guidingManager;

    uint32_t m_rtasAnimationRebuildTimer = 0;

    Pipeline m_pipeline;
    RootSig m_rootSig;
    DescriptorSet m_set;
    D12Resource m_primal;
    D12Resource m_outputRgba8Unorm;
    D12Resource* m_finalHdrOutput = nullptr;

    Pipeline m_pipelinePostProcess;
    RootSig m_rootSigPostProcess;
    DescriptorSet m_setPostProcess;

    bool m_restirClearScheduled = false;
    PathGuidingState m_guidingState = PathGuidingState::eIdle;
    bool m_isGuidingSpatialUpdateEnabled = true;
    bool m_isGuidingDirUpdateEnabled = true;
    bool m_guidingCrashOnException = true;
    uint32_t m_guidingFrameProgress = 0;

#if CHERRY_DEBUG_FEATURES_ENABLED
    DebugManager m_debugManager;
#endif
};


#endif //CHERRYSPROUT_PATHTRACER_H
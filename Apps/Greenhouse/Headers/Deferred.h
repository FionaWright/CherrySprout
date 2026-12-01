//
// Created by fiona on 01/06/2026.
//

#ifndef CHERRYSPROUT_DEFERRED_H
#define CHERRYSPROUT_DEFERRED_H

#include "GBufferPrePass.h"
#include "IRenderBackend.h"
#include "HWI/DescriptorSet.h"
#include "HWI/RootSig.h"
#include "HWI/Pipeline.h"
#include "HWI/RtasBuilder.h"
#include "Render/RestirManager.h"
#include "Render/ShadowMapManager.h"
#include "Render/Skybox.h"
#include "Utils/CBVs.h"

#include "PathTracing/FeatFlags/FeatFlags.hpp"

struct Scene;
struct TimeArgs;

#define MAX_BLOOM_DEPTH 10

class Deferred final : public IRenderBackend
{
public:
    void Init(D3D* d3d, Heap* heap, UploadHeap* uploadHeapCBV) override;
    void LoadSceneData(D3D* d3d, Scene* scene, Heap* heap, UploadHeap* uploadHeapCBV, EnvironmentMap* envMap, LightImportanceSampler*
                       lightImportanceSampler, GBufferPrePass* gbuffer, bool isAnimationEnabled) override;;
    void Update(D3D* d3d, Heap* heap, TimeArgs timeArgs) override;
    void PostUpdate(D3D* d3d, const GreenHouseRenderInfo& renderInfo) override;
    void Render(D3D* d3d, ID3D12GraphicsCommandList* cmdList, const GreenHouseRenderInfo& renderInfo, D12Resource* RTV, D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle) override;
    void UnreserveData() override {};
    void GUI(GreenhouseConfig* config, bool& frameDirty) override;

    void MarkShadowMapMatricesDirty() { m_shadowMapManager.MarkMatricesDirty(); }

    size_t TotalCbvRequiredSize() override
    {
        return  Align(sizeof(CbvForward), 256) +
                Align(sizeof(CbvShadowMapSample), 256) +
                Align(sizeof(CbvPostProcessing), 256) +
                Align(sizeof(CbvAO), 256) +
                Align(sizeof(CbvFilterBloom), 256) +
                Skybox::GetCbvRequiredSize() +
                GBufferPrePass::GetCbvRequiredSize() +
                ShadowMapManager::GetCbvRequiredSize();
    }

private:
    Pipeline m_pipelineLighting;
    RootSig m_rootSigLighting;
    DescriptorSet m_setLighting;

    Pipeline m_pipelineBloomDownsample;
    Pipeline m_pipelineBloomUpsample;
    RootSig m_rootSigBloom;
    DescriptorSet m_setBloomExtract;
    DescriptorSet m_setBloomH;
    DescriptorSet m_setBloomV;
    DescriptorSet m_setBloomDown[MAX_BLOOM_DEPTH];
    DescriptorSet m_setBloomUp[MAX_BLOOM_DEPTH];
    RootConstants m_rootConstantsBloom;

    Pipeline m_pipelineGTAO;
    RootSig m_rootSigGTAO;
    DescriptorSet m_setGTAO;

    Pipeline m_pipelineATrous;
    RootSig m_rootSigATrous;
    RootConstants m_rootConstantsATrous;
    DescriptorSet m_setATrousFirstDI;
    DescriptorSet m_setATrousFirstGI;
    DescriptorSet m_setATrousAncillary[MAX_A_TROUS_ITERATIONS];

    Pipeline m_pipelineAccum;
    RootSig m_rootSigAccum;
    DescriptorSet m_setAccumDI;
    DescriptorSet m_setAccumGI;

    Pipeline m_pipelinePostProcess;
    RootSig m_rootSigPostProcess;
    DescriptorSet m_setPostProcess;

    D12Resource m_texPrimal;
    D12Resource m_texPing;
    D12Resource m_texPong;
    D12Resource m_texAO;
    D12Resource m_texRestirDiBake;
    D12Resource m_texRestirDiAccumPrev;
    D12Resource m_texRestirDiAccum;
    D12Resource m_texRestirGiBake;
    D12Resource m_texRestirGiAccumPrev;
    D12Resource m_texRestirGiAccum;
    D12Resource m_texBloom[MAX_BLOOM_DEPTH];
    D12Resource m_texOutputRgba8Unorm;
    D12Resource m_texDummy;
    D12Resource m_texGBufferMatIdxPrev;
    D12Resource m_texGBufferDepthPrev;

    RtasBuilder m_rtasBuilder;
    RestirManager m_restirManager;

    DescriptorSet m_setPT;
    RootSig m_rootSigPT;

    bool m_prevRestirDiEnabled = false;
    bool m_prevRestirGiEnabled = false;
    bool m_restirBuffersDirty = true;

    FeatFlagsCORE m_featFlagsCore = eCORE_None;
    FeatFlagsADV m_featFlagsAdv = eADV_None;

    Skybox m_skybox;
    std::wstring m_currentPanoFilepath;

    D12Resource m_brdfIntMap;

    ShadowMapManager m_shadowMapManager;

    std::vector<uint32_t> m_renderOrder;
    std::vector<std::string> m_compileArgs;
};


#endif //CHERRYSPROUT_FORWARD_H
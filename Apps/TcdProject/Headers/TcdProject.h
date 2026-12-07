#ifndef CHERRYSPROUT_LAB3_H
#define CHERRYSPROUT_LAB3_H

#include "GBufferPrePass.h"
#include "HWI/DescriptorSet.h"
#include "HWI/Pipeline.h"
#include "HWI/RootSig.h"
#include "HWI/RtasBuilder.h"
#include "Render/CameraController.h"
#include "Render/EnvironmentMap.h"
#include "Render/RestirManager.h"
#include "Render/ShadowMapManager.h"
#include "Render/Skybox.h"
#include "Scene/AnimationManager.h"
#include "Scene/SceneManager.h"
#include "System/App.h"
#include "PathTracing/FeatFlags/FeatFlags.hpp"
#include "Render/LightImportanceSampler.h"

struct Scene;
struct TimeArgs;

#define MAX_BLOOM_DEPTH 10

struct RasterConfig
{
    uint32_t SmCascadeCount = 1;
    uint32_t SmPcfCount = 16;

    bool IsFrustumCullingEnabled = true;
    bool IsFrustumCullingFrozen = false;

    bool IsBloomEnabled = true;
    bool IsPostProcessingEnabled = true;
    float BloomRadius = 0.0001;
    uint32_t BloomDownsampleCount = 3;

    uint32_t AoPhiSamples = 7;
    uint32_t AoHemiSamples = 30;
    float AoHemiRadius = 40.0f;

    uint32_t RestirNumCandidates = 8;
    bool RestirTemporalEnabled = true;
    bool RestirSpatialEnabled = true;
    bool RestirClearBuffers = true;

    float RestirDiAccumAlpha = 0.05f;
    float RestirGiAccumAlpha = 0.3f;
    float RestirDiAccumFT = 2.0f;
    float RestirGiAccumFT = 0.5f;

    bool IsATrousEnabled = true;
    uint32_t ATrousNumIterationsDI = 2;
    float ATrousPhiCDI = 3.0f;
    float ATrousPhiNDI = 0.1f;
    float ATrousPhiPDI = 0.1f;
    uint32_t ATrousNumIterationsGI = 3;
    float ATrousPhiCGI = 0.5f;
    float ATrousPhiNGI = 0.01f;
    float ATrousPhiPGI = 0.1f;

    float SmWidth = 25.0f;
    float SmHeight = 25.0f;
    float SmNear = 0.01f;
    float SmFar = 1000.0f;
    float SmDirDist = 300.0f;
    float SmPcfRadius = 3.0f;
    float SmBiasDepthDistant = 0.000001f;
    float SmBiasDepthPoint = 0.001f;
    float SmBiasNormalDistant = 0.01f;
    float SmBiasNormalPoint = 0.001f;

    bool FlagEnabledEnvironmentMap = true;
    bool FlagEnabledPunctualLights = true;
    bool FlagEnabledDirectionalLight = true;
    bool FlagEnabledShadowMaps = true;
    bool FlagEnabledAmbient = false;
    bool FlagEnabledAmbientOcclusion = true;
    bool FlagEnabledRayTracedDI = false;
    bool FlagEnabledRayTracedGI = false;
};

struct PathTracerConfig
{
    uint32_t Seed = 1205;
    uint32_t SPP = 1;
    uint32_t MaxRayDepth = 4;
    uint32_t MaxShadowRayDepth = 8;
    uint32_t MaxFrameCount = 0;
    uint32_t RussianRouletteMinBounces = 1;
    uint32_t DirectNumSamples = 1;

    uint32_t RestirTemporalConfidenceCapDI = 5;
    uint32_t RestirTemporalConfidenceCapGI = 200;
    uint32_t RestirTemporalConfidenceCapPT = 30;
    uint32_t RestirSpatialConfidenceCapDI = 5;
    uint32_t RestirSpatialConfidenceCapGI = 200;
    uint32_t RestirSpatialConfidenceCapPT = 30;
    uint32_t RestirGenCandidatesCount = 8;
    uint32_t RestirSpatialNumSamples = 5;

    float FireFlyThreshold = 2.5f;
    float DofFocalDist = 0.1f;
    float DofLensRadius = 0.003f;

    float SprAlpha = 0.0f;

    float RestirTemporalNormalDivThreshold = 0.9f;
    float RestirSpatialNormalDivThreshold = 0.9f;
    float RestirTemporalDepthDivThreshold = 5.0f;
    float RestirSpatialDepthDivThreshold = 5.0f;
    float RestirSpatialRadius = 30.0f;

    bool TrueRandomSeedMode = false;

    bool RestirTemporalEnabled = false;
    bool RestirSpatialEnabled = false;

    FeatFlagsCORE              FlagsCore           = s_defaultFeatFlagsCORE;
    FeatFlagsADV               FlagsAdv            = s_defaultFeatFlagsADV;
};

#define MAX_WORLD_CHUNK_COUNT 200
#define ROOM_SIZE 8.1f
#define CHUNK_SIZE (ROOM_SIZE * 2.0f)
#define LOADED_CHUNK_RANGE 1
#define UNLOADED_CHUNK_RANGE 4

struct Chunk
{
    bool IsTombstoned;

    uint32_t X, Y;
    std::vector<uint32_t> ObjectInstanceIndices;
    std::vector<uint32_t> PunctualLightIndices;
};

struct Prefab
{
    bool IsFlippable = true;
    std::vector<uint32_t> ObjectIndices;
    std::vector<PunctualLight> Punctuals;
};

class TcdProject final : public App
{
public:
    void Init(D3D* d3d) override;
    void Update(D3D* d3d, TimeArgs timeArgs) override;
    void Render(D3D* d3d, ID3D12GraphicsCommandList* cmdList) override;
    void PostUpdate(D3D* d3d) override;
    void RenderGUI() override;
    void OnResize(uint32_t width, uint32_t height) override;

    [[nodiscard]] const char* GetName() const override { return "TCD Project"; }

private:
    void instantiatePrefab(const Prefab* prefab, XMFLOAT3 translation, float rotation, std::vector<uint32_t>& instanceIndices, std::vector<
                           uint32_t>& punctualIndices);
    void loadChunk(uint32_t x, uint32_t y);
    void unloadChunk(uint32_t chunkIdx);
    bool loadChunksInCameraRange(const Camera* camera);

    float m_aspectRatio = 0.0f;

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
    RootConstants m_rootConstantsAccum;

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
    D12Resource m_brdfIntMap;

    DescriptorSet m_setPT;
    RootSig m_rootSigPT;

    bool m_prevRestirDiEnabled = false;
    bool m_prevRestirGiEnabled = false;
    bool m_restirBuffersDirty = true;

    bool m_lsdDirty = true;
    uint32_t m_lsdBasePunctuals = 0;
    uint32_t m_lsdBaseEmissives = 0;
    uint32_t m_lsdCount = 0;

    FeatFlagsCORE m_featFlagsCore = eCORE_None;
    FeatFlagsADV m_featFlagsAdv = eADV_None;

    EnvironmentMap m_envMap;
    Skybox m_skybox;
    std::wstring m_currentPanoFilepath;

    std::vector<uint32_t> m_renderOrder;
    std::vector<std::string> m_compileArgs;

    RtasBuilder m_rtasBuilder;
    RestirManager m_restirManager;
    GBufferPrePass m_gbufferPrePass;
    ShadowMapManager m_shadowMapManager;
    CameraController m_cameraController;
    SceneManager m_sceneManager;
    AnimationManager m_animationManager;
    LightImportanceSampler m_lightImportanceSampler;
    AnimationType m_animType = AnimationType::eLBS;

    bool m_cameraDirty = true;
    bool m_skyboxEnabled = true;
    bool m_punctualsEnabled = true;
    bool m_ambientEnabled = true;
    bool m_shadowMapsEnabled = true;
    bool m_dirLightEnabled = true;
    bool m_animationEnabled = true;

    bool m_chunkLoadingFrozen = false;

    RasterConfig m_rasterConfig;
    PathTracerConfig m_pathTracerConfig;

    Heap m_heap;
    UploadHeap m_uploadHeapCBV;

    std::vector<ObjectInstance> m_objectInstances;
    std::vector<bool> m_objectInstanceIsTombstoned;
    std::queue<uint32_t> m_objectInstanceTombstones;

    std::vector<PunctualLight> m_punctualLights;
    std::queue<uint32_t> m_punctualTombstones;
    uint32_t m_lightCount = 0;

    Prefab m_prefabRoomA;
    Prefab m_prefabRoomB;
    std::vector<Prefab> m_prefabs;
    uint32_t m_prefabSelectIdx = 0;
    std::unordered_map<std::string, uint32_t> m_prefabMap;

    std::vector<Chunk> m_chunks;
    std::queue<uint32_t> m_chunkTombstones;
    uint16_t m_worldChunks[MAX_WORLD_CHUNK_COUNT][MAX_WORLD_CHUNK_COUNT]{};

    DirectX::XMFLOAT3 m_dirLightDir = DirectX::XMFLOAT3(-1,-1,-0.5);

    DirectX::XMMATRIX m_P = {};
    DirectX::XMMATRIX m_V = {};
    DirectX::XMMATRIX m_InvP = {};
    DirectX::XMMATRIX m_InvV = {};

    uint32_t m_frameIdx = 0;
};


#endif
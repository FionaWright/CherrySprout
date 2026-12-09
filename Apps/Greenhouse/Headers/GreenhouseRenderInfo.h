#ifndef H_GREENHOUSE_RENDER_INFO_H
#define H_GREENHOUSE_RENDER_INFO_H

#include "GBufferPrePass.h"
#include "Render/CameraController.h"
#include "Render/EnvironmentMap.h"
#include "Render/LightImportanceSampler.h"

struct RenderBackendConfig;
struct PathTracerConfig;
struct RasterConfig;

struct GreenHouseRenderInfo
{
    bool IsAnimationEnabled;

    Camera* Camera;
    DirectX::XMMATRIX V;
    DirectX::XMMATRIX InvV;
    DirectX::XMMATRIX P;
    DirectX::XMMATRIX InvP;
    Scene* Scene;
    Heap* Heap;

    EnvironmentMap* EnvironmentMap;
    LightImportanceSampler* LightImportanceSampler;
    GBufferPrePass* GBufferPrePass;

    std::vector<ObjectTransform> ObjectTransforms;

    RenderBackendConfig* BackendConfig;
    PathTracerConfig* PathTracerConfig;
    RasterConfig* RasterConfig;

    uint32_t LsdBasePunctuals = 0;
    uint32_t LsdBaseEmissives = 0;
    uint32_t LsdCount = 0;

    uint32_t FrameIndex = 0;
};

#endif
#ifndef H_GBUFFER_PRE_PASS_H
#define H_GBUFFER_PRE_PASS_H

#include <d3d12.h>

#include "HWI/D12Resource.h"
#include "HWI/DescriptorSet.h"
#include "HWI/Heap.h"
#include "HWI/Pipeline.h"
#include "HWI/RootSig.h"
#include "Render/Camera.h"
#include "Scene/SceneCPU.h"
#include "Utils/CBVs.h"
#include "Utils/D3DUtils.h"

struct Scene;
class D3D;
class Heap;

#define GBUFFER_FORMAT_MAT_IDX      DXGI_FORMAT_R8_UINT
#define GBUFFER_FORMAT_NORMALS_UV   DXGI_FORMAT_R16G16B16A16_FLOAT
#define GBUFFER_FORMAT_MV           DXGI_FORMAT_R32G32_FLOAT
#define GBUFFER_FORMAT_DEPTH        DXGI_FORMAT_D32_FLOAT
#define GBUFFER_FORMAT_DEPTH_SRV    DXGI_FORMAT_R32_FLOAT

struct GBufferPrePassConfig
{
    bool IsAnimationEnabled;
    bool IsJitterEnabled;

    uint32_t JitterSeed;

    Camera* Camera;

    DirectX::XMMATRIX V;
    DirectX::XMMATRIX P;

    std::vector<ObjectInstance> ObjectInstances;

    uint32_t FrameIndex = 0;
};

class GBufferPrePass
{
public:
    void Init(const D3D* d3d, Heap* heap, UploadHeap* uploadHeapCBV);
    void LoadSceneData(const D3D* d3d, Scene* scene);
    void Render(ID3D12GraphicsCommandList* cmdList, Heap* heap, Scene* scene, const GBufferPrePassConfig& config, const std::vector<
                uint32_t>* renderOrder = nullptr, const std::vector<bool>* tombstones = nullptr);
    void UnreserveData();

    [[nodiscard]] D12Resource* GetGBufferMaterialIdx() { return &m_gbufferTexMaterialIdx; }
    [[nodiscard]] D12Resource* GetGBufferNormalsUv() { return &m_gbufferTexNormalsUv; }
    [[nodiscard]] D12Resource* GetGBufferDepth() { return &m_gbufferTexDepth; }
    [[nodiscard]] D12Resource* GetGBufferMv() { return &m_gbufferTexMv; }

    [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE GetDsvHandle() const { return m_heapDSV.GetDescriptorHandleAtIndex(m_heapIdxDepth); }

    static size_t GetCbvRequiredSize()
    {
        return Align(sizeof(CbvMatrices_VP), 256);
    }

private:
    Heap m_heapRTV;
    Heap m_heapDSV;
    uint32_t m_heapIdxMatIdx = 0;
    uint32_t m_heapIdxNormalsUv = 0;
    uint32_t m_heapIdxMv = 0;
    uint32_t m_heapIdxDepth = 0;
    std::vector<DirectX::XMFLOAT4> m_rtvClearValues;

    DirectX::XMMATRIX m_prevV{};

    D12Resource m_gbufferTexMaterialIdx;
    D12Resource m_gbufferTexNormalsUv;
    D12Resource m_gbufferTexDepth;
    D12Resource m_gbufferTexMv;

    Pipeline m_pipeline;
    RootSig m_rootSig;
    DescriptorSet m_set;
    RootConstants m_rootConstants;
};

#endif
//
// Created by fionaw on 22/09/2025.
//

#include "System/pch.h"
#include "HWI/D3D.h"

#include "Utils/Helper.h"
#include "System/Config.h"
#include "System/Win32App.h"

#if !NDEBUG
#   include "Debug/DebugOutputRedirector.h"
#endif


// Helper function for acquiring the first available hardware adapter that supports Direct3D 12.
// If no such adapter can be found, *ppAdapter will be set to nullptr.
_Use_decl_annotations_

void getHardwareAdapter(
    IDXGIFactory1* pFactory,
    IDXGIAdapter1** ppAdapter,
    const bool requestHighPerformanceAdapter = false)
{
    *ppAdapter = nullptr;

    ComPtr<IDXGIAdapter1> adapter;

    ComPtr<IDXGIFactory6> factory6;
    if (SUCCEEDED(pFactory->QueryInterface(IID_PPV_ARGS(&factory6))))
    {
        for (
            UINT adapterIndex = 0;
            SUCCEEDED(factory6->EnumAdapterByGpuPreference(
                adapterIndex,
                requestHighPerformanceAdapter == true ? DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE :
                DXGI_GPU_PREFERENCE_UNSPECIFIED,
                IID_PPV_ARGS(&adapter)));
            ++adapterIndex)
        {
            DXGI_ADAPTER_DESC1 desc;
            adapter->GetDesc1(&desc);

            if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
            {
                // Don't select the Basic Render Driver adapter.
                // If you want a software adapter, pass in "/warp" on the command line.
                continue;
            }

            // Check to see whether the adapter supports Direct3D 12, but don't create the
            // actual device yet.
            if (SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), nullptr)))
            {
                break;
            }
        }
    }

    if (adapter.Get() == nullptr)
    {
        for (UINT adapterIndex = 0; SUCCEEDED(pFactory->EnumAdapters1(adapterIndex, &adapter)); ++adapterIndex)
        {
            DXGI_ADAPTER_DESC1 desc;
            adapter->GetDesc1(&desc);

            if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
            {
                // Don't select the Basic Render Driver adapter.
                // If you want a software adapter, pass in "/warp" on the command line.
                continue;
            }

            // Check to see whether the adapter supports Direct3D 12, but don't create the
            // actual device yet.
            if (SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), nullptr)))
            {
                break;
            }
        }
    }

    *ppAdapter = adapter.Detach();
}

D3D::~D3D()
{
    if (m_logFile.is_open())
        m_logFile.close();
}

void D3D::Init(const size_t width, const size_t height)
{
    UINT dxgiFactoryFlags = 0;

#ifndef NDEBUG
    {
        ComPtr<ID3D12Debug> debugController;
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debugController))))
        {
            debugController->EnableDebugLayer();
            dxgiFactoryFlags |= DXGI_CREATE_FACTORY_DEBUG;

            if (Config::GetSystem().IsGpuValidationEnabled)
            {
                Microsoft::WRL::ComPtr<ID3D12Debug1> debugController1;
                if (SUCCEEDED(debugController.As(&debugController1)))
                {
                    debugController1->SetEnableGPUBasedValidation(TRUE);
                    debugController1->SetEnableSynchronizedCommandQueueValidation(TRUE);
                }
            }
        }
    }
#endif

    V(CreateDXGIFactory2(dxgiFactoryFlags, IID_PPV_ARGS(&m_factory)));

    if (m_useWarpDevice)
    {
        ComPtr<IDXGIAdapter> warpAdapter;
        V(m_factory->EnumWarpAdapter(IID_PPV_ARGS(&warpAdapter)));

        V(D3D12CreateDevice(
            warpAdapter.Get(),
            D3D_FEATURE_LEVEL_12_1,
            IID_PPV_ARGS(&m_device)
        ));
    }
    else
    {
        ComPtr<IDXGIAdapter1> hardwareAdapter;
        getHardwareAdapter(m_factory.Get(), &hardwareAdapter, true);

        DXGI_ADAPTER_DESC1 desc{};
        hardwareAdapter->GetDesc1(&desc);
        std::wcout
            << L"Hardware Adaptor Information:\n"
            << L"GPU: " << desc.Description << L'\n'
            << L"Vendor ID: 0x" << std::hex << desc.VendorId << std::dec << L'\n'
            << L"Device ID: 0x" << std::hex << desc.DeviceId << std::dec << L'\n'
            << L"Dedicated VRAM: "
            << (desc.DedicatedVideoMemory / (1024 * 1024))
            << L" MB\n";

        V(D3D12CreateDevice(
            hardwareAdapter.Get(),
            D3D_FEATURE_LEVEL_12_1,
            IID_PPV_ARGS(&m_device)
        ));
    }

    ComPtr<IDXGIFactory5> factory5;
    HRESULT hr = m_factory.As(&factory5);
    if (SUCCEEDED(hr))
    {
        BOOL allowTearing = FALSE;
        hr = factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allowTearing, sizeof(allowTearing));
        m_tearingSupport = SUCCEEDED(hr) && allowTearing;
    }

#if !NDEBUG
    if (SUCCEEDED(m_device.As(&m_infoQueue)))
    {
        m_logFile.open("d3d12log.txt");

        V(m_infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR, TRUE));
        V(m_infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION, TRUE));
        V(m_infoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_WARNING, FALSE));

        DWORD cookie = 0;
        V(m_infoQueue->RegisterMessageCallback(
            DebugMessageCallback,
            D3D12_MESSAGE_CALLBACK_FLAG_NONE,
            &std::cout, // passed to callback as `context`
            &cookie));

        V(m_infoQueue->RegisterMessageCallback(
            DebugMessageCallback,
            D3D12_MESSAGE_CALLBACK_FLAG_NONE,
            &m_logFile, // passed to callback as `context`
            &cookie));

        // You can also filter messages if it's too noisy
    }
#endif

    D3D12_FEATURE_DATA_D3D12_OPTIONS5 options5 = {};
    {
        ID3D12Device16* device16 = nullptr;
        hr = m_device->QueryInterface(IID_PPV_ARGS(&device16));

        if (SUCCEEDED(hr))
        {
            hr = device16->CheckFeatureSupport1(
                D3D12_FEATURE_D3D12_OPTIONS5,
                &options5,
                sizeof(options5),
                621
            );

            device16->Release();
        }
        else
        {
            hr = E_NOINTERFACE;
        }

        if (FAILED(hr))
        {
            options5.RaytracingTier = D3D12_RAYTRACING_TIER_1_0;
        }
    }
    m_rayTracingSupported = options5.RaytracingTier >= D3D12_RAYTRACING_TIER_1_1;

    // Describe and create the command queue.
    D3D12_COMMAND_QUEUE_DESC queueDesc = {};
    queueDesc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;

    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    V(m_device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&m_commandQueueDirect.Queue)));
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE;
    V(m_device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&m_commandQueueCompute.Queue)));
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_COPY;
    V(m_device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&m_commandQueueCopy.Queue)));

    InitFrameResources(width, height);

    // Create synchronization objects and wait until assets have been uploaded to the GPU.
    {
        V(m_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_commandQueueDirect.Fence)));
        V(m_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_commandQueueCompute.Fence)));
        V(m_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_commandQueueCopy.Fence)));

        // Create an event handle to use for frame synchronization.
        m_fenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
        if (m_fenceEvent == nullptr)
        {
            V(HRESULT_FROM_WIN32(GetLastError()));
        }
    }

    for (int i = 0; i < NUM_FRAMES_IN_FLIGHT; i++)
        m_frameBufferFences[i] = 0;

    CherryPrint("D3D Initialized");
}

ComPtr<ID3D12GraphicsCommandList> D3D::CreateCmdList(ID3D12CommandAllocator* allocator,
                                                     const D3D12_COMMAND_LIST_TYPE type) const
{
    ComPtr<ID3D12GraphicsCommandList> cmdList = nullptr;
    V(m_device->CreateCommandList(0, type, allocator, nullptr, IID_PPV_ARGS(&cmdList)));

    return cmdList;
}

void D3D::InitFrameResources(uint32_t width, uint32_t height)
{
    uint32_t msaaSamples = Config::GetRender().MsaaSampleCount;

    if (msaaSamples > 1)
    {
        D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS msaaInfo{};
        msaaInfo.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        msaaInfo.SampleCount = msaaSamples;
        msaaInfo.Flags = D3D12_MULTISAMPLE_QUALITY_LEVELS_FLAG_NONE;

        V(m_device->CheckFeatureSupport(
            D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS,
            &msaaInfo,
            sizeof(msaaInfo)));

        const bool msaa4Unsupported = msaaInfo.NumQualityLevels == 0;
        if (msaa4Unsupported)
        {
            Config::GetRender().MsaaSampleCount = 1;
            msaaSamples = 1;
        }
    }

    // Create descriptor heaps.
    {
        // Describe and create a render target view (RTV) descriptor heap.
        D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc = {};
        rtvHeapDesc.NumDescriptors = NUM_FRAMES_IN_FLIGHT + (msaaSamples > 1 ? 1 : 0);
        rtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        rtvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        V(m_device->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(&m_rtvHeap)));

        m_rtvDescriptorSize = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

        D3D12_DESCRIPTOR_HEAP_DESC dsvHeapDesc = {};
        dsvHeapDesc.NumDescriptors = 1;
        dsvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        dsvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        V(m_device->CreateDescriptorHeap(&dsvHeapDesc, IID_PPV_ARGS(&m_dsvHeap)));

        m_dsvDescriptorSize = m_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    }

    CD3DX12_CPU_DESCRIPTOR_HANDLE rtvHandle(m_rtvHeap->GetCPUDescriptorHandleForHeapStart());
    CD3DX12_CPU_DESCRIPTOR_HANDLE dsvHandle(m_dsvHeap->GetCPUDescriptorHandleForHeapStart());

    if (msaaSamples > 1)
    {
        D3D12_CLEAR_VALUE clearValue = {};
        clearValue.Format = Config::GetRender().RtvFormat;
        clearValue.Color[0] = Config::GetRender().RtvClearColor[0];
        clearValue.Color[1] = Config::GetRender().RtvClearColor[1];
        clearValue.Color[2] = Config::GetRender().RtvClearColor[2];
        clearValue.Color[3] = Config::GetRender().RtvClearColor[3];

        D3D12_RESOURCE_DESC desc = {};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.MipLevels = 1;
        desc.DepthOrArraySize = 1;
        desc.Width = width;
        desc.Height = height;
        desc.Format = Config::GetRender().RtvFormat;
        desc.SampleDesc.Count = msaaSamples;
        desc.SampleDesc.Quality = 0;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        m_msaaRTV.Init("MSAA RTV", m_device.Get(), desc, D3D12_RESOURCE_STATE_RENDER_TARGET, &clearValue);

        m_device->CreateRenderTargetView(m_msaaRTV.GetResource(), nullptr, rtvHandle);
        rtvHandle.Offset(1, m_rtvDescriptorSize);
    }

    DXGI_SWAP_CHAIN_DESC1 swapChainDesc = {};
    swapChainDesc.BufferCount = NUM_FRAMES_IN_FLIGHT;
    swapChainDesc.Width = width;
    swapChainDesc.Height = height;
    swapChainDesc.Format = Config::GetRender().RtvFormat;
    swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    swapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    swapChainDesc.SampleDesc.Count = 1;
    swapChainDesc.SampleDesc.Quality = 0;
    swapChainDesc.Flags = m_tearingSupport ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;

    if (!m_swapChain)
    {
        ComPtr<IDXGISwapChain1> swapChain;
        V(m_factory->CreateSwapChainForHwnd(
            m_commandQueueDirect.Queue.Get(), // Swap chain needs the queue so that it can force a flush on it.
            Win32App::GetHwnd(),
            &swapChainDesc,
            nullptr,
            nullptr,
            &swapChain
        ));
        // This sample does not support fullscreen transitions.
        V(m_factory->MakeWindowAssociation(Win32App::GetHwnd(), DXGI_MWA_NO_ALT_ENTER));
        V(swapChain.As(&m_swapChain));
    }
    else
    {
        for (int i = 0; i < NUM_FRAMES_IN_FLIGHT; i++)
        {
            m_rtvs[i].Reset();
        }
        m_depthStencilBuffer.Reset();

        V(m_swapChain->ResizeBuffers(
            NUM_FRAMES_IN_FLIGHT,
            width,
            height,
            Config::GetRender().RtvFormat,
            m_tearingSupport ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0));
    }

    m_frameIndex = m_swapChain->GetCurrentBackBufferIndex();

    // Create frame resources.
    {
        auto heapProperties = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_DEFAULT);

        // Create an RTV for each frame.
        for (UINT n = 0; n < NUM_FRAMES_IN_FLIGHT; n++)
        {
            ComPtr<ID3D12Resource> rtvResource;
            V(m_swapChain->GetBuffer(n, IID_PPV_ARGS(&rtvResource)));
            m_device->CreateRenderTargetView(rtvResource.Get(), nullptr, rtvHandle);
            rtvHandle.Offset(1, m_rtvDescriptorSize);

            D3D12_RESOURCE_DESC desc = {};
            desc.Width = width;
            desc.Height = height;
            desc.Format = Config::GetRender().RtvFormat;
            desc.DepthOrArraySize = 1;
            desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            desc.MipLevels = 1;
            desc.SampleDesc.Count = 1;
            desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

            m_rtvs[n] = D12Resource(rtvResource, D3D12_RESOURCE_STATE_PRESENT, desc);
            std::wstring name = std::wstring(L"Swapchain Backbuffer #") + std::to_wstring(n);
            V(rtvResource->SetName(name.c_str()));
        }

        const float depthClearValue = Config::GetRender().DepthBufferType == DepthBufferType::eForward ? 1.0f : 0.0f;
        D3D12_CLEAR_VALUE clearValue = {};
        clearValue.Format = Config::GetRender().DsvFormat;
        clearValue.DepthStencil = {depthClearValue, 0};
        auto dsvResourceDesc = CD3DX12_RESOURCE_DESC::Tex2D(DXGI_FORMAT_R32_TYPELESS, width, height, 1, 1, msaaSamples, 0,
                                                            D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);

        // Create a single DSV, raster backends will be force flushed each frame as they are for debugging
        V(m_device->CreateCommittedResource(&heapProperties, D3D12_HEAP_FLAG_NONE, &dsvResourceDesc,
                                                D3D12_RESOURCE_STATE_DEPTH_WRITE, &clearValue,
                                                IID_PPV_ARGS(&m_depthStencilBuffer)));
        D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc = {};
        dsvDesc.Format = Config::GetRender().DsvFormat;
        dsvDesc.ViewDimension = msaaSamples > 1 ? D3D12_DSV_DIMENSION_TEXTURE2DMS : D3D12_DSV_DIMENSION_TEXTURE2D;
        m_device->CreateDepthStencilView(m_depthStencilBuffer.Get(), &dsvDesc, dsvHandle);
        dsvHandle.Offset(1, m_dsvDescriptorSize);
    }
}

ComPtr<ID3D12CommandAllocator> D3D::CreateAllocator(const D3D12_COMMAND_LIST_TYPE type) const
{
    ComPtr<ID3D12CommandAllocator> commandAllocator;
    V(m_device->CreateCommandAllocator(type, IID_PPV_ARGS(&commandAllocator)));
    return commandAllocator;
}

ComPtr<ID3D12GraphicsCommandList> D3D::GetAvailableCmdList(const D3D12_COMMAND_LIST_TYPE type)
{
    ComPtr<ID3D12CommandAllocator> commandAllocator;
    ComPtr<ID3D12GraphicsCommandList> cmdList;

    CommandQueue& queue = getQueue(type);

    if (!queue.AllocatorPool.empty() && IsFenceComplete(queue.AllocatorPool.front().Fence, type))
    {
        commandAllocator = queue.AllocatorPool.front().Allocator;
        queue.AllocatorPool.pop();

        V(commandAllocator->Reset());
    }
    else
    {
        commandAllocator = CreateAllocator(type);
        CherryPrint("Allocator Created!");
    }

    if (!queue.CommandListPool.empty())
    {
        cmdList = queue.CommandListPool.front();
        queue.CommandListPool.pop();

        V(cmdList->Reset(commandAllocator.Get(), nullptr));
    }
    else
    {
        cmdList = CreateCmdList(commandAllocator.Get(), type);
        CherryPrint("CmdList Created!");
    }

    // Associate the command allocator with the command list so that it can be
    // retrieved when the command list is executed.
    V(cmdList->SetPrivateDataInterface(__uuidof(ID3D12CommandAllocator), commandAllocator.Get()));
    return cmdList;
}

void D3D::DestroyAllCmdListsAndAllocators()
{
    std::queue<CommandAllocatorEntry> emptyAlloc;
    std::swap(m_commandQueueDirect.AllocatorPool, emptyAlloc);
    std::swap(m_commandQueueCompute.AllocatorPool, emptyAlloc);
    std::swap(m_commandQueueCopy.AllocatorPool, emptyAlloc);

    std::queue<ComPtr<ID3D12GraphicsCommandList>> emptyList;
    std::swap(m_commandQueueDirect.CommandListPool, emptyList);
    std::swap(m_commandQueueCompute.CommandListPool, emptyList);
    std::swap(m_commandQueueCopy.CommandListPool, emptyList);
}

void D3D::ExecuteCommandList(ID3D12GraphicsCommandList* cmdList)
{
    CommandQueue& queue = getQueue(cmdList->GetType());

    ID3D12CommandAllocator* commandAllocator;
    UINT dataSize = sizeof(commandAllocator);

    V(cmdList->GetPrivateData(__uuidof(ID3D12CommandAllocator), &dataSize, &commandAllocator));

    ID3D12CommandList* ppCommandLists[] = {cmdList};
    queue.Queue->ExecuteCommandLists(_countof(ppCommandLists), ppCommandLists);

    const UINT64 fence = queue.NextFenceValue;
    V(queue.Queue->Signal(queue.Fence.Get(), fence));
    queue.NextFenceValue++;

    queue.AllocatorPool.push({fence, commandAllocator});
    queue.CommandListPool.emplace(cmdList);
    commandAllocator->Release();
}

void D3D::Present()
{
    const UINT syncInterval = Config::GetSystem().VSyncEnabled ? 1 : 0;
    const UINT presentFlags = m_tearingSupport && syncInterval == 0 ? DXGI_PRESENT_ALLOW_TEARING : 0;
    V(m_swapChain->Present(syncInterval, presentFlags));

    CommandQueue& queue = getQueue(D3D12_COMMAND_LIST_TYPE_DIRECT);

    const UINT64 fence = queue.NextFenceValue;
    V(queue.Queue->Signal(queue.Fence.Get(), fence));
    m_frameBufferFences[m_frameIndex] = fence;
    queue.NextFenceValue++;

    m_frameIndex = m_swapChain->GetCurrentBackBufferIndex();

    WaitForSignal(m_frameBufferFences[m_frameIndex], D3D12_COMMAND_LIST_TYPE_DIRECT);

    if (Config::GetSystem().ForceSyncCpuGpu)
        Flush();
}

UINT64 D3D::Signal(const D3D12_COMMAND_LIST_TYPE type)
{
    CommandQueue& queue = getQueue(type);
    const UINT64 value = queue.NextFenceValue;
    V(queue.Queue->Signal(queue.Fence.Get(), value));
    queue.NextFenceValue++;
    return value;
}

void D3D::Flush()
{
    UINT64 fence = 0;

    fence = Signal(D3D12_COMMAND_LIST_TYPE_DIRECT);
    WaitForSignal(fence, D3D12_COMMAND_LIST_TYPE_DIRECT);

    fence = Signal(D3D12_COMMAND_LIST_TYPE_COMPUTE);
    WaitForSignal(fence, D3D12_COMMAND_LIST_TYPE_COMPUTE);

    fence = Signal(D3D12_COMMAND_LIST_TYPE_COPY);
    WaitForSignal(fence, D3D12_COMMAND_LIST_TYPE_COPY);

    V(m_device->GetDeviceRemovedReason());
}

void D3D::WaitForSignal(const UINT64 fence, const D3D12_COMMAND_LIST_TYPE type)
{
    if (!IsFenceComplete(fence, type))
    {
        V(getQueue(type).Fence->SetEventOnCompletion(fence, m_fenceEvent));
        WaitForSingleObject(m_fenceEvent, INFINITE);
    }
}

bool D3D::IsFenceComplete(const UINT64 fenceVal, const D3D12_COMMAND_LIST_TYPE type)
{
    return getQueue(type).Fence->GetCompletedValue() >= fenceVal;
}

CommandQueue& D3D::getQueue(const D3D12_COMMAND_LIST_TYPE type)
{
    switch (type)
    {
    case D3D12_COMMAND_LIST_TYPE_DIRECT:
        return m_commandQueueDirect;
    case D3D12_COMMAND_LIST_TYPE_COMPUTE:
        return m_commandQueueCompute;
    case D3D12_COMMAND_LIST_TYPE_COPY:
        return m_commandQueueCopy;
    default:
        throw std::exception("Unsupported command queue type");
    }
}

#include <gtest/gtest.h>
#include "proxy/dxgi_proxy.h"
#include "core/dll_lifecycle.h"
#include "core/injector_runtime.h"
#include "core/logger.h"
#include "core/perf_trace.h"
#include "proxy/system_dxgi.h"
#include "openxr/openxr_manager.h"
#include "fake_desktop_cursor_port.h"
#include "fake_openxr_events.h"
#include "fake_openxr_tracking.h"
#include "fake_openxr_runtime.h"
#include "ngx/ngx_interceptor.h"
#include <wrl/client.h>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_set>

using Microsoft::WRL::ComPtr;

namespace fs25vr {

static std::unique_ptr<InjectorRuntime> MakeRuntime(
    std::shared_ptr<OpenXrManager> openXrManager,
    std::shared_ptr<VRBridge> vrBridge = nullptr,
    std::shared_ptr<IDesktopCursorPort> cursorPort = nullptr) {
    InjectorRuntime::Dependencies deps;
    deps.openXrManager = std::move(openXrManager);
    deps.vrBridge = std::move(vrBridge);
    deps.cursorPort = std::move(cursorPort);
    return std::make_unique<InjectorRuntime>(std::move(deps));
}

class MockFailingOpenXrDispatch : public IOpenXrDispatch {
public:
    XrResult EnumerateInstanceExtensionProperties(const char*, uint32_t, uint32_t*, XrExtensionProperties*) override {
        return XR_ERROR_RUNTIME_UNAVAILABLE;
    }
    XrResult CreateInstance(const XrInstanceCreateInfo*, XrInstance*) override {
        return XR_ERROR_RUNTIME_UNAVAILABLE;
    }
    XrResult DestroyInstance(XrInstance) override { return XR_SUCCESS; }
    XrResult GetInstanceProperties(XrInstance, XrInstanceProperties*) override { return XR_ERROR_RUNTIME_UNAVAILABLE; }
    XrResult GetSystem(XrInstance, const XrSystemGetInfo*, XrSystemId*) override { return XR_ERROR_RUNTIME_UNAVAILABLE; }
    XrResult GetSystemProperties(XrInstance, XrSystemId, XrSystemProperties*) override { return XR_ERROR_RUNTIME_UNAVAILABLE; }
    XrResult EnumerateViewConfigurationViews(XrInstance, XrSystemId, XrViewConfigurationType, uint32_t, uint32_t*, XrViewConfigurationView*) override { return XR_ERROR_RUNTIME_UNAVAILABLE; }
    XrResult GetD3D12GraphicsRequirementsKHR(XrInstance, XrSystemId, XrGraphicsRequirementsD3D12KHR*) override { return XR_ERROR_RUNTIME_UNAVAILABLE; }
    XrResult CreateSession(XrInstance, const XrSessionCreateInfo*, XrSession*) override { return XR_ERROR_FUNCTION_UNSUPPORTED; }
    XrResult BeginSession(XrSession, const XrSessionBeginInfo*) override { return XR_ERROR_FUNCTION_UNSUPPORTED; }
    XrResult EndSession(XrSession) override { return XR_SUCCESS; }
    XrResult DestroySession(XrSession) override { return XR_SUCCESS; }
    XrResult CreateReferenceSpace(XrSession, const XrReferenceSpaceCreateInfo*, XrSpace*) override { return XR_ERROR_FUNCTION_UNSUPPORTED; }
    XrResult DestroySpace(XrSpace) override { return XR_SUCCESS; }
    XrResult LocateSpace(XrSpace, XrSpace, XrTime, XrSpaceLocation*) override { return XR_ERROR_FUNCTION_UNSUPPORTED; }
    XrResult LocateViews(XrSession, const XrViewLocateInfo*, XrViewState*, uint32_t, uint32_t*, XrView*) override { return XR_ERROR_FUNCTION_UNSUPPORTED; }
    XrResult EnumerateSwapchainFormats(XrSession, uint32_t, uint32_t*, int64_t*) override { return XR_ERROR_FUNCTION_UNSUPPORTED; }
    XrResult CreateSwapchain(XrSession, const XrSwapchainCreateInfo*, XrSwapchain*) override { return XR_ERROR_FUNCTION_UNSUPPORTED; }
    XrResult DestroySwapchain(XrSwapchain) override { return XR_SUCCESS; }
    XrResult EnumerateSwapchainImages(XrSwapchain, uint32_t, uint32_t*, XrSwapchainImageBaseHeader*) override { return XR_ERROR_FUNCTION_UNSUPPORTED; }
    XrResult AcquireSwapchainImage(XrSwapchain, const XrSwapchainImageAcquireInfo*, uint32_t*) override { return XR_ERROR_FUNCTION_UNSUPPORTED; }
    XrResult WaitSwapchainImage(XrSwapchain, const XrSwapchainImageWaitInfo*) override { return XR_ERROR_FUNCTION_UNSUPPORTED; }
    XrResult ReleaseSwapchainImage(XrSwapchain, const XrSwapchainImageReleaseInfo*) override { return XR_ERROR_FUNCTION_UNSUPPORTED; }
    XrResult WaitFrame(XrSession, const XrFrameWaitInfo*, XrFrameState*) override { return XR_ERROR_FUNCTION_UNSUPPORTED; }
    XrResult BeginFrame(XrSession, const XrFrameBeginInfo*) override { return XR_ERROR_FUNCTION_UNSUPPORTED; }
    XrResult EndFrame(XrSession, const XrFrameEndInfo*) override { return XR_ERROR_FUNCTION_UNSUPPORTED; }
};

TEST(DxgiProxyTest, ResolvesSystemDxgiExports) {
    SystemDxgi systemDxgi;
    ASSERT_TRUE(systemDxgi.LoadSystemDxgi());

    const char* exportNames[] = {
        "CreateDXGIFactory",
        "CreateDXGIFactory1",
        "CreateDXGIFactory2",
        "DXGIDeclareAdapterRemovalSupport",
        "DXGIGetDebugInterface1",
        "ApplyCompatResolutionQuirking",
        "CompatString",
        "CompatValue",
        "DXGID3D10CreateDevice",
        "DXGID3D10CreateLayeredDevice",
        "DXGID3D10GetLayeredDeviceSize",
        "DXGID3D10RegisterLayers",
        "DXGIDisableVBlankVirtualization",
        "DXGIDumpJournal",
        "DXGIReportAdapterConfiguration",
        "PIXBeginCapture",
        "PIXEndCapture",
        "PIXGetCaptureState",
        "SetAppCompatStringPointer",
        "UpdateHMDEmulationStatus"
    };

    for (const char* name : exportNames) {
        FARPROC proc = systemDxgi.GetExport(name);
        EXPECT_NE(proc, nullptr) << "Failed to resolve system export: " << name;
    }
}

TEST(DxgiProxyTest, ForwardsCreateDXGIFactory1SilentlyInPassThrough) {
    auto mockDispatch = std::make_shared<MockFailingOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    auto systemDxgi = std::make_shared<SystemDxgi>();

    DxgiProxy proxy(systemDxgi, openXrManager, nullptr, nullptr, std::make_shared<MirrorWindowController>(), nullptr);

    ComPtr<IDXGIFactory1> factory;
    HRESULT hr = proxy.CreateDXGIFactory1(IID_PPV_ARGS(&factory));

    EXPECT_EQ(hr, S_OK);
    ASSERT_NE(factory.Get(), nullptr);

    EXPECT_TRUE(openXrManager->IsPassThrough());
    EXPECT_FALSE(openXrManager->IsActive());
}

TEST(DxgiProxyTest, ForwardsCreateDXGIFactory2SilentlyInPassThrough) {
    auto mockDispatch = std::make_shared<MockFailingOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    auto systemDxgi = std::make_shared<SystemDxgi>();

    DxgiProxy proxy(systemDxgi, openXrManager, nullptr, nullptr, std::make_shared<MirrorWindowController>(), nullptr);

    ComPtr<IDXGIFactory2> factory;
    HRESULT hr = proxy.CreateDXGIFactory2(0, IID_PPV_ARGS(&factory));

    EXPECT_EQ(hr, S_OK);
    ASSERT_NE(factory.Get(), nullptr);
    EXPECT_TRUE(openXrManager->IsPassThrough());
}

class DxgiCallingOpenXrRuntime : public FakeOpenXrRuntime {
public:
    DxgiProxy* proxy = nullptr;
    HRESULT nestedResult = E_PENDING;
    ComPtr<IDXGIFactory1> nestedFactory;

    XrResult GetSystem(XrInstance instance, const XrSystemGetInfo* getInfo, XrSystemId* systemId) override {
        nestedResult = proxy->CreateDXGIFactory1(IID_PPV_ARGS(&nestedFactory));
        return FakeOpenXrRuntime::GetSystem(instance, getInfo, systemId);
    }
};

TEST(DxgiProxyTest, RuntimeCreatingAFactoryDuringInitializationDoesNotDeadlock) {
    auto* runtime = new std::shared_ptr<DxgiCallingOpenXrRuntime>(std::make_shared<DxgiCallingOpenXrRuntime>());
    auto* openXrManager = new std::shared_ptr<OpenXrManager>(std::make_shared<OpenXrManager>(*runtime));
    auto* proxy = new DxgiProxy(std::make_shared<SystemDxgi>(), *openXrManager, nullptr, nullptr,
                                std::make_shared<MirrorWindowController>(), nullptr);
    (*runtime)->proxy = proxy;

    auto result = std::make_shared<std::promise<bool>>();
    std::future<bool> outerCall = result->get_future();
    std::thread([proxy, result] {
        ComPtr<IDXGIFactory1> factory;
        HRESULT hr = proxy->CreateDXGIFactory1(IID_PPV_ARGS(&factory));
        result->set_value(SUCCEEDED(hr) && factory != nullptr);
    }).detach();
    if (outerCall.wait_for(std::chrono::seconds(10)) != std::future_status::ready) {
        FAIL() << "CreateDXGIFactory1 deadlocked when the runtime re-entered it during OpenXR initialization.";
    }

    EXPECT_TRUE(outerCall.get());
    EXPECT_EQ((*runtime)->nestedResult, S_OK);
    EXPECT_NE((*runtime)->nestedFactory.Get(), nullptr);
    EXPECT_TRUE((*openXrManager)->IsActive());

    (*runtime)->nestedFactory.Reset();
    delete proxy;
    delete openXrManager;
    delete runtime;
}

class GraphicsBindingRequiredOpenXrRuntime : public FakeOpenXrRuntime {
public:
    uint32_t createSessionCalls = 0;

    XrResult CreateSession(XrInstance instance, const XrSessionCreateInfo* createInfo, XrSession* session) override {
        ++createSessionCalls;
        if (!createInfo || !createInfo->next) return XR_ERROR_GRAPHICS_DEVICE_INVALID;
        return FakeOpenXrRuntime::CreateSession(instance, createInfo, session);
    }
};

TEST(DxgiProxyTest, SessionWaitsForTheGamesD3D12DeviceInsteadOfBeingCreatedAtStartup) {
    auto runtime = std::make_shared<GraphicsBindingRequiredOpenXrRuntime>();
    auto openXrManager = std::make_shared<OpenXrManager>(runtime);
    DxgiProxy proxy(std::make_shared<SystemDxgi>(), openXrManager, nullptr, nullptr,
                    std::make_shared<MirrorWindowController>(), nullptr);

    ComPtr<IDXGIFactory1> factory;
    ASSERT_EQ(proxy.CreateDXGIFactory1(IID_PPV_ARGS(&factory)), S_OK);
    EXPECT_TRUE(openXrManager->IsActive());
    EXPECT_EQ(runtime->createSessionCalls, 0u);
    EXPECT_FALSE(openXrManager->HasSession());

    auto* device = reinterpret_cast<ID3D12Device*>(static_cast<uintptr_t>(0x1000));
    auto* queue = reinterpret_cast<ID3D12CommandQueue*>(static_cast<uintptr_t>(0x2000));
    openXrManager->SetD3D12DeviceAndQueue(device, queue);
    EXPECT_EQ(runtime->createSessionCalls, 1u);
    EXPECT_TRUE(openXrManager->HasSession());
    EXPECT_TRUE(openXrManager->HasTrackingSpaces());
}

class MockActiveOpenXrDispatch : public IOpenXrDispatch {
public:
    uint32_t acquireSwapchainImageCalls = 0;
    uint32_t waitSwapchainImageCalls = 0;
    uint32_t releaseSwapchainImageCalls = 0;
    uint32_t waitFrameCalls = 0;
    uint32_t beginFrameCalls = 0;
    uint32_t endFrameCalls = 0;

    XrResult EnumerateInstanceExtensionProperties(const char*, uint32_t propertyCapacityInput, uint32_t* propertyCountOutput, XrExtensionProperties* properties) override {
        if (propertyCountOutput) *propertyCountOutput = 1;
        if (propertyCapacityInput > 0 && properties) {
            properties[0].type = XR_TYPE_EXTENSION_PROPERTIES;
            properties[0].next = nullptr;
            strncpy_s(properties[0].extensionName, XR_KHR_D3D12_ENABLE_EXTENSION_NAME, XR_MAX_EXTENSION_NAME_SIZE - 1);
            properties[0].extensionVersion = 1;
        }
        return XR_SUCCESS;
    }
    XrResult CreateInstance(const XrInstanceCreateInfo*, XrInstance* instance) override {
        if (instance) *instance = reinterpret_cast<XrInstance>(static_cast<uintptr_t>(0xDEADBEEF));
        return XR_SUCCESS;
    }
    XrResult DestroyInstance(XrInstance) override { return XR_SUCCESS; }
    XrResult GetInstanceProperties(XrInstance, XrInstanceProperties* props) override {
        if (props) {
            strncpy_s(props->runtimeName, "MockVR Runtime", XR_MAX_RUNTIME_NAME_SIZE - 1);
            props->runtimeVersion = XR_MAKE_VERSION(1, 0, 0);
        }
        return XR_SUCCESS;
    }
    XrResult GetSystem(XrInstance, const XrSystemGetInfo*, XrSystemId* systemId) override {
        if (systemId) *systemId = 12345;
        return XR_SUCCESS;
    }
    XrResult GetSystemProperties(XrInstance, XrSystemId, XrSystemProperties* props) override {
        if (props) {
            props->systemId = 12345;
            props->trackingProperties.orientationTracking = XR_TRUE;
            props->trackingProperties.positionTracking = XR_TRUE;
        }
        return XR_SUCCESS;
    }
    uint32_t mockRecommendedViewWidth[2] = { 2160, 2160 };
    uint32_t mockRecommendedViewHeight[2] = { 2160, 2160 };
    XrResult EnumerateViewConfigurationViews(XrInstance, XrSystemId, XrViewConfigurationType, uint32_t viewCapacityInput, uint32_t* viewCountOutput, XrViewConfigurationView* configurationViews) override {
        if (viewCountOutput) *viewCountOutput = 2;
        if (viewCapacityInput >= 2 && configurationViews) {
            for (uint32_t i = 0; i < 2; ++i) {
                configurationViews[i].type = XR_TYPE_VIEW_CONFIGURATION_VIEW;
                configurationViews[i].next = nullptr;
                configurationViews[i].recommendedImageRectWidth = mockRecommendedViewWidth[i];
                configurationViews[i].recommendedImageRectHeight = mockRecommendedViewHeight[i];
                configurationViews[i].maxImageRectWidth = 4096;
                configurationViews[i].maxImageRectHeight = 4096;
                configurationViews[i].recommendedSwapchainSampleCount = 1;
                configurationViews[i].maxSwapchainSampleCount = 4;
            }
        }
        return XR_SUCCESS;
    }
    XrResult GetD3D12GraphicsRequirementsKHR(XrInstance, XrSystemId, XrGraphicsRequirementsD3D12KHR* reqs) override {
        if (reqs) {
            reqs->minFeatureLevel = D3D_FEATURE_LEVEL_12_0;
            reqs->adapterLuid = { 0, 0 };
        }
        return XR_SUCCESS;
    }
    FakeOpenXrEventQueue events;
    XrResult PollEvent(XrInstance, XrEventDataBuffer* eventData) override { return events.Poll(eventData); }
    XrResult CreateSession(XrInstance, const XrSessionCreateInfo*, XrSession* session) override {
        if (session) *session = reinterpret_cast<XrSession>(static_cast<uintptr_t>(0xCAFE0001));
        events.PushSessionState(XR_SESSION_STATE_READY);
        return XR_SUCCESS;
    }
    XrResult BeginSession(XrSession, const XrSessionBeginInfo*) override { return XR_SUCCESS; }
    XrResult EndSession(XrSession) override { return XR_SUCCESS; }
    XrResult DestroySession(XrSession) override { return XR_SUCCESS; }
    // Head at (0, 1.5, 0) with the eyes 64 mm apart, both with the same asymmetric FOV; tests
    // move the head and change FOVs through tracking.
    FakeOpenXrTracking tracking = MakeDefaultTracking();
    static FakeOpenXrTracking MakeDefaultTracking() {
        FakeOpenXrTracking tracking;
        tracking.head.pose.position = { 0.0f, 1.5f, 0.0f };
        for (uint32_t i = 0; i < 2; ++i) {
            tracking.SetEyeFov(i, { -0.90f, 0.80f, 0.85f, -0.85f });
            tracking.views[i].pose.position = { (i == 0 ? -0.032f : 0.032f), 1.5f, 0.0f };
        }
        return tracking;
    }
    XrResult CreateReferenceSpace(XrSession, const XrReferenceSpaceCreateInfo* createInfo, XrSpace* space) override {
        return tracking.CreateReferenceSpace(createInfo, space);
    }
    XrResult DestroySpace(XrSpace space) override {
        tracking.DestroySpace(space);
        return XR_SUCCESS;
    }
    std::vector<XrTime> locateSpaceTimes;
    XrResult LocateSpace(XrSpace, XrSpace baseSpace, XrTime time, XrSpaceLocation* location) override {
        locateSpaceTimes.push_back(time);
        return tracking.LocateSpace(baseSpace, location);
    }
    XrResult LocateViews(XrSession, const XrViewLocateInfo*, XrViewState* viewState, uint32_t viewCapacityInput, uint32_t* viewCountOutput, XrView* views) override {
        return tracking.LocateViews(viewState, viewCapacityInput, viewCountOutput, views);
    }
    XrResult EnumerateSwapchainFormats(XrSession, uint32_t formatCapacityInput, uint32_t* formatCountOutput, int64_t* formats) override {
        if (formatCountOutput) *formatCountOutput = 1;
        if (formatCapacityInput > 0 && formats) {
            formats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        }
        return XR_SUCCESS;
    }
    bool failCreateSwapchain = false;
    XrResult CreateSwapchain(XrSession, const XrSwapchainCreateInfo*, XrSwapchain* swapchain) override {
        if (failCreateSwapchain) return XR_ERROR_RUNTIME_FAILURE;
        static uintptr_t s_chain = 0x54AC0001;
        if (swapchain) *swapchain = reinterpret_cast<XrSwapchain>(s_chain++);
        return XR_SUCCESS;
    }
    XrResult DestroySwapchain(XrSwapchain) override { return XR_SUCCESS; }
    XrResult EnumerateSwapchainImages(XrSwapchain, uint32_t imageCapacityInput, uint32_t* imageCountOutput, XrSwapchainImageBaseHeader* images) override {
        if (imageCountOutput) *imageCountOutput = 2;
        if (imageCapacityInput >= 2 && images) {
            for (uint32_t i = 0; i < 2; ++i) {
                auto* d3d12Image = reinterpret_cast<XrSwapchainImageD3D12KHR*>(&images[i]);
                d3d12Image->type = XR_TYPE_SWAPCHAIN_IMAGE_D3D12_KHR;
                d3d12Image->next = nullptr;
                d3d12Image->texture = nullptr;
            }
        }
        return XR_SUCCESS;
    }
    bool enforceCallOrder = false;
    bool isFrameWaiting = false;
    bool isFrameBegun = false;
    std::unordered_set<XrSwapchain> acquiredSwapchains;
    uint32_t callOrderErrors = 0;

    XrResult AcquireSwapchainImage(XrSwapchain swapchain, const XrSwapchainImageAcquireInfo*, uint32_t* index) override {
        acquireSwapchainImageCalls++;
        if (enforceCallOrder && (!isFrameBegun || acquiredSwapchains.count(swapchain) > 0)) {
            callOrderErrors++;
            return XR_ERROR_CALL_ORDER_INVALID;
        }
        if (enforceCallOrder) acquiredSwapchains.insert(swapchain);
        if (index) *index = 0;
        return XR_SUCCESS;
    }
    XrResult WaitSwapchainImage(XrSwapchain swapchain, const XrSwapchainImageWaitInfo*) override {
        waitSwapchainImageCalls++;
        if (enforceCallOrder && (!isFrameBegun || acquiredSwapchains.count(swapchain) == 0)) {
            callOrderErrors++;
            return XR_ERROR_CALL_ORDER_INVALID;
        }
        return XR_SUCCESS;
    }
    XrResult ReleaseSwapchainImage(XrSwapchain swapchain, const XrSwapchainImageReleaseInfo*) override {
        releaseSwapchainImageCalls++;
        if (enforceCallOrder && (!isFrameBegun || acquiredSwapchains.count(swapchain) == 0)) {
            callOrderErrors++;
            return XR_ERROR_CALL_ORDER_INVALID;
        }
        if (enforceCallOrder) acquiredSwapchains.erase(swapchain);
        return XR_SUCCESS;
    }
    XrResult WaitFrame(XrSession, const XrFrameWaitInfo*, XrFrameState* frameState) override {
        waitFrameCalls++;
        if (enforceCallOrder && isFrameBegun) {
            callOrderErrors++;
            return XR_ERROR_CALL_ORDER_INVALID;
        }
        if (enforceCallOrder) isFrameWaiting = true;
        if (frameState) {
            frameState->type = XR_TYPE_FRAME_STATE;
            frameState->predictedDisplayTime = 1000000 + static_cast<XrTime>(waitFrameCalls - 1) * 11111111;
            frameState->predictedDisplayPeriod = 11111111;
            frameState->shouldRender = XR_TRUE;
        }
        return XR_SUCCESS;
    }
    XrResult BeginFrame(XrSession, const XrFrameBeginInfo*) override {
        beginFrameCalls++;
        if (enforceCallOrder && (!isFrameWaiting || isFrameBegun)) {
            callOrderErrors++;
            return XR_ERROR_CALL_ORDER_INVALID;
        }
        if (enforceCallOrder) {
            isFrameWaiting = false;
            isFrameBegun = true;
        }
        return XR_SUCCESS;
    }
    XrFrameEndInfo lastFrameEndInfo{};
    std::vector<XrCompositionLayerQuad> lastSubmittedQuadLayers;

    XrResult EndFrame(XrSession, const XrFrameEndInfo* frameEndInfo) override {
        endFrameCalls++;
        if (enforceCallOrder && (!isFrameBegun || !acquiredSwapchains.empty())) {
            callOrderErrors++;
            return XR_ERROR_CALL_ORDER_INVALID;
        }
        if (enforceCallOrder) isFrameBegun = false;
        if (frameEndInfo) {
            lastFrameEndInfo = *frameEndInfo;
            lastSubmittedQuadLayers.clear();
            if (frameEndInfo->layerCount > 0 && frameEndInfo->layers) {
                for (uint32_t l = 0; l < frameEndInfo->layerCount; ++l) {
                    const auto* baseHeader = frameEndInfo->layers[l];
                    if (baseHeader && baseHeader->type == XR_TYPE_COMPOSITION_LAYER_QUAD) {
                        const auto* quadLayer = reinterpret_cast<const XrCompositionLayerQuad*>(baseHeader);
                        if (quadLayer) {
                            lastSubmittedQuadLayers.push_back(*quadLayer);
                        }
                    }
                }
            }
        }
        return XR_SUCCESS;
    }
};

struct MockComObject {
    void** vtable;
};

static int s_mockPresentCalls = 0;
__declspec(noinline) HRESULT STDMETHODCALLTYPE MockPresent(IDXGISwapChain*, UINT, UINT) {
    volatile int a = 1;
    volatile int b = 2;
    volatile int c = a + b;
    s_mockPresentCalls += c;
    return S_OK;
}
// What one real MockPresent call adds to s_mockPresentCalls.
constexpr int kMockPresentIncrement = 3;

static int s_mockCreateSwapChainCalls = 0;
__declspec(noinline) HRESULT STDMETHODCALLTYPE MockCreateSwapChain(IDXGIFactory*, IUnknown*, DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**) {
    volatile int a = 3;
    volatile int b = 4;
    volatile int c = a + b;
    s_mockCreateSwapChainCalls += c;
    return S_OK;
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE MockQueryInterface(IUnknown*, REFIID, void** ppv) {
    if (ppv) *ppv = nullptr;
    return E_NOINTERFACE;
}
__declspec(noinline) ULONG STDMETHODCALLTYPE MockAddRef(IUnknown*) { return 2; }
__declspec(noinline) ULONG STDMETHODCALLTYPE MockRelease(IUnknown*) { return 1; }

static void* s_activeMockDevice = nullptr;
static void* s_activeMockQueue = nullptr;

__declspec(noinline) HRESULT STDMETHODCALLTYPE MockDeviceQI(IUnknown* self, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    if (riid == __uuidof(ID3D12Device) || riid == __uuidof(IUnknown)) {
        *ppv = self;
        return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE MockQueueQI(IUnknown* self, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    if (riid == __uuidof(ID3D12CommandQueue) || riid == __uuidof(IUnknown)) {
        *ppv = self;
        return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE MockQueueGetDevice(ID3D12CommandQueue*, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    if ((riid == __uuidof(ID3D12Device) || riid == __uuidof(IUnknown)) && s_activeMockDevice) {
        *ppv = s_activeMockDevice;
        return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE MockSwapChainQI(IUnknown* self, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    if (riid == __uuidof(IDXGISwapChain) || riid == __uuidof(IDXGISwapChain1) || riid == __uuidof(IUnknown)) {
        *ppv = self;
        return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE MockSwapChainGetDeviceWithQueue(IDXGISwapChain*, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    if ((riid == __uuidof(ID3D12CommandQueue) || riid == __uuidof(IUnknown)) && s_activeMockQueue) {
        *ppv = s_activeMockQueue;
        return S_OK;
    }
    if (riid == __uuidof(ID3D12Device) && s_activeMockDevice) {
        *ppv = s_activeMockDevice;
        return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE MockGetDevice(IDXGISwapChain*, REFIID, void** ppv) {
    if (ppv) *ppv = nullptr;
    return E_NOINTERFACE;
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE MockGetDesc(IDXGISwapChain*, DXGI_SWAP_CHAIN_DESC* pDesc) {
    if (pDesc) {
        pDesc->BufferDesc.Width = 1920;
        pDesc->BufferDesc.Height = 1080;
        pDesc->BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    }
    return S_OK;
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE MockGetBuffer(IDXGISwapChain*, UINT, REFIID, void** ppv) {
    if (ppv) *ppv = nullptr;
    return S_OK;
}

TEST(DxgiProxyTest, OnPresentCopiesLeftEyeOnFrame0AndRightEyeOnFrame1WithPairSubmission) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    vrBridge->PerformHandshake();
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    EXPECT_EQ(vrBridge->GetFrameParity(), 0u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 0u);

    proxy.OnPresent(nullptr, 0, 0);

    EXPECT_TRUE(openXrManager->GetEyeSwapchain(0).hasCopiedFrame);
    EXPECT_FALSE(openXrManager->GetEyeSwapchain(1).hasCopiedFrame);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 0u);
    EXPECT_EQ(vrBridge->GetFrameParity(), 1u);

    proxy.OnPresent(nullptr, 0, 0);

    EXPECT_EQ(mockDispatch->endFrameCalls, 1u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);
    EXPECT_EQ(vrBridge->GetFrameParity(), 0u);
}

TEST(DxgiProxyTest, PerfTraceTimesTheInjectorsPresentPathPerStereoFrame) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));
    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    vrBridge->PerformHandshake();
    vrBridge->SetRenderingMode(VRRenderingMode::AFR);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    int64_t nowNs = 0;
    std::vector<std::string> lines;
    PerfTrace& trace = PerfTrace::Instance();
    trace.SetClock([&nowNs] { return nowNs += 100000; });  // every read is 0.1 ms later
    trace.SetSink([&lines](const std::string& line) { lines.push_back(line); });
    trace.Start(10);
    for (int i = 0; i < 4; ++i) proxy.OnPresent(nullptr, 0, 0);
    trace.Stop();
    trace.SetClock(nullptr);
    trace.SetSink(nullptr);

    ASSERT_FALSE(lines.empty());
    const std::string& summary = lines.back();
    ASSERT_EQ(summary.rfind("[PerfTrace] Summary", 0), 0u) << summary;
    EXPECT_NE(summary.find("(AFR)"), std::string::npos) << summary;
    for (const char* section : {"| frame ", "| injector present ", "| swapchain wait ", "| xrEndFrame ", "| xrWaitFrame ",
                                "| frame begin "}) {
        EXPECT_NE(summary.find(section), std::string::npos) << section << " missing from: " << summary;
    }
    EXPECT_EQ(mockDispatch->endFrameCalls, 2u);
}

TEST(InjectorRuntimeTest, WiresSubsystemsWithFakesAndDrivesPresentEndToEnd) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    vrBridge->PerformHandshake();

    InjectorRuntime::Dependencies deps;
    deps.openXrManager = openXrManager;
    deps.vrBridge = vrBridge;
    deps.luauInterceptor = std::make_shared<LuauInterceptor>(vrBridge);
    deps.windowController = std::make_shared<MirrorWindowController>();
    deps.ngxInterceptor = std::make_shared<NgxInterceptor>();
    auto ngx = deps.ngxInterceptor;
    DxgiProxy* runtimeProxy = nullptr;

    {
        InjectorRuntime runtime(std::move(deps));
        runtimeProxy = &runtime.GetDxgiProxy();

        EXPECT_EQ(&runtime.GetOpenXrManager(), openXrManager.get());
        EXPECT_EQ(&runtime.GetVrBridge(), vrBridge.get());
        EXPECT_EQ(runtime.GetDxgiProxy().GetOpenXrManager(), openXrManager.get());
        EXPECT_EQ(runtime.GetDxgiProxy().GetVrBridge(), vrBridge.get());
        EXPECT_EQ(runtime.GetDxgiProxy().GetLuauInterceptor(), &runtime.GetLuauInterceptor());
        EXPECT_EQ(&runtime.GetDxgiProxy().GetWindowController(), &runtime.GetWindowController());
        EXPECT_EQ(ngx->GetVRBridge(), vrBridge.get());
        EXPECT_EQ(ngx->GetOpenXrManager(), openXrManager.get());
        EXPECT_EQ(ngx->GetDxgiProxy(), &runtime.GetDxgiProxy());

        runtime.GetDxgiProxy().OnPresent(nullptr, 0, 0);
        EXPECT_TRUE(openXrManager->GetEyeSwapchain(0).hasCopiedFrame);
        EXPECT_EQ(vrBridge->GetFrameParity(), 1u);
        runtime.GetDxgiProxy().OnPresent(nullptr, 0, 0);
        EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);
        EXPECT_EQ(mockDispatch->endFrameCalls, 1u);
    }

    EXPECT_NE(ngx->GetDxgiProxy(), runtimeProxy);
    EXPECT_NE(ngx->GetVRBridge(), vrBridge.get());
    EXPECT_NE(ngx->GetOpenXrManager(), openXrManager.get());
}

TEST(InjectorRuntimeTest, ProductionRuntimeCreatesAndWiresEverySubsystem) {
    InjectorRuntime& runtime = InjectorRuntime::Instance();
    NgxInterceptor& ngx = runtime.GetNgxInterceptor();
    EXPECT_EQ(ngx.GetDxgiProxy(), &runtime.GetDxgiProxy());
    EXPECT_EQ(ngx.GetVRBridge(), &runtime.GetVrBridge());
    EXPECT_EQ(ngx.GetOpenXrManager(), &runtime.GetOpenXrManager());
    EXPECT_EQ(runtime.GetDxgiProxy().GetVrBridge(), &runtime.GetVrBridge());
    EXPECT_EQ(runtime.GetDxgiProxy().GetOpenXrManager(), &runtime.GetOpenXrManager());
    EXPECT_EQ(runtime.GetDxgiProxy().GetSystemDxgi(), &runtime.GetSystemDxgi());
    EXPECT_EQ(runtime.GetVrBridge().GetOpenXrManager().get(), &runtime.GetOpenXrManager());
}

TEST(InjectorRuntimeTest, NgxInterceptorIgnoresAnInactiveProxyInPassThrough) {
    InjectorRuntime& runtime = InjectorRuntime::Instance();
    DxgiProxy& proxy = runtime.GetDxgiProxy();
    ASSERT_FALSE(proxy.IsActive());
    proxy.GetWindowController().SetTargetRenderResolution(1280, 720);

    uint32_t width = 123, height = 456;
    runtime.GetNgxInterceptor().GetTargetUpscalingDimensions(width, height);
    EXPECT_EQ(width, 0u);
    EXPECT_EQ(height, 0u);

    proxy.GetWindowController().SetTargetRenderResolution(0, 0);
}

TEST(InjectorRuntimeTest, UnwiredNgxInterceptorFindsNoSubsystemsThroughSingletons) {
    NgxInterceptor ngx;
    EXPECT_EQ(ngx.GetVRBridge(), nullptr);
    EXPECT_EQ(ngx.GetDxgiProxy(), nullptr);
    EXPECT_EQ(ngx.GetOpenXrManager(), nullptr);
    EXPECT_FALSE(ngx.IsSingleContextBypassActive());
    EXPECT_EQ(ngx.GetActiveDualPassEyeIndex(), 0u);
}

TEST(InjectorRuntimeTest, RuntimeWithoutInjectedNgxCreatesAndWiresItsOwn) {
    auto openXrManager = std::make_shared<OpenXrManager>(std::make_shared<MockActiveOpenXrDispatch>());
    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);

    InjectorRuntime::Dependencies deps;
    deps.openXrManager = openXrManager;
    deps.vrBridge = vrBridge;
    InjectorRuntime runtime(std::move(deps));

    NgxInterceptor& ngx = runtime.GetNgxInterceptor();
    EXPECT_EQ(ngx.GetVRBridge(), vrBridge.get());
    EXPECT_EQ(ngx.GetOpenXrManager(), openXrManager.get());
    EXPECT_EQ(ngx.GetDxgiProxy(), &runtime.GetDxgiProxy());
}

TEST(InjectorRuntimeTest, DestructorTakesNoNgxLockWhileProcessTerminates) {
    auto ngx = std::make_shared<NgxInterceptor>();
    InjectorRuntime::Dependencies deps;
    deps.openXrManager = std::make_shared<OpenXrManager>(std::make_shared<MockActiveOpenXrDispatch>());
    deps.ngxInterceptor = ngx;
    DxgiProxy* runtimeProxy = nullptr;
    {
        InjectorRuntime runtime(std::move(deps));
        runtimeProxy = &runtime.GetDxgiProxy();
        OnProcessDetach(reinterpret_cast<LPVOID>(1));
    }
    ResetProcessTerminatingForTesting();

    EXPECT_EQ(ngx->GetDxgiProxy(), runtimeProxy);
    ngx->SetDxgiProxy(nullptr);
    ngx->SetVRBridge(nullptr);
    ngx->SetOpenXrManager(nullptr);
}

namespace {

class DestructionLogger final : public IUnknown {
public:
    DestructionLogger(std::vector<std::string>& log, std::string name)
        : m_log(log), m_name(std::move(name)) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown)) {
            *ppv = static_cast<IUnknown*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG remaining = --m_refs;
        if (remaining == 0) {
            m_log.push_back(m_name);
            delete this;
        }
        return remaining;
    }

private:
    std::vector<std::string>& m_log;
    std::string m_name;
    std::atomic<ULONG> m_refs{1};
};

class TeardownRecordingOpenXrRuntime : public FakeOpenXrRuntime {
public:
    explicit TeardownRecordingOpenXrRuntime(std::vector<std::string>& log) : m_log(log) {}

    XrResult CreateSwapchain(XrSession session, const XrSwapchainCreateInfo* createInfo, XrSwapchain* swapchain) override {
        const XrResult result = FakeOpenXrRuntime::CreateSwapchain(session, createInfo, swapchain);
        if (XR_FAILED(result) || !createInfo || !swapchain || !device) return result;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = createInfo->width;
        desc.Height = createInfo->height;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = static_cast<DXGI_FORMAT>(createInfo->format);
        desc.SampleDesc.Count = 1;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        ComPtr<ID3D12Resource> tex;
        if (SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                      D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, IID_PPV_ARGS(&tex)))) {
            m_images[*swapchain] = tex;
        }
        return result;
    }
    XrResult EnumerateSwapchainImages(XrSwapchain swapchain, uint32_t capacity, uint32_t* count,
                                      XrSwapchainImageBaseHeader* images) override {
        if (count) *count = 1;
        if (capacity >= 1 && images) {
            auto* d3d12Images = reinterpret_cast<XrSwapchainImageD3D12KHR*>(images);
            d3d12Images[0].type = XR_TYPE_SWAPCHAIN_IMAGE_D3D12_KHR;
            d3d12Images[0].next = nullptr;
            auto it = m_images.find(swapchain);
            d3d12Images[0].texture = it != m_images.end() ? it->second.Get() : nullptr;
        }
        return XR_SUCCESS;
    }
    XrResult DestroySwapchain(XrSwapchain swapchain) override {
        m_log.push_back("DestroySwapchain");
        m_images.erase(swapchain);
        return FakeOpenXrRuntime::DestroySwapchain(swapchain);
    }
    XrResult DestroySession(XrSession session) override {
        m_log.push_back("DestroySession");
        return FakeOpenXrRuntime::DestroySession(session);
    }
    XrResult DestroyInstance(XrInstance instance) override {
        m_log.push_back("DestroyInstance");
        return FakeOpenXrRuntime::DestroyInstance(instance);
    }

    ID3D12Device* device = nullptr;

private:
    std::vector<std::string>& m_log;
    std::map<XrSwapchain, ComPtr<ID3D12Resource>> m_images;
};

class ReleaseRecordingDevice final : public ID3D12Device {
public:
    ReleaseRecordingDevice(ComPtr<ID3D12Device> inner, std::vector<std::string>& log, std::string tag)
        : m_inner(std::move(inner)), m_log(log), m_tag(std::move(tag)) {}
    ~ReleaseRecordingDevice() { m_log.push_back(std::move(m_tag)); }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override {
        if (!ppvObject) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(ID3D12Object) || riid == __uuidof(ID3D12Device)) {
            *ppvObject = static_cast<ID3D12Device*>(this);
            AddRef();
            return S_OK;
        }
        return m_inner->QueryInterface(riid, ppvObject);
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_refCount; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG remaining = --m_refCount;
        if (remaining == 0) delete this;
        return remaining;
    }
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID guid, UINT* pDataSize, void* pData) override {
        return m_inner->GetPrivateData(guid, pDataSize, pData);
    }
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID guid, UINT DataSize, const void* pData) override {
        return m_inner->SetPrivateData(guid, DataSize, pData);
    }
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID guid, const IUnknown* pData) override {
        return m_inner->SetPrivateDataInterface(guid, pData);
    }
    HRESULT STDMETHODCALLTYPE SetName(LPCWSTR Name) override { return m_inner->SetName(Name); }
    UINT STDMETHODCALLTYPE GetNodeCount() override { return m_inner->GetNodeCount(); }
    HRESULT STDMETHODCALLTYPE CreateCommandQueue(const D3D12_COMMAND_QUEUE_DESC* pDesc, REFIID riid, void** ppCommandQueue) override {
        return m_inner->CreateCommandQueue(pDesc, riid, ppCommandQueue);
    }
    HRESULT STDMETHODCALLTYPE CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE type, REFIID riid, void** ppCommandAllocator) override {
        return m_inner->CreateCommandAllocator(type, riid, ppCommandAllocator);
    }
    HRESULT STDMETHODCALLTYPE CreateGraphicsPipelineState(const D3D12_GRAPHICS_PIPELINE_STATE_DESC* pDesc, REFIID riid,
                                                          void** ppPipelineState) override {
        return m_inner->CreateGraphicsPipelineState(pDesc, riid, ppPipelineState);
    }
    HRESULT STDMETHODCALLTYPE CreateComputePipelineState(const D3D12_COMPUTE_PIPELINE_STATE_DESC* pDesc, REFIID riid,
                                                         void** ppPipelineState) override {
        return m_inner->CreateComputePipelineState(pDesc, riid, ppPipelineState);
    }
    HRESULT STDMETHODCALLTYPE CreateCommandList(UINT nodeMask, D3D12_COMMAND_LIST_TYPE type, ID3D12CommandAllocator* pCommandAllocator,
                                                ID3D12PipelineState* pInitialState, REFIID riid, void** ppCommandList) override {
        return m_inner->CreateCommandList(nodeMask, type, pCommandAllocator, pInitialState, riid, ppCommandList);
    }
    HRESULT STDMETHODCALLTYPE CheckFeatureSupport(D3D12_FEATURE Feature, void* pFeatureSupportData, UINT FeatureSupportDataSize) override {
        return m_inner->CheckFeatureSupport(Feature, pFeatureSupportData, FeatureSupportDataSize);
    }
    HRESULT STDMETHODCALLTYPE CreateDescriptorHeap(const D3D12_DESCRIPTOR_HEAP_DESC* pDescriptorHeapDesc, REFIID riid,
                                                   void** ppvHeap) override {
        return m_inner->CreateDescriptorHeap(pDescriptorHeapDesc, riid, ppvHeap);
    }
    UINT STDMETHODCALLTYPE GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE DescriptorHeapType) override {
        return m_inner->GetDescriptorHandleIncrementSize(DescriptorHeapType);
    }
    HRESULT STDMETHODCALLTYPE CreateRootSignature(UINT nodeMask, const void* pBlobWithRootSignature, SIZE_T blobLengthInBytes,
                                                  REFIID riid, void** ppvRootSignature) override {
        return m_inner->CreateRootSignature(nodeMask, pBlobWithRootSignature, blobLengthInBytes, riid, ppvRootSignature);
    }
    void STDMETHODCALLTYPE CreateConstantBufferView(const D3D12_CONSTANT_BUFFER_VIEW_DESC* pDesc,
                                                    D3D12_CPU_DESCRIPTOR_HANDLE DestDescriptor) override {
        m_inner->CreateConstantBufferView(pDesc, DestDescriptor);
    }
    void STDMETHODCALLTYPE CreateShaderResourceView(ID3D12Resource* pResource, const D3D12_SHADER_RESOURCE_VIEW_DESC* pDesc,
                                                    D3D12_CPU_DESCRIPTOR_HANDLE DestDescriptor) override {
        m_inner->CreateShaderResourceView(pResource, pDesc, DestDescriptor);
    }
    void STDMETHODCALLTYPE CreateUnorderedAccessView(ID3D12Resource* pResource, ID3D12Resource* pCounterResource,
                                                     const D3D12_UNORDERED_ACCESS_VIEW_DESC* pDesc,
                                                     D3D12_CPU_DESCRIPTOR_HANDLE DestDescriptor) override {
        m_inner->CreateUnorderedAccessView(pResource, pCounterResource, pDesc, DestDescriptor);
    }
    void STDMETHODCALLTYPE CreateRenderTargetView(ID3D12Resource* pResource, const D3D12_RENDER_TARGET_VIEW_DESC* pDesc,
                                                  D3D12_CPU_DESCRIPTOR_HANDLE DestDescriptor) override {
        m_inner->CreateRenderTargetView(pResource, pDesc, DestDescriptor);
    }
    void STDMETHODCALLTYPE CreateDepthStencilView(ID3D12Resource* pResource, const D3D12_DEPTH_STENCIL_VIEW_DESC* pDesc,
                                                  D3D12_CPU_DESCRIPTOR_HANDLE DestDescriptor) override {
        m_inner->CreateDepthStencilView(pResource, pDesc, DestDescriptor);
    }
    void STDMETHODCALLTYPE CreateSampler(const D3D12_SAMPLER_DESC* pDesc, D3D12_CPU_DESCRIPTOR_HANDLE DestDescriptor) override {
        m_inner->CreateSampler(pDesc, DestDescriptor);
    }
    void STDMETHODCALLTYPE CopyDescriptors(UINT NumDescriptors, const D3D12_CPU_DESCRIPTOR_HANDLE* pDestDescriptorRangeStarts,
                                           const UINT* pDestDescriptorRangeSizes, UINT NumSrcDescriptors,
                                           const D3D12_CPU_DESCRIPTOR_HANDLE* pSrcDescriptorRangeStarts,
                                           const UINT* pSrcDescriptorRangeSizes,
                                           D3D12_DESCRIPTOR_HEAP_TYPE DescriptorHeapType) override {
        m_inner->CopyDescriptors(NumDescriptors, pDestDescriptorRangeStarts, pDestDescriptorRangeSizes, NumSrcDescriptors,
                                 pSrcDescriptorRangeStarts, pSrcDescriptorRangeSizes, DescriptorHeapType);
    }
    void STDMETHODCALLTYPE CopyDescriptorsSimple(UINT NumDescriptors, D3D12_CPU_DESCRIPTOR_HANDLE DestDescriptorRangeStart,
                                                 D3D12_CPU_DESCRIPTOR_HANDLE SrcDescriptorRangeStart,
                                                 D3D12_DESCRIPTOR_HEAP_TYPE DescriptorHeapType) override {
        m_inner->CopyDescriptorsSimple(NumDescriptors, DestDescriptorRangeStart, SrcDescriptorRangeStart, DescriptorHeapType);
    }
    D3D12_RESOURCE_ALLOCATION_INFO STDMETHODCALLTYPE GetResourceAllocationInfo(UINT visibleMask, UINT numResourceDescs,
                                                                               const D3D12_RESOURCE_DESC* pResourceDescs) override {
        return m_inner->GetResourceAllocationInfo(visibleMask, numResourceDescs, pResourceDescs);
    }
    D3D12_HEAP_PROPERTIES STDMETHODCALLTYPE GetCustomHeapProperties(UINT nodeMask, D3D12_HEAP_TYPE heapType) override {
        return m_inner->GetCustomHeapProperties(nodeMask, heapType);
    }
    HRESULT STDMETHODCALLTYPE CreateCommittedResource(const D3D12_HEAP_PROPERTIES* pHeapProperties, D3D12_HEAP_FLAGS HeapFlags,
                                                      const D3D12_RESOURCE_DESC* pDesc, D3D12_RESOURCE_STATES InitialResourceState,
                                                      const D3D12_CLEAR_VALUE* pOptimizedClearValue, REFIID riidResource,
                                                      void** ppvResource) override {
        return m_inner->CreateCommittedResource(pHeapProperties, HeapFlags, pDesc, InitialResourceState, pOptimizedClearValue,
                                                riidResource, ppvResource);
    }
    HRESULT STDMETHODCALLTYPE CreateHeap(const D3D12_HEAP_DESC* pDesc, REFIID riid, void** ppvHeap) override {
        return m_inner->CreateHeap(pDesc, riid, ppvHeap);
    }
    HRESULT STDMETHODCALLTYPE CreatePlacedResource(ID3D12Heap* pHeap, UINT64 HeapOffset, const D3D12_RESOURCE_DESC* pDesc,
                                                   D3D12_RESOURCE_STATES InitialState, const D3D12_CLEAR_VALUE* pOptimizedClearValue,
                                                   REFIID riid, void** ppvResource) override {
        return m_inner->CreatePlacedResource(pHeap, HeapOffset, pDesc, InitialState, pOptimizedClearValue, riid, ppvResource);
    }
    HRESULT STDMETHODCALLTYPE CreateReservedResource(const D3D12_RESOURCE_DESC* pDesc, D3D12_RESOURCE_STATES InitialState,
                                                     const D3D12_CLEAR_VALUE* pOptimizedClearValue, REFIID riid,
                                                     void** ppvResource) override {
        return m_inner->CreateReservedResource(pDesc, InitialState, pOptimizedClearValue, riid, ppvResource);
    }
    HRESULT STDMETHODCALLTYPE CreateSharedHandle(ID3D12DeviceChild* pObject, const SECURITY_ATTRIBUTES* pAttributes, DWORD Access,
                                                 LPCWSTR Name, HANDLE* pHandle) override {
        return m_inner->CreateSharedHandle(pObject, pAttributes, Access, Name, pHandle);
    }
    HRESULT STDMETHODCALLTYPE OpenSharedHandle(HANDLE NTHandle, REFIID riid, void** ppvObj) override {
        return m_inner->OpenSharedHandle(NTHandle, riid, ppvObj);
    }
    HRESULT STDMETHODCALLTYPE OpenSharedHandleByName(LPCWSTR Name, DWORD Access, HANDLE* pNTHandle) override {
        return m_inner->OpenSharedHandleByName(Name, Access, pNTHandle);
    }
    HRESULT STDMETHODCALLTYPE MakeResident(UINT NumObjects, ID3D12Pageable* const* ppObjects) override {
        return m_inner->MakeResident(NumObjects, ppObjects);
    }
    HRESULT STDMETHODCALLTYPE Evict(UINT NumObjects, ID3D12Pageable* const* ppObjects) override {
        return m_inner->Evict(NumObjects, ppObjects);
    }
    HRESULT STDMETHODCALLTYPE CreateFence(UINT64 InitialValue, D3D12_FENCE_FLAGS Flags, REFIID riid, void** ppFence) override {
        return m_inner->CreateFence(InitialValue, Flags, riid, ppFence);
    }
    HRESULT STDMETHODCALLTYPE GetDeviceRemovedReason() override { return m_inner->GetDeviceRemovedReason(); }
    void STDMETHODCALLTYPE GetCopyableFootprints(const D3D12_RESOURCE_DESC* pResourceDesc, UINT FirstSubresource, UINT NumSubresources,
                                                 UINT64 BaseOffset, D3D12_PLACED_SUBRESOURCE_FOOTPRINT* pLayouts, UINT* pNumRows,
                                                 UINT64* pRowSizeInBytes, UINT64* pTotalBytes) override {
        m_inner->GetCopyableFootprints(pResourceDesc, FirstSubresource, NumSubresources, BaseOffset, pLayouts, pNumRows, pRowSizeInBytes,
                                       pTotalBytes);
    }
    HRESULT STDMETHODCALLTYPE CreateQueryHeap(const D3D12_QUERY_HEAP_DESC* pDesc, REFIID riid, void** ppvHeap) override {
        return m_inner->CreateQueryHeap(pDesc, riid, ppvHeap);
    }
    HRESULT STDMETHODCALLTYPE SetStablePowerState(BOOL Enable) override { return m_inner->SetStablePowerState(Enable); }
    HRESULT STDMETHODCALLTYPE CreateCommandSignature(const D3D12_COMMAND_SIGNATURE_DESC* pDesc, ID3D12RootSignature* pRootSignature,
                                                     REFIID riid, void** ppvCommandSignature) override {
        return m_inner->CreateCommandSignature(pDesc, pRootSignature, riid, ppvCommandSignature);
    }
    void STDMETHODCALLTYPE GetResourceTiling(ID3D12Resource* pTiledResource, UINT* pNumTilesForEntireResource,
                                             D3D12_PACKED_MIP_INFO* pPackedMipDesc, D3D12_TILE_SHAPE* pStandardTileShapeForNonTiledResource,
                                             UINT* pNumSubresourceTilings, UINT FirstSubresourceTilingToGet,
                                             D3D12_SUBRESOURCE_TILING* pSubresourceTilingsForNonTiledResource) override {
        m_inner->GetResourceTiling(pTiledResource, pNumTilesForEntireResource, pPackedMipDesc, pStandardTileShapeForNonTiledResource,
                                   pNumSubresourceTilings, FirstSubresourceTilingToGet, pSubresourceTilingsForNonTiledResource);
    }
    LUID STDMETHODCALLTYPE GetAdapterLuid() override { return m_inner->GetAdapterLuid(); }

private:
    std::atomic<ULONG> m_refCount{ 1 };
    ComPtr<ID3D12Device> m_inner;
    std::vector<std::string>& m_log;
    std::string m_tag;
};

}

TEST(InjectorRuntimeTest, DestroysOpenXrAndEyeCopyResourcesBeforeReleasingD3D12DeviceAndQueue) {
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> realDevice;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) ||
        FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) ||
        FAILED(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&realDevice)))) {
        GTEST_SKIP() << "no WARP D3D12 device";
    }
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC direct{D3D12_COMMAND_LIST_TYPE_DIRECT};
    ASSERT_TRUE(SUCCEEDED(realDevice->CreateCommandQueue(&direct, IID_PPV_ARGS(&queue))));

    std::vector<std::string> events;
    ComPtr<ID3D12Device> device;
    device.Attach(new ReleaseRecordingDevice(realDevice, events, "D3D12DeviceReleased"));
    static const GUID kQueueTag = {0x12345678, 0x1111, 0x2222, {0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0x02}};
    {
        auto* queueNotifier = new DestructionLogger(events, "D3D12QueueReleased");
        ASSERT_TRUE(SUCCEEDED(queue->SetPrivateDataInterface(kQueueTag, queueNotifier)));
        queueNotifier->Release();
    }

    auto dispatch = std::make_shared<TeardownRecordingOpenXrRuntime>(events);
    dispatch->device = realDevice.Get();
    dispatch->tracking.SetEyeFov(0, {-0.8f, 0.8f, 0.8f, -0.8f});
    dispatch->tracking.SetEyeFov(1, {-0.8f, 0.8f, 0.8f, -0.8f});
    auto openXrManager = std::make_shared<OpenXrManager>(dispatch);
    ASSERT_TRUE(openXrManager->Initialize());

    InjectorRuntime::Dependencies deps;
    deps.openXrManager = openXrManager;
    auto runtime = std::make_unique<InjectorRuntime>(std::move(deps));
    runtime->GetDxgiProxy().SetD3D12DeviceAndQueue(device.Get(), queue.Get());
    ASSERT_TRUE(openXrManager->HasSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(256, 256));

    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = 256;
    desc.Height = 256;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    ComPtr<ID3D12Resource> backBuffer;
    ASSERT_TRUE(SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                          D3D12_RESOURCE_STATE_PRESENT, nullptr, IID_PPV_ARGS(&backBuffer))));
    ASSERT_TRUE(openXrManager->CopyBackBufferToEye(0, backBuffer.Get()));
    ASSERT_TRUE(openXrManager->CopyBackBufferToEye(1, backBuffer.Get()));
    ASSERT_TRUE(openXrManager->SubmitFramePair());

    backBuffer.Reset();
    queue.Reset();
    device.Reset();
    openXrManager.reset();
    runtime.reset();

    auto pos = [&](const std::string& name) {
        return std::find(events.begin(), events.end(), name);
    };
    auto itSwapchain = pos("DestroySwapchain");
    auto itSession = pos("DestroySession");
    auto itInstance = pos("DestroyInstance");
    auto itQueue = pos("D3D12QueueReleased");
    auto itDevice = pos("D3D12DeviceReleased");
    ASSERT_NE(itSwapchain, events.end());
    ASSERT_NE(itSession, events.end());
    ASSERT_NE(itInstance, events.end());
    ASSERT_NE(itQueue, events.end());
    ASSERT_NE(itDevice, events.end());
    EXPECT_LT(itSwapchain, itQueue);
    EXPECT_LT(itSession, itQueue);
    EXPECT_LT(itInstance, itQueue);
    EXPECT_LT(itSwapchain, itDevice);
    EXPECT_LT(itSession, itDevice);
    EXPECT_LT(itInstance, itDevice);
}

TEST(DxgiProxyTest, SequentialDualPassSubPass0SuppressesPresentAndAdvancesSubPass) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    vrBridge->PerformHandshake();
    vrBridge->SetRenderingMode(VRRenderingMode::SequentialDualPass);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    EXPECT_EQ(vrBridge->GetRenderingMode(), VRRenderingMode::SequentialDualPass);
    EXPECT_EQ(vrBridge->GetSubPassIndex(), 0u);
    EXPECT_EQ(vrBridge->GetFrameParity(), 0u);
    EXPECT_EQ(vrBridge->GetFrameIndex(), 0u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 0u);

    bool presented = proxy.OnPresent(nullptr, 0, 0);

    EXPECT_FALSE(presented);
    EXPECT_TRUE(proxy.IsPresentSuppressed());
    EXPECT_TRUE(openXrManager->GetEyeSwapchain(0).hasCopiedFrame);
    EXPECT_FALSE(openXrManager->GetEyeSwapchain(1).hasCopiedFrame);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 0u);
    EXPECT_EQ(mockDispatch->endFrameCalls, 0u);
    EXPECT_EQ(vrBridge->GetSubPassIndex(), 1u);
    EXPECT_EQ(vrBridge->GetFrameParity(), 1u);
    EXPECT_EQ(vrBridge->GetFrameIndex(), 0u);
}

TEST(DxgiProxyTest, SequentialDualPassSubPass1SubmitsPairAndExecutesPresent) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    vrBridge->PerformHandshake();
    vrBridge->SetRenderingMode(VRRenderingMode::SequentialDualPass);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    EXPECT_FALSE(proxy.OnPresent(nullptr, 0, 0));
    EXPECT_EQ(vrBridge->GetSubPassIndex(), 1u);
    EXPECT_EQ(vrBridge->GetFrameIndex(), 0u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 0u);

    bool presented = proxy.OnPresent(nullptr, 0, 0);
    EXPECT_TRUE(presented);
    EXPECT_FALSE(proxy.IsPresentSuppressed());
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);
    EXPECT_EQ(mockDispatch->endFrameCalls, 1u);
    EXPECT_EQ(vrBridge->GetSubPassIndex(), 0u);
    EXPECT_EQ(vrBridge->GetFrameParity(), 0u);
    EXPECT_EQ(vrBridge->GetFrameIndex(), 1u);
}

namespace {
fs25vr::CameraRecord CameraAt(uint32_t eye, double x) {
    fs25vr::CameraRecord r;
    r.eye = eye;
    r.position[0] = x;
    r.fovY = 1.0f;
    return r;
}
}

TEST(DxgiProxyTest, EveryStereoPresentAdvancesTheRenderedFrameThatStampsCameraRecords) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    vrBridge->PerformHandshake();
    vrBridge->SetRenderingMode(VRRenderingMode::SequentialDualPass);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);
    CameraRecordStore& records = vrBridge->GetCameraRecords();

    ASSERT_EQ(records.GetFrame(), 0u);
    ASSERT_TRUE(records.Report(CameraAt(0, 0.0)));
    EXPECT_FALSE(proxy.OnPresent(nullptr, 0, 0));
    EXPECT_EQ(records.GetFrame(), 1u);

    ASSERT_TRUE(records.Report(CameraAt(1, 0.064)));
    auto resolved = records.Resolve(1);
    ASSERT_TRUE(resolved.current.has_value());
    EXPECT_EQ(resolved.current->frame, 1u);
    ASSERT_TRUE(resolved.previousFrame.has_value());
    EXPECT_EQ(resolved.previousFrame->eye, 0u);
    EXPECT_TRUE(proxy.OnPresent(nullptr, 0, 0));
    EXPECT_EQ(records.GetFrame(), 2u);
}

TEST(DxgiProxyTest, PresentsOutsideStereoPresentationDiscardCameraRecordsInsteadOfLettingThemGoStale) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    vrBridge->PerformHandshake();
    vrBridge->SetRenderingMode(VRRenderingMode::SequentialDualPass);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);
    CameraRecordStore& records = vrBridge->GetCameraRecords();

    ASSERT_TRUE(records.Report(CameraAt(0, 0.0)));
    vrBridge->Set2DViewActive(true);
    EXPECT_TRUE(proxy.OnPresent(nullptr, 0, 0));
    EXPECT_EQ(records.GetFrame(), 0u);
    EXPECT_FALSE(records.Resolve(0).current.has_value());
}

static void ExpectBothEyesLocatedAtThePairsDisplayTime(VRRenderingMode mode) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    mockDispatch->enforceCallOrder = true;
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    vrBridge->PerformHandshake();
    vrBridge->SetRenderingMode(mode);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);
    openXrManager->PollEvents();
    ASSERT_TRUE(openXrManager->IsSessionRunning());

    mockDispatch->tracking.head.pose.position = { 1.0f, 1.5f, 0.0f };
    proxy.OnPresentReturned();

    for (uint32_t pair = 1; pair <= 3; ++pair) {
        ASSERT_TRUE(openXrManager->IsFrameBegun());

        for (uint32_t eye = 0; eye < 2; ++eye) {
            mockDispatch->tracking.head.pose.position = { 100.0f + eye, 1.5f, 0.0f };
            HeadPose pose = vrBridge->GetHeadPose();
            EXPECT_NEAR(pose.position.x, static_cast<float>(pair), 1e-4f) << "pair " << pair << " eye " << eye;
            ASSERT_TRUE(openXrManager->IsFrameBegun());
            proxy.OnPresent(nullptr, 0, 0);
            mockDispatch->tracking.head.pose.position = { static_cast<float>(pair + 1), 1.5f, 0.0f };
            proxy.OnPresentReturned();
            if (eye == 0) {
                EXPECT_TRUE(openXrManager->IsFrameBegun()) << "the pair's frame stays begun until it is submitted";
            }
        }
        EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), pair);
    }

    for (XrTime time : mockDispatch->locateSpaceTimes) {
        EXPECT_EQ((time - 1000000) % 11111111, 0) << "time " << time;
    }
    EXPECT_EQ(mockDispatch->waitFrameCalls, 4u);
    EXPECT_EQ(mockDispatch->callOrderErrors, 0u);
}

TEST(DxgiProxyTest, SequentialDualPassBothEyesAreLocatedAtThePairsDisplayTime) {
    ExpectBothEyesLocatedAtThePairsDisplayTime(VRRenderingMode::SequentialDualPass);
}

TEST(DxgiProxyTest, AfrBothEyesAreLocatedAtThePairsDisplayTime) {
    ExpectBothEyesLocatedAtThePairsDisplayTime(VRRenderingMode::AFR);
}

TEST(DxgiProxyTest, OnPresentReturnedDoesNotBeginAFrameWithoutARunningSessionAndSwapchains) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    DxgiProxy proxy(nullptr, openXrManager, nullptr, nullptr, std::make_shared<MirrorWindowController>(), nullptr);

    proxy.OnPresentReturned();

    EXPECT_FALSE(openXrManager->IsFrameBegun());
    EXPECT_EQ(mockDispatch->waitFrameCalls, 0u);
}

TEST(DxgiProxyTest, OnPresentReturnedDoesNotBeginAFrameAfterAFailedPresent) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));
    DxgiProxy proxy(nullptr, openXrManager, nullptr, nullptr, std::make_shared<MirrorWindowController>(), nullptr);
    openXrManager->PollEvents();
    ASSERT_TRUE(openXrManager->IsSessionRunning());

    proxy.OnPresentReturned(DXGI_ERROR_DEVICE_REMOVED);
    EXPECT_FALSE(openXrManager->IsFrameBegun());
    EXPECT_EQ(mockDispatch->waitFrameCalls, 0u);

    proxy.OnPresentReturned(DXGI_STATUS_OCCLUDED);
    EXPECT_TRUE(openXrManager->IsFrameBegun());
    EXPECT_EQ(mockDispatch->waitFrameCalls, 1u);
}

TEST(DxgiProxyTest, AttachSwapChainDetourSuppressesPhysicalPresentOnSubPass0) {
    s_mockPresentCalls = 0;
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    vrBridge->PerformHandshake();
    vrBridge->SetRenderingMode(VRRenderingMode::SequentialDualPass);
    auto proxyRuntime = MakeRuntime(openXrManager, vrBridge);
    DxgiProxy& proxy = proxyRuntime->GetDxgiProxy();

    std::vector<void*> vtable(30, nullptr);
    vtable[0] = reinterpret_cast<void*>(&MockQueryInterface);
    vtable[1] = reinterpret_cast<void*>(&MockAddRef);
    vtable[2] = reinterpret_cast<void*>(&MockRelease);
    vtable[7] = reinterpret_cast<void*>(&MockGetDevice);
    vtable[kPresentVTableSlot] = reinterpret_cast<void*>(&MockPresent);
    vtable[9] = reinterpret_cast<void*>(&MockGetBuffer);
    vtable[12] = reinterpret_cast<void*>(&MockGetDesc);
    MockComObject mockSwapChain{ vtable.data() };

    ASSERT_TRUE(proxy.AttachSwapChain(reinterpret_cast<IDXGISwapChain*>(&mockSwapChain)));
    auto pSwapChain = reinterpret_cast<IDXGISwapChain*>(&mockSwapChain);
    void** hookedVTable = *reinterpret_cast<void***>(pSwapChain);
    auto pfnPresent = reinterpret_cast<HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT)>(hookedVTable[kPresentVTableSlot]);

    HRESULT hr0 = pfnPresent(pSwapChain, 1, 0);
    EXPECT_EQ(hr0, S_OK);
    EXPECT_EQ(s_mockPresentCalls, 0);
    EXPECT_EQ(vrBridge->GetSubPassIndex(), 1u);
    EXPECT_TRUE(openXrManager->GetEyeSwapchain(0).hasCopiedFrame);

    HRESULT hr1 = pfnPresent(pSwapChain, 1, 0);
    EXPECT_EQ(hr1, S_OK);
    EXPECT_GT(s_mockPresentCalls, 0);
    EXPECT_EQ(vrBridge->GetSubPassIndex(), 0u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);

    proxy.DetachAll();
}

struct MirrorPresentRig {
    std::shared_ptr<MockActiveOpenXrDispatch> dispatch = std::make_shared<MockActiveOpenXrDispatch>();
    std::shared_ptr<OpenXrManager> openXrManager = std::make_shared<OpenXrManager>(dispatch);
    std::shared_ptr<VRBridge> vrBridge;
    std::shared_ptr<FakeDesktopCursorPort> cursorPort = std::make_shared<FakeDesktopCursorPort>();
    HWND gameWindow = nullptr;
    RECT clientArea{};
    std::unique_ptr<InjectorRuntime> runtime;
    std::vector<void*> vtable = std::vector<void*>(30, nullptr);
    MockComObject mockSwapChain{ vtable.data() };
    IDXGISwapChain* swapChain = reinterpret_cast<IDXGISwapChain*>(&mockSwapChain);
    HRESULT(STDMETHODCALLTYPE* pfnPresent)(IDXGISwapChain*, UINT, UINT) = nullptr;

    explicit MirrorPresentRig(VRRenderingMode mode, bool companionHandshake = true) {
        s_mockPresentCalls = 0;
        gameWindow = CreateWindowA("STATIC", "MirrorPresentRigGameWnd", WS_OVERLAPPEDWINDOW,
            GetSystemMetrics(SM_XVIRTUALSCREEN) + 50, GetSystemMetrics(SM_YVIRTUALSCREEN) + 50, 800, 600,
            nullptr, nullptr, nullptr, nullptr);
        EXPECT_TRUE(gameWindow != nullptr);
        GetClientRect(gameWindow, &clientArea);
        POINT origin{ 0, 0 };
        ClientToScreen(gameWindow, &origin);
        OffsetRect(&clientArea, origin.x, origin.y);
        EXPECT_TRUE(openXrManager->Initialize());
        EXPECT_TRUE(openXrManager->CreateSession());
        EXPECT_TRUE(openXrManager->CreateTrackingSpaces());
        EXPECT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));
        vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
        if (companionHandshake) {
            vrBridge->PerformHandshake();
        }
        vrBridge->SetRenderingMode(mode);
        dispatch->events.PushSessionState(XR_SESSION_STATE_FOCUSED);
        runtime = MakeRuntime(openXrManager, vrBridge, cursorPort);
        runtime->GetWindowController().SetGameHwnd(gameWindow);
        vtable[0] = reinterpret_cast<void*>(&MockQueryInterface);
        vtable[1] = reinterpret_cast<void*>(&MockAddRef);
        vtable[2] = reinterpret_cast<void*>(&MockRelease);
        vtable[7] = reinterpret_cast<void*>(&MockGetDevice);
        vtable[kPresentVTableSlot] = reinterpret_cast<void*>(&MockPresent);
        vtable[9] = reinterpret_cast<void*>(&MockGetBuffer);
        vtable[12] = reinterpret_cast<void*>(&MockGetDesc);
        EXPECT_TRUE(runtime->GetDxgiProxy().AttachSwapChain(swapChain));
        void** hookedVTable = *reinterpret_cast<void***>(swapChain);
        pfnPresent = reinterpret_cast<HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT)>(hookedVTable[kPresentVTableSlot]);
    }
    ~MirrorPresentRig() {
        runtime->GetDxgiProxy().DetachAll();
        if (gameWindow) DestroyWindow(gameWindow);
    }

    int Present() {
        int before = s_mockPresentCalls;
        EXPECT_EQ(pfnPresent(swapChain, 1, 0), S_OK);
        return (s_mockPresentCalls - before) / kMockPresentIncrement;
    }
};

TEST(DxgiProxyTest, DesktopMirrorIsOnByDefaultAndEveryAfrPresentReachesDxgi) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    EXPECT_TRUE(rig.vrBridge->IsDesktopMirrorEnabled());
    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ(rig.Present(), 1);
    }
}

TEST(DxgiProxyTest, DesktopMirrorOffSuppressesEveryAfrPresentAndKeepsTheEyePairsFlowing) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ(rig.Present(), 0);
        EXPECT_TRUE(rig.runtime->GetDxgiProxy().IsPresentSuppressed());
    }
    EXPECT_EQ(s_mockPresentCalls, 0);
    EXPECT_EQ(rig.openXrManager->GetSubmittedFramePairCount(), 2u);
    EXPECT_EQ(rig.vrBridge->GetFrameIndex(), 4u);
}

TEST(DxgiProxyTest, DesktopMirrorOffSuppressesBothSequentialDualPassSubPasses) {
    MirrorPresentRig rig(VRRenderingMode::SequentialDualPass);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    for (int pair = 0; pair < 2; ++pair) {
        EXPECT_EQ(rig.Present(), 0);
        EXPECT_EQ(rig.vrBridge->GetSubPassIndex(), 1u);
        EXPECT_EQ(rig.Present(), 0);
        EXPECT_EQ(rig.vrBridge->GetSubPassIndex(), 0u);
    }
    EXPECT_EQ(s_mockPresentCalls, 0);
    EXPECT_EQ(rig.openXrManager->GetSubmittedFramePairCount(), 2u);
}

TEST(DxgiProxyTest, DesktopMirrorOffSuppressesMenuQuadFramesAndKeepsSubmittingTheQuad) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    for (int i = 0; i < 3; ++i) {
        EXPECT_EQ(rig.Present(), 0);
    }
    EXPECT_EQ(rig.openXrManager->GetSubmittedQuadFrameCount(), 3u);
    EXPECT_EQ(rig.openXrManager->GetSubmittedFramePairCount(), 0u);
}

TEST(DxgiProxyTest, DesktopMirrorOffSuppressesPresentsInTwoDFloatingWindowMode) {
    MirrorPresentRig rig(VRRenderingMode::SequentialDualPass);
    rig.vrBridge->Set2DViewActive(true);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    for (int i = 0; i < 3; ++i) {
        EXPECT_EQ(rig.Present(), 0);
    }
    EXPECT_EQ(rig.openXrManager->GetSubmittedQuadFrameCount(), 3u);
}

TEST(DxgiProxyTest, DesktopMirrorTurnedOnAgainPresentsEveryFrameAgain) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    EXPECT_EQ(rig.Present(), 0);
    EXPECT_EQ(rig.Present(), 0);
    rig.vrBridge->SetDesktopMirrorEnabled(true);
    EXPECT_EQ(rig.Present(), 1);
    EXPECT_EQ(rig.Present(), 1);
    EXPECT_FALSE(rig.runtime->GetDxgiProxy().IsPresentSuppressed());
}

TEST(DxgiProxyTest, DesktopMirrorOffStillPresentsWhileTheSessionIsNotRunning) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    EXPECT_EQ(rig.Present(), 0);
    ASSERT_TRUE(rig.openXrManager->IsSessionRunning());

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_STOPPING);
    EXPECT_EQ(rig.Present(), 1);
    EXPECT_EQ(rig.Present(), 1);
    ASSERT_FALSE(rig.openXrManager->IsSessionRunning());

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_READY);
    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_FOCUSED);
    EXPECT_EQ(rig.Present(), 1);
    EXPECT_EQ(rig.Present(), 0);
    EXPECT_EQ(rig.Present(), 0);
    EXPECT_TRUE(rig.openXrManager->IsSessionRunning());
}

TEST(DxgiProxyTest, DesktopMirrorOffShowsAgainWhileTheHeadsetIsAsleepEvenThoughTheSessionKeepsRunning) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    EXPECT_EQ(rig.Present(), 0);

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_VISIBLE);
    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_SYNCHRONIZED);
    EXPECT_EQ(rig.Present(), 1);
    EXPECT_EQ(rig.Present(), 1);
    ASSERT_TRUE(rig.openXrManager->IsSessionRunning());

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_VISIBLE);
    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_FOCUSED);
    EXPECT_EQ(rig.Present(), 1);
    EXPECT_EQ(rig.Present(), 0);
    EXPECT_EQ(rig.Present(), 0);
}

TEST(DxgiProxyTest, DesktopMirrorOffShowsAgainWhileTheDashboardHasFocus) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    EXPECT_EQ(rig.Present(), 0);

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_VISIBLE);
    EXPECT_EQ(rig.Present(), 1);
    EXPECT_EQ(rig.Present(), 1);

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_FOCUSED);
    EXPECT_EQ(rig.Present(), 1);
    EXPECT_EQ(rig.Present(), 0);
}

TEST(DxgiProxyTest, DesktopMirrorOffStillPresentsInPassThroughMode) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    EXPECT_EQ(rig.Present(), 0);

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_LOSS_PENDING);
    EXPECT_EQ(rig.Present(), 1);
    ASSERT_TRUE(rig.openXrManager->IsPassThrough());
    EXPECT_EQ(rig.Present(), 1);
}

TEST(DxgiProxyTest, DesktopMirrorOffStillPresentsBeforeTheCompanionModHandshake) {
    MirrorPresentRig rig(VRRenderingMode::AFR, false);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    EXPECT_EQ(rig.Present(), 1);
    EXPECT_EQ(rig.Present(), 1);

    rig.vrBridge->PerformHandshake();
    EXPECT_EQ(rig.Present(), 1);
    EXPECT_EQ(rig.Present(), 0);
}

TEST(DxgiProxyTest, DesktopMirrorSettingDoesNotChangeWhatTheHeadsetReceives) {
    for (VRRenderingMode mode : { VRRenderingMode::AFR, VRRenderingMode::SequentialDualPass }) {
        uint64_t pairs[2] = {};
        uint64_t quads[2] = {};
        uint64_t frames[2] = {};
        uint64_t beginFrames[2] = {};
        for (int mirrorOff = 0; mirrorOff < 2; ++mirrorOff) {
            MirrorPresentRig rig(mode);
            rig.vrBridge->SetDesktopMirrorEnabled(mirrorOff == 0);
            for (int i = 0; i < 6; ++i) rig.Present();
            rig.vrBridge->SetMenuVisible(true);
            for (int i = 0; i < 2; ++i) rig.Present();
            rig.vrBridge->SetMenuVisible(false);
            for (int i = 0; i < 4; ++i) rig.Present();
            pairs[mirrorOff] = rig.openXrManager->GetSubmittedFramePairCount();
            quads[mirrorOff] = rig.openXrManager->GetSubmittedQuadFrameCount();
            frames[mirrorOff] = rig.vrBridge->GetFrameIndex();
            beginFrames[mirrorOff] = rig.dispatch->beginFrameCalls;
        }
        EXPECT_EQ(pairs[0], pairs[1]);
        EXPECT_EQ(quads[0], quads[1]);
        EXPECT_EQ(frames[0], frames[1]);
        EXPECT_EQ(beginFrames[0], beginFrames[1]);
        EXPECT_GT(pairs[0], 0u);
        EXPECT_EQ(quads[0], 2u);
    }
}

TEST(DxgiProxyTest, BlackFrameTurningTheMirrorOffWhileTheSessionRunsPresentsExactlyOnceInAfr) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    EXPECT_EQ(rig.Present(), 1);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    EXPECT_EQ(rig.Present(), 1);
    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ(rig.Present(), 0);
    }
}

TEST(DxgiProxyTest, BlackFrameTurningTheMirrorOffPresentsExactlyOnceInSequentialDualPass) {
    MirrorPresentRig rig(VRRenderingMode::SequentialDualPass);
    EXPECT_EQ(rig.Present(), 0);
    EXPECT_EQ(rig.Present(), 1);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    EXPECT_EQ(rig.Present(), 0);
    EXPECT_EQ(rig.Present(), 1);
    for (int pair = 0; pair < 3; ++pair) {
        EXPECT_EQ(rig.Present(), 0);
        EXPECT_EQ(rig.Present(), 0);
    }
}

TEST(DxgiProxyTest, BlackFrameTurningTheMirrorOffOnAMenuQuadFramePresentsExactlyOnce) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    EXPECT_EQ(rig.Present(), 1);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    EXPECT_EQ(rig.Present(), 1);
    EXPECT_EQ(rig.Present(), 0);
    EXPECT_EQ(rig.Present(), 0);
    EXPECT_EQ(rig.openXrManager->GetSubmittedQuadFrameCount(), 4u);
}

TEST(DxgiProxyTest, BlackFrameTurningTheMirrorOffInTwoDFloatingWindowModePresentsExactlyOnce) {
    MirrorPresentRig rig(VRRenderingMode::SequentialDualPass);
    rig.vrBridge->Set2DViewActive(true);
    EXPECT_EQ(rig.Present(), 1);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    EXPECT_EQ(rig.Present(), 1);
    EXPECT_EQ(rig.Present(), 0);
}

TEST(DxgiProxyTest, BlackFrameTheSessionResumingWithTheMirrorOffPresentsExactlyOnce) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    EXPECT_EQ(rig.Present(), 1);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    EXPECT_EQ(rig.Present(), 1);
    EXPECT_EQ(rig.Present(), 0);

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_STOPPING);
    EXPECT_EQ(rig.Present(), 1);
    EXPECT_EQ(rig.Present(), 1);
    ASSERT_FALSE(rig.openXrManager->IsSessionRunning());

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_READY);
    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_FOCUSED);
    EXPECT_EQ(rig.Present(), 1);
    EXPECT_EQ(rig.Present(), 0);
    EXPECT_EQ(rig.Present(), 0);
}

TEST(DxgiProxyTest, BlackFrameTheCompanionHandshakeArrivingWithTheMirrorOffPresentsExactlyOnce) {
    MirrorPresentRig rig(VRRenderingMode::AFR, false);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    EXPECT_EQ(rig.Present(), 1);
    EXPECT_EQ(rig.Present(), 1);

    rig.vrBridge->PerformHandshake();
    EXPECT_EQ(rig.Present(), 1);
    EXPECT_EQ(rig.Present(), 0);
}

TEST(DxgiProxyTest, BlackFrameEachTimeTheMirrorGoesFromShowingToOffPresentsOnce) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    EXPECT_EQ(rig.Present(), 1);
    for (int cycle = 0; cycle < 3; ++cycle) {
        rig.vrBridge->SetDesktopMirrorEnabled(false);
        EXPECT_EQ(rig.Present(), 1);
        EXPECT_EQ(rig.Present(), 0);
        EXPECT_EQ(rig.Present(), 0);
        rig.vrBridge->SetDesktopMirrorEnabled(true);
        EXPECT_EQ(rig.Present(), 1);
        EXPECT_EQ(rig.Present(), 1);
    }
}

TEST(DxgiProxyTest, BlackFrameDoesNotChangeWhatTheHeadsetReceives) {
    for (VRRenderingMode mode : { VRRenderingMode::AFR, VRRenderingMode::SequentialDualPass }) {
        uint64_t pairs[2] = {};
        uint64_t quads[2] = {};
        uint64_t frames[2] = {};
        uint64_t beginFrames[2] = {};
        for (int mirrorOff = 0; mirrorOff < 2; ++mirrorOff) {
            MirrorPresentRig rig(mode);
            for (int i = 0; i < 4; ++i) rig.Present();
            rig.vrBridge->SetDesktopMirrorEnabled(mirrorOff == 0);
            for (int i = 0; i < 6; ++i) rig.Present();
            pairs[mirrorOff] = rig.openXrManager->GetSubmittedFramePairCount();
            quads[mirrorOff] = rig.openXrManager->GetSubmittedQuadFrameCount();
            frames[mirrorOff] = rig.vrBridge->GetFrameIndex();
            beginFrames[mirrorOff] = rig.dispatch->beginFrameCalls;
        }
        EXPECT_EQ(pairs[0], pairs[1]);
        EXPECT_EQ(quads[0], quads[1]);
        EXPECT_EQ(frames[0], frames[1]);
        EXPECT_EQ(beginFrames[0], beginFrames[1]);
        EXPECT_GT(pairs[0], 0u);
    }
}

static ::testing::AssertionResult ClipIs(const std::optional<RECT>& actual, const RECT& expected) {
    if (!actual) {
        return ::testing::AssertionFailure() << "the cursor is not clipped";
    }
    if (actual->left != expected.left || actual->top != expected.top ||
        actual->right != expected.right || actual->bottom != expected.bottom) {
        return ::testing::AssertionFailure() << "clip is [" << actual->left << "," << actual->top << " - " << actual->right
                                             << "," << actual->bottom << "], expected [" << expected.left << "," << expected.top
                                             << " - " << expected.right << "," << expected.bottom << "]";
    }
    return ::testing::AssertionSuccess();
}

TEST(DxgiProxyTest, TheGamesGameplayClipReachesTheDesktopAsThePhysicalClientAreaUnderResolutionDecoupling) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.runtime->GetWindowController().SetTargetRenderResolution(3840, 2160);
    ASSERT_TRUE(rig.runtime->GetWindowController().IsDetourClipCursorInstalled());

    RECT gameplayClip{ 0, 0, 3840, 2160 };
    EXPECT_TRUE(ClipCursor(&gameplayClip));

    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));
}

TEST(DxgiProxyTest, TheGamesMouseLookWarpReachesTheDesktopAsThePhysicalCenterUnderResolutionDecoupling) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.runtime->GetWindowController().SetTargetRenderResolution(3840, 2160);
    ASSERT_TRUE(rig.runtime->GetWindowController().IsDetourSetCursorPosInstalled());

    EXPECT_TRUE(SetCursorPos(rig.clientArea.left + 1920, rig.clientArea.top + 1080));

    EXPECT_EQ(rig.cursorPort->setCursorPosCalls, 1);
    EXPECT_NEAR(rig.cursorPort->cursor.x, (rig.clientArea.left + rig.clientArea.right) / 2, 1);
    EXPECT_NEAR(rig.cursorPort->cursor.y, (rig.clientArea.top + rig.clientArea.bottom) / 2, 1);
}

TEST(DxgiProxyTest, TheDrawnCursorFollowsTheDesktopCursorWhileTheGameWindowIsInTheForeground) {
    MirrorPresentRig rig(VRRenderingMode::AFR, false);
    rig.cursorPort->foreground = rig.gameWindow;
    rig.cursorPort->cursor = { rig.clientArea.left + (rig.clientArea.right - rig.clientArea.left) / 4,
                               rig.clientArea.top + (rig.clientArea.bottom - rig.clientArea.top) / 2 };

    rig.Present();

    const MenuCursorState& cursor = rig.openXrManager->GetMenuCursorState();
    EXPECT_TRUE(cursor.visible);
    EXPECT_NEAR(cursor.normX, 0.25f, 0.01f);
    EXPECT_NEAR(cursor.normY, 0.5f, 0.01f);
}

TEST(DxgiProxyTest, TheDrawnCursorIsHiddenWhileAnotherWindowIsInTheForeground) {
    MirrorPresentRig rig(VRRenderingMode::AFR, false);
    rig.cursorPort->cursor = { (rig.clientArea.left + rig.clientArea.right) / 2, (rig.clientArea.top + rig.clientArea.bottom) / 2 };
    rig.cursorPort->foreground = GetDesktopWindow();

    rig.Present();

    EXPECT_FALSE(rig.openXrManager->GetMenuCursorState().visible);
}

TEST(DxgiProxyTest, TheDrawnCursorIsHiddenWhileTheSystemCursorIsHidden) {
    MirrorPresentRig rig(VRRenderingMode::AFR, false);
    rig.cursorPort->foreground = rig.gameWindow;
    rig.cursorPort->cursor = { (rig.clientArea.left + rig.clientArea.right) / 2, (rig.clientArea.top + rig.clientArea.bottom) / 2 };
    rig.cursorPort->cursorShowing = false;

    rig.Present();

    EXPECT_FALSE(rig.openXrManager->GetMenuCursorState().visible);
}

TEST(DxgiProxyTest, PendingRenderingModeLatchedStrictlyOnCompletedFrameBoundaryFromSequentialDualPassToAfr) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    vrBridge->PerformHandshake();
    vrBridge->SetRenderingMode(VRRenderingMode::SequentialDualPass);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    EXPECT_FALSE(proxy.OnPresent(nullptr, 0, 0));
    EXPECT_EQ(vrBridge->GetSubPassIndex(), 1u);

    vrBridge->SetPendingRenderingMode(VRRenderingMode::AFR);
    EXPECT_EQ(vrBridge->GetPendingRenderingMode(), VRRenderingMode::AFR);
    EXPECT_EQ(vrBridge->GetRenderingMode(), VRRenderingMode::SequentialDualPass);

    EXPECT_TRUE(proxy.OnPresent(nullptr, 0, 0));
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);

    EXPECT_EQ(vrBridge->GetRenderingMode(), VRRenderingMode::AFR);
    EXPECT_FALSE(vrBridge->GetPendingRenderingMode().has_value());
    EXPECT_EQ(vrBridge->GetSubPassIndex(), 0u);
    EXPECT_EQ(vrBridge->GetFrameParity(), 0u);
}

TEST(DxgiProxyTest, PendingRenderingModeLatchedStrictlyOnCompletedFrameBoundaryFromAfrToSequentialDualPass) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    vrBridge->PerformHandshake();
    vrBridge->SetRenderingMode(VRRenderingMode::AFR);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    vrBridge->SetPendingRenderingMode(VRRenderingMode::SequentialDualPass);
    EXPECT_EQ(vrBridge->GetPendingRenderingMode(), VRRenderingMode::SequentialDualPass);
    EXPECT_EQ(vrBridge->GetRenderingMode(), VRRenderingMode::AFR);

    EXPECT_TRUE(proxy.OnPresent(nullptr, 0, 0));
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 0u);
    EXPECT_EQ(vrBridge->GetFrameParity(), 1u);
    EXPECT_EQ(vrBridge->GetRenderingMode(), VRRenderingMode::AFR);
    EXPECT_EQ(vrBridge->GetPendingRenderingMode(), VRRenderingMode::SequentialDualPass);

    EXPECT_TRUE(proxy.OnPresent(nullptr, 0, 0));
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);

    EXPECT_EQ(vrBridge->GetRenderingMode(), VRRenderingMode::SequentialDualPass);
    EXPECT_FALSE(vrBridge->GetPendingRenderingMode().has_value());
    EXPECT_EQ(vrBridge->GetSubPassIndex(), 0u);
    EXPECT_EQ(vrBridge->GetFrameParity(), 0u);

    EXPECT_FALSE(proxy.OnPresent(nullptr, 0, 0));
    EXPECT_TRUE(proxy.IsPresentSuppressed());
    EXPECT_EQ(vrBridge->GetSubPassIndex(), 1u);
}

TEST(DxgiProxyTest, LuauSetRenderingModeQueuesPendingModeWhenProxyActiveAndLatchesOnBoundary) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    vrBridge->PerformHandshake();
    vrBridge->SetRenderingMode(VRRenderingMode::SequentialDualPass);
    auto proxyRuntime = MakeRuntime(openXrManager, vrBridge);
    DxgiProxy& proxy = proxyRuntime->GetDxgiProxy();

    lua_State* L = luaL_newstate();
    luaL_openlibs(L);
    ASSERT_TRUE(vrBridge->Inject(L));

    EXPECT_FALSE(proxy.OnPresent(nullptr, 0, 0));
    EXPECT_EQ(vrBridge->GetSubPassIndex(), 1u);

    lua_getglobal(L, "VRBridge");
    lua_getfield(L, -1, "setRenderingMode");
    lua_pushstring(L, "AFR");
    ASSERT_EQ(lua_pcall(L, 1, 0, 0), 0);
    lua_pop(L, 1);

    EXPECT_EQ(vrBridge->GetPendingRenderingMode(), VRRenderingMode::AFR);
    EXPECT_EQ(vrBridge->GetRenderingMode(), VRRenderingMode::SequentialDualPass);

    EXPECT_TRUE(proxy.OnPresent(nullptr, 0, 0));
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);

    EXPECT_EQ(vrBridge->GetRenderingMode(), VRRenderingMode::AFR);
    EXPECT_FALSE(vrBridge->GetPendingRenderingMode().has_value());

    lua_close(L);
}

TEST(DxgiProxyTest, AttachSwapChainHooksPresentAndInvokesOnPresent) {
    s_mockPresentCalls = 0;
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    vrBridge->PerformHandshake();
    vrBridge->SetRenderingMode(VRRenderingMode::AFR);
    auto proxyRuntime = MakeRuntime(openXrManager, vrBridge);
    DxgiProxy& proxy = proxyRuntime->GetDxgiProxy();

    std::vector<void*> vtable(30, nullptr);
    vtable[0] = reinterpret_cast<void*>(&MockQueryInterface);
    vtable[1] = reinterpret_cast<void*>(&MockAddRef);
    vtable[2] = reinterpret_cast<void*>(&MockRelease);
    vtable[7] = reinterpret_cast<void*>(&MockGetDevice);
    vtable[kPresentVTableSlot] = reinterpret_cast<void*>(&MockPresent);
    vtable[9] = reinterpret_cast<void*>(&MockGetBuffer);
    vtable[12] = reinterpret_cast<void*>(&MockGetDesc);
    MockComObject mockSwapChain{ vtable.data() };

    ASSERT_TRUE(proxy.AttachSwapChain(reinterpret_cast<IDXGISwapChain*>(&mockSwapChain)));
    EXPECT_TRUE(proxy.IsSwapChainAttached());

    auto pSwapChain = reinterpret_cast<IDXGISwapChain*>(&mockSwapChain);
    void** hookedVTable = *reinterpret_cast<void***>(pSwapChain);
    auto pfnPresent = reinterpret_cast<HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT)>(hookedVTable[kPresentVTableSlot]);

    EXPECT_EQ(vrBridge->GetFrameParity(), 0u);
    HRESULT hr = pfnPresent(pSwapChain, 1, 0);
    EXPECT_EQ(hr, S_OK);
    EXPECT_GT(s_mockPresentCalls, 0);
    EXPECT_TRUE(openXrManager->GetEyeSwapchain(0).hasCopiedFrame);
    EXPECT_EQ(vrBridge->GetFrameParity(), 1u);

    proxy.DetachAll();
    EXPECT_FALSE(proxy.IsSwapChainAttached());
}

TEST(DxgiProxyTest, PresentHookActsForTheRuntimeThatInstalledItAndIsRemovedWithIt) {
    s_mockPresentCalls = 0;
    auto makeActive = []() {
        auto openXr = std::make_shared<OpenXrManager>(std::make_shared<MockActiveOpenXrDispatch>());
        EXPECT_TRUE(openXr->Initialize());
        EXPECT_TRUE(openXr->CreateSession());
        EXPECT_TRUE(openXr->CreateTrackingSpaces());
        EXPECT_TRUE(openXr->CreateEyeSwapchains(1920, 1080));
        return openXr;
    };
    auto installerXr = makeActive();
    auto installerBridge = std::make_shared<VRBridge>(installerXr, nullptr);
    installerBridge->PerformHandshake();
    installerBridge->SetRenderingMode(VRRenderingMode::AFR);
    auto installer = MakeRuntime(installerXr, installerBridge);

    std::vector<void*> vtable(30, nullptr);
    vtable[0] = reinterpret_cast<void*>(&MockQueryInterface);
    vtable[1] = reinterpret_cast<void*>(&MockAddRef);
    vtable[2] = reinterpret_cast<void*>(&MockRelease);
    vtable[7] = reinterpret_cast<void*>(&MockGetDevice);
    vtable[kPresentVTableSlot] = reinterpret_cast<void*>(&MockPresent);
    vtable[9] = reinterpret_cast<void*>(&MockGetBuffer);
    vtable[12] = reinterpret_cast<void*>(&MockGetDesc);
    MockComObject mockSwapChain{ vtable.data() };
    auto pSwapChain = reinterpret_cast<IDXGISwapChain*>(&mockSwapChain);
    ASSERT_TRUE(installer->GetDxgiProxy().AttachSwapChain(pSwapChain));

    auto newerXr = makeActive();
    auto newerBridge = std::make_shared<VRBridge>(newerXr, nullptr);
    newerBridge->PerformHandshake();
    newerBridge->SetRenderingMode(VRRenderingMode::AFR);
    auto newer = MakeRuntime(newerXr, newerBridge);
    ASSERT_EQ(InjectorRuntime::Current(), newer.get());

    auto pfnPresent = reinterpret_cast<HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT)>(vtable[kPresentVTableSlot]);
    EXPECT_EQ(pfnPresent(pSwapChain, 1, 0), S_OK);
    EXPECT_EQ(s_mockPresentCalls, kMockPresentIncrement) << "Present must reach the real function through the installer's original";
    EXPECT_EQ(installerBridge->GetFrameParity(), 1u);
    EXPECT_EQ(newerBridge->GetFrameParity(), 0u);

    installer.reset();
    EXPECT_EQ(pfnPresent(pSwapChain, 1, 0), S_OK);
    EXPECT_EQ(s_mockPresentCalls, 2 * kMockPresentIncrement);
    EXPECT_EQ(newerBridge->GetFrameParity(), 0u) << "an unhooked Present must not reach any proxy";
}

TEST(DxgiProxyTest, StandaloneProxyInstallsNoDetours) {
    s_mockPresentCalls = 0;
    auto openXr = std::make_shared<OpenXrManager>(std::make_shared<MockActiveOpenXrDispatch>());
    ASSERT_TRUE(openXr->Initialize());
    ASSERT_TRUE(openXr->CreateSession());
    DxgiProxy proxy(nullptr, openXr, nullptr, nullptr, std::make_shared<MirrorWindowController>(), nullptr);

    std::vector<void*> vtable(30, nullptr);
    vtable[0] = reinterpret_cast<void*>(&MockQueryInterface);
    vtable[1] = reinterpret_cast<void*>(&MockAddRef);
    vtable[2] = reinterpret_cast<void*>(&MockRelease);
    vtable[kPresentVTableSlot] = reinterpret_cast<void*>(&MockPresent);
    vtable[12] = reinterpret_cast<void*>(&MockGetDesc);
    MockComObject mockSwapChain{ vtable.data() };
    auto pSwapChain = reinterpret_cast<IDXGISwapChain*>(&mockSwapChain);

    EXPECT_FALSE(proxy.AttachSwapChain(pSwapChain));
    EXPECT_FALSE(proxy.IsSwapChainAttached());
    auto pfnPresent = reinterpret_cast<HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT)>(vtable[kPresentVTableSlot]);
    EXPECT_EQ(pfnPresent(pSwapChain, 1, 0), S_OK);
    EXPECT_EQ(s_mockPresentCalls, kMockPresentIncrement);
}

TEST(DxgiProxyTest, ProxyWithNullCollaboratorsForwardsSafely) {
    DxgiProxy proxy(nullptr, nullptr, nullptr, nullptr, std::make_shared<MirrorWindowController>(), nullptr);
    EXPECT_EQ(proxy.GetOpenXrManager(), nullptr);
    EXPECT_EQ(proxy.GetSystemDxgi(), nullptr);
    EXPECT_EQ(proxy.GetLuauInterceptor(), nullptr);
    EXPECT_EQ(proxy.GetVrBridge(), nullptr);
    EXPECT_FALSE(proxy.IsActive());

    void* factory = nullptr;
    EXPECT_EQ(proxy.CreateDXGIFactory(__uuidof(IDXGIFactory), &factory), E_FAIL);
    EXPECT_EQ(factory, nullptr);

    NgxInterceptor ngx;
    ngx.SetDxgiProxy(&proxy);
    EXPECT_EQ(ngx.GetOpenXrManager(), nullptr);
    ngx.SetDxgiProxy(nullptr);
}

TEST(InjectorRuntimeTest, CurrentIsTheNewestLiveRuntimeWhateverTheDestructionOrder) {
    auto make = []() {
        InjectorRuntime::Dependencies deps;
        deps.openXrManager = std::make_shared<OpenXrManager>(std::make_shared<MockFailingOpenXrDispatch>());
        return std::make_unique<InjectorRuntime>(std::move(deps));
    };
    InjectorRuntime* before = InjectorRuntime::Current();

    auto a = make();
    auto b = make();
    auto c = make();
    EXPECT_EQ(InjectorRuntime::Current(), c.get());

    b.reset();
    EXPECT_EQ(InjectorRuntime::Current(), c.get());

    c.reset();
    EXPECT_EQ(InjectorRuntime::Current(), a.get());

    a.reset();
    EXPECT_EQ(InjectorRuntime::Current(), before);
}

TEST(InjectorRuntimeTest, AdoptsTheCollaboratorsOfASuppliedVrBridge) {
    auto openXrManager = std::make_shared<OpenXrManager>(std::make_shared<MockFailingOpenXrDispatch>());
    auto ngx = std::make_shared<NgxInterceptor>();
    InjectorRuntime::Dependencies deps;
    deps.vrBridge = std::make_shared<VRBridge>(openXrManager, ngx);
    InjectorRuntime runtime(std::move(deps));

    EXPECT_EQ(&runtime.GetOpenXrManager(), openXrManager.get());
    EXPECT_EQ(&runtime.GetNgxInterceptor(), ngx.get());
    EXPECT_EQ(ngx->GetDxgiProxy(), &runtime.GetDxgiProxy());
}

#define FS25VR_CHILD_CHECK(cond) \
    do { if (!(cond)) { std::fprintf(stderr, "check failed: %s\n", #cond); failures++; } } while (0)

static int s_childClipCalls = 0;
static bool s_childClipWasRelease = false;
__declspec(noinline) static BOOL WINAPI ChildClipCursorStandIn(const RECT* rect) {
    ++s_childClipCalls;
    s_childClipWasRelease = (rect == nullptr);
    return TRUE;
}

static int HookEntryPointsFailSafeChild() {
    int failures = 0;
    FS25VR_CHILD_CHECK(InjectorRuntime::Current() == nullptr);
    FS25VR_CHILD_CHECK(DxgiProxy::Intercept_Present(nullptr, 0, 0) == S_OK);
    FS25VR_CHILD_CHECK(DxgiProxy::Intercept_Present1(nullptr, 0, 0, nullptr) == S_OK);
    FS25VR_CHILD_CHECK(DxgiProxy::Intercept_ResizeBuffers(nullptr, 0, 0, 0, DXGI_FORMAT_UNKNOWN, 0) == E_FAIL);
    FS25VR_CHILD_CHECK(DxgiProxy::Intercept_ResizeBuffers1(nullptr, 0, 0, 0, DXGI_FORMAT_UNKNOWN, 0, nullptr, nullptr) == E_FAIL);
    FS25VR_CHILD_CHECK(DxgiProxy::Intercept_CreateSwapChain(nullptr, nullptr, nullptr, nullptr) == E_FAIL);
    FS25VR_CHILD_CHECK(DxgiProxy::Intercept_CreateSwapChainForHwnd(nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr) == E_FAIL);
    FS25VR_CHILD_CHECK(DxgiProxy::Intercept_CheckColorSpaceSupport(nullptr, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709, nullptr) == E_FAIL);
    FS25VR_CHILD_CHECK(DxgiProxy::Intercept_SetColorSpace1(nullptr, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709) == E_FAIL);
    FS25VR_CHILD_CHECK(DxgiProxy::Intercept_OutputGetDesc1(nullptr, nullptr) == E_FAIL);
    FS25VR_CHILD_CHECK(LuauInterceptor::DetourEntryPoint(nullptr) == 0);

    HWND wnd = CreateWindowA("STATIC", "NoRuntimeWnd", WS_OVERLAPPEDWINDOW, 10, 10, 640, 480, nullptr, nullptr, nullptr, nullptr);
    FS25VR_CHILD_CHECK(wnd != nullptr);
    if (wnd) {
        RECT rc{};
        FS25VR_CHILD_CHECK(MirrorWindowController::Intercept_GetClientRect(wnd, &rc));
        POINT pt{ 100, 100 };
        FS25VR_CHILD_CHECK(MirrorWindowController::Intercept_ScreenToClient(wnd, &pt));
        DestroyWindow(wnd);
    }

    FunctionDetour clipCursor;
    void* pfnClipCursor = reinterpret_cast<void*>(GetProcAddress(GetModuleHandleA("user32.dll"), "ClipCursor"));
    FS25VR_CHILD_CHECK(pfnClipCursor != nullptr);
    if (pfnClipCursor && clipCursor.Install(pfnClipCursor, reinterpret_cast<void*>(&ChildClipCursorStandIn))) {
        const RECT clip{ 1, 2, 3, 4 };
        FS25VR_CHILD_CHECK(MirrorWindowController::Intercept_ClipCursor(&clip));
        FS25VR_CHILD_CHECK(s_childClipCalls == 1 && !s_childClipWasRelease);
        FS25VR_CHILD_CHECK(MirrorWindowController::Intercept_ClipCursor(nullptr));
        FS25VR_CHILD_CHECK(s_childClipCalls == 2 && s_childClipWasRelease);
        clipCursor.Uninstall();
    } else {
        FS25VR_CHILD_CHECK(false && "could not stand in for ClipCursor");
    }
    return failures;
}

#undef FS25VR_CHILD_CHECK

TEST(InjectorRuntimeTest, HookEntryPointsFailSafeWithNoLiveRuntime) {
    EXPECT_EXIT(std::exit(HookEntryPointsFailSafeChild()), ::testing::ExitedWithCode(0), "");
}

TEST(DxgiProxyTest, AttachFactoryHooksCreateSwapChain) {
    s_mockCreateSwapChainCalls = 0;
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    auto proxyRuntime = MakeRuntime(openXrManager, vrBridge);
    DxgiProxy& proxy = proxyRuntime->GetDxgiProxy();

    std::vector<void*> vtable(30, nullptr);
    vtable[0] = reinterpret_cast<void*>(&MockQueryInterface);
    vtable[1] = reinterpret_cast<void*>(&MockAddRef);
    vtable[2] = reinterpret_cast<void*>(&MockRelease);
    vtable[kCreateSwapChainVTableSlot] = reinterpret_cast<void*>(&MockCreateSwapChain);
    MockComObject mockFactory{ vtable.data() };

    ASSERT_TRUE(proxy.AttachFactory(reinterpret_cast<IDXGIFactory*>(&mockFactory)));
    EXPECT_TRUE(proxy.IsFactoryAttached());

    auto pFactory = reinterpret_cast<IDXGIFactory*>(&mockFactory);
    void** hookedVTable = *reinterpret_cast<void***>(pFactory);
    auto pfnCreate = reinterpret_cast<HRESULT(STDMETHODCALLTYPE*)(IDXGIFactory*, IUnknown*, DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**)>(hookedVTable[kCreateSwapChainVTableSlot]);

    HRESULT hr = pfnCreate(pFactory, nullptr, nullptr, nullptr);
    EXPECT_EQ(hr, S_OK);
    EXPECT_GT(s_mockCreateSwapChainCalls, 0);

    proxy.DetachAll();
    EXPECT_FALSE(proxy.IsFactoryAttached());
}

class WrappingFactory final : public IDXGIFactory2 {
public:
    explicit WrappingFactory(ComPtr<IDXGIFactory2> inner) : m_inner(std::move(inner)) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IDXGIObject) || riid == __uuidof(IDXGIFactory) ||
            riid == __uuidof(IDXGIFactory1) || riid == __uuidof(IDXGIFactory2)) {
            *ppv = static_cast<IDXGIFactory2*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_refs; }
    ULONG STDMETHODCALLTYPE Release() override { return --m_refs; }

    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID n, UINT s, const void* d) override { return m_inner->SetPrivateData(n, s, d); }
    HRESULT STDMETHODCALLTYPE SetPrivateDataInterface(REFGUID n, const IUnknown* u) override { return m_inner->SetPrivateDataInterface(n, u); }
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID n, UINT* s, void* d) override { return m_inner->GetPrivateData(n, s, d); }
    HRESULT STDMETHODCALLTYPE GetParent(REFIID riid, void** p) override { return m_inner->GetParent(riid, p); }
    HRESULT STDMETHODCALLTYPE EnumAdapters(UINT i, IDXGIAdapter** a) override { return m_inner->EnumAdapters(i, a); }
    HRESULT STDMETHODCALLTYPE MakeWindowAssociation(HWND w, UINT f) override { return m_inner->MakeWindowAssociation(w, f); }
    HRESULT STDMETHODCALLTYPE GetWindowAssociation(HWND* w) override { return m_inner->GetWindowAssociation(w); }
    HRESULT STDMETHODCALLTYPE CreateSwapChain(IUnknown* d, DXGI_SWAP_CHAIN_DESC* desc, IDXGISwapChain** s) override {
        return m_inner->CreateSwapChain(d, desc, s);
    }
    HRESULT STDMETHODCALLTYPE CreateSoftwareAdapter(HMODULE m, IDXGIAdapter** a) override { return m_inner->CreateSoftwareAdapter(m, a); }
    HRESULT STDMETHODCALLTYPE EnumAdapters1(UINT i, IDXGIAdapter1** a) override { return m_inner->EnumAdapters1(i, a); }
    BOOL STDMETHODCALLTYPE IsCurrent() override { return m_inner->IsCurrent(); }
    BOOL STDMETHODCALLTYPE IsWindowedStereoEnabled() override { return m_inner->IsWindowedStereoEnabled(); }
    HRESULT STDMETHODCALLTYPE CreateSwapChainForHwnd(IUnknown* d, HWND w, const DXGI_SWAP_CHAIN_DESC1* desc,
                                                     const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fs, IDXGIOutput* o,
                                                     IDXGISwapChain1** s) override {
        return m_inner->CreateSwapChainForHwnd(d, w, desc, fs, o, s);
    }
    HRESULT STDMETHODCALLTYPE CreateSwapChainForCoreWindow(IUnknown* d, IUnknown* w, const DXGI_SWAP_CHAIN_DESC1* desc,
                                                           IDXGIOutput* o, IDXGISwapChain1** s) override {
        return m_inner->CreateSwapChainForCoreWindow(d, w, desc, o, s);
    }
    HRESULT STDMETHODCALLTYPE GetSharedResourceAdapterLuid(HANDLE h, LUID* l) override { return m_inner->GetSharedResourceAdapterLuid(h, l); }
    HRESULT STDMETHODCALLTYPE RegisterStereoStatusWindow(HWND w, UINT m, DWORD* c) override { return m_inner->RegisterStereoStatusWindow(w, m, c); }
    HRESULT STDMETHODCALLTYPE RegisterStereoStatusEvent(HANDLE e, DWORD* c) override { return m_inner->RegisterStereoStatusEvent(e, c); }
    void STDMETHODCALLTYPE UnregisterStereoStatus(DWORD c) override { m_inner->UnregisterStereoStatus(c); }
    HRESULT STDMETHODCALLTYPE RegisterOcclusionStatusWindow(HWND w, UINT m, DWORD* c) override { return m_inner->RegisterOcclusionStatusWindow(w, m, c); }
    HRESULT STDMETHODCALLTYPE RegisterOcclusionStatusEvent(HANDLE e, DWORD* c) override { return m_inner->RegisterOcclusionStatusEvent(e, c); }
    void STDMETHODCALLTYPE UnregisterOcclusionStatus(DWORD c) override { m_inner->UnregisterOcclusionStatus(c); }
    HRESULT STDMETHODCALLTYPE CreateSwapChainForComposition(IUnknown* d, const DXGI_SWAP_CHAIN_DESC1* desc,
                                                            IDXGIOutput* o, IDXGISwapChain1** s) override {
        return m_inner->CreateSwapChainForComposition(d, desc, o, s);
    }

private:
    ComPtr<IDXGIFactory2> m_inner;
    ULONG m_refs = 1;
};

static std::array<uint8_t, 16> FirstBytes(const void* function) {
    std::array<uint8_t, 16> bytes{};
    std::memcpy(bytes.data(), function, bytes.size());
    return bytes;
}

TEST(DxgiProxyTest, AttachFactoryHooksTheSystemFactoryBehindAWrapper) {
    auto openXrManager = std::make_shared<OpenXrManager>(std::make_shared<MockActiveOpenXrDispatch>());
    ASSERT_TRUE(openXrManager->Initialize());
    auto proxyRuntime = MakeRuntime(openXrManager);
    DxgiProxy& proxy = proxyRuntime->GetDxgiProxy();

    SystemDxgi systemDxgi;
    ComPtr<IDXGIFactory2> systemFactory;
    ASSERT_EQ(systemDxgi.GetCreateDXGIFactory2()(0, IID_PPV_ARGS(&systemFactory)), S_OK);
    void** systemVTable = *reinterpret_cast<void***>(systemFactory.Get());
    void* systemCreateForHwnd = systemVTable[kCreateSwapChainForHwndVTableSlot];
    ASSERT_TRUE(IsInSystemDxgi(systemCreateForHwnd));

    WrappingFactory wrapper(systemFactory);
    void** wrapperVTable = *reinterpret_cast<void***>(static_cast<IDXGIFactory2*>(&wrapper));
    void* wrapperCreateForHwnd = wrapperVTable[kCreateSwapChainForHwndVTableSlot];
    ASSERT_FALSE(IsInSystemDxgi(wrapperCreateForHwnd));

    const auto systemBefore = FirstBytes(systemCreateForHwnd);
    const auto wrapperBefore = FirstBytes(wrapperCreateForHwnd);

    ASSERT_TRUE(proxy.AttachFactory(&wrapper));
    EXPECT_NE(FirstBytes(systemCreateForHwnd), systemBefore) << "The system's CreateSwapChainForHwnd was not hooked.";
    EXPECT_EQ(FirstBytes(wrapperCreateForHwnd), wrapperBefore) << "The wrapper's CreateSwapChainForHwnd was hooked.";

    proxy.DetachAll();
    EXPECT_EQ(FirstBytes(systemCreateForHwnd), systemBefore);
}

TEST(DxgiProxyTest, AttachFactoryHooksTheSystemFactoryItselfWhenItIsNotWrapped) {
    auto openXrManager = std::make_shared<OpenXrManager>(std::make_shared<MockActiveOpenXrDispatch>());
    ASSERT_TRUE(openXrManager->Initialize());
    auto proxyRuntime = MakeRuntime(openXrManager);
    DxgiProxy& proxy = proxyRuntime->GetDxgiProxy();

    SystemDxgi systemDxgi;
    ComPtr<IDXGIFactory2> systemFactory;
    ASSERT_EQ(systemDxgi.GetCreateDXGIFactory2()(0, IID_PPV_ARGS(&systemFactory)), S_OK);
    void* systemCreateForHwnd = (*reinterpret_cast<void***>(systemFactory.Get()))[kCreateSwapChainForHwndVTableSlot];
    const auto before = FirstBytes(systemCreateForHwnd);

    ASSERT_TRUE(proxy.AttachFactory(systemFactory.Get()));
    EXPECT_NE(FirstBytes(systemCreateForHwnd), before);

    proxy.DetachAll();
    EXPECT_EQ(FirstBytes(systemCreateForHwnd), before);
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE MockSwapChain3QI(IUnknown* self, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    if (riid == __uuidof(IDXGISwapChain) || riid == __uuidof(IDXGISwapChain1) ||
        riid == __uuidof(IDXGISwapChain3) || riid == __uuidof(IUnknown)) {
        *ppv = self;
        return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE MockCheckColorSpaceSupport(IDXGISwapChain3*, DXGI_COLOR_SPACE_TYPE, UINT* pSupport) {
    volatile UINT present = DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT;
    if (pSupport) *pSupport = present;
    return S_OK;
}

static int s_mockSetColorSpace1Calls = 0;
static DXGI_COLOR_SPACE_TYPE s_mockLastColorSpace = DXGI_COLOR_SPACE_RESERVED;
__declspec(noinline) HRESULT STDMETHODCALLTYPE MockSetColorSpace1(IDXGISwapChain3*, DXGI_COLOR_SPACE_TYPE colorSpace) {
    volatile int one = 1;
    s_mockSetColorSpace1Calls += one;
    s_mockLastColorSpace = colorSpace;
    return S_OK;
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE MockOutput6QI(IUnknown* self, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    if (riid == __uuidof(IDXGIOutput) || riid == __uuidof(IDXGIOutput6) || riid == __uuidof(IUnknown)) {
        *ppv = self;
        return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE MockOutputGetDesc1(IDXGIOutput6*, DXGI_OUTPUT_DESC1* pDesc) {
    volatile int colorSpace = DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
    if (pDesc) {
        *pDesc = {};
        pDesc->ColorSpace = static_cast<DXGI_COLOR_SPACE_TYPE>(colorSpace);
        pDesc->BitsPerColor = 10;
    }
    return S_OK;
}

TEST(DxgiProxyTest, IsHdrColorSpaceCoversHdr10ScRgbAndHlgOnly) {
    EXPECT_TRUE(IsHdrColorSpace(DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020));
    EXPECT_TRUE(IsHdrColorSpace(DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709));
    EXPECT_TRUE(IsHdrColorSpace(DXGI_COLOR_SPACE_YCBCR_FULL_GHLG_TOPLEFT_P2020));
    EXPECT_FALSE(IsHdrColorSpace(DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709));
    EXPECT_FALSE(IsHdrColorSpace(DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P2020));
}

TEST(DxgiProxyTest, SwapChainReportsHdrColorSpacesUnsupportedOnlyWhileVrIsActive) {
    s_mockSetColorSpace1Calls = 0;
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    auto proxyRuntime = MakeRuntime(openXrManager);
    DxgiProxy& proxy = proxyRuntime->GetDxgiProxy();

    std::vector<void*> vtable(41, nullptr);
    vtable[0] = reinterpret_cast<void*>(&MockSwapChain3QI);
    vtable[1] = reinterpret_cast<void*>(&MockAddRef);
    vtable[2] = reinterpret_cast<void*>(&MockRelease);
    vtable[7] = reinterpret_cast<void*>(&MockGetDevice);
    vtable[kPresentVTableSlot] = reinterpret_cast<void*>(&MockPresent);
    vtable[9] = reinterpret_cast<void*>(&MockGetBuffer);
    vtable[12] = reinterpret_cast<void*>(&MockGetDesc);
    vtable[kCheckColorSpaceSupportVTableSlot] = reinterpret_cast<void*>(&MockCheckColorSpaceSupport);
    vtable[kSetColorSpace1VTableSlot] = reinterpret_cast<void*>(&MockSetColorSpace1);
    MockComObject mockSwapChain{ vtable.data() };
    auto sc3 = reinterpret_cast<IDXGISwapChain3*>(&mockSwapChain);

    ASSERT_TRUE(proxy.AttachSwapChain(reinterpret_cast<IDXGISwapChain*>(&mockSwapChain)));
    ASSERT_TRUE(proxy.IsDetourColorSpaceInstalled());
    auto pfnCheck = reinterpret_cast<HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain3*, DXGI_COLOR_SPACE_TYPE, UINT*)>(
        vtable[kCheckColorSpaceSupportVTableSlot]);
    auto pfnSet = reinterpret_cast<HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain3*, DXGI_COLOR_SPACE_TYPE)>(
        vtable[kSetColorSpace1VTableSlot]);

    UINT support = 0;
    EXPECT_EQ(pfnCheck(sc3, DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020, &support), S_OK);
    EXPECT_EQ(support, 0u);
    EXPECT_EQ(pfnCheck(sc3, DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709, &support), S_OK);
    EXPECT_EQ(support, 0u);
    EXPECT_EQ(pfnCheck(sc3, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709, &support), S_OK);
    EXPECT_EQ(support, static_cast<UINT>(DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT));

    EXPECT_EQ(pfnSet(sc3, DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020), S_OK);
    EXPECT_EQ(s_mockSetColorSpace1Calls, 1);
    EXPECT_EQ(s_mockLastColorSpace, DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020);

    EXPECT_FALSE(openXrManager->EnsureBackBufferFormatSupported(DXGI_FORMAT_R10G10B10A2_UNORM));
    ASSERT_FALSE(proxy.IsActive());
    EXPECT_EQ(pfnCheck(sc3, DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020, &support), S_OK);
    EXPECT_EQ(support, static_cast<UINT>(DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT));

    proxy.DetachAll();
    EXPECT_FALSE(proxy.IsDetourColorSpaceInstalled());
}

TEST(DxgiProxyTest, DisplayOutputReportsSdrOnlyWhileVrIsActive) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    auto proxyRuntime = MakeRuntime(openXrManager);
    DxgiProxy& proxy = proxyRuntime->GetDxgiProxy();

    std::vector<void*> vtable(29, nullptr);
    vtable[0] = reinterpret_cast<void*>(&MockOutput6QI);
    vtable[1] = reinterpret_cast<void*>(&MockAddRef);
    vtable[2] = reinterpret_cast<void*>(&MockRelease);
    vtable[kOutputGetDesc1VTableSlot] = reinterpret_cast<void*>(&MockOutputGetDesc1);
    MockComObject mockOutput{ vtable.data() };
    auto output6 = reinterpret_cast<IDXGIOutput6*>(&mockOutput);

    ASSERT_TRUE(proxy.AttachOutput(reinterpret_cast<IDXGIOutput*>(&mockOutput)));
    auto pfnGetDesc1 = reinterpret_cast<HRESULT(STDMETHODCALLTYPE*)(IDXGIOutput6*, DXGI_OUTPUT_DESC1*)>(
        vtable[kOutputGetDesc1VTableSlot]);

    DXGI_OUTPUT_DESC1 desc{};
    EXPECT_EQ(pfnGetDesc1(output6, &desc), S_OK);
    EXPECT_EQ(desc.ColorSpace, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);
    EXPECT_EQ(desc.BitsPerColor, 10u);

    EXPECT_FALSE(openXrManager->EnsureBackBufferFormatSupported(DXGI_FORMAT_R10G10B10A2_UNORM));
    ASSERT_FALSE(proxy.IsActive());
    EXPECT_EQ(pfnGetDesc1(output6, &desc), S_OK);
    EXPECT_EQ(desc.ColorSpace, DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020);

    proxy.DetachAll();
    EXPECT_FALSE(proxy.IsOutputAttached());
}

TEST(DxgiProxyTest, OnPresentPacesAfrFromTheFirstFrame) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    vrBridge->PerformHandshake();
    vrBridge->SetRenderingMode(VRRenderingMode::AFR);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_TRUE(openXrManager->GetEyeSwapchain(0).hasCopiedFrame);
    EXPECT_FALSE(openXrManager->GetEyeSwapchain(1).hasCopiedFrame);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 0u);
    EXPECT_EQ(vrBridge->GetFrameParity(), 1u);
    EXPECT_EQ(vrBridge->GetFrameIndex(), 1u);

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_FALSE(openXrManager->GetEyeSwapchain(0).hasCopiedFrame);
    EXPECT_FALSE(openXrManager->GetEyeSwapchain(1).hasCopiedFrame);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);
    EXPECT_EQ(vrBridge->GetFrameParity(), 0u);
    EXPECT_EQ(vrBridge->GetFrameIndex(), 2u);
}

TEST(DxgiProxyTest, EnforcesStrictOpenXrLifecycleAcrossAfrPresentation) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    mockDispatch->enforceCallOrder = true;

    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    vrBridge->PerformHandshake();
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    proxy.OnPresent(nullptr, 0, 0);
    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(mockDispatch->callOrderErrors, 0u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);
    EXPECT_FALSE(openXrManager->IsFrameBegun());

    proxy.OnPresent(nullptr, 0, 0);
    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(mockDispatch->callOrderErrors, 0u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 2u);
    EXPECT_FALSE(openXrManager->IsFrameBegun());
}

struct MockD3D12Environment {
    std::vector<void*> devVTable;
    std::vector<void*> queueVTable;
    MockComObject mockDevice{ nullptr };
    MockComObject mockQueue{ nullptr };

    MockD3D12Environment() : devVTable(20, nullptr), queueVTable(20, nullptr) {
        devVTable[0] = reinterpret_cast<void*>(&MockDeviceQI);
        devVTable[1] = reinterpret_cast<void*>(&MockAddRef);
        devVTable[2] = reinterpret_cast<void*>(&MockRelease);
        mockDevice.vtable = devVTable.data();

        queueVTable[0] = reinterpret_cast<void*>(&MockQueueQI);
        queueVTable[1] = reinterpret_cast<void*>(&MockAddRef);
        queueVTable[2] = reinterpret_cast<void*>(&MockRelease);
        queueVTable[7] = reinterpret_cast<void*>(&MockQueueGetDevice);
        mockQueue.vtable = queueVTable.data();

        s_activeMockDevice = &mockDevice;
        s_activeMockQueue = &mockQueue;
    }

    ~MockD3D12Environment() {
        s_activeMockDevice = nullptr;
        s_activeMockQueue = nullptr;
    }

    IUnknown* GetDeviceUnknown() { return reinterpret_cast<IUnknown*>(&mockDevice); }
    IUnknown* GetQueueUnknown() { return reinterpret_cast<IUnknown*>(&mockQueue); }
    ID3D12Device* GetDevice() { return reinterpret_cast<ID3D12Device*>(&mockDevice); }
    ID3D12CommandQueue* GetQueue() { return reinterpret_cast<ID3D12CommandQueue*>(&mockQueue); }
};

TEST(DxgiProxyTest, ConsolidatesDeviceAndQueueExtractionFromCommandQueue) {
    MockD3D12Environment env;

    ComPtr<ID3D12Device> extractedDevice;
    ComPtr<ID3D12CommandQueue> extractedQueue;

    EXPECT_TRUE(DxgiProxy::ExtractD3D12DeviceAndQueue(
        env.GetQueueUnknown(), extractedDevice, extractedQueue));
    EXPECT_EQ(extractedQueue.Get(), env.GetQueue());
    EXPECT_EQ(extractedDevice.Get(), env.GetDevice());

    DxgiProxy proxy(nullptr, nullptr, nullptr, nullptr, std::make_shared<MirrorWindowController>(), nullptr);
    EXPECT_TRUE(proxy.ResolveD3D12DeviceAndQueue(env.GetQueueUnknown()));
    EXPECT_EQ(proxy.GetD3D12CommandQueue(), env.GetQueue());
    EXPECT_EQ(proxy.GetD3D12Device(), env.GetDevice());
}

TEST(DxgiProxyTest, ConsolidatesDeviceAndQueueExtractionFromDevice) {
    MockD3D12Environment env;

    ComPtr<ID3D12Device> extractedDevice;
    ComPtr<ID3D12CommandQueue> extractedQueue;

    EXPECT_TRUE(DxgiProxy::ExtractD3D12DeviceAndQueue(
        env.GetDeviceUnknown(), extractedDevice, extractedQueue));
    EXPECT_EQ(extractedDevice.Get(), env.GetDevice());
    EXPECT_EQ(extractedQueue.Get(), nullptr);

    DxgiProxy proxy(nullptr, nullptr, nullptr, nullptr, std::make_shared<MirrorWindowController>(), nullptr);
    EXPECT_TRUE(proxy.ResolveD3D12DeviceAndQueue(env.GetDeviceUnknown()));
    EXPECT_EQ(proxy.GetD3D12Device(), env.GetDevice());
    EXPECT_EQ(proxy.GetD3D12CommandQueue(), nullptr);
}

TEST(DxgiProxyTest, ConsolidatesDeviceAndQueueExtractionFromSwapChain) {
    MockD3D12Environment env;

    std::vector<void*> scVTable(30, nullptr);
    scVTable[0] = reinterpret_cast<void*>(&MockSwapChainQI);
    scVTable[1] = reinterpret_cast<void*>(&MockAddRef);
    scVTable[2] = reinterpret_cast<void*>(&MockRelease);
    scVTable[7] = reinterpret_cast<void*>(&MockSwapChainGetDeviceWithQueue);
    MockComObject mockSwapChain{ scVTable.data() };

    ComPtr<ID3D12Device> extractedDevice;
    ComPtr<ID3D12CommandQueue> extractedQueue;

    EXPECT_TRUE(DxgiProxy::ExtractD3D12DeviceAndQueue(
        reinterpret_cast<IUnknown*>(&mockSwapChain), extractedDevice, extractedQueue));
    EXPECT_EQ(extractedQueue.Get(), env.GetQueue());
    EXPECT_EQ(extractedDevice.Get(), env.GetDevice());
}

TEST(DxgiProxyTest, CreateSwapChainInterceptorsConsolidateDeviceAndQueueExtraction) {
    MockD3D12Environment env;

    auto proxyRuntime = MakeRuntime(nullptr);
    DxgiProxy& proxy = proxyRuntime->GetDxgiProxy();
    DxgiProxy::Intercept_CreateSwapChain(nullptr, env.GetQueueUnknown(), nullptr, nullptr);
    EXPECT_EQ(proxy.GetD3D12CommandQueue(), env.GetQueue());
    EXPECT_EQ(proxy.GetD3D12Device(), env.GetDevice());

    proxy.SetD3D12DeviceAndQueue(nullptr, nullptr);
    EXPECT_EQ(proxy.GetD3D12Device(), nullptr);
    EXPECT_EQ(proxy.GetD3D12CommandQueue(), nullptr);

    DxgiProxy::Intercept_CreateSwapChainForHwnd(nullptr, env.GetQueueUnknown(), nullptr, nullptr, nullptr, nullptr, nullptr);
    EXPECT_EQ(proxy.GetD3D12CommandQueue(), env.GetQueue());
    EXPECT_EQ(proxy.GetD3D12Device(), env.GetDevice());
}

__declspec(noinline) void STDMETHODCALLTYPE MockExecuteCommandLists(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*) {
    static volatile int calls = 0;
    calls = calls + 1;
}

TEST(DxgiProxyTest, ResolvingTheD3D12QueueInstallsNoCommandQueueHooks) {
    constexpr size_t kExecuteCommandListsSlot = 10;
    MockD3D12Environment env;
    env.queueVTable[kExecuteCommandListsSlot] = reinterpret_cast<void*>(&MockExecuteCommandLists);

    const void* slotBefore = env.queueVTable[kExecuteCommandListsSlot];
    std::array<uint8_t, 16> codeBefore{};
    std::memcpy(codeBefore.data(), slotBefore, codeBefore.size());

    auto proxyRuntime = MakeRuntime(nullptr);
    DxgiProxy& proxy = proxyRuntime->GetDxgiProxy();
    DxgiProxy::Intercept_CreateSwapChain(nullptr, env.GetQueueUnknown(), nullptr, nullptr);
    ASSERT_EQ(proxy.GetD3D12CommandQueue(), env.GetQueue());
    proxy.SetD3D12DeviceAndQueue(env.GetDevice(), env.GetQueue());

    std::array<uint8_t, 16> codeAfter{};
    std::memcpy(codeAfter.data(), env.queueVTable[kExecuteCommandListsSlot], codeAfter.size());
    EXPECT_EQ(env.queueVTable[kExecuteCommandListsSlot], slotBefore) << "queue vtable must not be patched";
    EXPECT_EQ(codeAfter, codeBefore) << "ExecuteCommandLists must not be detoured";

    proxy.SetD3D12DeviceAndQueue(nullptr, nullptr);
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE MockGetDescZeroDimensions(IDXGISwapChain*, DXGI_SWAP_CHAIN_DESC* pDesc) {
    if (pDesc) {
        pDesc->BufferDesc.Width = 0;
        pDesc->BufferDesc.Height = 0;
        pDesc->BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    }
    return S_OK;
}

TEST(DxgiProxyTest, ConfiguresBackbufferMatchedOpenXrEyeSwapchainDimensionsOnPresent) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    mockDispatch->mockRecommendedViewWidth[0] = 2064;
    mockDispatch->mockRecommendedViewHeight[0] = 2208;
    mockDispatch->mockRecommendedViewWidth[1] = 2160;
    mockDispatch->mockRecommendedViewHeight[1] = 2160;

    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());

    EXPECT_EQ(openXrManager->GetRecommendedEyeWidth(0), 2064u);
    EXPECT_EQ(openXrManager->GetRecommendedEyeHeight(0), 2208u);
    EXPECT_EQ(openXrManager->GetRecommendedEyeWidth(1), 2160u);
    EXPECT_EQ(openXrManager->GetRecommendedEyeHeight(1), 2160u);
    EXPECT_FALSE(openXrManager->HasEyeSwapchains());

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    std::vector<void*> scVTable(30, nullptr);
    scVTable[0] = reinterpret_cast<void*>(&MockSwapChainQI);
    scVTable[1] = reinterpret_cast<void*>(&MockAddRef);
    scVTable[2] = reinterpret_cast<void*>(&MockRelease);
    scVTable[7] = reinterpret_cast<void*>(&MockGetDevice);
    scVTable[kPresentVTableSlot] = reinterpret_cast<void*>(&MockPresent);
    scVTable[9] = reinterpret_cast<void*>(&MockGetBuffer);
    scVTable[12] = reinterpret_cast<void*>(&MockGetDesc);
    MockComObject mockSwapChain{ scVTable.data() };

    auto pSwapChain = reinterpret_cast<IDXGISwapChain*>(&mockSwapChain);

    proxy.OnPresent(pSwapChain, 0, 0);

    EXPECT_TRUE(openXrManager->HasEyeSwapchains());
    EXPECT_EQ(openXrManager->GetEyeSwapchain(0).width, 1920u);
    EXPECT_EQ(openXrManager->GetEyeSwapchain(0).height, 1080u);
    EXPECT_EQ(openXrManager->GetEyeSwapchain(1).width, 1920u);
    EXPECT_EQ(openXrManager->GetEyeSwapchain(1).height, 1080u);
}

TEST(DxgiProxyTest, FallsBackToRecommendedDimensionsWhenBackbufferDimensionsUnavailable) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    mockDispatch->mockRecommendedViewWidth[0] = 2064;
    mockDispatch->mockRecommendedViewHeight[0] = 2208;
    mockDispatch->mockRecommendedViewWidth[1] = 2160;
    mockDispatch->mockRecommendedViewHeight[1] = 2160;

    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());

    EXPECT_FALSE(openXrManager->HasEyeSwapchains());

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    std::vector<void*> scVTable(30, nullptr);
    scVTable[0] = reinterpret_cast<void*>(&MockSwapChainQI);
    scVTable[1] = reinterpret_cast<void*>(&MockAddRef);
    scVTable[2] = reinterpret_cast<void*>(&MockRelease);
    scVTable[7] = reinterpret_cast<void*>(&MockGetDevice);
    scVTable[kPresentVTableSlot] = reinterpret_cast<void*>(&MockPresent);
    scVTable[9] = reinterpret_cast<void*>(&MockGetBuffer);
    scVTable[12] = reinterpret_cast<void*>(&MockGetDescZeroDimensions);
    MockComObject mockSwapChain{ scVTable.data() };

    auto pSwapChain = reinterpret_cast<IDXGISwapChain*>(&mockSwapChain);

    proxy.OnPresent(pSwapChain, 0, 0);

    EXPECT_TRUE(openXrManager->HasEyeSwapchains());
    EXPECT_EQ(openXrManager->GetEyeSwapchain(0).width, 2064u);
    EXPECT_EQ(openXrManager->GetEyeSwapchain(0).height, 2208u);
    EXPECT_EQ(openXrManager->GetEyeSwapchain(1).width, 2160u);
    EXPECT_EQ(openXrManager->GetEyeSwapchain(1).height, 2160u);
}

TEST(DxgiProxyTest, FallsBackToDefaultDimensionsWhenBothBackbufferAndRecommendedUnavailable) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    mockDispatch->mockRecommendedViewWidth[0] = 0;
    mockDispatch->mockRecommendedViewHeight[0] = 0;
    mockDispatch->mockRecommendedViewWidth[1] = 0;
    mockDispatch->mockRecommendedViewHeight[1] = 0;

    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());

    EXPECT_FALSE(openXrManager->HasEyeSwapchains());

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    std::vector<void*> scVTable(30, nullptr);
    scVTable[0] = reinterpret_cast<void*>(&MockSwapChainQI);
    scVTable[1] = reinterpret_cast<void*>(&MockAddRef);
    scVTable[2] = reinterpret_cast<void*>(&MockRelease);
    scVTable[7] = reinterpret_cast<void*>(&MockGetDevice);
    scVTable[kPresentVTableSlot] = reinterpret_cast<void*>(&MockPresent);
    scVTable[9] = reinterpret_cast<void*>(&MockGetBuffer);
    scVTable[12] = reinterpret_cast<void*>(&MockGetDescZeroDimensions);
    MockComObject mockSwapChain{ scVTable.data() };

    auto pSwapChain = reinterpret_cast<IDXGISwapChain*>(&mockSwapChain);

    proxy.OnPresent(pSwapChain, 0, 0);

    EXPECT_TRUE(openXrManager->HasEyeSwapchains());
    EXPECT_EQ(openXrManager->GetEyeSwapchain(0).width, 1920u);
    EXPECT_EQ(openXrManager->GetEyeSwapchain(0).height, 1080u);
    EXPECT_EQ(openXrManager->GetEyeSwapchain(1).width, 1920u);
    EXPECT_EQ(openXrManager->GetEyeSwapchain(1).height, 1080u);
}

TEST(DxgiProxyTest, OnPresentSubmitsFloatingQuadLayerWhenNoCompanionHandshake) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    EXPECT_FALSE(vrBridge->IsCompanionActive());
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 0u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 0u);

    proxy.OnPresent(nullptr, 0, 0);

    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 1u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 0u);
    EXPECT_EQ(mockDispatch->endFrameCalls, 1u);
    ASSERT_EQ(mockDispatch->lastSubmittedQuadLayers.size(), 1u);

    const auto& quad = mockDispatch->lastSubmittedQuadLayers[0];
    EXPECT_EQ(quad.type, XR_TYPE_COMPOSITION_LAYER_QUAD);
    EXPECT_EQ(quad.space, openXrManager->GetLocalSpace());
    EXPECT_EQ(quad.eyeVisibility, XR_EYE_VISIBILITY_BOTH);
    EXPECT_EQ(quad.subImage.swapchain, openXrManager->GetEyeSwapchain(0).handle);
    EXPECT_FLOAT_EQ(quad.pose.position.x, 0.0f);
    // Dynamic quad auto-centering aligns the quad to the head eye level (1.5f in mock dispatch)
    EXPECT_FLOAT_EQ(quad.pose.position.y, 1.5f);
    EXPECT_FLOAT_EQ(quad.pose.position.z, -1.5f);
    EXPECT_FLOAT_EQ(quad.pose.orientation.w, 1.0f);
    EXPECT_NEAR(quad.size.width, 1.6f, 0.001f);
    EXPECT_NEAR(quad.size.height, 0.9f, 0.001f);
}

TEST(DxgiProxyTest, OnPresentSubmitsQuadContinuouslyWithoutAfrPacing) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    for (int i = 0; i < 4; ++i) {
        proxy.OnPresent(nullptr, 0, 0);
        EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), static_cast<uint64_t>(i + 1));
        EXPECT_EQ(vrBridge->GetFrameParity(), 0u);
    }
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 0u);
}

TEST(DxgiProxyTest, OnPresentPollsEventsPausesVrWhileStoppedAndResumesOnReady) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    EXPECT_TRUE(proxy.OnPresent(nullptr, 0, 0));
    EXPECT_TRUE(openXrManager->IsSessionRunning());
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 1u);

    mockDispatch->events.PushSessionState(XR_SESSION_STATE_STOPPING);
    EXPECT_TRUE(proxy.OnPresent(nullptr, 0, 0));
    EXPECT_TRUE(proxy.OnPresent(nullptr, 0, 0));
    EXPECT_FALSE(openXrManager->IsSessionRunning());
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 1u);

    mockDispatch->events.PushSessionState(XR_SESSION_STATE_READY);
    EXPECT_TRUE(proxy.OnPresent(nullptr, 0, 0));
    EXPECT_TRUE(openXrManager->IsSessionRunning());
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 2u);
}

TEST(DxgiProxyTest, KeepsGameSyncIntervalWhileSessionIsPaused) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    EXPECT_EQ(proxy.EffectiveSyncInterval(1), 1u);

    proxy.OnPresent(nullptr, 1, 0);
    ASSERT_TRUE(openXrManager->IsSessionRunning());
    EXPECT_EQ(proxy.EffectiveSyncInterval(1), 0u);

    mockDispatch->events.PushSessionState(XR_SESSION_STATE_STOPPING);
    proxy.OnPresent(nullptr, 1, 0);
    ASSERT_FALSE(openXrManager->IsSessionRunning());
    EXPECT_EQ(proxy.EffectiveSyncInterval(1), 1u);

    mockDispatch->events.PushSessionState(XR_SESSION_STATE_READY);
    proxy.OnPresent(nullptr, 1, 0);
    EXPECT_EQ(proxy.EffectiveSyncInterval(1), 0u);
}

TEST(DxgiProxyTest, KeepsGameSyncIntervalWhileSessionRunsWithoutEyeSwapchains) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    proxy.OnPresent(nullptr, 1, 0);
    ASSERT_TRUE(openXrManager->IsSessionRunning());
    ASSERT_FALSE(openXrManager->HasEyeSwapchains());
    EXPECT_EQ(proxy.EffectiveSyncInterval(1), 1u);

    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));
    EXPECT_EQ(proxy.EffectiveSyncInterval(1), 0u);
}

TEST(DxgiProxyTest, AfrResumesWithLeftEyeAfterSessionPause) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);
    vrBridge->PerformHandshake();
    vrBridge->SetRenderingMode(VRRenderingMode::AFR);

    proxy.OnPresent(nullptr, 0, 0);
    ASSERT_EQ(vrBridge->GetFrameParity(), 1u);
    mockDispatch->events.PushSessionState(XR_SESSION_STATE_STOPPING);
    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(vrBridge->GetFrameParity(), 0u);

    mockDispatch->events.PushSessionState(XR_SESSION_STATE_READY);
    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 0u);
    EXPECT_EQ(vrBridge->GetFrameParity(), 1u);

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);
}

TEST(DxgiProxyTest, PendingRenderingModeLatchesWhileSessionIsPaused) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);
    vrBridge->PerformHandshake();
    vrBridge->SetRenderingMode(VRRenderingMode::SequentialDualPass);

    proxy.OnPresent(nullptr, 0, 0);
    mockDispatch->events.PushSessionState(XR_SESSION_STATE_STOPPING);
    proxy.OnPresent(nullptr, 0, 0);
    ASSERT_FALSE(openXrManager->IsSessionRunning());

    vrBridge->SetPendingRenderingMode(VRRenderingMode::AFR);
    EXPECT_TRUE(proxy.OnPresent(nullptr, 0, 0));
    EXPECT_FALSE(vrBridge->GetPendingRenderingMode().has_value());
    EXPECT_EQ(vrBridge->GetRenderingMode(), VRRenderingMode::AFR);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 0u);
}

TEST(DxgiProxyTest, PendingRenderingModeLatchesOnMenuQuadFrame) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);
    vrBridge->PerformHandshake();
    vrBridge->SetRenderingMode(VRRenderingMode::SequentialDualPass);
    vrBridge->SetMenuVisible(true);

    vrBridge->SetPendingRenderingMode(VRRenderingMode::AFR);
    EXPECT_TRUE(proxy.OnPresent(nullptr, 0, 0));
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 1u);
    EXPECT_FALSE(vrBridge->GetPendingRenderingMode().has_value());
    EXPECT_EQ(vrBridge->GetRenderingMode(), VRRenderingMode::AFR);
}

TEST(DxgiProxyTest, PendingRenderingModeLatchesWhenNoEyeSwapchainsExist) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    mockDispatch->failCreateSwapchain = true;
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    EXPECT_FALSE(openXrManager->CreateEyeSwapchains(1920, 1080));
    ASSERT_FALSE(openXrManager->HasEyeSwapchains());
    ASSERT_TRUE(openXrManager->IsActive());

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);
    vrBridge->PerformHandshake();
    vrBridge->SetRenderingMode(VRRenderingMode::SequentialDualPass);

    vrBridge->SetPendingRenderingMode(VRRenderingMode::AFR);
    EXPECT_TRUE(proxy.OnPresent(nullptr, 0, 0));
    EXPECT_FALSE(vrBridge->GetPendingRenderingMode().has_value());
    EXPECT_EQ(vrBridge->GetRenderingMode(), VRRenderingMode::AFR);
}

TEST(DxgiProxyTest, PendingRenderingModeLatchesWhenDroppingToPassThrough) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);
    vrBridge->PerformHandshake();
    vrBridge->SetRenderingMode(VRRenderingMode::SequentialDualPass);

    proxy.OnPresent(nullptr, 0, 0);
    ASSERT_EQ(vrBridge->GetSubPassIndex(), 1u);
    vrBridge->SetPendingRenderingMode(VRRenderingMode::AFR);
    mockDispatch->events.PushSessionState(XR_SESSION_STATE_EXITING);
    EXPECT_TRUE(proxy.OnPresent(nullptr, 0, 0));
    ASSERT_TRUE(openXrManager->IsPassThrough());
    EXPECT_FALSE(vrBridge->GetPendingRenderingMode().has_value());
    EXPECT_EQ(vrBridge->GetRenderingMode(), VRRenderingMode::AFR);
}

TEST(DxgiProxyTest, OnPresentContinuesInPassThroughAfterLossPending) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    EXPECT_TRUE(proxy.OnPresent(nullptr, 0, 0));
    ASSERT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 1u);

    mockDispatch->events.PushSessionState(XR_SESSION_STATE_LOSS_PENDING);
    EXPECT_TRUE(proxy.OnPresent(nullptr, 0, 0));
    EXPECT_TRUE(openXrManager->IsPassThrough());
    EXPECT_TRUE(proxy.OnPresent(nullptr, 0, 0));
    EXPECT_FALSE(proxy.IsPresentSuppressed());
}

TEST(DxgiProxyTest, SeamlesslyTransitionsBetweenQuadAndStereoOnCompanionHandshakeAndUnload) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    proxy.OnPresent(nullptr, 0, 0);
    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 2u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 0u);

    vrBridge->PerformHandshake();
    EXPECT_TRUE(vrBridge->IsCompanionActive());

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 2u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 0u);
    EXPECT_EQ(vrBridge->GetFrameParity(), 1u);

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);
    EXPECT_EQ(vrBridge->GetFrameParity(), 0u);

    vrBridge->SetCompanionActive(false);
    EXPECT_FALSE(vrBridge->IsCompanionActive());

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 3u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);
}

TEST(DxgiProxyTest, DynamicallySwitchesBetweenProjectionAndQuadWhenInGameMenuToggled) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    vrBridge->PerformHandshake();
    ASSERT_TRUE(vrBridge->IsCompanionActive());
    EXPECT_FALSE(vrBridge->IsMenuVisible());

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 0u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 0u);
    EXPECT_EQ(vrBridge->GetFrameParity(), 1u);

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 0u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);
    EXPECT_EQ(vrBridge->GetFrameParity(), 0u);

    vrBridge->SetMenuVisible(true);
    EXPECT_TRUE(vrBridge->IsMenuVisible());
    EXPECT_EQ(vrBridge->GetFrameParity(), 0u);

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 1u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 2u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 3u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);

    vrBridge->SetMenuVisible(false);
    EXPECT_FALSE(vrBridge->IsMenuVisible());
    EXPECT_EQ(vrBridge->GetFrameParity(), 0u);

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 3u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);
    EXPECT_EQ(vrBridge->GetFrameParity(), 1u);

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 3u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 2u);
    EXPECT_EQ(vrBridge->GetFrameParity(), 0u);
}

TEST(DxgiProxyTest, MidPairMenuTransitionDoesNotDeadlockSwapchainsOrLeakFrames) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    vrBridge->PerformHandshake();
    ASSERT_TRUE(vrBridge->IsCompanionActive());

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 0u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 0u);
    EXPECT_EQ(vrBridge->GetFrameParity(), 1u);

    vrBridge->SetMenuVisible(true);
    EXPECT_TRUE(vrBridge->IsMenuVisible());

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 1u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 0u);

    vrBridge->SetMenuVisible(false);
    EXPECT_FALSE(vrBridge->IsMenuVisible());
    EXPECT_EQ(vrBridge->GetFrameParity(), 0u);

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(vrBridge->GetFrameParity(), 1u);
    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(vrBridge->GetFrameParity(), 0u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 1u);
}

TEST(DxgiProxyTest, TwoDViewModeSwitchesPresentationBetweenFramePairsAndQuadLayers) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    vrBridge->PerformHandshake();
    ASSERT_TRUE(vrBridge->IsCompanionActive());
    EXPECT_FALSE(vrBridge->IsMenuVisible());
    EXPECT_FALSE(vrBridge->Is2DViewActive());

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 0u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 0u);
    EXPECT_EQ(vrBridge->GetFrameParity(), 1u);

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 0u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);
    EXPECT_EQ(vrBridge->GetFrameParity(), 0u);

    vrBridge->Set2DViewActive(true);
    EXPECT_TRUE(vrBridge->Is2DViewActive());
    EXPECT_EQ(vrBridge->GetFrameParity(), 0u);

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 1u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 2u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 3u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);

    vrBridge->Set2DViewActive(false);
    EXPECT_FALSE(vrBridge->Is2DViewActive());
    EXPECT_EQ(vrBridge->GetFrameParity(), 0u);

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 3u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);
    EXPECT_EQ(vrBridge->GetFrameParity(), 1u);

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 3u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 2u);
    EXPECT_EQ(vrBridge->GetFrameParity(), 0u);
}

TEST(DxgiProxyTest, MidPair2DViewTransitionDoesNotDeadlockSwapchainsOrLeakFrames) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    vrBridge->PerformHandshake();
    ASSERT_TRUE(vrBridge->IsCompanionActive());

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 0u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 0u);
    EXPECT_EQ(vrBridge->GetFrameParity(), 1u);

    vrBridge->Set2DViewActive(true);
    EXPECT_TRUE(vrBridge->Is2DViewActive());

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 1u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 0u);

    vrBridge->Set2DViewActive(false);
    EXPECT_FALSE(vrBridge->Is2DViewActive());
    EXPECT_EQ(vrBridge->GetFrameParity(), 0u);

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(vrBridge->GetFrameParity(), 1u);
    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(vrBridge->GetFrameParity(), 0u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 1u);
}

TEST(DxgiProxyTest, TransitionInto2DFloatingWindowModeTriggersQuadAlignment) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    vrBridge->PerformHandshake();
    ASSERT_TRUE(vrBridge->IsCompanionActive());

    proxy.OnPresent(nullptr, 0, 0);
    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);

    HeadPose simPose;
    simPose.position = Vector3(2.0f, 1.7f, 3.0f);
    simPose.isValid = true;
    mockDispatch->tracking.SetHeadPose(simPose);

    vrBridge->Set2DViewActive(true);
    proxy.OnPresent(nullptr, 0, 0);

    EXPECT_TRUE(openXrManager->HasMenuQuadPose());
    XrPosef quadPose = openXrManager->GetLastSubmittedQuadLayer().pose;
    EXPECT_NEAR(quadPose.position.x, 2.0f, 0.001f);
    EXPECT_NEAR(quadPose.position.y, 1.7f, 0.001f);
    EXPECT_NEAR(quadPose.position.z, 1.5f, 0.001f); // 3.0 - 1.5 = 1.5
}

TEST(DxgiProxyTest, TwoDViewModePersistentAcrossInGameMenuTransitions) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    vrBridge->PerformHandshake();
    ASSERT_TRUE(vrBridge->IsCompanionActive());

    vrBridge->Set2DViewActive(true);
    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 1u);

    vrBridge->SetMenuVisible(true);
    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 2u);

    vrBridge->SetMenuVisible(false);
    EXPECT_TRUE(vrBridge->Is2DViewActive());
    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 3u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 0u);

    vrBridge->Set2DViewActive(false);
    proxy.OnPresent(nullptr, 0, 0);
    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_EQ(openXrManager->GetSubmittedQuadFrameCount(), 3u);
    EXPECT_EQ(openXrManager->GetSubmittedFramePairCount(), 1u);
}

TEST(DxgiProxyTest, TransitionIntoMenuModeTriggersQuadAlignment) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    HeadPose simPose;
    simPose.position = Vector3(1.0f, 1.6f, -2.0f);
    simPose.isValid = true;
    mockDispatch->tracking.SetHeadPose(simPose);

    proxy.OnPresent(nullptr, 0, 0);
    EXPECT_TRUE(openXrManager->HasMenuQuadPose());
    XrPosef quadPose = openXrManager->GetLastSubmittedQuadLayer().pose;
    EXPECT_NEAR(quadPose.position.x, 1.0f, 0.001f);
    EXPECT_NEAR(quadPose.position.y, 1.6f, 0.001f);
    EXPECT_NEAR(quadPose.position.z, -3.5f, 0.001f);
}

TEST(DxgiProxyTest, OnPresentInitializesCursorSwapchainInMenuMode) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    EXPECT_FALSE(openXrManager->HasCursorSwapchain());

    proxy.OnPresent(nullptr, 0, 0);

    EXPECT_TRUE(openXrManager->HasCursorSwapchain());
    EXPECT_EQ(openXrManager->GetCursorSwapchain().width, 64u);
    EXPECT_EQ(openXrManager->GetCursorSwapchain().height, 64u);
}

TEST(DxgiProxyTest, UpdateMenuCursorStateHandlesNullHwndSafely) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    EXPECT_NO_THROW(proxy.GetWindowController().UpdateMenuCursorState(nullptr, openXrManager.get()));
    EXPECT_FALSE(openXrManager->GetMenuCursorState().visible);
}

TEST(DxgiProxyTest, ScreenToNormalizedClientHandlesNullOrInvalidHwndSafely) {
    float normX = 0.0f, normY = 0.0f;
    POINT pt{ 100, 100 };
    EXPECT_FALSE(MirrorWindowController::ScreenToNormalizedClient(nullptr, pt, normX, normY));
    EXPECT_FALSE(MirrorWindowController::ScreenToNormalizedClient(reinterpret_cast<HWND>(static_cast<uintptr_t>(0xDEADBEEF)), pt, normX, normY));
}

TEST(DxgiProxyTest, ScreenToNormalizedClientNormalizesAndClipsBounds) {
    HWND testWnd = CreateWindowA("STATIC", "TestWindow", WS_POPUP, 100, 100, 200, 200, nullptr, nullptr, nullptr, nullptr);
    ASSERT_TRUE(testWnd != nullptr);

    float normX = -1.0f, normY = -1.0f;
    POINT centerPt{ 200, 200 };
    EXPECT_TRUE(MirrorWindowController::ScreenToNormalizedClient(testWnd, centerPt, normX, normY));
    EXPECT_NEAR(normX, 0.5f, 0.05f);
    EXPECT_NEAR(normY, 0.5f, 0.05f);

    POINT outsidePt{ 50, 50 };
    EXPECT_FALSE(MirrorWindowController::ScreenToNormalizedClient(testWnd, outsidePt, normX, normY));

    DestroyWindow(testWnd);
}

TEST(DxgiProxyTest, OnPresentSubmitsCursorQuadWhenCursorShowing) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
    ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));

    auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
    DxgiProxy proxy(nullptr, openXrManager, nullptr, vrBridge, std::make_shared<MirrorWindowController>(), nullptr);

    proxy.OnPresent(nullptr, 0, 0);
    ASSERT_TRUE(openXrManager->HasCursorSwapchain());

    openXrManager->SetMenuCursorState({ true, 0.5f, 0.5f, MenuCursorState::kDefaultCursorSize });

    proxy.OnPresent(nullptr, 0, 0);
    ASSERT_EQ(mockDispatch->lastSubmittedQuadLayers.size(), 2u);

    const auto& cursorQuad = mockDispatch->lastSubmittedQuadLayers[1];
    EXPECT_EQ(cursorQuad.layerFlags, XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT);
    EXPECT_EQ(cursorQuad.subImage.swapchain, openXrManager->GetCursorSwapchain().handle);
    EXPECT_FLOAT_EQ(cursorQuad.size.width, MenuCursorState::kDefaultCursorSize);
}

TEST(DxgiProxyTest, ComputeClampedMirrorWindowRect_Standard16x9Displays) {
    RECT work1080{ 0, 0, 1920, 1080 };
    RECT res1080 = MirrorWindowController::ComputeClampedMirrorWindowRect(work1080, WS_POPUP, 0, false);
    EXPECT_EQ(res1080.left, 0);
    EXPECT_EQ(res1080.top, 0);
    EXPECT_EQ(res1080.right, 1920);
    EXPECT_EQ(res1080.bottom, 1080);

    RECT work1440{ 0, 0, 2560, 1440 };
    RECT res1440 = MirrorWindowController::ComputeClampedMirrorWindowRect(work1440, WS_POPUP, 0, false);
    EXPECT_EQ(res1440.left, 0);
    EXPECT_EQ(res1440.top, 0);
    EXPECT_EQ(res1440.right, 2560);
    EXPECT_EQ(res1440.bottom, 1440);

    RECT work4k{ 0, 0, 3840, 2160 };
    RECT res4k = MirrorWindowController::ComputeClampedMirrorWindowRect(work4k, WS_POPUP, 0, false);
    EXPECT_EQ(res4k.left, 0);
    EXPECT_EQ(res4k.top, 0);
    EXPECT_EQ(res4k.right, 3840);
    EXPECT_EQ(res4k.bottom, 2160);

    RECT work720{ 0, 0, 1280, 720 };
    RECT res720 = MirrorWindowController::ComputeClampedMirrorWindowRect(work720, WS_POPUP, 0, false);
    EXPECT_EQ(res720.left, 0);
    EXPECT_EQ(res720.top, 0);
    EXPECT_EQ(res720.right, 1280);
    EXPECT_EQ(res720.bottom, 720);
}

TEST(DxgiProxyTest, ComputeClampedMirrorWindowRect_WindowedStylesPreserveBordersAndFitWorkArea) {
    RECT frameRect{ 0, 0, 0, 0 };
    AdjustWindowRectEx(&frameRect, WS_OVERLAPPEDWINDOW, FALSE, 0);
    int frameW = frameRect.right - frameRect.left;
    int frameH = frameRect.bottom - frameRect.top;

    std::vector<RECT> workAreas = {
        { 0, 0, 1920, 1040 },
        { 0, 0, 2560, 1400 },
        { 0, 0, 3840, 2100 }
    };

    for (const auto& workArea : workAreas) {
        RECT res = MirrorWindowController::ComputeClampedMirrorWindowRect(workArea, WS_OVERLAPPEDWINDOW, 0, false);
        int workW = workArea.right - workArea.left;
        int workH = workArea.bottom - workArea.top;
        int outerW = res.right - res.left;
        int outerH = res.bottom - res.top;

        EXPECT_GE(res.left, workArea.left);
        EXPECT_GE(res.top, workArea.top);
        EXPECT_LE(res.right, workArea.right);
        EXPECT_LE(res.bottom, workArea.bottom);
        EXPECT_LE(outerW, workW);
        EXPECT_LE(outerH, workH);

        EXPECT_EQ(res.left, workArea.left + (workW - outerW) / 2);
        EXPECT_EQ(res.top, workArea.top + (workH - outerH) / 2);

        int clientW = outerW - frameW;
        int clientH = outerH - frameH;
        EXPECT_GT(clientW, 0);
        EXPECT_GT(clientH, 0);
        EXPECT_LE(std::abs(clientW - (clientH * 16) / 9), 1);
    }
}

TEST(DxgiProxyTest, ComputeClampedMirrorWindowRect_UltrawideAndSuperUltrawideDisplays) {
    RECT work2560x1080{ 0, 0, 2560, 1080 };
    RECT res2560 = MirrorWindowController::ComputeClampedMirrorWindowRect(work2560x1080, WS_POPUP, 0, false);
    EXPECT_EQ(res2560.left, 320);
    EXPECT_EQ(res2560.top, 0);
    EXPECT_EQ(res2560.right, 2240);
    EXPECT_EQ(res2560.bottom, 1080);
    EXPECT_EQ(res2560.right - res2560.left, 1920);
    EXPECT_EQ(res2560.bottom - res2560.top, 1080);

    RECT work3440x1440{ 0, 0, 3440, 1440 };
    RECT res3440 = MirrorWindowController::ComputeClampedMirrorWindowRect(work3440x1440, WS_POPUP, 0, false);
    EXPECT_EQ(res3440.left, 440);
    EXPECT_EQ(res3440.top, 0);
    EXPECT_EQ(res3440.right, 3000);
    EXPECT_EQ(res3440.bottom, 1440);
    EXPECT_EQ(res3440.right - res3440.left, 2560);
    EXPECT_EQ(res3440.bottom - res3440.top, 1440);

    RECT work5120x1440{ 0, 0, 5120, 1440 };
    RECT res5120 = MirrorWindowController::ComputeClampedMirrorWindowRect(work5120x1440, WS_POPUP, 0, false);
    EXPECT_EQ(res5120.left, 1280);
    EXPECT_EQ(res5120.top, 0);
    EXPECT_EQ(res5120.right, 3840);
    EXPECT_EQ(res5120.bottom, 1440);
    EXPECT_EQ(res5120.right - res5120.left, 2560);
    EXPECT_EQ(res5120.bottom - res5120.top, 1440);
}

TEST(DxgiProxyTest, ComputeClampedMirrorWindowRect_PortraitAndTallDisplays) {
    RECT work1080x1920{ 0, 0, 1080, 1920 };
    RECT res1080 = MirrorWindowController::ComputeClampedMirrorWindowRect(work1080x1920, WS_POPUP, 0, false);
    EXPECT_EQ(res1080.left, 0);
    EXPECT_EQ(res1080.right, 1080);
    int expectedH1080 = (1080 * 9) / 16;
    EXPECT_EQ(res1080.bottom - res1080.top, expectedH1080);
    EXPECT_EQ(res1080.top, (1920 - expectedH1080) / 2);
    EXPECT_EQ(res1080.bottom, res1080.top + expectedH1080);

    RECT work1440x2560{ 0, 0, 1440, 2560 };
    RECT res1440 = MirrorWindowController::ComputeClampedMirrorWindowRect(work1440x2560, WS_POPUP, 0, false);
    EXPECT_EQ(res1440.left, 0);
    EXPECT_EQ(res1440.right, 1440);
    int expectedH1440 = (1440 * 9) / 16;
    EXPECT_EQ(res1440.bottom - res1440.top, expectedH1440);
    EXPECT_EQ(res1440.top, (2560 - expectedH1440) / 2);
    EXPECT_EQ(res1440.bottom, res1440.top + expectedH1440);

    RECT frameRect{ 0, 0, 0, 0 };
    AdjustWindowRectEx(&frameRect, WS_OVERLAPPEDWINDOW, FALSE, 0);
    int frameW = frameRect.right - frameRect.left;
    int frameH = frameRect.bottom - frameRect.top;

    RECT workPortraitWindowed{ 0, 0, 1080, 1880 };
    RECT resWindowed = MirrorWindowController::ComputeClampedMirrorWindowRect(workPortraitWindowed, WS_OVERLAPPEDWINDOW, 0, false);
    int outerW = resWindowed.right - resWindowed.left;
    int outerH = resWindowed.bottom - resWindowed.top;

    EXPECT_GE(resWindowed.left, 0);
    EXPECT_GE(resWindowed.top, 0);
    EXPECT_LE(resWindowed.right, 1080);
    EXPECT_LE(resWindowed.bottom, 1880);

    EXPECT_EQ(resWindowed.left, (1080 - outerW) / 2);
    EXPECT_EQ(resWindowed.top, (1880 - outerH) / 2);

    int clientW = outerW - frameW;
    int clientH = outerH - frameH;
    EXPECT_EQ(clientW, 1080 - frameW);
    EXPECT_LE(std::abs(clientH - (clientW * 9) / 16), 1);
}

TEST(DxgiProxyTest, ComputeClampedMirrorWindowRect_MultiMonitorOffsetOrigins) {
    RECT workRight{ 1920, 0, 3840, 1080 };
    RECT resRight = MirrorWindowController::ComputeClampedMirrorWindowRect(workRight, WS_POPUP, 0, false);
    EXPECT_EQ(resRight.left, 1920);
    EXPECT_EQ(resRight.top, 0);
    EXPECT_EQ(resRight.right, 3840);
    EXPECT_EQ(resRight.bottom, 1080);

    RECT workLeft{ -2560, 100, 0, 1540 };
    RECT resLeft = MirrorWindowController::ComputeClampedMirrorWindowRect(workLeft, WS_POPUP, 0, false);
    EXPECT_EQ(resLeft.left, -2560);
    EXPECT_EQ(resLeft.top, 100);
    EXPECT_EQ(resLeft.right, 0);
    EXPECT_EQ(resLeft.bottom, 1540);

    RECT workLeftUltrawide{ -3440, 0, 0, 1440 };
    RECT resLeftUW = MirrorWindowController::ComputeClampedMirrorWindowRect(workLeftUltrawide, WS_POPUP, 0, false);
    EXPECT_EQ(resLeftUW.left, -3000);
    EXPECT_EQ(resLeftUW.right, -440);
    EXPECT_EQ(resLeftUW.top, 0);
    EXPECT_EQ(resLeftUW.bottom, 1440);
    EXPECT_EQ(resLeftUW.right - resLeftUW.left, 2560);
    EXPECT_EQ(resLeftUW.bottom - resLeftUW.top, 1440);
}

TEST(DxgiProxyTest, ComputeClampedMirrorWindowRect_DegenerateAndHwndOverload) {
    RECT zeroWork{ 100, 100, 100, 100 };
    RECT resZero = MirrorWindowController::ComputeClampedMirrorWindowRect(zeroWork, WS_POPUP, 0, false);
    EXPECT_EQ(resZero.left, 100);
    EXPECT_EQ(resZero.right, 100);

    RECT invertedWork{ 200, 200, 100, 100 };
    RECT resInverted = MirrorWindowController::ComputeClampedMirrorWindowRect(invertedWork, WS_POPUP, 0, false);
    EXPECT_EQ(resInverted.left, 200);
    EXPECT_EQ(resInverted.right, 100);

    RECT tinyWork{ 0, 0, 10, 10 };
    RECT resTiny = MirrorWindowController::ComputeClampedMirrorWindowRect(tinyWork, WS_OVERLAPPEDWINDOW, 0, false);
    EXPECT_EQ(resTiny.left, 0);
    EXPECT_EQ(resTiny.top, 0);
    EXPECT_EQ(resTiny.right, 10);
    EXPECT_EQ(resTiny.bottom, 10);

    RECT nullRes = MirrorWindowController::ComputeClampedMirrorWindowRect(static_cast<HWND>(nullptr));
    EXPECT_EQ(nullRes.left, 0);
    EXPECT_EQ(nullRes.top, 0);
    EXPECT_EQ(nullRes.right, 0);
    EXPECT_EQ(nullRes.bottom, 0);

    HWND invalidHwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(0xDEADBEEF));
    RECT invalidRes = MirrorWindowController::ComputeClampedMirrorWindowRect(invalidHwnd);
    EXPECT_EQ(invalidRes.left, 0);
    EXPECT_EQ(invalidRes.top, 0);
    EXPECT_EQ(invalidRes.right, 0);
    EXPECT_EQ(invalidRes.bottom, 0);

    HWND testWnd = CreateWindowA("STATIC", "ClampedMirrorTest", WS_OVERLAPPEDWINDOW, 50, 50, 4000, 3000, nullptr, nullptr, nullptr, nullptr);
    ASSERT_TRUE(testWnd != nullptr);

    HMONITOR hMon = MonitorFromWindow(testWnd, MONITOR_DEFAULTTONEAREST);
    ASSERT_TRUE(hMon != nullptr);
    MONITORINFO mi{ sizeof(MONITORINFO) };
    ASSERT_TRUE(GetMonitorInfo(hMon, &mi));

    RECT hwndRes = MirrorWindowController::ComputeClampedMirrorWindowRect(testWnd);
    int outerW = hwndRes.right - hwndRes.left;
    int outerH = hwndRes.bottom - hwndRes.top;
    int workW = mi.rcWork.right - mi.rcWork.left;
    int workH = mi.rcWork.bottom - mi.rcWork.top;

    EXPECT_LE(outerW, workW);
    EXPECT_LE(outerH, workH);
    EXPECT_GE(hwndRes.left, mi.rcWork.left);
    EXPECT_GE(hwndRes.top, mi.rcWork.top);
    EXPECT_LE(hwndRes.right, mi.rcWork.right);
    EXPECT_LE(hwndRes.bottom, mi.rcWork.bottom);

    DestroyWindow(testWnd);
}

TEST(DxgiProxyTest, WindowSubclassAttachesInActiveVrModeAndRemainsInertInPassThrough) {
    HWND testWnd = CreateWindowA("STATIC", "SubclassTestWnd", WS_OVERLAPPEDWINDOW, 50, 50, 4000, 3000, nullptr, nullptr, nullptr, nullptr);
    ASSERT_TRUE(testWnd != nullptr);

    {
        auto mockFailingDispatch = std::make_shared<MockFailingOpenXrDispatch>();
        auto ptOpenXrManager = std::make_shared<OpenXrManager>(mockFailingDispatch);
        ASSERT_TRUE(ptOpenXrManager->Initialize());
        EXPECT_TRUE(ptOpenXrManager->IsPassThrough());
        EXPECT_FALSE(ptOpenXrManager->IsActive());

        DxgiProxy ptProxy(nullptr, ptOpenXrManager, nullptr, nullptr, std::make_shared<MirrorWindowController>(), nullptr);
        ptProxy.GetWindowController().SetGameHwnd(testWnd);

        EXPECT_FALSE(ptProxy.GetWindowController().IsWindowSubclassed());
        EXPECT_FALSE(ptProxy.GetWindowController().AttachWindowSubclass(testWnd));
    }

    {
        auto mockActiveDispatch = std::make_shared<MockActiveOpenXrDispatch>();
        auto activeOpenXrManager = std::make_shared<OpenXrManager>(mockActiveDispatch);
        ASSERT_TRUE(activeOpenXrManager->Initialize());
        ASSERT_TRUE(activeOpenXrManager->CreateSession());
        EXPECT_TRUE(activeOpenXrManager->IsActive());

        DxgiProxy activeProxy(nullptr, activeOpenXrManager, nullptr, nullptr, std::make_shared<MirrorWindowController>(), nullptr);
        activeProxy.GetWindowController().SetGameHwnd(testWnd);

        EXPECT_TRUE(activeProxy.GetWindowController().IsWindowSubclassed());
        EXPECT_EQ(activeProxy.GetWindowController().GetGameHwnd(), testWnd);

        activeProxy.DetachAll();
        EXPECT_FALSE(activeProxy.GetWindowController().IsWindowSubclassed());
    }

    DestroyWindow(testWnd);
}

TEST(DxgiProxyTest, SubclassInterceptsWindowPosChangingAndClampsDimensions) {
    HWND testWnd = CreateWindowA("STATIC", "PosChangingTestWnd", WS_OVERLAPPEDWINDOW, 50, 50, 4000, 3000, nullptr, nullptr, nullptr, nullptr);
    ASSERT_TRUE(testWnd != nullptr);

    auto mockActiveDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto activeOpenXrManager = std::make_shared<OpenXrManager>(mockActiveDispatch);
    ASSERT_TRUE(activeOpenXrManager->Initialize());
    ASSERT_TRUE(activeOpenXrManager->CreateSession());

    DxgiProxy activeProxy(nullptr, activeOpenXrManager, nullptr, nullptr, std::make_shared<MirrorWindowController>(), nullptr);
    activeProxy.GetWindowController().SetGameHwnd(testWnd);
    ASSERT_TRUE(activeProxy.GetWindowController().IsWindowSubclassed());

    RECT expectedClamped = MirrorWindowController::ComputeClampedMirrorWindowRect(testWnd);
    int maxW = expectedClamped.right - expectedClamped.left;
    int maxH = expectedClamped.bottom - expectedClamped.top;
    ASSERT_GT(maxW, 0);
    ASSERT_GT(maxH, 0);

    WINDOWPOS wpOversized{};
    wpOversized.hwnd = testWnd;
    wpOversized.x = 250;
    wpOversized.y = 350;
    wpOversized.cx = 5000;
    wpOversized.cy = 4000;
    wpOversized.flags = 0;
    SendMessage(testWnd, WM_WINDOWPOSCHANGING, 0, reinterpret_cast<LPARAM>(&wpOversized));

    EXPECT_EQ(wpOversized.cx, maxW);
    EXPECT_EQ(wpOversized.cy, maxH);
    EXPECT_EQ(wpOversized.x, 250);
    EXPECT_EQ(wpOversized.y, 350);

    WINDOWPOS wpSmall{};
    wpSmall.hwnd = testWnd;
    wpSmall.cx = maxW / 2;
    wpSmall.cy = maxH / 2;
    wpSmall.flags = 0;
    SendMessage(testWnd, WM_WINDOWPOSCHANGING, 0, reinterpret_cast<LPARAM>(&wpSmall));

    EXPECT_EQ(wpSmall.cx, maxW / 2);
    EXPECT_EQ(wpSmall.cy, maxH / 2);

    WINDOWPOS wpNoSize{};
    wpNoSize.hwnd = testWnd;
    wpNoSize.cx = 9999;
    wpNoSize.cy = 9999;
    wpNoSize.flags = SWP_NOSIZE;
    SendMessage(testWnd, WM_WINDOWPOSCHANGING, 0, reinterpret_cast<LPARAM>(&wpNoSize));

    EXPECT_EQ(wpNoSize.cx, 9999);
    EXPECT_EQ(wpNoSize.cy, 9999);

    DestroyWindow(testWnd);
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE MockFactory2QI(IUnknown* self, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    if (riid == __uuidof(IDXGIFactory) || riid == __uuidof(IDXGIFactory2) || riid == __uuidof(IUnknown)) {
        *ppv = self;
        return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
}

static int s_mockCreateSwapChainForHwndCalls = 0;
__declspec(noinline) HRESULT STDMETHODCALLTYPE MockCreateSwapChainForHwnd(
    IDXGIFactory2*, IUnknown*, HWND, const DXGI_SWAP_CHAIN_DESC1*, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*,
    IDXGIOutput*, IDXGISwapChain1**) {
    volatile int a = 5;
    volatile int b = 6;
    volatile int c = a + b;
    s_mockCreateSwapChainForHwndCalls += c;
    return S_OK;
}

struct MockFactory2 {
    std::vector<void*> vtable;
    MockComObject object;
    MockFactory2() : vtable(30, nullptr), object{ vtable.data() } {
        vtable[0] = reinterpret_cast<void*>(&MockFactory2QI);
        vtable[1] = reinterpret_cast<void*>(&MockAddRef);
        vtable[2] = reinterpret_cast<void*>(&MockRelease);
        vtable[kCreateSwapChainVTableSlot] = reinterpret_cast<void*>(&MockCreateSwapChain);
        vtable[kCreateSwapChainForHwndVTableSlot] = reinterpret_cast<void*>(&MockCreateSwapChainForHwnd);
    }
    IDXGIFactory* Get() { return reinterpret_cast<IDXGIFactory*>(&object); }
};

TEST(DxgiProxyTest, InterceptCreateSwapChainForHwndAppliesInitialPrePresentationClamp) {
    HWND testWnd = CreateWindowA("STATIC", "InitialClampTestWnd", WS_OVERLAPPEDWINDOW, 50, 50, 4000, 3000, nullptr, nullptr, nullptr, nullptr);
    ASSERT_TRUE(testWnd != nullptr);

    {
        auto mockActiveDispatch = std::make_shared<MockActiveOpenXrDispatch>();
        auto activeOpenXrManager = std::make_shared<OpenXrManager>(mockActiveDispatch);
        ASSERT_TRUE(activeOpenXrManager->Initialize());
        ASSERT_TRUE(activeOpenXrManager->CreateSession());

        auto activeProxyRuntime = MakeRuntime(activeOpenXrManager);
        DxgiProxy& activeProxy = activeProxyRuntime->GetDxgiProxy();
        MockFactory2 factory;
        ASSERT_TRUE(activeProxy.AttachFactory(factory.Get()));

        RECT expectedClamped = MirrorWindowController::ComputeClampedMirrorWindowRect(testWnd);
        int expectedW = expectedClamped.right - expectedClamped.left;
        int expectedH = expectedClamped.bottom - expectedClamped.top;

        DxgiProxy::Intercept_CreateSwapChainForHwnd(nullptr, nullptr, testWnd, nullptr, nullptr, nullptr, nullptr);

        EXPECT_TRUE(activeProxy.GetWindowController().IsWindowSubclassed());
        EXPECT_EQ(activeProxy.GetWindowController().GetGameHwnd(), testWnd);

        RECT currentRect{};
        GetWindowRect(testWnd, &currentRect);
        EXPECT_EQ(currentRect.right - currentRect.left, expectedW);
        EXPECT_EQ(currentRect.bottom - currentRect.top, expectedH);
        EXPECT_EQ(currentRect.left, expectedClamped.left);
        EXPECT_EQ(currentRect.top, expectedClamped.top);
    }
    DestroyWindow(testWnd);

    HWND ptWnd = CreateWindowA("STATIC", "PassThroughClampTestWnd", WS_OVERLAPPEDWINDOW, 50, 50, 800, 600, nullptr, nullptr, nullptr, nullptr);
    ASSERT_TRUE(ptWnd != nullptr);
    {
        RECT origRect{};
        GetWindowRect(ptWnd, &origRect);

        auto mockFailingDispatch = std::make_shared<MockFailingOpenXrDispatch>();
        auto ptOpenXrManager = std::make_shared<OpenXrManager>(mockFailingDispatch);
        ASSERT_TRUE(ptOpenXrManager->Initialize());
        EXPECT_TRUE(ptOpenXrManager->IsPassThrough());

        auto ptProxyRuntime = MakeRuntime(ptOpenXrManager);
        DxgiProxy& ptProxy = ptProxyRuntime->GetDxgiProxy();

        DxgiProxy::Intercept_CreateSwapChainForHwnd(nullptr, nullptr, ptWnd, nullptr, nullptr, nullptr, nullptr);

        EXPECT_FALSE(ptProxy.GetWindowController().IsWindowSubclassed());

        RECT ptRect{};
        GetWindowRect(ptWnd, &ptRect);
        EXPECT_EQ(ptRect.right - ptRect.left, origRect.right - origRect.left);
        EXPECT_EQ(ptRect.bottom - ptRect.top, origRect.bottom - origRect.top);
        EXPECT_EQ(ptRect.left, origRect.left);
        EXPECT_EQ(ptRect.top, origRect.top);
    }
    DestroyWindow(ptWnd);
}

TEST(DxgiProxyTest, SubclassLifecycleTeardownOnNcDestroyAndDetachAll) {
    HWND testWnd1 = CreateWindowA("STATIC", "NcDestroyTestWnd", WS_OVERLAPPEDWINDOW, 50, 50, 1000, 800, nullptr, nullptr, nullptr, nullptr);
    ASSERT_TRUE(testWnd1 != nullptr);
    {
        auto mockActiveDispatch = std::make_shared<MockActiveOpenXrDispatch>();
        auto activeOpenXrManager = std::make_shared<OpenXrManager>(mockActiveDispatch);
        ASSERT_TRUE(activeOpenXrManager->Initialize());
        ASSERT_TRUE(activeOpenXrManager->CreateSession());

        DxgiProxy activeProxy(nullptr, activeOpenXrManager, nullptr, nullptr, std::make_shared<MirrorWindowController>(), nullptr);
        activeProxy.GetWindowController().SetGameHwnd(testWnd1);
        EXPECT_TRUE(activeProxy.GetWindowController().IsWindowSubclassed());

        DestroyWindow(testWnd1);
        EXPECT_FALSE(activeProxy.GetWindowController().IsWindowSubclassed());
        EXPECT_EQ(activeProxy.GetWindowController().GetGameHwnd(), nullptr);
    }

    HWND testWnd2 = CreateWindowA("STATIC", "DetachAllTestWnd", WS_OVERLAPPEDWINDOW, 50, 50, 1000, 800, nullptr, nullptr, nullptr, nullptr);
    ASSERT_TRUE(testWnd2 != nullptr);
    {
        auto mockActiveDispatch = std::make_shared<MockActiveOpenXrDispatch>();
        auto activeOpenXrManager = std::make_shared<OpenXrManager>(mockActiveDispatch);
        ASSERT_TRUE(activeOpenXrManager->Initialize());
        ASSERT_TRUE(activeOpenXrManager->CreateSession());

        DxgiProxy activeProxy(nullptr, activeOpenXrManager, nullptr, nullptr, std::make_shared<MirrorWindowController>(), nullptr);
        activeProxy.GetWindowController().SetGameHwnd(testWnd2);
        EXPECT_TRUE(activeProxy.GetWindowController().IsWindowSubclassed());

        activeProxy.DetachAll();
        EXPECT_FALSE(activeProxy.GetWindowController().IsWindowSubclassed());

        DestroyWindow(testWnd2);
    }
}

TEST(DxgiProxyTest, InterceptCreateSwapChainForHwndLeavesSwapChainUntouchedWhenFormatUnsupported) {
    auto mockActiveDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockActiveDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    auto proxyRuntime = MakeRuntime(openXrManager);
    DxgiProxy& proxy = proxyRuntime->GetDxgiProxy();

    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = 3840;
    desc.Height = 2160;
    desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.Scaling = DXGI_SCALING_NONE;
    DXGI_SWAP_CHAIN_FULLSCREEN_DESC fullscreenDesc{};
    fullscreenDesc.Windowed = FALSE;

    DxgiProxy::Intercept_CreateSwapChainForHwnd(nullptr, nullptr, nullptr, &desc, &fullscreenDesc, nullptr, nullptr);

    EXPECT_TRUE(openXrManager->IsPassThrough());
    EXPECT_FALSE(openXrManager->HasSession());
    EXPECT_EQ(desc.Scaling, DXGI_SCALING_NONE);
    EXPECT_TRUE(fullscreenDesc.Windowed == FALSE);
    EXPECT_EQ(proxy.GetWindowController().GetTargetRenderWidth(), 0u);
}

TEST(DxgiProxyTest, InterceptCreateSwapChainLeavesSwapChainUntouchedWhenFormatUnsupported) {
    auto mockActiveDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockActiveDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    auto proxyRuntime = MakeRuntime(openXrManager);

    DXGI_SWAP_CHAIN_DESC desc{};
    desc.BufferDesc.Width = 3840;
    desc.BufferDesc.Height = 2160;
    desc.BufferDesc.Format = DXGI_FORMAT_R10G10B10A2_UNORM;
    desc.Windowed = FALSE;

    DxgiProxy::Intercept_CreateSwapChain(nullptr, nullptr, &desc, nullptr);

    EXPECT_TRUE(openXrManager->IsPassThrough());
    EXPECT_FALSE(openXrManager->HasSession());
    EXPECT_TRUE(desc.Windowed == FALSE);
}

namespace {

struct SystemCreationRequest {
    int calls = 0;
    DXGI_SWAP_CHAIN_DESC desc{};
    DXGI_SWAP_CHAIN_DESC1 desc1{};
    DXGI_SWAP_CHAIN_FULLSCREEN_DESC fullscreenDesc{};
    bool hadFullscreenDesc = false;
};
SystemCreationRequest g_systemCreationRequest;

__declspec(noinline) HRESULT STDMETHODCALLTYPE DescRecordingCreateSwapChainForHwnd(
    IDXGIFactory2*, IUnknown*, HWND, const DXGI_SWAP_CHAIN_DESC1* desc, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fullscreenDesc,
    IDXGIOutput*, IDXGISwapChain1** ppSwapChain) {
    ++g_systemCreationRequest.calls;
    if (desc) g_systemCreationRequest.desc1 = *desc;
    g_systemCreationRequest.hadFullscreenDesc = fullscreenDesc != nullptr;
    if (fullscreenDesc) g_systemCreationRequest.fullscreenDesc = *fullscreenDesc;
    if (ppSwapChain) *ppSwapChain = nullptr;
    return S_OK;
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE DescRecordingCreateSwapChain(
    IDXGIFactory*, IUnknown*, DXGI_SWAP_CHAIN_DESC* desc, IDXGISwapChain** ppSwapChain) {
    ++g_systemCreationRequest.calls;
    if (desc) g_systemCreationRequest.desc = *desc;
    if (ppSwapChain) *ppSwapChain = nullptr;
    return S_OK;
}

}

TEST(DxgiProxyTest, InterceptCreateSwapChainForHwndEnforcesStretchScalingInActiveVrMode) {
    {
        g_systemCreationRequest = {};
        auto mockActiveDispatch = std::make_shared<MockActiveOpenXrDispatch>();
        auto activeOpenXrManager = std::make_shared<OpenXrManager>(mockActiveDispatch);
        ASSERT_TRUE(activeOpenXrManager->Initialize());
        ASSERT_TRUE(activeOpenXrManager->CreateSession());
        EXPECT_TRUE(activeOpenXrManager->IsActive());

        auto activeProxyRuntime = MakeRuntime(activeOpenXrManager);
        MockFactory2 factory;
        factory.vtable[kCreateSwapChainForHwndVTableSlot] = reinterpret_cast<void*>(&DescRecordingCreateSwapChainForHwnd);
        ASSERT_TRUE(activeProxyRuntime->GetDxgiProxy().AttachFactory(factory.Get()));

        const DXGI_SWAP_CHAIN_DESC1 desc = [] {
            DXGI_SWAP_CHAIN_DESC1 d{};
            d.Width = 3840;
            d.Height = 2160;
            d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            d.Scaling = DXGI_SCALING_NONE;
            return d;
        }();
        const DXGI_SWAP_CHAIN_FULLSCREEN_DESC fullscreenDesc = [] {
            DXGI_SWAP_CHAIN_FULLSCREEN_DESC fs{};
            fs.Windowed = FALSE;
            return fs;
        }();

        IDXGISwapChain1* outSwapChain = nullptr;
        EXPECT_EQ(DxgiProxy::Intercept_CreateSwapChainForHwnd(
            reinterpret_cast<IDXGIFactory2*>(factory.Get()), nullptr, nullptr, &desc, &fullscreenDesc, nullptr, &outSwapChain), S_OK);

        ASSERT_EQ(g_systemCreationRequest.calls, 1);
        EXPECT_EQ(g_systemCreationRequest.desc1.Scaling, DXGI_SCALING_STRETCH);
        ASSERT_TRUE(g_systemCreationRequest.hadFullscreenDesc);
        EXPECT_TRUE(g_systemCreationRequest.fullscreenDesc.Windowed == TRUE);
        EXPECT_EQ(desc.Scaling, DXGI_SCALING_NONE);
        EXPECT_TRUE(fullscreenDesc.Windowed == FALSE);
    }

    {
        g_systemCreationRequest = {};
        auto mockFailingDispatch = std::make_shared<MockFailingOpenXrDispatch>();
        auto ptOpenXrManager = std::make_shared<OpenXrManager>(mockFailingDispatch);
        ASSERT_TRUE(ptOpenXrManager->Initialize());
        EXPECT_TRUE(ptOpenXrManager->IsPassThrough());
        EXPECT_FALSE(ptOpenXrManager->IsActive());

        auto ptProxyRuntime = MakeRuntime(ptOpenXrManager);

        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = 1920;
        desc.Height = 1080;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.Scaling = DXGI_SCALING_NONE;

        DxgiProxy::Intercept_CreateSwapChainForHwnd(nullptr, nullptr, nullptr, &desc, nullptr, nullptr, nullptr);

        EXPECT_EQ(desc.Scaling, DXGI_SCALING_NONE);
    }

    {
        auto mockActiveDispatch = std::make_shared<MockActiveOpenXrDispatch>();
        auto activeOpenXrManager = std::make_shared<OpenXrManager>(mockActiveDispatch);
        ASSERT_TRUE(activeOpenXrManager->Initialize());
        ASSERT_TRUE(activeOpenXrManager->CreateSession());

        auto activeProxyRuntime = MakeRuntime(activeOpenXrManager);
        EXPECT_NO_THROW(DxgiProxy::Intercept_CreateSwapChainForHwnd(nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr));
    }
}

TEST(DxgiProxyTest, InterceptCreateSwapChainForHwndReportsFailureWhenNoOriginalIsAvailable) {
    auto mockDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    auto proxyRuntime = MakeRuntime(openXrManager);

    IDXGISwapChain1* swapChain = nullptr;
    EXPECT_EQ(DxgiProxy::Intercept_CreateSwapChainForHwnd(nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &swapChain), E_FAIL);
    EXPECT_EQ(swapChain, nullptr);
}

namespace {
class LogCapture {
public:
    explicit LogCapture(const char* fileName) : m_path(std::filesystem::temp_directory_path() / fileName) {
        Logger::Instance().SetLogFile(m_path);
    }
    ~LogCapture() {
        Logger::Instance().SetLogFile(Logger::DefaultLogPath());
        std::filesystem::remove(m_path);
    }
    std::string Text() const {
        Logger::Instance().Flush();
        std::ifstream file(m_path);
        return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }
private:
    std::filesystem::path m_path;
};
}

TEST(DxgiProxyTest, InterceptCreateSwapChainLogsRequestedAndPassedOnDescriptor) {
    auto mockActiveDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockActiveDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    auto proxyRuntime = MakeRuntime(openXrManager);
    LogCapture capture("fs25vr_swapchain_desc_test.log");

    DXGI_SWAP_CHAIN_DESC desc{};
    desc.BufferDesc.Width = 3840;
    desc.BufferDesc.Height = 2160;
    desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferCount = 3;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING | DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    desc.Windowed = FALSE;

    DxgiProxy::Intercept_CreateSwapChain(nullptr, nullptr, &desc, nullptr);

    const std::string log = capture.Text();
    EXPECT_NE(log.find("DxgiProxy: CreateSwapChain requested: 3840x2160 format=28 buffers=3 "
                       "swapEffect=FLIP_DISCARD(4) flags=0x840 (ALLOW_TEARING|FRAME_LATENCY_WAITABLE_OBJECT) "
                       "samples=1 modeScaling=0 windowed=0"), std::string::npos) << log;
    EXPECT_NE(log.find("DxgiProxy: CreateSwapChain passed on: 3840x2160 format=28 buffers=3 "
                       "swapEffect=FLIP_DISCARD(4) flags=0x840 (ALLOW_TEARING|FRAME_LATENCY_WAITABLE_OBJECT) "
                       "samples=1 modeScaling=0 windowed=1"), std::string::npos) << log;
}

TEST(DxgiProxyTest, InterceptCreateSwapChainForHwndLogsRequestedAndPassedOnDescriptor) {
    auto mockActiveDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto openXrManager = std::make_shared<OpenXrManager>(mockActiveDispatch);
    ASSERT_TRUE(openXrManager->Initialize());
    ASSERT_TRUE(openXrManager->CreateSession());
    auto proxyRuntime = MakeRuntime(openXrManager);
    LogCapture capture("fs25vr_swapchain_desc_test.log");

    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = 2560;
    desc.Height = 1440;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferCount = 2;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    desc.Scaling = DXGI_SCALING_NONE;
    desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    desc.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    DXGI_SWAP_CHAIN_FULLSCREEN_DESC fullscreenDesc{};
    fullscreenDesc.Windowed = FALSE;

    DxgiProxy::Intercept_CreateSwapChainForHwnd(nullptr, nullptr, nullptr, &desc, &fullscreenDesc, nullptr, nullptr);

    const std::string log = capture.Text();
    EXPECT_NE(log.find("DxgiProxy: CreateSwapChainForHwnd requested: 2560x1440 format=28 buffers=2 "
                       "swapEffect=FLIP_SEQUENTIAL(3) flags=0x800 (ALLOW_TEARING) samples=1 "
                       "scaling=NONE(1) alphaMode=3 windowed=0"), std::string::npos) << log;
    EXPECT_NE(log.find("DxgiProxy: CreateSwapChainForHwnd passed on: 2560x1440 format=28 buffers=2 "
                       "swapEffect=FLIP_SEQUENTIAL(3) flags=0x800 (ALLOW_TEARING) samples=1 "
                       "scaling=STRETCH(0) alphaMode=3 windowed=1"), std::string::npos) << log;
}

TEST(DxgiProxyTest, ClampedWindowRestoresFullNormalizedMouseRangeAcrossEdges) {
    HWND testWnd = CreateWindowA("STATIC", "ClampedMouseTestWnd", WS_OVERLAPPEDWINDOW, 50, 50, 3840, 2160, nullptr, nullptr, nullptr, nullptr);
    ASSERT_TRUE(testWnd != nullptr);

    auto mockActiveDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto activeOpenXrManager = std::make_shared<OpenXrManager>(mockActiveDispatch);
    ASSERT_TRUE(activeOpenXrManager->Initialize());
    ASSERT_TRUE(activeOpenXrManager->CreateSession());

    auto activeProxyRuntime = MakeRuntime(activeOpenXrManager);
    DxgiProxy& activeProxy = activeProxyRuntime->GetDxgiProxy();

    EXPECT_TRUE(activeProxy.GetWindowController().ApplyInitialWindowClamp(testWnd));
    activeProxy.GetWindowController().SetGameHwnd(testWnd);
    EXPECT_TRUE(activeProxy.GetWindowController().IsWindowSubclassed());

    RECT clientRect{};
    ASSERT_TRUE(GetClientRect(testWnd, &clientRect));
    int clientWidth = clientRect.right - clientRect.left;
    int clientHeight = clientRect.bottom - clientRect.top;
    ASSERT_GT(clientWidth, 0);
    ASSERT_GT(clientHeight, 0);

    POINT topLeft{ 0, 0 };
    POINT topRight{ clientWidth, 0 };
    POINT bottomLeft{ 0, clientHeight };
    POINT bottomRight{ clientWidth, clientHeight };
    POINT centerPoint{ clientWidth / 2, clientHeight / 2 };

    ASSERT_TRUE(ClientToScreen(testWnd, &topLeft));
    ASSERT_TRUE(ClientToScreen(testWnd, &topRight));
    ASSERT_TRUE(ClientToScreen(testWnd, &bottomLeft));
    ASSERT_TRUE(ClientToScreen(testWnd, &bottomRight));
    ASSERT_TRUE(ClientToScreen(testWnd, &centerPoint));

    HMONITOR hMonitor = MonitorFromWindow(testWnd, MONITOR_DEFAULTTONEAREST);
    ASSERT_TRUE(hMonitor != nullptr);
    MONITORINFO monitorInfo{ sizeof(MONITORINFO) };
    ASSERT_TRUE(GetMonitorInfo(hMonitor, &monitorInfo));
    EXPECT_GE(topLeft.x, monitorInfo.rcWork.left);
    EXPECT_GE(topLeft.y, monitorInfo.rcWork.top);
    EXPECT_LE(bottomRight.x, monitorInfo.rcWork.right);
    EXPECT_LE(bottomRight.y, monitorInfo.rcWork.bottom);

    float normX = 0.0f, normY = 0.0f;

    EXPECT_TRUE(MirrorWindowController::ScreenToNormalizedClient(testWnd, topLeft, normX, normY));
    EXPECT_FLOAT_EQ(normX, 0.0f);
    EXPECT_FLOAT_EQ(normY, 0.0f);

    EXPECT_TRUE(MirrorWindowController::ScreenToNormalizedClient(testWnd, topRight, normX, normY));
    EXPECT_FLOAT_EQ(normX, 1.0f);
    EXPECT_FLOAT_EQ(normY, 0.0f);

    EXPECT_TRUE(MirrorWindowController::ScreenToNormalizedClient(testWnd, bottomLeft, normX, normY));
    EXPECT_FLOAT_EQ(normX, 0.0f);
    EXPECT_FLOAT_EQ(normY, 1.0f);

    EXPECT_TRUE(MirrorWindowController::ScreenToNormalizedClient(testWnd, bottomRight, normX, normY));
    EXPECT_FLOAT_EQ(normX, 1.0f);
    EXPECT_FLOAT_EQ(normY, 1.0f);

    EXPECT_TRUE(MirrorWindowController::ScreenToNormalizedClient(testWnd, centerPoint, normX, normY));
    EXPECT_NEAR(normX, 0.5f, 0.005f);
    EXPECT_NEAR(normY, 0.5f, 0.005f);

    int unclampedW = 3840;
    int unclampedH = 2160;
    float unclampedMaxNormX = 2560.0f / static_cast<float>(unclampedW);
    float unclampedMaxNormY = 1440.0f / static_cast<float>(unclampedH);
    EXPECT_NEAR(unclampedMaxNormX, 0.6667f, 0.001f);
    EXPECT_NEAR(unclampedMaxNormY, 0.6667f, 0.001f);

    DestroyWindow(testWnd);
}

TEST(DxgiProxyTest, NormalizedMouseCoordinatesReachAbsoluteMenuQuadBoundariesInVr) {
    XrPosef menuQuadPose{};
    menuQuadPose.position = { 0.0f, 0.0f, -1.2f };
    menuQuadPose.orientation = { 0.0f, 0.0f, 0.0f, 1.0f };

    XrExtent2Df menuQuadSize{ 1.6f, 0.9f };
    float cursorSize = 0.04f;

    float minNormX = 0.0f, maxNormX = 1.0f;
    float minNormY = 0.0f, maxNormY = 1.0f;

    XrPosef poseTopLeft = OpenXrManager::ComputeCursorQuadPose(menuQuadPose, menuQuadSize, minNormX, minNormY, cursorSize, cursorSize);
    float tipTopLeftX = poseTopLeft.position.x - 0.5f * cursorSize;
    float tipTopLeftY = poseTopLeft.position.y + 0.5f * cursorSize;
    EXPECT_NEAR(tipTopLeftX, -menuQuadSize.width / 2.0f, 1e-4f);
    EXPECT_NEAR(tipTopLeftY, menuQuadSize.height / 2.0f, 1e-4f);

    XrPosef poseTopRight = OpenXrManager::ComputeCursorQuadPose(menuQuadPose, menuQuadSize, maxNormX, minNormY, cursorSize, cursorSize);
    float tipTopRightX = poseTopRight.position.x - 0.5f * cursorSize;
    float tipTopRightY = poseTopRight.position.y + 0.5f * cursorSize;
    EXPECT_NEAR(tipTopRightX, menuQuadSize.width / 2.0f, 1e-4f);
    EXPECT_NEAR(tipTopRightY, menuQuadSize.height / 2.0f, 1e-4f);

    XrPosef poseBottomLeft = OpenXrManager::ComputeCursorQuadPose(menuQuadPose, menuQuadSize, minNormX, maxNormY, cursorSize, cursorSize);
    float tipBottomLeftX = poseBottomLeft.position.x - 0.5f * cursorSize;
    float tipBottomLeftY = poseBottomLeft.position.y + 0.5f * cursorSize;
    EXPECT_NEAR(tipBottomLeftX, -menuQuadSize.width / 2.0f, 1e-4f);
    EXPECT_NEAR(tipBottomLeftY, -menuQuadSize.height / 2.0f, 1e-4f);

    XrPosef poseBottomRight = OpenXrManager::ComputeCursorQuadPose(menuQuadPose, menuQuadSize, maxNormX, maxNormY, cursorSize, cursorSize);
    float tipBottomRightX = poseBottomRight.position.x - 0.5f * cursorSize;
    float tipBottomRightY = poseBottomRight.position.y + 0.5f * cursorSize;
    EXPECT_NEAR(tipBottomRightX, menuQuadSize.width / 2.0f, 1e-4f);
    EXPECT_NEAR(tipBottomRightY, -menuQuadSize.height / 2.0f, 1e-4f);

    EXPECT_NEAR(tipTopRightX - tipTopLeftX, menuQuadSize.width, 1e-4f);
    EXPECT_NEAR(tipTopLeftY - tipBottomLeftY, menuQuadSize.height, 1e-4f);

    float clippedNormX = 2560.0f / 3840.0f; // ~0.6667
    float clippedNormY = 1440.0f / 2160.0f; // ~0.6667
    XrPosef poseClipped = OpenXrManager::ComputeCursorQuadPose(menuQuadPose, menuQuadSize, clippedNormX, clippedNormY, cursorSize, cursorSize);
    float tipClippedX = poseClipped.position.x - 0.5f * cursorSize;
    float tipClippedY = poseClipped.position.y + 0.5f * cursorSize;

    EXPECT_LT(tipClippedX, menuQuadSize.width / 4.0f);
    EXPECT_GT(tipClippedY, -menuQuadSize.height / 4.0f);
}

TEST(DxgiProxyTest, OnPresentEnforcesClampedMirrorWindowDimensionsWhenOversized) {
    HWND testWnd = CreateWindowA("STATIC", "OnPresentClampWnd", WS_OVERLAPPEDWINDOW, 50, 50, 5000, 4000, nullptr, nullptr, nullptr, nullptr);
    ASSERT_TRUE(testWnd != nullptr);

    auto mockActiveDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto activeOpenXrManager = std::make_shared<OpenXrManager>(mockActiveDispatch);
    ASSERT_TRUE(activeOpenXrManager->Initialize());
    ASSERT_TRUE(activeOpenXrManager->CreateSession());

    DxgiProxy activeProxy(nullptr, activeOpenXrManager, nullptr, nullptr, std::make_shared<MirrorWindowController>(), nullptr);
    activeProxy.GetWindowController().SetGameHwnd(testWnd);

    SetWindowPos(testWnd, nullptr, 80, 90, 5000, 4000, SWP_NOZORDER | SWP_NOACTIVATE);

    RECT expectedClamped = MirrorWindowController::ComputeClampedMirrorWindowRect(testWnd);
    int maxW = expectedClamped.right - expectedClamped.left;
    int maxH = expectedClamped.bottom - expectedClamped.top;

    activeProxy.OnPresent(nullptr, 0, 0);

    RECT curRect{};
    GetWindowRect(testWnd, &curRect);
    EXPECT_EQ(curRect.right - curRect.left, maxW);
    EXPECT_EQ(curRect.bottom - curRect.top, maxH);
    EXPECT_EQ(curRect.left, 80);
    EXPECT_EQ(curRect.top, 90);

    SetWindowPos(testWnd, nullptr, 200, 250, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    activeProxy.OnPresent(nullptr, 0, 0);

    GetWindowRect(testWnd, &curRect);
    EXPECT_EQ(curRect.left, 200);
    EXPECT_EQ(curRect.top, 250);
    EXPECT_EQ(curRect.right - curRect.left, maxW);
    EXPECT_EQ(curRect.bottom - curRect.top, maxH);

    activeProxy.DetachAll();
    DestroyWindow(testWnd);
}

TEST(DxgiProxyTest, SubclassHandlesGetMinMaxInfoAndCapsDimensions) {
    HWND testWnd = CreateWindowA("STATIC", "MinMaxInfoWnd", WS_OVERLAPPEDWINDOW, 50, 50, 1000, 800, nullptr, nullptr, nullptr, nullptr);
    ASSERT_TRUE(testWnd != nullptr);

    auto mockActiveDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto activeOpenXrManager = std::make_shared<OpenXrManager>(mockActiveDispatch);
    ASSERT_TRUE(activeOpenXrManager->Initialize());
    ASSERT_TRUE(activeOpenXrManager->CreateSession());

    DxgiProxy activeProxy(nullptr, activeOpenXrManager, nullptr, nullptr, std::make_shared<MirrorWindowController>(), nullptr);
    activeProxy.GetWindowController().AttachWindowSubclass(testWnd);

    RECT expectedClamped = MirrorWindowController::ComputeClampedMirrorWindowRect(testWnd);
    int maxW = expectedClamped.right - expectedClamped.left;
    int maxH = expectedClamped.bottom - expectedClamped.top;

    MINMAXINFO mmi{};
    mmi.ptMinTrackSize = { 4000, 3000 };
    mmi.ptMaxTrackSize = { 10000, 10000 };
    mmi.ptMaxSize = { 10000, 10000 };

    SendMessageA(testWnd, WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&mmi));

    EXPECT_EQ(mmi.ptMinTrackSize.x, maxW);
    EXPECT_EQ(mmi.ptMinTrackSize.y, maxH);
    EXPECT_EQ(mmi.ptMaxTrackSize.x, maxW);
    EXPECT_EQ(mmi.ptMaxTrackSize.y, maxH);
    EXPECT_EQ(mmi.ptMaxSize.x, maxW);
    EXPECT_EQ(mmi.ptMaxSize.y, maxH);

    activeProxy.DetachAll();
    DestroyWindow(testWnd);
}

TEST(DxgiProxyTest, SubclassSuppressesEnforcementDuringModalMoveAndSize) {
    HWND testWnd = CreateWindowA("STATIC", "SizeMoveWnd", WS_OVERLAPPEDWINDOW, 50, 50, 5000, 4000, nullptr, nullptr, nullptr, nullptr);
    ASSERT_TRUE(testWnd != nullptr);

    auto mockActiveDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto activeOpenXrManager = std::make_shared<OpenXrManager>(mockActiveDispatch);
    ASSERT_TRUE(activeOpenXrManager->Initialize());
    ASSERT_TRUE(activeOpenXrManager->CreateSession());

    DxgiProxy activeProxy(nullptr, activeOpenXrManager, nullptr, nullptr, std::make_shared<MirrorWindowController>(), nullptr);
    activeProxy.GetWindowController().SetGameHwnd(testWnd);

    EXPECT_FALSE(activeProxy.GetWindowController().IsInSizeMove());

    activeProxy.OnPresent(nullptr, 0, 0);

    SendMessageA(testWnd, WM_ENTERSIZEMOVE, 0, 0);
    EXPECT_TRUE(activeProxy.GetWindowController().IsInSizeMove());

    activeProxy.OnPresent(nullptr, 0, 0);
    EXPECT_TRUE(activeProxy.GetWindowController().IsInSizeMove());

    SendMessageA(testWnd, WM_EXITSIZEMOVE, 0, 0);
    EXPECT_FALSE(activeProxy.GetWindowController().IsInSizeMove());

    activeProxy.OnPresent(nullptr, 0, 0);
    RECT postDragRect{};
    GetWindowRect(testWnd, &postDragRect);
    RECT expectedClamped = MirrorWindowController::ComputeClampedMirrorWindowRect(testWnd);
    int maxW = expectedClamped.right - expectedClamped.left;
    int maxH = expectedClamped.bottom - expectedClamped.top;
    EXPECT_EQ(postDragRect.right - postDragRect.left, maxW);
    EXPECT_EQ(postDragRect.bottom - postDragRect.top, maxH);

    activeProxy.DetachAll();
    EXPECT_FALSE(activeProxy.GetWindowController().IsInSizeMove());
    DestroyWindow(testWnd);
}

namespace {

struct TestSubclassObserverState {
    int lastWidth = 0;
    int lastHeight = 0;
    int lastMouseX = 0;
    int lastMouseY = 0;
    int wmSizeCount = 0;
};

LRESULT CALLBACK TestSubclassObserverProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR dwRefData) {
    auto* obs = reinterpret_cast<TestSubclassObserverState*>(dwRefData);
    if (obs) {
        if (uMsg == WM_SIZE) {
            obs->lastWidth = LOWORD(lParam);
            obs->lastHeight = HIWORD(lParam);
            obs->wmSizeCount++;
        } else if (uMsg == WM_MOUSEMOVE || uMsg == WM_LBUTTONDOWN) {
            obs->lastMouseX = static_cast<short>(LOWORD(lParam));
            obs->lastMouseY = static_cast<short>(HIWORD(lParam));
        }
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

static UINT s_lastResizeBuffersWidth = 0;
static UINT s_lastResizeBuffersHeight = 0;

__declspec(noinline) HRESULT STDMETHODCALLTYPE MockResizeBuffersImpl(IDXGISwapChain*, UINT, UINT Width, UINT Height, DXGI_FORMAT, UINT) {
    s_lastResizeBuffersWidth = Width;
    s_lastResizeBuffersHeight = Height;
    return S_OK;
}

}

TEST(DxgiProxyTest, SubclassPreservesTargetRenderResolutionOnWmSizeAndWindowPosChanged) {
    HWND testWnd = CreateWindowA("STATIC", "ResDecoupleSizeWnd", WS_OVERLAPPEDWINDOW, 50, 50, 1000, 800, nullptr, nullptr, nullptr, nullptr);
    ASSERT_TRUE(testWnd != nullptr);

    TestSubclassObserverState observer{};
    ASSERT_TRUE(SetWindowSubclass(testWnd, TestSubclassObserverProc, 0x9999, reinterpret_cast<DWORD_PTR>(&observer)));

    auto mockActiveDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto activeOpenXrManager = std::make_shared<OpenXrManager>(mockActiveDispatch);
    ASSERT_TRUE(activeOpenXrManager->Initialize());
    ASSERT_TRUE(activeOpenXrManager->CreateSession());

    DxgiProxy activeProxy(nullptr, activeOpenXrManager, nullptr, nullptr, std::make_shared<MirrorWindowController>(), nullptr);
    activeProxy.GetWindowController().SetTargetRenderResolution(3840, 2160);
    EXPECT_TRUE(activeProxy.GetWindowController().AttachWindowSubclass(testWnd));

    SendMessageA(testWnd, WM_SIZE, SIZE_RESTORED, MAKELPARAM(1920, 1080));

    EXPECT_EQ(observer.lastWidth, 3840);
    EXPECT_EQ(observer.lastHeight, 2160);
    EXPECT_EQ(observer.wmSizeCount, 1);

    WINDOWPOS wp{};
    wp.hwnd = testWnd;
    wp.cx = 1920;
    wp.cy = 1080;
    wp.flags = 0;
    SendMessageA(testWnd, WM_WINDOWPOSCHANGED, 0, reinterpret_cast<LPARAM>(&wp));

    EXPECT_EQ(observer.lastWidth, 3840);
    EXPECT_EQ(observer.lastHeight, 2160);
    EXPECT_GE(observer.wmSizeCount, 2);

    activeProxy.DetachAll();
    RemoveWindowSubclass(testWnd, TestSubclassObserverProc, 0x9999);
    DestroyWindow(testWnd);
}

TEST(DxgiProxyTest, GetClientRectAndScreenToClientReportTargetRenderResolutionInActiveVrMode) {
    HWND testWnd = CreateWindowA("STATIC", "ResDecoupleDetourWnd", WS_OVERLAPPEDWINDOW, 50, 50, 1000, 800, nullptr, nullptr, nullptr, nullptr);
    ASSERT_TRUE(testWnd != nullptr);

    auto mockActiveDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto activeOpenXrManager = std::make_shared<OpenXrManager>(mockActiveDispatch);
    ASSERT_TRUE(activeOpenXrManager->Initialize());
    ASSERT_TRUE(activeOpenXrManager->CreateSession());

    auto activeProxyRuntime = MakeRuntime(activeOpenXrManager);
    DxgiProxy& activeProxy = activeProxyRuntime->GetDxgiProxy();
    activeProxy.GetWindowController().SetTargetRenderResolution(3840, 2160);
    EXPECT_TRUE(activeProxy.GetWindowController().AttachWindowSubclass(testWnd));
    EXPECT_TRUE(activeProxy.GetWindowController().IsDetourGetClientRectInstalled());
    EXPECT_TRUE(activeProxy.GetWindowController().IsDetourScreenToClientInstalled());
    EXPECT_TRUE(activeProxy.GetWindowController().IsDetourSetCursorPosInstalled());
    EXPECT_TRUE(activeProxy.GetWindowController().IsDetourClipCursorInstalled());

    RECT clientRc{};
    EXPECT_TRUE(GetClientRect(testWnd, &clientRc));
    EXPECT_EQ(clientRc.left, 0);
    EXPECT_EQ(clientRc.top, 0);
    EXPECT_EQ(clientRc.right, 3840);
    EXPECT_EQ(clientRc.bottom, 2160);

    RECT unSubclassedRc{};
    {
        HWND otherWnd = CreateWindowA("STATIC", "OtherWnd", WS_OVERLAPPEDWINDOW, 0, 0, 400, 300, nullptr, nullptr, nullptr, nullptr);
        ASSERT_TRUE(otherWnd != nullptr);
        RECT otherRc{};
        EXPECT_TRUE(GetClientRect(otherWnd, &otherRc));
        EXPECT_NE(otherRc.right, 3840);
        DestroyWindow(otherWnd);
    }

    RECT realPhysRc{};
    activeProxy.GetWindowController().DetachWindowSubclass();
    EXPECT_TRUE(GetClientRect(testWnd, &realPhysRc));
    int physW = realPhysRc.right - realPhysRc.left;
    int physH = realPhysRc.bottom - realPhysRc.top;
    ASSERT_GT(physW, 0);
    ASSERT_GT(physH, 0);

    EXPECT_TRUE(activeProxy.GetWindowController().AttachWindowSubclass(testWnd));

    POINT ptBottomRight{ physW, physH };
    EXPECT_TRUE(ClientToScreen(testWnd, &ptBottomRight));
    EXPECT_TRUE(ScreenToClient(testWnd, &ptBottomRight));
    EXPECT_NEAR(ptBottomRight.x, 3840, 1);
    EXPECT_NEAR(ptBottomRight.y, 2160, 1);

    POINT screenPt{ physW, physH };
    EXPECT_TRUE(ClientToScreen(testWnd, &screenPt));
    float normX = 0.0f, normY = 0.0f;
    EXPECT_TRUE(MirrorWindowController::ScreenToNormalizedClient(testWnd, screenPt, normX, normY));
    EXPECT_FLOAT_EQ(normX, 1.0f);
    EXPECT_FLOAT_EQ(normY, 1.0f);

    activeProxy.DetachAll();
    EXPECT_FALSE(activeProxy.GetWindowController().IsDetourGetClientRectInstalled());
    EXPECT_FALSE(activeProxy.GetWindowController().IsDetourScreenToClientInstalled());
    EXPECT_FALSE(activeProxy.GetWindowController().IsDetourSetCursorPosInstalled());
    EXPECT_FALSE(activeProxy.GetWindowController().IsDetourClipCursorInstalled());

    RECT restoredRc{};
    EXPECT_TRUE(GetClientRect(testWnd, &restoredRc));
    EXPECT_EQ(restoredRc.right, physW);
    EXPECT_EQ(restoredRc.bottom, physH);

    DestroyWindow(testWnd);
}

TEST(DxgiProxyTest, SetCursorPosCentersCursorAndEnablesBidirectionalLookParity) {
    HWND testWnd = CreateWindowA("STATIC", "MouseLookCenterWnd", WS_OVERLAPPEDWINDOW,
        GetSystemMetrics(SM_XVIRTUALSCREEN) + 50, GetSystemMetrics(SM_YVIRTUALSCREEN) + 50, 800, 600,
        nullptr, nullptr, nullptr, nullptr);
    ASSERT_TRUE(testWnd != nullptr);

    auto mockActiveDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto activeOpenXrManager = std::make_shared<OpenXrManager>(mockActiveDispatch);
    ASSERT_TRUE(activeOpenXrManager->Initialize());
    ASSERT_TRUE(activeOpenXrManager->CreateSession());

    auto cursorPort = std::make_shared<FakeDesktopCursorPort>();
    auto activeProxyRuntime = MakeRuntime(activeOpenXrManager, nullptr, cursorPort);
    DxgiProxy& activeProxy = activeProxyRuntime->GetDxgiProxy();
    activeProxy.GetWindowController().SetTargetRenderResolution(3840, 2160);
    EXPECT_TRUE(activeProxy.GetWindowController().AttachWindowSubclass(testWnd));
    ASSERT_TRUE(activeProxy.GetWindowController().IsDetourSetCursorPosInstalled());
    ASSERT_TRUE(activeProxy.GetWindowController().IsDetourClipCursorInstalled());

    RECT physRc{};
    {
        activeProxy.GetWindowController().DetachWindowSubclass();
        EXPECT_TRUE(GetClientRect(testWnd, &physRc));
        EXPECT_TRUE(activeProxy.GetWindowController().AttachWindowSubclass(testWnd));
    }
    int physW = physRc.right - physRc.left;
    int physH = physRc.bottom - physRc.top;

    POINT physTopLeft{ 0, 0 };
    EXPECT_TRUE(ClientToScreen(testWnd, &physTopLeft));

    int expectedPhysCenterX = physTopLeft.x + physW / 2;
    int expectedPhysCenterY = physTopLeft.y + physH / 2;

    POINT warpVirtualCenter{ physTopLeft.x + 1920, physTopLeft.y + 1080 };
    int computedPhysX = 0;
    int computedPhysY = 0;
    EXPECT_TRUE(activeProxy.GetWindowController().ScaleVirtualCursorToPhysical(testWnd, warpVirtualCenter.x, warpVirtualCenter.y, computedPhysX, computedPhysY));
    EXPECT_NEAR(computedPhysX, expectedPhysCenterX, 1);
    EXPECT_NEAR(computedPhysY, expectedPhysCenterY, 1);

    if (physW < 3800) {
        EXPECT_NE(computedPhysX, physTopLeft.x + 1920);
    }

    RECT virtualClipRc{ physTopLeft.x, physTopLeft.y, physTopLeft.x + 3840, physTopLeft.y + 2160 };
    RECT constrainedClipRc{};
    EXPECT_TRUE(activeProxy.GetWindowController().ConstrainVirtualClipRectToPhysical(testWnd, &virtualClipRc, constrainedClipRc));
    EXPECT_EQ(constrainedClipRc.left, physTopLeft.x);
    EXPECT_EQ(constrainedClipRc.top, physTopLeft.y);
    EXPECT_EQ(constrainedClipRc.right, physTopLeft.x + physW);
    EXPECT_EQ(constrainedClipRc.bottom, physTopLeft.y + physH);

    EXPECT_TRUE(SetCursorPos(warpVirtualCenter.x, warpVirtualCenter.y));
    EXPECT_NEAR(cursorPort->cursor.x, expectedPhysCenterX, 1);
    EXPECT_NEAR(cursorPort->cursor.y, expectedPhysCenterY, 1);

    EXPECT_TRUE(ClipCursor(&virtualClipRc));
    ASSERT_TRUE(cursorPort->clip.has_value());
    EXPECT_NEAR(cursorPort->clip->left, physTopLeft.x, 1);
    EXPECT_NEAR(cursorPort->clip->top, physTopLeft.y, 1);
    EXPECT_NEAR(cursorPort->clip->right, physTopLeft.x + physW, 1);
    EXPECT_NEAR(cursorPort->clip->bottom, physTopLeft.y + physH, 1);
    EXPECT_TRUE(ClipCursor(nullptr));
    EXPECT_FALSE(cursorPort->clip.has_value());

    POINT moveRightScreen{ expectedPhysCenterX + 20, expectedPhysCenterY };
    EXPECT_TRUE(ScreenToClient(testWnd, &moveRightScreen));
    int rightDelta = moveRightScreen.x - 1920;

    POINT moveLeftScreen{ expectedPhysCenterX - 20, expectedPhysCenterY };
    EXPECT_TRUE(ScreenToClient(testWnd, &moveLeftScreen));
    int leftDelta = 1920 - moveLeftScreen.x;

    EXPECT_GT(rightDelta, 0);
    EXPECT_GT(leftDelta, 0);
    EXPECT_NEAR(rightDelta, leftDelta, 1);

    activeProxy.DetachAll();
    EXPECT_FALSE(activeProxy.GetWindowController().IsDetourSetCursorPosInstalled());
    EXPECT_FALSE(activeProxy.GetWindowController().IsDetourClipCursorInstalled());
    DestroyWindow(testWnd);
}

TEST(DxgiProxyTest, SubclassScalesMouseMessagesAcrossFullTargetResolution) {
    HWND testWnd = CreateWindowA("STATIC", "ResDecoupleMouseWnd", WS_OVERLAPPEDWINDOW, 50, 50, 1000, 800, nullptr, nullptr, nullptr, nullptr);
    ASSERT_TRUE(testWnd != nullptr);

    TestSubclassObserverState observer{};
    ASSERT_TRUE(SetWindowSubclass(testWnd, TestSubclassObserverProc, 0x8888, reinterpret_cast<DWORD_PTR>(&observer)));

    auto mockActiveDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto activeOpenXrManager = std::make_shared<OpenXrManager>(mockActiveDispatch);
    ASSERT_TRUE(activeOpenXrManager->Initialize());
    ASSERT_TRUE(activeOpenXrManager->CreateSession());

    DxgiProxy activeProxy(nullptr, activeOpenXrManager, nullptr, nullptr, std::make_shared<MirrorWindowController>(), nullptr);
    activeProxy.GetWindowController().SetTargetRenderResolution(3840, 2160);
    EXPECT_TRUE(activeProxy.GetWindowController().AttachWindowSubclass(testWnd));

    activeProxy.GetWindowController().DetachWindowSubclass();
    RECT physRc{};
    GetClientRect(testWnd, &physRc);
    int physW = physRc.right - physRc.left;
    int physH = physRc.bottom - physRc.top;
    EXPECT_TRUE(activeProxy.GetWindowController().AttachWindowSubclass(testWnd));

    SendMessageA(testWnd, WM_MOUSEMOVE, 0, MAKELPARAM(static_cast<WORD>(physW), static_cast<WORD>(physH)));
    EXPECT_EQ(observer.lastMouseX, 3840);
    EXPECT_EQ(observer.lastMouseY, 2160);

    SendMessageA(testWnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(static_cast<WORD>(physW / 2), static_cast<WORD>(physH / 2)));
    EXPECT_NEAR(observer.lastMouseX, 1920, 2);
    EXPECT_NEAR(observer.lastMouseY, 1080, 2);

    SendMessageA(testWnd, WM_MOUSEMOVE, 0, MAKELPARAM(0, 0));
    EXPECT_EQ(observer.lastMouseX, 0);
    EXPECT_EQ(observer.lastMouseY, 0);

    activeProxy.DetachAll();
    RemoveWindowSubclass(testWnd, TestSubclassObserverProc, 0x8888);
    DestroyWindow(testWnd);
}

TEST(DxgiProxyTest, AttachSwapChainDetoursResizeBuffersAndOverridesTargetResolution) {
    auto mockActiveDispatch = std::make_shared<MockActiveOpenXrDispatch>();
    auto activeOpenXrManager = std::make_shared<OpenXrManager>(mockActiveDispatch);
    ASSERT_TRUE(activeOpenXrManager->Initialize());
    ASSERT_TRUE(activeOpenXrManager->CreateSession());

    auto activeProxyRuntime = MakeRuntime(activeOpenXrManager);
    DxgiProxy& activeProxy = activeProxyRuntime->GetDxgiProxy();
    activeProxy.GetWindowController().SetTargetRenderResolution(3840, 2160);

    std::vector<void*> scVTable(50, nullptr);
    scVTable[0] = reinterpret_cast<void*>(&MockSwapChainQI);
    scVTable[1] = reinterpret_cast<void*>(&MockAddRef);
    scVTable[2] = reinterpret_cast<void*>(&MockRelease);
    scVTable[7] = reinterpret_cast<void*>(&MockGetDevice);
    scVTable[kPresentVTableSlot] = reinterpret_cast<void*>(&MockPresent);
    scVTable[9] = reinterpret_cast<void*>(&MockGetBuffer);
    scVTable[12] = reinterpret_cast<void*>(&MockGetDesc);
    scVTable[kResizeBuffersVTableSlot] = reinterpret_cast<void*>(&MockResizeBuffersImpl);
    MockComObject mockSwapChain{ scVTable.data() };

    auto pSwapChain = reinterpret_cast<IDXGISwapChain*>(&mockSwapChain);

    EXPECT_TRUE(activeProxy.AttachSwapChain(pSwapChain));
    EXPECT_TRUE(activeProxy.IsDetourResizeBuffersInstalled());

    s_lastResizeBuffersWidth = 0;
    s_lastResizeBuffersHeight = 0;
    pSwapChain->ResizeBuffers(2, 1920, 1080, DXGI_FORMAT_R8G8B8A8_UNORM, 0);

    EXPECT_EQ(s_lastResizeBuffersWidth, 3840u);
    EXPECT_EQ(s_lastResizeBuffersHeight, 2160u);

    s_lastResizeBuffersWidth = 0;
    s_lastResizeBuffersHeight = 0;
    pSwapChain->ResizeBuffers(2, 0, 0, DXGI_FORMAT_UNKNOWN, 0);

    EXPECT_EQ(s_lastResizeBuffersWidth, 3840u);
    EXPECT_EQ(s_lastResizeBuffersHeight, 2160u);

    activeProxy.DetachAll();
    EXPECT_FALSE(activeProxy.IsDetourResizeBuffersInstalled());
}

namespace {
std::wstring WindowTitle(HWND hWnd) {
    int length = GetWindowTextLengthW(hWnd);
    std::wstring title(static_cast<size_t>(length) + 1, L'\0');
    int copied = GetWindowTextW(hWnd, title.data(), length + 1);
    title.resize(static_cast<size_t>(copied));
    return title;
}

struct MirrorTitleWindow {
    explicit MirrorTitleWindow(MirrorPresentRig& rig, const char* title = "Farming Simulator 25") {
        hWnd = CreateWindowA("STATIC", title, WS_OVERLAPPEDWINDOW, 0, 0, 640, 360, nullptr, nullptr, nullptr, nullptr);
        EXPECT_NE(hWnd, nullptr);
        rig.runtime->GetDxgiProxy().GetWindowController().SetGameHwnd(hWnd);
    }
    ~MirrorTitleWindow() {
        if (hWnd) DestroyWindow(hWnd);
    }
    std::wstring Title() const { return WindowTitle(hWnd); }
    HWND hWnd = nullptr;
};

bool TitleSaysMirrorIsOff(const std::wstring& title) {
    return title.find(L"desktop mirror is off") != std::wstring::npos &&
           title.find(L"vrDesktopMirror on") != std::wstring::npos;
}
}

TEST(DxgiProxyTest, DesktopMirrorOffSetsATitleThatNamesTheCommandToRestoreIt) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    MirrorTitleWindow window(rig);
    rig.Present();
    EXPECT_EQ(window.Title(), L"Farming Simulator 25");

    rig.vrBridge->SetDesktopMirrorEnabled(false);
    rig.Present();
    EXPECT_TRUE(TitleSaysMirrorIsOff(window.Title())) << "title was a different text";
    rig.Present();
    EXPECT_TRUE(TitleSaysMirrorIsOff(window.Title()));
}

TEST(DxgiProxyTest, DesktopMirrorGoingOffSetsTheTitleAndPresentsExactlyOnceThenNone) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    MirrorTitleWindow window(rig);
    EXPECT_EQ(rig.Present(), 1);
    EXPECT_EQ(window.Title(), L"Farming Simulator 25");

    rig.vrBridge->SetDesktopMirrorEnabled(false);
    EXPECT_EQ(rig.Present(), 1);
    EXPECT_TRUE(TitleSaysMirrorIsOff(window.Title())) << "title not set on the black frame";
    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ(rig.Present(), 0);
        EXPECT_TRUE(TitleSaysMirrorIsOff(window.Title()));
    }
}

TEST(DxgiProxyTest, DesktopMirrorTitleIsUntouchedWhileTheMirrorIsOn) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    MirrorTitleWindow window(rig);
    for (int i = 0; i < 4; ++i) {
        rig.Present();
        EXPECT_EQ(window.Title(), L"Farming Simulator 25");
    }
    SetWindowTextA(window.hWnd, "Farming Simulator 25 - map");
    rig.Present();
    EXPECT_EQ(window.Title(), L"Farming Simulator 25 - map");
}

TEST(DxgiProxyTest, DesktopMirrorTurnedOnRestoresTheKeptTitle) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    MirrorTitleWindow window(rig);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    rig.Present();
    ASSERT_TRUE(TitleSaysMirrorIsOff(window.Title()));

    rig.vrBridge->SetDesktopMirrorEnabled(true);
    rig.Present();
    EXPECT_EQ(window.Title(), L"Farming Simulator 25");
}

TEST(DxgiProxyTest, DesktopMirrorTitleKeepsTheFullLengthOfALongTitle) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    const std::string longTitle = "Farming Simulator 25 - " + std::string(700, 'x') + " - end";
    MirrorTitleWindow window(rig, longTitle.c_str());
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    rig.Present();
    rig.vrBridge->SetDesktopMirrorEnabled(true);
    rig.Present();
    EXPECT_EQ(window.Title(), std::wstring(longTitle.begin(), longTitle.end()));
}

TEST(DxgiProxyTest, DesktopMirrorTitleBehavesTheSameInSequentialDualPassAndMenuFrames) {
    MirrorPresentRig rig(VRRenderingMode::SequentialDualPass);
    MirrorTitleWindow window(rig);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    rig.Present();
    rig.Present();
    EXPECT_TRUE(TitleSaysMirrorIsOff(window.Title()));
    rig.vrBridge->SetMenuVisible(true);
    rig.Present();
    EXPECT_TRUE(TitleSaysMirrorIsOff(window.Title()));
    rig.vrBridge->SetDesktopMirrorEnabled(true);
    rig.Present();
    EXPECT_EQ(window.Title(), L"Farming Simulator 25");
}

TEST(DxgiProxyTest, DesktopMirrorTitleIsRestoredWhenTheSessionStopsRunningAndSetAgainOnResume) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    MirrorTitleWindow window(rig);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    rig.Present();
    ASSERT_TRUE(TitleSaysMirrorIsOff(window.Title()));

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_STOPPING);
    rig.Present();
    EXPECT_EQ(window.Title(), L"Farming Simulator 25");

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_READY);
    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_FOCUSED);
    rig.Present();
    EXPECT_TRUE(TitleSaysMirrorIsOff(window.Title()));
    rig.vrBridge->SetDesktopMirrorEnabled(true);
    rig.Present();
    EXPECT_EQ(window.Title(), L"Farming Simulator 25");
}

TEST(DxgiProxyTest, DesktopMirrorTitleIsRestoredWhileTheHeadsetIsAsleepAndLogsWhy) {
    LogCapture capture("fs25vr_desktop_mirror_title_test.log");
    MirrorPresentRig rig(VRRenderingMode::AFR);
    MirrorTitleWindow window(rig);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    rig.Present();
    ASSERT_TRUE(TitleSaysMirrorIsOff(window.Title()));

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_SYNCHRONIZED);
    rig.Present();
    EXPECT_EQ(window.Title(), L"Farming Simulator 25");
    EXPECT_NE(capture.Text().find("DxgiProxy: Desktop mirror on by itself (headset not in use)"), std::string::npos)
        << capture.Text();

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_FOCUSED);
    rig.Present();
    EXPECT_TRUE(TitleSaysMirrorIsOff(window.Title()));
}

TEST(DxgiProxyTest, DesktopMirrorTitleIsRestoredOnPassThroughDrop) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    MirrorTitleWindow window(rig);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    rig.Present();
    ASSERT_TRUE(TitleSaysMirrorIsOff(window.Title()));

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_LOSS_PENDING);
    rig.Present();
    ASSERT_TRUE(rig.openXrManager->IsPassThrough());
    EXPECT_EQ(window.Title(), L"Farming Simulator 25");
}

TEST(DxgiProxyTest, DesktopMirrorTitleIsRestoredWhenTheHandshakeIsLost) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    MirrorTitleWindow window(rig);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    rig.Present();
    ASSERT_TRUE(TitleSaysMirrorIsOff(window.Title()));

    rig.vrBridge->SetCompanionActive(false);
    rig.Present();
    EXPECT_EQ(window.Title(), L"Farming Simulator 25");
}

TEST(DxgiProxyTest, DesktopMirrorTitleIsRestoredWhenTheInjectorDetaches) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    MirrorTitleWindow window(rig);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    rig.Present();
    ASSERT_TRUE(TitleSaysMirrorIsOff(window.Title()));

    rig.runtime->GetDxgiProxy().DetachAll();
    EXPECT_EQ(window.Title(), L"Farming Simulator 25");
}

TEST(DxgiProxyTest, DesktopMirrorTitleIsNotChangedWhileTheMirrorShowsByItself) {
    MirrorPresentRig rig(VRRenderingMode::AFR, false);
    MirrorTitleWindow window(rig);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    rig.Present();
    rig.Present();
    EXPECT_EQ(window.Title(), L"Farming Simulator 25");

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_LOSS_PENDING);
    rig.Present();
    rig.Present();
    EXPECT_EQ(window.Title(), L"Farming Simulator 25");
}

TEST(DxgiProxyTest, DesktopMirrorOffTitleIsSetWhenTheGameWindowIsKnownOnlyAfterTheMirrorWentOff) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    rig.Present();
    rig.Present();

    MirrorTitleWindow window(rig);
    EXPECT_EQ(window.Title(), L"Farming Simulator 25");
    rig.Present();
    EXPECT_TRUE(TitleSaysMirrorIsOff(window.Title())) << "title never applied to the late window";

    rig.vrBridge->SetDesktopMirrorEnabled(true);
    rig.Present();
    EXPECT_EQ(window.Title(), L"Farming Simulator 25");
}

TEST(DxgiProxyTest, DesktopMirrorOffTitleMovesToTheNewGameWindowWhenTheWindowChangesWhileOff) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    MirrorTitleWindow oldWindow(rig, "Old Window");
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    rig.Present();
    ASSERT_TRUE(TitleSaysMirrorIsOff(oldWindow.Title()));

    MirrorTitleWindow newWindow(rig, "New Window");
    EXPECT_EQ(oldWindow.Title(), L"Old Window");
    rig.Present();
    EXPECT_TRUE(TitleSaysMirrorIsOff(newWindow.Title())) << "title never applied to the new window";
    EXPECT_EQ(oldWindow.Title(), L"Old Window");

    rig.vrBridge->SetDesktopMirrorEnabled(true);
    rig.Present();
    EXPECT_EQ(newWindow.Title(), L"New Window");
    EXPECT_EQ(oldWindow.Title(), L"Old Window");
}

namespace {
size_t CountOf(const std::string& text, const std::string& needle) {
    size_t count = 0;
    for (size_t at = text.find(needle); at != std::string::npos; at = text.find(needle, at + needle.size())) ++count;
    return count;
}
}

TEST(DxgiProxyTest, DesktopMirrorTransitionsAreLoggedOncePerChange) {
    LogCapture capture("fs25vr_desktop_mirror_title_test.log");
    MirrorPresentRig rig(VRRenderingMode::AFR);
    MirrorTitleWindow window(rig);

    rig.Present();
    EXPECT_EQ(capture.Text().find("DxgiProxy: Desktop mirror"), std::string::npos) << capture.Text();

    rig.vrBridge->SetDesktopMirrorEnabled(false);
    for (int i = 0; i < 3; ++i) rig.Present();
    EXPECT_EQ(CountOf(capture.Text(), "DxgiProxy: Desktop mirror off"), 1u) << capture.Text();

    rig.vrBridge->SetDesktopMirrorEnabled(true);
    for (int i = 0; i < 3; ++i) rig.Present();
    const std::string log = capture.Text();
    EXPECT_EQ(CountOf(log, "DxgiProxy: Desktop mirror on by command (vrDesktopMirror on)"), 1u) << log;
    EXPECT_EQ(CountOf(log, "DxgiProxy: Desktop mirror off"), 1u) << log;
}

TEST(DxgiProxyTest, DesktopMirrorComingBackByItselfLogsTheReason) {
    LogCapture capture("fs25vr_desktop_mirror_title_test.log");
    {
        MirrorPresentRig rig(VRRenderingMode::AFR);
        MirrorTitleWindow window(rig);
        rig.vrBridge->SetDesktopMirrorEnabled(false);
        rig.Present();
        rig.dispatch->events.PushSessionState(XR_SESSION_STATE_STOPPING);
        rig.Present();
        EXPECT_NE(capture.Text().find("DxgiProxy: Desktop mirror on by itself (session not running)"), std::string::npos)
            << capture.Text();
    }
    {
        MirrorPresentRig rig(VRRenderingMode::AFR);
        MirrorTitleWindow window(rig);
        rig.vrBridge->SetDesktopMirrorEnabled(false);
        rig.Present();
        rig.dispatch->events.PushSessionState(XR_SESSION_STATE_LOSS_PENDING);
        rig.Present();
        EXPECT_NE(capture.Text().find("DxgiProxy: Desktop mirror on by itself (Pass-Through Mode)"), std::string::npos)
            << capture.Text();
    }
    {
        MirrorPresentRig rig(VRRenderingMode::AFR);
        MirrorTitleWindow window(rig);
        rig.vrBridge->SetDesktopMirrorEnabled(false);
        rig.Present();
        rig.vrBridge->SetCompanionActive(false);
        rig.Present();
        EXPECT_NE(capture.Text().find("DxgiProxy: Desktop mirror on by itself (Companion Mod handshake lost)"), std::string::npos)
            << capture.Text();
    }
}

namespace {
void GiveTheGameWindowFocus(MirrorPresentRig& rig) {
    rig.cursorPort->foreground = rig.gameWindow;
    rig.cursorPort->cursor = { (rig.clientArea.left + rig.clientArea.right) / 2, (rig.clientArea.top + rig.clientArea.bottom) / 2 };
}
}

TEST(DxgiProxyTest, MouseConfinementHoldsToTheClientAreaInTheMainMenu) {
    MirrorPresentRig rig(VRRenderingMode::AFR, false);
    GiveTheGameWindowFocus(rig);

    rig.Present();

    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));
}

TEST(DxgiProxyTest, MouseConfinementHoldsWhateverIsShowingOnEveryPresentPath) {
    struct Scenario {
        const char* name;
        VRRenderingMode mode;
        bool handshake;
        bool menuVisible;
        bool twoDView;
    };
    const Scenario scenarios[] = {
        { "main menu (no handshake)", VRRenderingMode::AFR, false, false, false },
        { "in-game menu", VRRenderingMode::AFR, true, true, false },
        { "dialog on the menu quad", VRRenderingMode::SequentialDualPass, true, true, false },
        { "2D Floating Window Mode", VRRenderingMode::SequentialDualPass, true, false, true },
        { "gameplay, AFR", VRRenderingMode::AFR, true, false, false },
        { "gameplay, Sequential Dual Pass", VRRenderingMode::SequentialDualPass, true, false, false },
    };
    for (const Scenario& scenario : scenarios) {
        SCOPED_TRACE(scenario.name);
        MirrorPresentRig rig(scenario.mode, scenario.handshake);
        rig.vrBridge->SetMenuVisible(scenario.menuVisible);
        rig.vrBridge->Set2DViewActive(scenario.twoDView);
        GiveTheGameWindowFocus(rig);

        rig.Present();
        EXPECT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));
        rig.cursorPort->clip.reset();
        rig.Present();
        EXPECT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));
    }
}

TEST(DxgiProxyTest, MouseConfinementKeepsTheDeskMouseOnThePictureWhenTheGameReleasesItsClipInAMenu) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    rig.Present();
    ASSERT_TRUE(rig.runtime->GetWindowController().IsDetourClipCursorInstalled());

    EXPECT_TRUE(ClipCursor(nullptr));

    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));
}

TEST(DxgiProxyTest, MouseConfinementRestoresAClipClearedFromOutsideAndDoesNotSetARightClipAgain) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    rig.Present();
    ASSERT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));
    const int setClipCalls = rig.cursorPort->setClipCalls;

    rig.Present();
    rig.Present();
    EXPECT_EQ(rig.cursorPort->setClipCalls, setClipCalls) << "a clip that is already right was set again";

    rig.cursorPort->clip.reset();
    rig.Present();
    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));
    EXPECT_EQ(rig.cursorPort->setClipCalls, setClipCalls + 1);
}

TEST(DxgiProxyTest, MouseConfinementLetsGoWhileAnotherWindowIsInTheForegroundAndHoldsAgainWhenTheGameWindowIsBack) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    rig.Present();
    ASSERT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));

    rig.cursorPort->foreground = GetDesktopWindow();
    rig.Present();
    EXPECT_FALSE(rig.cursorPort->clip.has_value());

    rig.cursorPort->foreground = rig.gameWindow;
    rig.Present();
    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));
}

TEST(DxgiProxyTest, MouseConfinementHoldsWhileAChildOfTheGameWindowHasFocus) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    HWND child = CreateWindowA("STATIC", "child", WS_CHILD | WS_VISIBLE, 0, 0, 50, 50, rig.gameWindow, nullptr, nullptr, nullptr);
    ASSERT_TRUE(child != nullptr);
    rig.cursorPort->foreground = child;

    rig.Present();

    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));
    DestroyWindow(child);
}

TEST(DxgiProxyTest, MouseConfinementNeverSetsAnythingWhileTheGameWindowDoesNotHaveFocus) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    rig.cursorPort->foreground = GetDesktopWindow();
    for (int i = 0; i < 3; ++i) rig.Present();
    EXPECT_FALSE(rig.cursorPort->clip.has_value());
    EXPECT_EQ(rig.cursorPort->setClipCalls, 0);
}

TEST(DxgiProxyTest, MouseConfinementLeavesNoClipOnceTheGameHasReleasedItsOwnAfterFocusIsLostInGameplay) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    GiveTheGameWindowFocus(rig);
    ASSERT_TRUE(rig.runtime->GetWindowController().IsDetourClipCursorInstalled());
    EXPECT_TRUE(ClipCursor(&rig.clientArea));
    rig.Present();
    const int setClipCalls = rig.cursorPort->setClipCalls;

    rig.cursorPort->foreground = GetDesktopWindow();
    rig.Present();
    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea)) << "the game's own clip is not the Injector's to release";
    EXPECT_EQ(rig.cursorPort->setClipCalls, setClipCalls);

    EXPECT_TRUE(ClipCursor(nullptr));
    EXPECT_FALSE(rig.cursorPort->clip.has_value());
}

TEST(DxgiProxyTest, MouseConfinementLettingGoDuringGameplayPutsBackTheGamesOwnRectangle) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    GiveTheGameWindowFocus(rig);
    ASSERT_TRUE(rig.runtime->GetWindowController().IsDetourClipCursorInstalled());
    rig.runtime->GetWindowController().SetTargetRenderResolution(0, 0);
    RECT gameRect = rig.clientArea;
    InflateRect(&gameRect, -100, -100);
    EXPECT_TRUE(ClipCursor(&gameRect));
    rig.Present();
    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_STOPPING);
    rig.Present();

    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, gameRect));
}

TEST(DxgiProxyTest, MouseConfinementLettingGoInAMenuLeavesNoClip) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    ASSERT_TRUE(rig.runtime->GetWindowController().IsDetourClipCursorInstalled());
    EXPECT_TRUE(ClipCursor(nullptr));
    rig.Present();
    ASSERT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_STOPPING);
    rig.Present();

    EXPECT_FALSE(rig.cursorPort->clip.has_value());
}

TEST(DxgiProxyTest, MouseConfinementLetsGoWhileTheSessionIsNotRunningAndHoldsAgainWhenItRunsAgain) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    rig.Present();
    ASSERT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_STOPPING);
    rig.Present();
    EXPECT_FALSE(rig.cursorPort->clip.has_value());
    rig.Present();
    EXPECT_FALSE(rig.cursorPort->clip.has_value());

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_READY);
    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_FOCUSED);
    rig.Present();
    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));
}

TEST(DxgiProxyTest, MouseConfinementKeepsHoldingWhileTheRuntimeDashboardHasTheFocus) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    rig.Present();

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_VISIBLE);
    rig.cursorPort->clip.reset();
    rig.Present();
    ASSERT_FALSE(rig.openXrManager->IsSessionFocused());
    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));
}

TEST(DxgiProxyTest, MouseConfinementFollowsTheWindowWhenItMovesOrResizes) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    rig.Present();
    ASSERT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));

    RECT windowRect{};
    ASSERT_TRUE(GetWindowRect(rig.gameWindow, &windowRect));
    ASSERT_TRUE(SetWindowPos(rig.gameWindow, nullptr, windowRect.left + 30, windowRect.top + 20, 0, 0,
                             SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE));
    RECT movedArea = rig.clientArea;
    OffsetRect(&movedArea, 30, 20);
    rig.Present();
    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, movedArea));

    RECT frame{ 0, 0, 640, 480 };
    AdjustWindowRectEx(&frame, WS_OVERLAPPEDWINDOW, FALSE, 0);
    ASSERT_TRUE(SetWindowPos(rig.gameWindow, nullptr, 0, 0, frame.right - frame.left, frame.bottom - frame.top,
                             SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE));
    POINT origin{ 0, 0 };
    ClientToScreen(rig.gameWindow, &origin);
    const RECT resizedArea{ origin.x, origin.y, origin.x + 640, origin.y + 480 };
    rig.Present();
    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, resizedArea));
}

TEST(DxgiProxyTest, MouseConfinementHoldsToThePhysicalClientAreaWhenTheRenderSizeIsLargerThanTheWindow) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    rig.runtime->GetWindowController().SetTargetRenderResolution(3840, 2160);
    GiveTheGameWindowFocus(rig);

    rig.Present();

    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));
}

TEST(DxgiProxyTest, MouseConfinementSetsNothingInPassThroughMode) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    GiveTheGameWindowFocus(rig);
    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_LOSS_PENDING);

    for (int i = 0; i < 3; ++i) rig.Present();

    ASSERT_TRUE(rig.openXrManager->IsPassThrough());
    EXPECT_FALSE(rig.cursorPort->clip.has_value());
    EXPECT_EQ(rig.cursorPort->setClipCalls, 0);
}

TEST(DxgiProxyTest, MouseConfinementLetsGoWhenTheInjectorDropsToPassThroughMode) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    rig.Present();
    ASSERT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_LOSS_PENDING);
    rig.Present();

    ASSERT_TRUE(rig.openXrManager->IsPassThrough());
    EXPECT_FALSE(rig.cursorPort->clip.has_value());
}

TEST(DxgiProxyTest, MouseConfinementIsReleasedWhenTheControllerDetaches) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    rig.Present();
    ASSERT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));

    rig.runtime->GetDxgiProxy().DetachAll();

    EXPECT_FALSE(rig.cursorPort->clip.has_value());
}

TEST(DxgiProxyTest, MouseConfinementLogsEachStartAndStopOnceWithItsReason) {
    LogCapture capture("fs25vr_mouse_confinement_test.log");
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    const std::string holds = "Mouse Confinement holds the Desk Mouse to the game picture (";
    const std::string releases = "Mouse Confinement released the Desk Mouse (";

    rig.Present();
    EXPECT_EQ(capture.Text().find("Mouse Confinement"), std::string::npos) << capture.Text();

    GiveTheGameWindowFocus(rig);
    for (int i = 0; i < 3; ++i) rig.Present();
    EXPECT_EQ(CountOf(capture.Text(), holds + "headset in use)"), 1u) << capture.Text();

    rig.cursorPort->foreground = GetDesktopWindow();
    for (int i = 0; i < 3; ++i) rig.Present();
    EXPECT_EQ(CountOf(capture.Text(), releases + "focus lost)"), 1u) << capture.Text();

    rig.cursorPort->foreground = rig.gameWindow;
    for (int i = 0; i < 3; ++i) rig.Present();
    EXPECT_EQ(CountOf(capture.Text(), holds + "focus regained)"), 1u) << capture.Text();

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_STOPPING);
    for (int i = 0; i < 3; ++i) rig.Present();
    EXPECT_EQ(CountOf(capture.Text(), releases + "session not running)"), 1u) << capture.Text();

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_READY);
    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_FOCUSED);
    for (int i = 0; i < 3; ++i) rig.Present();
    EXPECT_EQ(CountOf(capture.Text(), holds + "session running again)"), 1u) << capture.Text();

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_LOSS_PENDING);
    for (int i = 0; i < 3; ++i) rig.Present();
    EXPECT_EQ(CountOf(capture.Text(), releases + "Pass-Through Mode)"), 1u) << capture.Text();
    EXPECT_EQ(CountOf(capture.Text(), "Mouse Confinement"), 6u) << capture.Text();
}

namespace {
POINT PictureCentre(const RECT& picture) {
    return { (picture.left + picture.right) / 2, (picture.top + picture.bottom) / 2 };
}
POINT OffThePicture(const RECT& picture) {
    return { picture.left - 20, picture.top - 20 };
}
}

TEST(DxgiProxyTest, MouseConfinementStartingToHoldWithTheDeskMouseOffThePictureBringsItToTheMiddle) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    rig.cursorPort->foreground = rig.gameWindow;
    rig.cursorPort->cursor = OffThePicture(rig.clientArea);

    rig.Present();

    EXPECT_EQ(rig.cursorPort->setCursorPosCalls, 1);
    EXPECT_EQ(rig.cursorPort->cursor.x, PictureCentre(rig.clientArea).x);
    EXPECT_EQ(rig.cursorPort->cursor.y, PictureCentre(rig.clientArea).y);
}

TEST(DxgiProxyTest, MouseConfinementStartingToHoldWithTheDeskMouseOnThePictureLeavesItWhereItIs) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    rig.cursorPort->foreground = rig.gameWindow;
    const POINT spot{ rig.clientArea.left + 10, rig.clientArea.bottom - 10 };
    rig.cursorPort->cursor = spot;

    rig.Present();

    EXPECT_EQ(rig.cursorPort->setCursorPosCalls, 0);
    EXPECT_EQ(rig.cursorPort->cursor.x, spot.x);
    EXPECT_EQ(rig.cursorPort->cursor.y, spot.y);
}

TEST(DxgiProxyTest, MouseConfinementNeverMovesTheDeskMouseWhileItKeepsHolding) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    rig.Present();
    ASSERT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));

    rig.cursorPort->cursor = OffThePicture(rig.clientArea);
    rig.cursorPort->clip.reset();
    for (int i = 0; i < 3; ++i) rig.Present();

    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));
    EXPECT_EQ(rig.cursorPort->setCursorPosCalls, 0);
    EXPECT_EQ(rig.cursorPort->cursor.x, OffThePicture(rig.clientArea).x);
    EXPECT_EQ(rig.cursorPort->cursor.y, OffThePicture(rig.clientArea).y);
}

TEST(DxgiProxyTest, MouseConfinementBringsAnOutsideDeskMouseToTheMiddleWhenTheGameWindowRegainsFocus) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    rig.Present();
    rig.cursorPort->foreground = GetDesktopWindow();
    rig.Present();
    rig.cursorPort->cursor = OffThePicture(rig.clientArea);
    rig.Present();
    ASSERT_EQ(rig.cursorPort->setCursorPosCalls, 0) << "moved while the game window had no focus";

    rig.cursorPort->foreground = rig.gameWindow;
    rig.Present();

    EXPECT_EQ(rig.cursorPort->setCursorPosCalls, 1);
    EXPECT_EQ(rig.cursorPort->cursor.x, PictureCentre(rig.clientArea).x);
    EXPECT_EQ(rig.cursorPort->cursor.y, PictureCentre(rig.clientArea).y);
}

TEST(DxgiProxyTest, MouseConfinementBringsAnOutsideDeskMouseToTheMiddleWhenTheSessionRunsAgain) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    rig.Present();
    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_STOPPING);
    rig.Present();
    rig.cursorPort->cursor = OffThePicture(rig.clientArea);
    rig.Present();
    ASSERT_EQ(rig.cursorPort->setCursorPosCalls, 0) << "moved while the session was not running";

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_READY);
    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_FOCUSED);
    rig.Present();

    EXPECT_EQ(rig.cursorPort->setCursorPosCalls, 1);
    EXPECT_EQ(rig.cursorPort->cursor.x, PictureCentre(rig.clientArea).x);
    EXPECT_EQ(rig.cursorPort->cursor.y, PictureCentre(rig.clientArea).y);
}

TEST(DxgiProxyTest, MouseConfinementMovesTheDeskMouseOnlyOncePerStartAcrossFramesAndPresentPaths) {
    MirrorPresentRig rig(VRRenderingMode::SequentialDualPass);
    rig.cursorPort->foreground = rig.gameWindow;
    rig.cursorPort->cursor = OffThePicture(rig.clientArea);

    for (int i = 0; i < 4; ++i) rig.Present();

    EXPECT_EQ(rig.cursorPort->setCursorPosCalls, 1);
}

TEST(DxgiProxyTest, MouseConfinementBringsTheDeskMouseToThePhysicalMiddleWhenTheRenderSizeIsLargerThanTheWindow) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    rig.runtime->GetWindowController().SetTargetRenderResolution(3840, 2160);
    rig.cursorPort->foreground = rig.gameWindow;
    rig.cursorPort->cursor = OffThePicture(rig.clientArea);

    rig.Present();

    EXPECT_EQ(rig.cursorPort->setCursorPosCalls, 1);
    EXPECT_EQ(rig.cursorPort->cursor.x, PictureCentre(rig.clientArea).x);
    EXPECT_EQ(rig.cursorPort->cursor.y, PictureCentre(rig.clientArea).y);
}

TEST(DxgiProxyTest, MouseConfinementLetsGoWhileTheFlagIsOffAndHoldsAgainWhenItIsBackOn) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    rig.Present();
    ASSERT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));

    rig.vrBridge->SetMouseConfinementEnabled(false);
    rig.Present();
    EXPECT_FALSE(rig.cursorPort->clip.has_value());
    rig.Present();
    EXPECT_FALSE(rig.cursorPort->clip.has_value());

    rig.vrBridge->SetMouseConfinementEnabled(true);
    rig.Present();
    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));
}

TEST(DxgiProxyTest, MouseConfinementNeverSetsAnythingWhileTheFlagIsOffEvenWithoutAHeldClip) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMouseConfinementEnabled(false);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    for (int i = 0; i < 3; ++i) rig.Present();
    EXPECT_FALSE(rig.cursorPort->clip.has_value());
    EXPECT_EQ(rig.cursorPort->setClipCalls, 0);
}

TEST(DxgiProxyTest, MouseConfinementFlagOffDoesNotTurnTheGamesReleaseInAMenuIntoTheirPicture) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMouseConfinementEnabled(false);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    rig.Present();
    ASSERT_TRUE(rig.runtime->GetWindowController().IsDetourClipCursorInstalled());

    EXPECT_TRUE(ClipCursor(nullptr));

    EXPECT_FALSE(rig.cursorPort->clip.has_value());
}

TEST(DxgiProxyTest, MouseConfinementHoldsWithTheFlagOffWhileThereIsNoCompanionHandshake) {
    MirrorPresentRig rig(VRRenderingMode::AFR, false);
    rig.vrBridge->SetMouseConfinementEnabled(false);
    GiveTheGameWindowFocus(rig);

    rig.Present();

    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));
}

TEST(DxgiProxyTest, MouseConfinementHoldsAgainAfterTheMapUnloadsWithTheFlagOff) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMouseConfinementEnabled(false);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    rig.Present();
    ASSERT_FALSE(rig.cursorPort->clip.has_value());

    rig.vrBridge->SetCompanionActive(false);
    rig.vrBridge->SetMouseConfinementEnabled(true);
    rig.Present();

    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));
}

TEST(DxgiProxyTest, MouseConfinementFlagOffStillAppliesTheGamesOwnGameplayRectangle) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMouseConfinementEnabled(false);
    GiveTheGameWindowFocus(rig);
    ASSERT_TRUE(rig.runtime->GetWindowController().IsDetourClipCursorInstalled());
    rig.runtime->GetWindowController().SetTargetRenderResolution(0, 0);
    RECT gameRect = rig.clientArea;
    InflateRect(&gameRect, -100, -100);

    EXPECT_TRUE(ClipCursor(&gameRect));
    rig.Present();

    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, gameRect));
}

TEST(DxgiProxyTest, MouseConfinementTurnedOffDuringGameplayLeavesTheGamesRectangleInPlace) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    GiveTheGameWindowFocus(rig);
    ASSERT_TRUE(rig.runtime->GetWindowController().IsDetourClipCursorInstalled());
    rig.runtime->GetWindowController().SetTargetRenderResolution(0, 0);
    RECT gameRect = rig.clientArea;
    InflateRect(&gameRect, -100, -100);
    EXPECT_TRUE(ClipCursor(&gameRect));
    rig.Present();
    ASSERT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));

    rig.vrBridge->SetMouseConfinementEnabled(false);
    rig.Present();

    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, gameRect)) << "mouse-look must keep the game's own capture";
    rig.Present();
    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, gameRect));
}

TEST(DxgiProxyTest, MouseConfinementTurnedOffDuringGameplayWithTheGamesRectangleEqualToThePictureKeepsIt) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    GiveTheGameWindowFocus(rig);
    ASSERT_TRUE(rig.runtime->GetWindowController().IsDetourClipCursorInstalled());
    rig.runtime->GetWindowController().SetTargetRenderResolution(0, 0);
    RECT gameRect = rig.clientArea;
    EXPECT_TRUE(ClipCursor(&gameRect));
    rig.Present();

    rig.vrBridge->SetMouseConfinementEnabled(false);
    rig.Present();

    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, gameRect));
}

TEST(DxgiProxyTest, MouseConfinementLogsStartsAndStopsCausedByTheSettingAsByCommand) {
    LogCapture capture("fs25vr_mouse_confinement_test.log");
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    const std::string holds = "Mouse Confinement holds the Desk Mouse to the game picture (";
    const std::string releases = "Mouse Confinement released the Desk Mouse (";
    for (int i = 0; i < 3; ++i) rig.Present();
    EXPECT_EQ(CountOf(capture.Text(), holds + "headset in use)"), 1u) << capture.Text();

    rig.vrBridge->SetMouseConfinementEnabled(false);
    for (int i = 0; i < 3; ++i) rig.Present();
    EXPECT_EQ(CountOf(capture.Text(), releases + "turned off by command (vrMouseConfinement off))"), 1u) << capture.Text();

    rig.vrBridge->SetMouseConfinementEnabled(true);
    for (int i = 0; i < 3; ++i) rig.Present();
    EXPECT_EQ(CountOf(capture.Text(), holds + "turned on by command)"), 1u) << capture.Text();
    EXPECT_EQ(CountOf(capture.Text(), "Mouse Confinement"), 3u) << capture.Text();
}

TEST(DxgiProxyTest, MouseConfinementLogsTheSettingWhenTheFlagIsTurnedOffWhileFocusIsAlreadyLost) {
    LogCapture capture("fs25vr_mouse_confinement_test.log");
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    rig.Present();

    rig.cursorPort->foreground = GetDesktopWindow();
    rig.Present();
    rig.vrBridge->SetMouseConfinementEnabled(false);
    rig.cursorPort->foreground = rig.gameWindow;
    for (int i = 0; i < 3; ++i) rig.Present();
    EXPECT_FALSE(rig.cursorPort->clip.has_value());

    rig.vrBridge->SetMouseConfinementEnabled(true);
    rig.Present();
    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));
    EXPECT_NE(capture.Text().find("Mouse Confinement holds the Desk Mouse to the game picture (turned on by command)"), std::string::npos)
        << capture.Text();
}

namespace {
void MoveGameWindowBy(MirrorPresentRig& rig, int dx, int dy) {
    RECT windowRect{};
    ASSERT_TRUE(GetWindowRect(rig.gameWindow, &windowRect));
    ASSERT_TRUE(SetWindowPos(rig.gameWindow, nullptr, windowRect.left + dx, windowRect.top + dy, 0, 0,
                             SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE));
}
}

TEST(DxgiProxyTest, MouseConfinementLettingGoAfterTheWindowMovedPutsBackTheGamesRectangleWhereTheWindowIsNow) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    GiveTheGameWindowFocus(rig);
    rig.runtime->GetWindowController().SetTargetRenderResolution(0, 0);
    RECT gameRect = rig.clientArea;
    InflateRect(&gameRect, -100, -100);
    EXPECT_TRUE(ClipCursor(&gameRect));
    rig.Present();

    MoveGameWindowBy(rig, 30, 20);
    rig.Present();
    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_STOPPING);
    rig.Present();

    RECT movedGameRect = gameRect;
    OffsetRect(&movedGameRect, 30, 20);
    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, movedGameRect));
}

TEST(DxgiProxyTest, MouseConfinementLettingGoInTheFrameTheWindowMovedPutsBackTheGamesRectangleWhereTheWindowIsNow) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    GiveTheGameWindowFocus(rig);
    rig.runtime->GetWindowController().SetTargetRenderResolution(0, 0);
    RECT gameRect = rig.clientArea;
    InflateRect(&gameRect, -100, -100);
    EXPECT_TRUE(ClipCursor(&gameRect));
    rig.Present();

    MoveGameWindowBy(rig, -40, 25);
    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_STOPPING);
    rig.Present();

    RECT movedGameRect = gameRect;
    OffsetRect(&movedGameRect, -40, 25);
    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, movedGameRect));
}

TEST(DxgiProxyTest, MouseConfinementLeavesAClipAnotherProgramSetInPlaceWhenItLetsGo) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    rig.Present();
    ASSERT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));

    RECT other = rig.clientArea;
    InflateRect(&other, -50, -50);
    rig.cursorPort->clip = other;
    const int setClipCalls = rig.cursorPort->setClipCalls;
    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_STOPPING);
    rig.Present();

    EXPECT_TRUE(ClipIs(rig.cursorPort->clip, other));
    EXPECT_EQ(rig.cursorPort->setClipCalls, setClipCalls);
}

TEST(DxgiProxyTest, MouseConfinementLetsGoOfNothingWhenTheClipWasClearedFromOutside) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    rig.Present();
    ASSERT_TRUE(ClipIs(rig.cursorPort->clip, rig.clientArea));

    rig.cursorPort->clip.reset();
    const int setClipCalls = rig.cursorPort->setClipCalls;
    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_STOPPING);
    rig.Present();

    EXPECT_FALSE(rig.cursorPort->clip.has_value());
    EXPECT_EQ(rig.cursorPort->setClipCalls, setClipCalls);
}

TEST(DxgiProxyTest, MouseConfinementLogsFocusRegainedWhenTheFlagIsTurnedOnWhileFocusIsLost) {
    LogCapture capture("fs25vr_mouse_confinement_test.log");
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    rig.Present();

    rig.vrBridge->SetMouseConfinementEnabled(false);
    rig.Present();
    rig.cursorPort->foreground = GetDesktopWindow();
    rig.Present();
    rig.vrBridge->SetMouseConfinementEnabled(true);
    rig.Present();
    rig.cursorPort->foreground = rig.gameWindow;
    rig.Present();

    const std::string log = capture.Text();
    EXPECT_NE(log.find("Mouse Confinement holds the Desk Mouse to the game picture (focus regained)"), std::string::npos) << log;
    EXPECT_EQ(log.find("(turned on by command)"), std::string::npos) << log;
}

TEST(DxgiProxyTest, MouseConfinementLogsFocusRegainedWhenTheSessionRunsAgainWhileFocusIsLost) {
    LogCapture capture("fs25vr_mouse_confinement_test.log");
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    rig.Present();

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_STOPPING);
    rig.Present();
    rig.cursorPort->foreground = GetDesktopWindow();
    rig.Present();
    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_READY);
    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_FOCUSED);
    rig.Present();
    rig.cursorPort->foreground = rig.gameWindow;
    rig.Present();

    const std::string log = capture.Text();
    EXPECT_NE(log.find("Mouse Confinement holds the Desk Mouse to the game picture (focus regained)"), std::string::npos) << log;
    EXPECT_EQ(log.find("(session running again)"), std::string::npos) << log;
}

TEST(DxgiProxyTest, MouseConfinementLogsSessionRunningAgainWhenTheSessionIsTheLastThingToComeBack) {
    LogCapture capture("fs25vr_mouse_confinement_test.log");
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    GiveTheGameWindowFocus(rig);
    rig.Present();

    rig.cursorPort->foreground = GetDesktopWindow();
    rig.Present();
    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_STOPPING);
    rig.Present();
    rig.cursorPort->foreground = rig.gameWindow;
    rig.Present();
    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_READY);
    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_FOCUSED);
    rig.Present();

    const std::string log = capture.Text();
    EXPECT_NE(log.find("Mouse Confinement holds the Desk Mouse to the game picture (session running again)"), std::string::npos) << log;
}

TEST(DxgiProxyTest, MouseConfinementCentresTheDrawnCursorInTheFrameHoldingStarts) {
    MirrorPresentRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetMenuVisible(true);
    rig.cursorPort->foreground = rig.gameWindow;
    rig.cursorPort->cursor = OffThePicture(rig.clientArea);

    rig.Present();

    const MenuCursorState& cursor = rig.openXrManager->GetMenuCursorState();
    EXPECT_TRUE(cursor.visible);
    EXPECT_NEAR(cursor.normX, 0.5f, 0.01f);
    EXPECT_NEAR(cursor.normY, 0.5f, 0.01f);
}

namespace {

struct PresentCall {
    const void* swapChain;
    UINT syncInterval;
    UINT flags;
};
std::vector<PresentCall> g_systemPresents;
HRESULT g_systemPresentResult = S_OK;

__declspec(noinline) HRESULT STDMETHODCALLTYPE RecordingPresent(IDXGISwapChain* self, UINT syncInterval, UINT flags) {
    g_systemPresents.push_back({ self, syncInterval, flags });
    return g_systemPresentResult;
}

struct Present1Call {
    const void* swapChain;
    UINT syncInterval;
    UINT flags;
    const DXGI_PRESENT_PARAMETERS* params;
};
std::vector<Present1Call> g_systemPresents1;

__declspec(noinline) HRESULT STDMETHODCALLTYPE RecordingPresent1(
    IDXGISwapChain1* self, UINT syncInterval, UINT flags, const DXGI_PRESENT_PARAMETERS* params) {
    g_systemPresents1.push_back({ self, syncInterval, flags, params });
    return g_systemPresentResult;
}

struct ResizeCall {
    const void* swapChain;
    UINT bufferCount;
    UINT width;
    UINT height;
    DXGI_FORMAT format;
    UINT flags;
    const UINT* creationNodeMask;
    IUnknown* const* presentQueue;
};
std::vector<ResizeCall> g_systemResizes;

__declspec(noinline) HRESULT STDMETHODCALLTYPE RecordingResizeBuffers(
    IDXGISwapChain* self, UINT bufferCount, UINT width, UINT height, DXGI_FORMAT format, UINT flags) {
    g_systemResizes.push_back({ self, bufferCount, width, height, format, flags, nullptr, nullptr });
    return S_OK;
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE RecordingResizeBuffers1(
    IDXGISwapChain3* self, UINT bufferCount, UINT width, UINT height, DXGI_FORMAT format, UINT flags,
    const UINT* creationNodeMask, IUnknown* const* presentQueue) {
    g_systemResizes.push_back({ self, bufferCount, width, height, format, flags, creationNodeMask, presentQueue });
    return S_OK;
}

struct ColorSpaceCall {
    const void* swapChain;
    DXGI_COLOR_SPACE_TYPE colorSpace;
};
std::vector<ColorSpaceCall> g_systemColorSpaceChecks;
std::vector<ColorSpaceCall> g_systemColorSpaceSets;

__declspec(noinline) HRESULT STDMETHODCALLTYPE RecordingCheckColorSpaceSupport(
    IDXGISwapChain3* self, DXGI_COLOR_SPACE_TYPE colorSpace, UINT* support) {
    g_systemColorSpaceChecks.push_back({ self, colorSpace });
    if (support) *support = DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT;
    return S_OK;
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE RecordingSetColorSpace1(IDXGISwapChain3* self, DXGI_COLOR_SPACE_TYPE colorSpace) {
    g_systemColorSpaceSets.push_back({ self, colorSpace });
    return S_OK;
}

__declspec(noinline) UINT STDMETHODCALLTYPE RecordingGetCurrentBackBufferIndex(IDXGISwapChain3*) {
    volatile UINT index = 0;
    return index;
}

// The swap chain the system's factory creates next: what the hooked CreateSwapChainForHwnd and CreateSwapChain return
// through their original, i.e. the system's object (behind a wrapper such as ReShade's, the one the hooks are called with).
IDXGISwapChain* g_swapChainTheSystemCreates = nullptr;
HWND g_windowTheSystemWasAskedFor = nullptr;
// Runs the moment a creation reaches the system, for a test to look at what the Injector still holds by then. Tests
// point it at their own locals, so the rig clears it when it goes, however the test ends.
std::function<void()> g_onSystemCreation;

struct TestWindow {
    HWND handle = nullptr;
    explicit TestWindow(const char* title) {
        handle = CreateWindowA("STATIC", title, WS_OVERLAPPEDWINDOW, 50, 50, 800, 600, nullptr, nullptr, nullptr, nullptr);
        EXPECT_TRUE(handle != nullptr);
    }
    TestWindow(const TestWindow&) = delete;
    TestWindow& operator=(const TestWindow&) = delete;
    ~TestWindow() { if (handle) DestroyWindow(handle); }
};

struct GameAndOtherSwapChainRig {
    std::shared_ptr<MockActiveOpenXrDispatch> dispatch = std::make_shared<MockActiveOpenXrDispatch>();
    std::shared_ptr<OpenXrManager> openXrManager = std::make_shared<OpenXrManager>(dispatch);
    std::shared_ptr<VRBridge> vrBridge;
    std::vector<std::unique_ptr<TestWindow>> windows;
    std::unique_ptr<InjectorRuntime> runtime;
    std::vector<void*> vtable = std::vector<void*>(41, nullptr);
    MockComObject gameObject{ vtable.data() };
    MockComObject otherObject{ vtable.data() };
    IDXGISwapChain* game = reinterpret_cast<IDXGISwapChain*>(&gameObject);
    IDXGISwapChain* other = reinterpret_cast<IDXGISwapChain*>(&otherObject);

    MockComObject replacementObject{ vtable.data() };
    IDXGISwapChain* replacement = reinterpret_cast<IDXGISwapChain*>(&replacementObject);

    // `attachGame` false leaves the proxy attached to nothing, for tests that let the game create its swap chain
    // through the hooked factory.
    explicit GameAndOtherSwapChainRig(VRRenderingMode mode, bool attachGame = true) {
        g_systemPresents.clear();
        g_systemPresentResult = S_OK;
        g_systemPresents1.clear();
        g_systemResizes.clear();
        g_systemColorSpaceChecks.clear();
        g_systemColorSpaceSets.clear();
        g_swapChainTheSystemCreates = nullptr;
        g_windowTheSystemWasAskedFor = nullptr;
        g_onSystemCreation = nullptr;
        EXPECT_TRUE(openXrManager->Initialize());
        EXPECT_TRUE(openXrManager->CreateSession());
        EXPECT_TRUE(openXrManager->CreateTrackingSpaces());
        EXPECT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080));
        vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
        vrBridge->PerformHandshake();
        vrBridge->SetRenderingMode(mode);
        dispatch->events.PushSessionState(XR_SESSION_STATE_FOCUSED);
        runtime = MakeRuntime(openXrManager, vrBridge);
        vtable[0] = reinterpret_cast<void*>(&MockSwapChain3QI);
        vtable[1] = reinterpret_cast<void*>(&MockAddRef);
        vtable[2] = reinterpret_cast<void*>(&MockRelease);
        vtable[7] = reinterpret_cast<void*>(&MockGetDevice);
        vtable[kPresentVTableSlot] = reinterpret_cast<void*>(&RecordingPresent);
        vtable[9] = reinterpret_cast<void*>(&MockGetBuffer);
        vtable[12] = reinterpret_cast<void*>(&MockGetDesc);
        vtable[kPresent1VTableSlot] = reinterpret_cast<void*>(&RecordingPresent1);
        vtable[kResizeBuffersVTableSlot] = reinterpret_cast<void*>(&RecordingResizeBuffers);
        vtable[kResizeBuffers1VTableSlot] = reinterpret_cast<void*>(&RecordingResizeBuffers1);
        vtable[kCheckColorSpaceSupportVTableSlot] = reinterpret_cast<void*>(&RecordingCheckColorSpaceSupport);
        vtable[kSetColorSpace1VTableSlot] = reinterpret_cast<void*>(&RecordingSetColorSpace1);
        vtable[36] = reinterpret_cast<void*>(&RecordingGetCurrentBackBufferIndex);
        if (attachGame) EXPECT_TRUE(runtime->GetDxgiProxy().AttachSwapChain(game));
    }
    ~GameAndOtherSwapChainRig() {
        g_onSystemCreation = nullptr;
        runtime->GetDxgiProxy().DetachAll();
    }

    HWND MakeWindow(const char* title) {
        windows.push_back(std::make_unique<TestWindow>(title));
        return windows.back()->handle;
    }

    HRESULT Present(IDXGISwapChain* swapChain, UINT syncInterval, UINT flags) {
        auto pfn = reinterpret_cast<HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT)>(
            (*reinterpret_cast<void***>(swapChain))[kPresentVTableSlot]);
        return pfn(swapChain, syncInterval, flags);
    }
    HRESULT Present1(IDXGISwapChain* swapChain, UINT syncInterval, UINT flags, const DXGI_PRESENT_PARAMETERS* params) {
        auto pfn = reinterpret_cast<HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*)>(
            (*reinterpret_cast<void***>(swapChain))[kPresent1VTableSlot]);
        return pfn(static_cast<IDXGISwapChain1*>(swapChain), syncInterval, flags, params);
    }
    HRESULT ResizeBuffers(IDXGISwapChain* swapChain, UINT width, UINT height) {
        return swapChain->ResizeBuffers(2, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, 0x20);
    }
    HRESULT ResizeBuffers1(IDXGISwapChain* swapChain, UINT width, UINT height, const UINT* nodeMask, IUnknown* const* queues) {
        return static_cast<IDXGISwapChain3*>(swapChain)->ResizeBuffers1(
            3, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, 0x40, nodeMask, queues);
    }
    UINT CheckColorSpaceSupport(IDXGISwapChain* swapChain, DXGI_COLOR_SPACE_TYPE colorSpace) {
        UINT support = 0;
        EXPECT_EQ(static_cast<IDXGISwapChain3*>(swapChain)->CheckColorSpaceSupport(colorSpace, &support), S_OK);
        return support;
    }
    HRESULT SetColorSpace1(IDXGISwapChain* swapChain, DXGI_COLOR_SPACE_TYPE colorSpace) {
        return static_cast<IDXGISwapChain3*>(swapChain)->SetColorSpace1(colorSpace);
    }
};

}

TEST(DxgiProxyTest, ASecondSwapChainsPresentReachesDxgiWithItsOwnArgumentsAndTheInjectorDoesNothingForIt) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::AFR);
    const uint32_t waitFramesBefore = rig.dispatch->waitFrameCalls;
    const uint32_t beginFramesBefore = rig.dispatch->beginFrameCalls;

    EXPECT_EQ(rig.Present(rig.other, 2, DXGI_PRESENT_ALLOW_TEARING), S_OK);

    ASSERT_EQ(g_systemPresents.size(), 1u);
    EXPECT_EQ(g_systemPresents[0].swapChain, static_cast<const void*>(rig.other));
    EXPECT_EQ(g_systemPresents[0].syncInterval, 2u) << "xrWaitFrame paces the game's Presents only";
    EXPECT_EQ(g_systemPresents[0].flags, static_cast<UINT>(DXGI_PRESENT_ALLOW_TEARING));
    EXPECT_FALSE(rig.openXrManager->GetEyeSwapchain(0).hasCopiedFrame);
    EXPECT_FALSE(rig.openXrManager->GetEyeSwapchain(1).hasCopiedFrame);
    EXPECT_EQ(rig.openXrManager->GetSubmittedFramePairCount(), 0u);
    EXPECT_EQ(rig.vrBridge->GetFrameParity(), 0u);
    EXPECT_EQ(rig.dispatch->waitFrameCalls, waitFramesBefore);
    EXPECT_EQ(rig.dispatch->beginFrameCalls, beginFramesBefore) << "no frame is begun after another swap chain's Present";
}

TEST(DxgiProxyTest, ASecondSwapChainsPresent1ReachesDxgiWithItsOwnArgumentsAndTheInjectorDoesNothingForIt) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::AFR);
    const uint32_t waitFramesBefore = rig.dispatch->waitFrameCalls;
    const uint32_t beginFramesBefore = rig.dispatch->beginFrameCalls;
    DXGI_PRESENT_PARAMETERS params{};
    params.DirtyRectsCount = 0;

    EXPECT_EQ(rig.Present1(rig.other, 3, DXGI_PRESENT_RESTART, &params), S_OK);

    ASSERT_EQ(g_systemPresents1.size(), 1u);
    EXPECT_EQ(g_systemPresents1[0].swapChain, static_cast<const void*>(rig.other));
    EXPECT_EQ(g_systemPresents1[0].syncInterval, 3u);
    EXPECT_EQ(g_systemPresents1[0].flags, static_cast<UINT>(DXGI_PRESENT_RESTART));
    EXPECT_EQ(g_systemPresents1[0].params, &params);
    EXPECT_FALSE(rig.openXrManager->GetEyeSwapchain(0).hasCopiedFrame);
    EXPECT_EQ(rig.openXrManager->GetSubmittedFramePairCount(), 0u);
    EXPECT_EQ(rig.vrBridge->GetFrameParity(), 0u);
    EXPECT_EQ(rig.dispatch->waitFrameCalls, waitFramesBefore);
    EXPECT_EQ(rig.dispatch->beginFrameCalls, beginFramesBefore);
}

namespace {

HRESULT g_removableDeviceReason = S_OK;

__declspec(noinline) HRESULT STDMETHODCALLTYPE RemovableDeviceGetDeviceRemovedReason(ID3D12Device*) {
    return g_removableDeviceReason;
}

constexpr size_t kGetDeviceRemovedReasonVTableSlot = 37;

struct RemovableDeviceAndQueue {
    std::vector<void*> deviceVtable = std::vector<void*>(48, nullptr);
    std::vector<void*> queueVtable = std::vector<void*>(48, nullptr);
    MockComObject deviceObject{ deviceVtable.data() };
    MockComObject queueObject{ queueVtable.data() };
    ID3D12Device* device = reinterpret_cast<ID3D12Device*>(&deviceObject);
    ID3D12CommandQueue* queue = reinterpret_cast<ID3D12CommandQueue*>(&queueObject);

    explicit RemovableDeviceAndQueue(HRESULT reason) {
        g_removableDeviceReason = reason;
        for (auto* vtable : { &deviceVtable, &queueVtable }) {
            (*vtable)[0] = reinterpret_cast<void*>(&MockQueryInterface);
            (*vtable)[1] = reinterpret_cast<void*>(&MockAddRef);
            (*vtable)[2] = reinterpret_cast<void*>(&MockRelease);
        }
        deviceVtable[kGetDeviceRemovedReasonVTableSlot] = reinterpret_cast<void*>(&RemovableDeviceGetDeviceRemovedReason);
    }
};

size_t CountOccurrences(const std::string& text, const std::string& needle) {
    size_t count = 0;
    for (size_t at = text.find(needle); at != std::string::npos; at = text.find(needle, at + needle.size())) ++count;
    return count;
}

struct SessionProxyRig {
    std::shared_ptr<MockActiveOpenXrDispatch> dispatch = std::make_shared<MockActiveOpenXrDispatch>();
    std::shared_ptr<OpenXrManager> openXrManager = std::make_shared<OpenXrManager>(dispatch);
    std::unique_ptr<DxgiProxy> proxy;

    SessionProxyRig() {
        EXPECT_TRUE(openXrManager->Initialize());
        EXPECT_TRUE(openXrManager->CreateSession());
        EXPECT_TRUE(openXrManager->CreateTrackingSpaces());
        proxy = std::make_unique<DxgiProxy>(nullptr, openXrManager, nullptr, nullptr, std::make_shared<MirrorWindowController>(), nullptr);
    }
};

}

TEST(DxgiProxyTest, APresentReturningDeviceRemovedLogsBothHresultsInHexAndTheNextFailuresStaySilent) {
    SessionProxyRig rig;
    RemovableDeviceAndQueue gpu(DXGI_ERROR_DEVICE_HUNG);
    rig.proxy->SetD3D12DeviceAndQueue(gpu.device, gpu.queue);
    LogCapture capture("fs25vr_device_removed_present_test.log");

    rig.proxy->OnPresentReturned(DXGI_ERROR_DEVICE_REMOVED);

    const std::string first = capture.Text();
    EXPECT_EQ(CountOccurrences(first, "0x887A0005"), 1u) << first;
    EXPECT_EQ(CountOccurrences(first, "0x887A0006"), 1u) << first;
    EXPECT_EQ(CountOccurrences(first, "removed reason"), 1u) << first;

    rig.proxy->OnPresentReturned(DXGI_ERROR_DEVICE_REMOVED);
    rig.proxy->OnPresentReturned(DXGI_ERROR_DEVICE_RESET);
    rig.proxy->OnPresentReturned(DXGI_ERROR_DEVICE_REMOVED);
    EXPECT_EQ(capture.Text(), first);
}

TEST(DxgiProxyTest, APresentReturningDeviceResetLogsItsOwnHresultAndTheRemovedReason) {
    SessionProxyRig rig;
    RemovableDeviceAndQueue gpu(DXGI_ERROR_DRIVER_INTERNAL_ERROR);
    rig.proxy->SetD3D12DeviceAndQueue(gpu.device, gpu.queue);
    LogCapture capture("fs25vr_device_reset_present_test.log");

    rig.proxy->OnPresentReturned(DXGI_ERROR_DEVICE_RESET);

    const std::string log = capture.Text();
    EXPECT_EQ(CountOccurrences(log, "0x887A0007"), 1u) << log;
    EXPECT_EQ(CountOccurrences(log, "0x887A0020"), 1u) << log;
}

TEST(DxgiProxyTest, APresentThatSucceedsOrFailsWithAnotherErrorLogsNothing) {
    SessionProxyRig rig;
    RemovableDeviceAndQueue gpu(DXGI_ERROR_DEVICE_HUNG);
    rig.proxy->SetD3D12DeviceAndQueue(gpu.device, gpu.queue);
    LogCapture capture("fs25vr_present_other_results_test.log");

    for (HRESULT result : { S_OK, DXGI_STATUS_OCCLUDED, DXGI_ERROR_WAS_STILL_DRAWING, DXGI_ERROR_INVALID_CALL, E_FAIL }) {
        rig.proxy->OnPresentReturned(result);
    }

    EXPECT_EQ(capture.Text().find("removed reason"), std::string::npos) << capture.Text();
}

TEST(DxgiProxyTest, ADeviceRemovedPresentIsLoggedAgainAfterPresentsSucceededInBetween) {
    SessionProxyRig rig;
    RemovableDeviceAndQueue gpu(DXGI_ERROR_DEVICE_HUNG);
    rig.proxy->SetD3D12DeviceAndQueue(gpu.device, gpu.queue);
    LogCapture capture("fs25vr_device_removed_again_test.log");

    rig.proxy->OnPresentReturned(DXGI_ERROR_DEVICE_REMOVED);
    rig.proxy->OnPresentReturned(DXGI_ERROR_INVALID_CALL);
    rig.proxy->OnPresentReturned(DXGI_ERROR_DEVICE_REMOVED);
    EXPECT_EQ(CountOccurrences(capture.Text(), "removed reason"), 1u) << "another error does not end the failure";

    rig.proxy->OnPresentReturned(S_OK);
    rig.proxy->OnPresentReturned(DXGI_ERROR_DEVICE_REMOVED);
    EXPECT_EQ(CountOccurrences(capture.Text(), "removed reason"), 2u) << capture.Text();
}

TEST(DxgiProxyTest, ADeviceRemovedPresentWithoutAD3D12DeviceStillLogsItsHresultOnce) {
    SessionProxyRig rig;
    LogCapture capture("fs25vr_device_removed_no_device_test.log");

    rig.proxy->OnPresentReturned(DXGI_ERROR_DEVICE_REMOVED);
    rig.proxy->OnPresentReturned(DXGI_ERROR_DEVICE_REMOVED);

    EXPECT_EQ(CountOccurrences(capture.Text(), "0x887A0005"), 1u) << capture.Text();
}

TEST(DxgiProxyTest, TheGamesPresentAndPresent1HooksLogADeviceRemovedResultOncePerFailure) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::AFR);
    RemovableDeviceAndQueue gpu(DXGI_ERROR_DEVICE_HUNG);
    rig.runtime->GetDxgiProxy().SetD3D12DeviceAndQueue(gpu.device, gpu.queue);
    LogCapture capture("fs25vr_device_removed_hooks_test.log");

    g_systemPresentResult = DXGI_ERROR_DEVICE_REMOVED;
    EXPECT_EQ(rig.Present(rig.game, 1, 0), DXGI_ERROR_DEVICE_REMOVED);
    EXPECT_EQ(rig.Present(rig.game, 1, 0), DXGI_ERROR_DEVICE_REMOVED);
    const std::string afterPresent = capture.Text();
    EXPECT_EQ(CountOccurrences(afterPresent, "0x887A0005"), 1u) << afterPresent;
    EXPECT_EQ(CountOccurrences(afterPresent, "0x887A0006"), 1u) << afterPresent;

    EXPECT_EQ(rig.Present1(rig.game, 1, 0, nullptr), DXGI_ERROR_DEVICE_REMOVED);
    EXPECT_EQ(capture.Text(), afterPresent) << "Present1 is the same failure";

    g_systemPresentResult = S_OK;
    EXPECT_EQ(rig.Present1(rig.game, 1, 0, nullptr), S_OK);
    g_systemPresentResult = DXGI_ERROR_DEVICE_RESET;
    EXPECT_EQ(rig.Present1(rig.game, 1, 0, nullptr), DXGI_ERROR_DEVICE_RESET);
    EXPECT_EQ(CountOccurrences(capture.Text(), "0x887A0007"), 1u) << capture.Text();
}

TEST(DxgiProxyTest, ASuppressedSubPassPresentBetweenTwoFailingPresentsDoesNotMakeTheFailureLogAgain) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::SequentialDualPass);
    RemovableDeviceAndQueue gpu(DXGI_ERROR_DEVICE_HUNG);
    rig.runtime->GetDxgiProxy().SetD3D12DeviceAndQueue(gpu.device, gpu.queue);
    LogCapture capture("fs25vr_device_removed_sub_pass_test.log");

    g_systemPresentResult = DXGI_ERROR_DEVICE_REMOVED;
    for (int i = 0; i < 6; ++i) {
        rig.Present(rig.game, 1, 0);
    }

    ASSERT_EQ(g_systemPresents.size(), 3u);
    EXPECT_EQ(CountOccurrences(capture.Text(), "removed reason"), 1u) << capture.Text();
}

TEST(DxgiProxyTest, AnotherSwapChainsDeviceRemovedPresentIsNotLogged) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::AFR);
    RemovableDeviceAndQueue gpu(DXGI_ERROR_DEVICE_HUNG);
    rig.runtime->GetDxgiProxy().SetD3D12DeviceAndQueue(gpu.device, gpu.queue);
    LogCapture capture("fs25vr_device_removed_other_chain_test.log");

    g_systemPresentResult = DXGI_ERROR_DEVICE_REMOVED;
    EXPECT_EQ(rig.Present(rig.other, 1, 0), DXGI_ERROR_DEVICE_REMOVED);

    EXPECT_EQ(capture.Text().find("removed reason"), std::string::npos) << capture.Text();
}

TEST(DxgiProxyTest, ASecondSwapChainPresentingBetweenTheGamesAfrFramesLeavesTheEyeOrderAlone) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::AFR);

    EXPECT_EQ(rig.Present(rig.game, 1, 0), S_OK);
    EXPECT_TRUE(rig.openXrManager->GetEyeSwapchain(0).hasCopiedFrame);
    EXPECT_EQ(rig.vrBridge->GetFrameParity(), 1u);
    EXPECT_EQ(rig.Present(rig.other, 1, 0), S_OK);
    EXPECT_EQ(rig.Present1(rig.other, 1, 0, nullptr), S_OK);
    EXPECT_EQ(rig.vrBridge->GetFrameParity(), 1u) << "the game's next frame is still the right eye";
    EXPECT_FALSE(rig.openXrManager->GetEyeSwapchain(1).hasCopiedFrame);
    EXPECT_EQ(rig.openXrManager->GetSubmittedFramePairCount(), 0u);

    EXPECT_EQ(rig.Present(rig.game, 1, 0), S_OK);
    EXPECT_EQ(rig.openXrManager->GetSubmittedFramePairCount(), 1u);
    EXPECT_EQ(rig.vrBridge->GetFrameParity(), 0u);
    EXPECT_EQ(rig.Present(rig.other, 1, 0), S_OK);
    EXPECT_EQ(rig.Present(rig.game, 1, 0), S_OK);
    EXPECT_EQ(rig.vrBridge->GetFrameParity(), 1u);
    EXPECT_EQ(rig.openXrManager->GetSubmittedFramePairCount(), 1u);
}

TEST(DxgiProxyTest, ASecondSwapChainPresentingBetweenTheGamesSubPassesLeavesTheEyeOrderAlone) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::SequentialDualPass);

    EXPECT_EQ(rig.Present(rig.game, 1, 0), S_OK);
    EXPECT_EQ(rig.vrBridge->GetSubPassIndex(), 1u);
    EXPECT_TRUE(g_systemPresents.empty());
    EXPECT_EQ(rig.Present(rig.other, 1, 0), S_OK);
    ASSERT_EQ(g_systemPresents.size(), 1u) << "the other swap chain's Present is not held back by the game's sub-pass";
    EXPECT_EQ(g_systemPresents[0].swapChain, static_cast<const void*>(rig.other));
    EXPECT_EQ(rig.vrBridge->GetSubPassIndex(), 1u) << "the game's next sub-pass is still the right eye";
    EXPECT_EQ(rig.openXrManager->GetSubmittedFramePairCount(), 0u);

    EXPECT_EQ(rig.Present(rig.game, 1, 0), S_OK);
    EXPECT_EQ(rig.vrBridge->GetSubPassIndex(), 0u);
    EXPECT_EQ(rig.openXrManager->GetSubmittedFramePairCount(), 1u);
    ASSERT_EQ(g_systemPresents.size(), 2u);
    EXPECT_EQ(g_systemPresents[1].swapChain, static_cast<const void*>(rig.game));
}

TEST(DxgiProxyTest, ASecondSwapChainsPresentIsStillPassedOnWhileTheDesktopMirrorIsOff) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::AFR);
    rig.vrBridge->SetDesktopMirrorEnabled(false);
    for (int i = 0; i < 2; ++i) {
        rig.Present(rig.game, 1, 0);
    }
    ASSERT_TRUE(rig.runtime->GetDxgiProxy().IsPresentSuppressed());
    const size_t gameRealPresents = g_systemPresents.size();

    rig.Present(rig.other, 1, 0);
    rig.Present1(rig.other, 1, 0, nullptr);

    ASSERT_EQ(g_systemPresents.size(), gameRealPresents + 1);
    EXPECT_EQ(g_systemPresents.back().swapChain, static_cast<const void*>(rig.other));
    ASSERT_EQ(g_systemPresents1.size(), 1u);
    EXPECT_EQ(g_systemPresents1[0].swapChain, static_cast<const void*>(rig.other));
    rig.Present(rig.game, 1, 0);
    EXPECT_EQ(g_systemPresents.size(), gameRealPresents + 1) << "the game's own Presents are still held back";
}

TEST(DxgiProxyTest, ASecondSwapChainsResizeBuffersKeepsTheSizeItAskedFor) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::AFR);
    MirrorWindowController& controller = rig.runtime->GetDxgiProxy().GetWindowController();
    controller.SetTargetRenderResolution(3840, 2160);
    controller.SetWindowClampDirty(false);

    EXPECT_EQ(rig.ResizeBuffers(rig.other, 1280, 720), S_OK);

    ASSERT_EQ(g_systemResizes.size(), 1u);
    EXPECT_EQ(g_systemResizes[0].swapChain, static_cast<const void*>(rig.other));
    EXPECT_EQ(g_systemResizes[0].bufferCount, 2u);
    EXPECT_EQ(g_systemResizes[0].width, 1280u);
    EXPECT_EQ(g_systemResizes[0].height, 720u);
    EXPECT_EQ(g_systemResizes[0].format, DXGI_FORMAT_R8G8B8A8_UNORM);
    EXPECT_EQ(g_systemResizes[0].flags, 0x20u);
    EXPECT_FALSE(controller.IsWindowClampDirty()) << "the game window's clamp is not the other swap chain's business";

    EXPECT_EQ(rig.ResizeBuffers(rig.game, 1280, 720), S_OK);
    ASSERT_EQ(g_systemResizes.size(), 2u);
    EXPECT_EQ(g_systemResizes[1].width, 3840u);
    EXPECT_EQ(g_systemResizes[1].height, 2160u);
    EXPECT_TRUE(controller.IsWindowClampDirty());
}

TEST(DxgiProxyTest, ASecondSwapChainsResizeBuffers1KeepsTheSizeItAskedForAndItsOtherArguments) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::AFR);
    rig.runtime->GetDxgiProxy().GetWindowController().SetTargetRenderResolution(3840, 2160);
    const UINT nodeMask[2] = { 1, 1 };
    IUnknown* queues[2] = { nullptr, nullptr };

    EXPECT_EQ(rig.ResizeBuffers1(rig.other, 640, 480, nodeMask, queues), S_OK);

    ASSERT_EQ(g_systemResizes.size(), 1u);
    EXPECT_EQ(g_systemResizes[0].swapChain, static_cast<const void*>(rig.other));
    EXPECT_EQ(g_systemResizes[0].bufferCount, 3u);
    EXPECT_EQ(g_systemResizes[0].width, 640u);
    EXPECT_EQ(g_systemResizes[0].height, 480u);
    EXPECT_EQ(g_systemResizes[0].flags, 0x40u);
    EXPECT_EQ(g_systemResizes[0].creationNodeMask, nodeMask);
    EXPECT_EQ(g_systemResizes[0].presentQueue, queues);

    EXPECT_EQ(rig.ResizeBuffers1(rig.game, 640, 480, nodeMask, queues), S_OK);
    ASSERT_EQ(g_systemResizes.size(), 2u);
    EXPECT_EQ(g_systemResizes[1].width, 3840u);
    EXPECT_EQ(g_systemResizes[1].height, 2160u);
}

TEST(DxgiProxyTest, ASecondSwapChainsColourSpaceQueriesAndSettingsAreAnsweredByDxgiUnchanged) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::AFR);
    ASSERT_TRUE(rig.runtime->GetDxgiProxy().IsActive());
    LogCapture capture("fs25vr_second_swap_chain_colour_space.log");

    EXPECT_EQ(rig.CheckColorSpaceSupport(rig.game, DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020), 0u);
    EXPECT_EQ(rig.CheckColorSpaceSupport(rig.other, DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020),
              static_cast<UINT>(DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT));
    ASSERT_EQ(g_systemColorSpaceChecks.size(), 2u);
    EXPECT_EQ(g_systemColorSpaceChecks[1].swapChain, static_cast<const void*>(rig.other));
    EXPECT_EQ(g_systemColorSpaceChecks[1].colorSpace, DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020);

    EXPECT_EQ(rig.SetColorSpace1(rig.other, DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709), S_OK);
    ASSERT_EQ(g_systemColorSpaceSets.size(), 1u);
    EXPECT_EQ(g_systemColorSpaceSets[0].swapChain, static_cast<const void*>(rig.other));
    EXPECT_EQ(g_systemColorSpaceSets[0].colorSpace, DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709);
    const std::string log = capture.Text();
    EXPECT_EQ(log.find("Game set swap chain color space"), std::string::npos)
        << "another swap chain's colour space is not the game's:\n" << log;
}

namespace {

__declspec(noinline) HRESULT STDMETHODCALLTYPE RecordingCreateSwapChainForHwnd(
    IDXGIFactory2*, IUnknown*, HWND window, const DXGI_SWAP_CHAIN_DESC1*, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*,
    IDXGIOutput*, IDXGISwapChain1** ppSwapChain) {
    if (g_onSystemCreation) g_onSystemCreation();
    g_windowTheSystemWasAskedFor = window;
    if (ppSwapChain) *ppSwapChain = static_cast<IDXGISwapChain1*>(g_swapChainTheSystemCreates);
    return S_OK;
}

__declspec(noinline) HRESULT STDMETHODCALLTYPE RecordingCreateSwapChain(
    IDXGIFactory*, IUnknown*, DXGI_SWAP_CHAIN_DESC* desc, IDXGISwapChain** ppSwapChain) {
    if (g_onSystemCreation) g_onSystemCreation();
    g_windowTheSystemWasAskedFor = desc ? desc->OutputWindow : nullptr;
    if (ppSwapChain) *ppSwapChain = g_swapChainTheSystemCreates;
    return S_OK;
}

struct CreatingFactory {
    MockFactory2 factory;
    explicit CreatingFactory(DxgiProxy& proxy) {
        factory.vtable[kCreateSwapChainVTableSlot] = reinterpret_cast<void*>(&RecordingCreateSwapChain);
        factory.vtable[kCreateSwapChainForHwndVTableSlot] = reinterpret_cast<void*>(&RecordingCreateSwapChainForHwnd);
        EXPECT_TRUE(proxy.AttachFactory(factory.Get()));
    }
    void CreateForHwnd(IDXGISwapChain* created, HWND window) {
        g_swapChainTheSystemCreates = created;
        IDXGISwapChain1* out = nullptr;
        EXPECT_EQ(DxgiProxy::Intercept_CreateSwapChainForHwnd(
            reinterpret_cast<IDXGIFactory2*>(factory.Get()), nullptr, window, nullptr, nullptr, nullptr, &out), S_OK);
        EXPECT_EQ(static_cast<IDXGISwapChain*>(out), created);
    }
    void Create(IDXGISwapChain* created, HWND window) {
        g_swapChainTheSystemCreates = created;
        DXGI_SWAP_CHAIN_DESC desc{};
        desc.OutputWindow = window;
        desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        IDXGISwapChain* out = nullptr;
        EXPECT_EQ(DxgiProxy::Intercept_CreateSwapChain(factory.Get(), nullptr, &desc, &out), S_OK);
        EXPECT_EQ(out, created);
    }
};

}

TEST(DxgiProxyTest, TheSwapChainTheGameCreatesForItsWindowIsTheGamesAndAnotherWindowsIsNot) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::AFR, false);
    HWND gameWindow = rig.MakeWindow("SecondSwapChainGameWnd");
    HWND otherWindow = rig.MakeWindow("SecondSwapChainOtherWnd");
    CreatingFactory creating(rig.runtime->GetDxgiProxy());

    creating.CreateForHwnd(rig.game, gameWindow);
    creating.CreateForHwnd(rig.other, otherWindow);

    EXPECT_EQ(rig.runtime->GetDxgiProxy().GetWindowController().GetGameHwnd(), gameWindow);
    EXPECT_EQ(g_windowTheSystemWasAskedFor, otherWindow) << "the creation for the other window reached the system";
    rig.Present(rig.other, 1, 0);
    EXPECT_FALSE(rig.openXrManager->GetEyeSwapchain(0).hasCopiedFrame);
    EXPECT_EQ(rig.vrBridge->GetFrameParity(), 0u);
    rig.Present(rig.game, 1, 0);
    EXPECT_TRUE(rig.openXrManager->GetEyeSwapchain(0).hasCopiedFrame);
    EXPECT_EQ(rig.vrBridge->GetFrameParity(), 1u);
}

TEST(DxgiProxyTest, ASwapChainCreatedThroughTheOtherCreationMethodForAnotherWindowIsNotTheGamesEither) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::AFR, false);
    HWND gameWindow = rig.MakeWindow("SecondSwapChainGameWnd2");
    HWND otherWindow = rig.MakeWindow("SecondSwapChainOtherWnd2");
    CreatingFactory creating(rig.runtime->GetDxgiProxy());

    creating.Create(rig.game, gameWindow);
    creating.Create(rig.other, otherWindow);

    EXPECT_EQ(rig.runtime->GetDxgiProxy().GetWindowController().GetGameHwnd(), gameWindow);
    rig.Present(rig.other, 1, 0);
    EXPECT_FALSE(rig.openXrManager->GetEyeSwapchain(0).hasCopiedFrame);
    rig.Present(rig.game, 1, 0);
    EXPECT_TRUE(rig.openXrManager->GetEyeSwapchain(0).hasCopiedFrame);
}

TEST(DxgiProxyTest, ASwapChainCreatedLaterForTheGameWindowReplacesTheGamesSwapChain) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::AFR, false);
    HWND gameWindow = rig.MakeWindow("SecondSwapChainGameWnd3");
    CreatingFactory creating(rig.runtime->GetDxgiProxy());

    creating.CreateForHwnd(rig.game, gameWindow);
    creating.CreateForHwnd(rig.replacement, gameWindow);

    rig.Present(rig.game, 1, 0);
    EXPECT_FALSE(rig.openXrManager->GetEyeSwapchain(0).hasCopiedFrame) << "the old swap chain is no longer the game's";
    rig.Present(rig.replacement, 1, 0);
    EXPECT_TRUE(rig.openXrManager->GetEyeSwapchain(0).hasCopiedFrame);
    EXPECT_EQ(rig.vrBridge->GetFrameParity(), 1u);
}

TEST(DxgiProxyTest, TheFirstSwapChainCreatedThroughTheHookedFactoryIsTakenForTheGamesWhoeverCreatesIt) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::AFR, false);
    HWND firstWindow = rig.MakeWindow("FirstCreationWnd");
    CreatingFactory creating(rig.runtime->GetDxgiProxy());
    ASSERT_EQ(rig.runtime->GetDxgiProxy().GetWindowController().GetGameHwnd(), nullptr);

    creating.CreateForHwnd(rig.other, firstWindow);

    EXPECT_EQ(rig.runtime->GetDxgiProxy().GetWindowController().GetGameHwnd(), firstWindow);
    rig.Present(rig.other, 1, 0);
    EXPECT_TRUE(rig.openXrManager->GetEyeSwapchain(0).hasCopiedFrame);
    EXPECT_EQ(rig.vrBridge->GetFrameParity(), 1u);
}

namespace {

struct CountingSwapChain {
    void** vtable;
    long references = 1;
};

__declspec(noinline) HRESULT STDMETHODCALLTYPE CountingQueryInterface(IUnknown* self, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    if (riid == __uuidof(IDXGISwapChain) || riid == __uuidof(IDXGISwapChain1) || riid == __uuidof(IDXGISwapChain3) ||
        riid == __uuidof(IUnknown)) {
        ++reinterpret_cast<CountingSwapChain*>(self)->references;
        *ppv = self;
        return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
}
__declspec(noinline) ULONG STDMETHODCALLTYPE CountingAddRef(IUnknown* self) {
    return ++reinterpret_cast<CountingSwapChain*>(self)->references;
}
__declspec(noinline) ULONG STDMETHODCALLTYPE CountingRelease(IUnknown* self) {
    return --reinterpret_cast<CountingSwapChain*>(self)->references;
}

}

TEST(DxgiProxyTest, TheProxyHoldsNoReferenceToTheGamesSwapChain) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::AFR, false);
    HWND gameWindow = rig.MakeWindow("SecondSwapChainGameWnd5");
    CreatingFactory creating(rig.runtime->GetDxgiProxy());
    std::vector<void*> countingVTable = rig.vtable;
    countingVTable[0] = reinterpret_cast<void*>(&CountingQueryInterface);
    countingVTable[1] = reinterpret_cast<void*>(&CountingAddRef);
    countingVTable[2] = reinterpret_cast<void*>(&CountingRelease);
    CountingSwapChain created{ countingVTable.data() };

    creating.CreateForHwnd(reinterpret_cast<IDXGISwapChain*>(&created), gameWindow);

    EXPECT_EQ(created.references, 1) << "the game can still destroy the swap chain it created";
}

TEST(DxgiProxyTest, TheGamesSwapChainIsTheSystemObjectTheHooksAreCalledWithNotAWrapperAroundIt) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::AFR, false);
    HWND gameWindow = rig.MakeWindow("SecondSwapChainGameWnd4");
    CreatingFactory creating(rig.runtime->GetDxgiProxy());
    IDXGISwapChain* systemSwapChain = rig.game;
    IDXGISwapChain* wrapperTheGameHolds = rig.other;

    creating.CreateForHwnd(systemSwapChain, gameWindow);

    rig.Present(systemSwapChain, 1, 0);
    EXPECT_TRUE(rig.openXrManager->GetEyeSwapchain(0).hasCopiedFrame);
    ASSERT_EQ(g_systemPresents.size(), 1u);
    EXPECT_EQ(g_systemPresents[0].swapChain, static_cast<const void*>(systemSwapChain));
    EXPECT_EQ(rig.vrBridge->GetFrameParity(), 1u);
    rig.Present(wrapperTheGameHolds, 1, 0);
    EXPECT_EQ(rig.vrBridge->GetFrameParity(), 1u) << "only the system object the hooks were handed is the game's";
}

namespace {

struct BufferedSwapChain {
    void** vtable;
    CountingSwapChain buffer{ nullptr, 1 };
    int getBufferCalls = 0;
    std::vector<void*> bufferVTable = std::vector<void*>(3, nullptr);
    std::vector<void*> ownVTable;

    explicit BufferedSwapChain(const std::vector<void*>& systemVTable) : ownVTable(systemVTable) {
        bufferVTable[0] = reinterpret_cast<void*>(&CountingQueryInterface);
        bufferVTable[1] = reinterpret_cast<void*>(&CountingAddRef);
        bufferVTable[2] = reinterpret_cast<void*>(&CountingRelease);
        buffer.vtable = bufferVTable.data();
        ownVTable[9] = reinterpret_cast<void*>(&BufferedGetBuffer);
        vtable = ownVTable.data();
    }
    IDXGISwapChain* Get() { return reinterpret_cast<IDXGISwapChain*>(this); }

    static HRESULT STDMETHODCALLTYPE BufferedGetBuffer(IDXGISwapChain* self, UINT, REFIID, void** ppv) {
        auto* swapChain = reinterpret_cast<BufferedSwapChain*>(self);
        ++swapChain->getBufferCalls;
        ++swapChain->buffer.references;
        if (ppv) *ppv = &swapChain->buffer;
        return S_OK;
    }
};

}

TEST(DxgiProxyTest, TheOldSwapChainsBackBuffersAreReleasedBeforeTheCreationForTheGameWindowIsPassedOn) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::AFR, false);
    HWND gameWindow = rig.MakeWindow("ReplacedSwapChainGameWnd1");
    CreatingFactory creating(rig.runtime->GetDxgiProxy());
    BufferedSwapChain oldChain(rig.vtable);
    BufferedSwapChain newChain(rig.vtable);
    creating.CreateForHwnd(oldChain.Get(), gameWindow);
    rig.Present(oldChain.Get(), 1, 0);
    ASSERT_EQ(oldChain.buffer.references, 2) << "the Injector holds the back buffer it copied from";

    long referencesWhenTheSystemIsAsked = -1;
    g_onSystemCreation = [&] { referencesWhenTheSystemIsAsked = oldChain.buffer.references; };
    creating.CreateForHwnd(newChain.Get(), gameWindow);
    g_onSystemCreation = nullptr;

    EXPECT_EQ(referencesWhenTheSystemIsAsked, 1) << "the Injector let go of the old back buffer before the creation";
}

TEST(DxgiProxyTest, TheOldSwapChainsBackBuffersAreReleasedBeforeTheOtherCreationMethodIsPassedOnToo) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::AFR, false);
    HWND gameWindow = rig.MakeWindow("ReplacedSwapChainGameWnd2");
    CreatingFactory creating(rig.runtime->GetDxgiProxy());
    BufferedSwapChain oldChain(rig.vtable);
    BufferedSwapChain newChain(rig.vtable);
    creating.Create(oldChain.Get(), gameWindow);
    rig.Present(oldChain.Get(), 1, 0);
    ASSERT_EQ(oldChain.buffer.references, 2);

    long referencesWhenTheSystemIsAsked = -1;
    g_onSystemCreation = [&] { referencesWhenTheSystemIsAsked = oldChain.buffer.references; };
    creating.Create(newChain.Get(), gameWindow);
    g_onSystemCreation = nullptr;

    EXPECT_EQ(referencesWhenTheSystemIsAsked, 1);
}

TEST(DxgiProxyTest, ACreationForAnotherWindowReleasesNoneOfTheGamesBackBuffers) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::AFR, false);
    HWND gameWindow = rig.MakeWindow("ReplacedSwapChainGameWnd3");
    HWND otherWindow = rig.MakeWindow("ReplacedSwapChainOtherWnd3");
    CreatingFactory creating(rig.runtime->GetDxgiProxy());
    BufferedSwapChain gameChain(rig.vtable);
    BufferedSwapChain otherChain(rig.vtable);
    creating.CreateForHwnd(gameChain.Get(), gameWindow);
    rig.Present(gameChain.Get(), 1, 0);
    ASSERT_EQ(gameChain.buffer.references, 2);

    long referencesAtHwndCreation = -1;
    g_onSystemCreation = [&] { referencesAtHwndCreation = gameChain.buffer.references; };
    creating.CreateForHwnd(otherChain.Get(), otherWindow);
    long referencesAtPlainCreation = -1;
    g_onSystemCreation = [&] { referencesAtPlainCreation = gameChain.buffer.references; };
    creating.Create(otherChain.Get(), otherWindow);
    g_onSystemCreation = nullptr;

    EXPECT_EQ(referencesAtHwndCreation, 2) << "the game's swap chain carries on with the buffers it has";
    EXPECT_EQ(referencesAtPlainCreation, 2);
    const int getBufferCallsBefore = gameChain.getBufferCalls;
    rig.Present(gameChain.Get(), 1, 0);
    EXPECT_EQ(gameChain.getBufferCalls, getBufferCallsBefore) << "its cached back buffer is still the one it copies from";
}

TEST(DxgiProxyTest, AfterAReplacementAfrCarriesOnWithTheNewSwapChainsBuffersAndSubmitsTheEyePairs) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::AFR, false);
    HWND gameWindow = rig.MakeWindow("ReplacedSwapChainGameWnd4");
    CreatingFactory creating(rig.runtime->GetDxgiProxy());
    BufferedSwapChain oldChain(rig.vtable);
    BufferedSwapChain newChain(rig.vtable);
    creating.CreateForHwnd(oldChain.Get(), gameWindow);
    rig.Present(oldChain.Get(), 1, 0);
    EXPECT_EQ(rig.vrBridge->GetFrameParity(), 1u);

    creating.CreateForHwnd(newChain.Get(), gameWindow);

    rig.Present(newChain.Get(), 1, 0);
    EXPECT_EQ(rig.openXrManager->GetSubmittedFramePairCount(), 1u);
    EXPECT_EQ(rig.vrBridge->GetFrameParity(), 0u);
    EXPECT_EQ(newChain.getBufferCalls, 1) << "the new swap chain's own back buffer is what is copied";
    EXPECT_EQ(newChain.buffer.references, 2);
    rig.Present(newChain.Get(), 1, 0);
    rig.Present(newChain.Get(), 1, 0);
    EXPECT_EQ(rig.openXrManager->GetSubmittedFramePairCount(), 2u);
    EXPECT_EQ(oldChain.buffer.references, 1) << "nothing of the old swap chain is kept";
    EXPECT_EQ(oldChain.getBufferCalls, 1);
    ASSERT_EQ(g_systemPresents.size(), 4u) << "every AFR Present reaches DXGI while the mirror shows";
    EXPECT_EQ(g_systemPresents[3].swapChain, static_cast<const void*>(newChain.Get()));
}

TEST(DxgiProxyTest, AfterAReplacementSequentialDualPassCarriesOnWithTheNewSwapChainsBuffersAndSubmitsTheEyePairs) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::SequentialDualPass, false);
    HWND gameWindow = rig.MakeWindow("ReplacedSwapChainGameWnd5");
    CreatingFactory creating(rig.runtime->GetDxgiProxy());
    BufferedSwapChain oldChain(rig.vtable);
    BufferedSwapChain newChain(rig.vtable);
    creating.CreateForHwnd(oldChain.Get(), gameWindow);
    rig.Present(oldChain.Get(), 1, 0);
    EXPECT_EQ(rig.vrBridge->GetSubPassIndex(), 1u);

    creating.CreateForHwnd(newChain.Get(), gameWindow);

    rig.Present(newChain.Get(), 1, 0);
    EXPECT_EQ(rig.openXrManager->GetSubmittedFramePairCount(), 1u);
    EXPECT_EQ(rig.vrBridge->GetSubPassIndex(), 0u);
    ASSERT_EQ(g_systemPresents.size(), 1u);
    EXPECT_EQ(g_systemPresents[0].swapChain, static_cast<const void*>(newChain.Get()));
    EXPECT_EQ(newChain.getBufferCalls, 1);
    rig.Present(newChain.Get(), 1, 0);
    rig.Present(newChain.Get(), 1, 0);
    EXPECT_EQ(rig.openXrManager->GetSubmittedFramePairCount(), 2u);
    EXPECT_EQ(oldChain.buffer.references, 1);
}

TEST(DxgiProxyTest, ASwapChainCreatedAtTheOldOnesAddressDoesNotInheritTheOldBackBuffers) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::AFR, false);
    HWND gameWindow = rig.MakeWindow("ReplacedSwapChainGameWnd6");
    CreatingFactory creating(rig.runtime->GetDxgiProxy());
    BufferedSwapChain chain(rig.vtable);
    creating.CreateForHwnd(chain.Get(), gameWindow);
    rig.Present(chain.Get(), 1, 0);
    ASSERT_EQ(chain.getBufferCalls, 1);

    g_onSystemCreation = [&] { chain.buffer.references = 1; };
    creating.CreateForHwnd(chain.Get(), gameWindow);
    g_onSystemCreation = nullptr;

    rig.Present(chain.Get(), 1, 0);
    EXPECT_EQ(chain.getBufferCalls, 2) << "the new swap chain's back buffers are fetched, not the cached old ones";
}

namespace {

class SessionRefusingOpenXrRuntime : public FakeOpenXrRuntime {
public:
    uint32_t createSessionCalls = 0;
    LUID requiredAdapter{ 0x1234, 0x5678 };

    XrResult GetD3D12GraphicsRequirementsKHR(XrInstance instance, XrSystemId systemId,
                                             XrGraphicsRequirementsD3D12KHR* reqs) override {
        const XrResult result = FakeOpenXrRuntime::GetD3D12GraphicsRequirementsKHR(instance, systemId, reqs);
        if (reqs) reqs->adapterLuid = requiredAdapter;
        return result;
    }
    XrResult CreateSession(XrInstance, const XrSessionCreateInfo*, XrSession*) override {
        ++createSessionCalls;
        return XR_ERROR_GRAPHICS_DEVICE_INVALID;
    }
};

struct RefusedSessionRig {
    std::shared_ptr<SessionRefusingOpenXrRuntime> runtime = std::make_shared<SessionRefusingOpenXrRuntime>();
    std::shared_ptr<OpenXrManager> openXrManager = std::make_shared<OpenXrManager>(runtime);
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    HWND window = nullptr;
    RECT windowRect{};
    MockFactory2 factory;
    std::unique_ptr<InjectorRuntime> injector;

    explicit RefusedSessionRig(bool runtimeNeedsTheGamesAdapter = false) {
        g_systemCreationRequest = {};
        ComPtr<IDXGIFactory4> dxgiFactory;
        ComPtr<IDXGIAdapter> warp;
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&dxgiFactory))) || FAILED(dxgiFactory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) ||
            FAILED(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)))) {
            return;
        }
        D3D12_COMMAND_QUEUE_DESC direct{ D3D12_COMMAND_LIST_TYPE_DIRECT };
        if (FAILED(device->CreateCommandQueue(&direct, IID_PPV_ARGS(&queue)))) return;
        if (runtimeNeedsTheGamesAdapter) runtime->requiredAdapter = device->GetAdapterLuid();

        window = CreateWindowA("STATIC", "RefusedSessionGameWnd", WS_OVERLAPPEDWINDOW, 50, 50, 4000, 3000,
                               nullptr, nullptr, nullptr, nullptr);
        GetWindowRect(window, &windowRect);
        EXPECT_TRUE(openXrManager->Initialize());
        EXPECT_TRUE(openXrManager->IsActive());
        injector = MakeRuntime(openXrManager);
        factory.vtable[kCreateSwapChainVTableSlot] = reinterpret_cast<void*>(&DescRecordingCreateSwapChain);
        factory.vtable[kCreateSwapChainForHwndVTableSlot] = reinterpret_cast<void*>(&DescRecordingCreateSwapChainForHwnd);
        EXPECT_TRUE(Proxy().AttachFactory(factory.Get()));
    }
    ~RefusedSessionRig() {
        if (injector) Proxy().DetachAll();
        injector.reset();
        if (window) DestroyWindow(window);
    }
    bool Ready() const { return injector != nullptr; }
    DxgiProxy& Proxy() { return injector->GetDxgiProxy(); }

    HRESULT CreateForHwnd() {
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = 3840;
        desc.Height = 2160;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferCount = 2;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        desc.Scaling = DXGI_SCALING_NONE;
        DXGI_SWAP_CHAIN_FULLSCREEN_DESC fullscreenDesc{};
        fullscreenDesc.Windowed = FALSE;
        IDXGISwapChain1* out = nullptr;
        return DxgiProxy::Intercept_CreateSwapChainForHwnd(reinterpret_cast<IDXGIFactory2*>(factory.Get()), queue.Get(),
                                                           window, &desc, &fullscreenDesc, nullptr, &out);
    }
    HRESULT Create() {
        DXGI_SWAP_CHAIN_DESC desc{};
        desc.BufferDesc.Width = 3840;
        desc.BufferDesc.Height = 2160;
        desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferCount = 2;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        desc.OutputWindow = window;
        desc.Windowed = FALSE;
        IDXGISwapChain* out = nullptr;
        return DxgiProxy::Intercept_CreateSwapChain(factory.Get(), queue.Get(), &desc, &out);
    }

    void ExpectWindowUntouched() {
        RECT now{};
        GetWindowRect(window, &now);
        EXPECT_EQ(now.left, windowRect.left);
        EXPECT_EQ(now.top, windowRect.top);
        EXPECT_EQ(now.right - now.left, windowRect.right - windowRect.left) << "no window clamp";
        EXPECT_EQ(now.bottom - now.top, windowRect.bottom - windowRect.top) << "no window clamp";
        EXPECT_FALSE(Proxy().GetWindowController().IsWindowSubclassed());
    }
};

}

TEST(DxgiProxyTest, ARefusedSessionLeavesTheGamesCreateSwapChainForHwndAsTheGameAskedAndEntersPassThrough) {
    RefusedSessionRig rig;
    if (!rig.Ready()) GTEST_SKIP() << "no WARP D3D12 device";

    EXPECT_EQ(rig.CreateForHwnd(), S_OK);

    EXPECT_EQ(rig.runtime->createSessionCalls, 1u) << "the session was attempted with the game's device";
    EXPECT_TRUE(rig.openXrManager->IsPassThrough());
    EXPECT_FALSE(rig.Proxy().IsActive());
    ASSERT_EQ(g_systemCreationRequest.calls, 1);
    EXPECT_EQ(g_systemCreationRequest.desc1.Width, 3840u);
    EXPECT_EQ(g_systemCreationRequest.desc1.Height, 2160u);
    EXPECT_EQ(g_systemCreationRequest.desc1.Scaling, DXGI_SCALING_NONE) << "scaling as the game asked";
    ASSERT_TRUE(g_systemCreationRequest.hadFullscreenDesc);
    EXPECT_TRUE(g_systemCreationRequest.fullscreenDesc.Windowed == FALSE) << "fullscreen as the game asked";
    EXPECT_EQ(rig.Proxy().GetWindowController().GetTargetRenderWidth(), 0u) << "no Render Resolution recorded";
    EXPECT_EQ(rig.Proxy().GetWindowController().GetTargetRenderHeight(), 0u);
    rig.ExpectWindowUntouched();
}

TEST(DxgiProxyTest, ARefusedSessionLeavesTheGamesCreateSwapChainAsTheGameAskedAndEntersPassThrough) {
    RefusedSessionRig rig;
    if (!rig.Ready()) GTEST_SKIP() << "no WARP D3D12 device";

    EXPECT_EQ(rig.Create(), S_OK);

    EXPECT_EQ(rig.runtime->createSessionCalls, 1u);
    EXPECT_TRUE(rig.openXrManager->IsPassThrough());
    EXPECT_FALSE(rig.Proxy().IsActive());
    ASSERT_EQ(g_systemCreationRequest.calls, 1);
    EXPECT_TRUE(g_systemCreationRequest.desc.Windowed == FALSE) << "fullscreen as the game asked";
    EXPECT_EQ(g_systemCreationRequest.desc.BufferDesc.Width, 3840u);
    EXPECT_EQ(g_systemCreationRequest.desc.BufferDesc.Height, 2160u);
    EXPECT_EQ(rig.Proxy().GetWindowController().GetTargetRenderWidth(), 0u) << "no Render Resolution recorded";
    rig.ExpectWindowUntouched();
}

TEST(DxgiProxyTest, AfterARefusedSessionTheDisplaysHdrIsNoLongerHiddenFromTheGame) {
    RefusedSessionRig rig;
    if (!rig.Ready()) GTEST_SKIP() << "no WARP D3D12 device";
    std::vector<void*> vtable(29, nullptr);
    vtable[0] = reinterpret_cast<void*>(&MockOutput6QI);
    vtable[1] = reinterpret_cast<void*>(&MockAddRef);
    vtable[2] = reinterpret_cast<void*>(&MockRelease);
    vtable[kOutputGetDesc1VTableSlot] = reinterpret_cast<void*>(&MockOutputGetDesc1);
    MockComObject mockOutput{ vtable.data() };
    auto output6 = reinterpret_cast<IDXGIOutput6*>(&mockOutput);
    ASSERT_TRUE(rig.Proxy().AttachOutput(reinterpret_cast<IDXGIOutput*>(&mockOutput)));
    auto pfnGetDesc1 = reinterpret_cast<HRESULT(STDMETHODCALLTYPE*)(IDXGIOutput6*, DXGI_OUTPUT_DESC1*)>(
        vtable[kOutputGetDesc1VTableSlot]);
    DXGI_OUTPUT_DESC1 desc{};
    ASSERT_EQ(pfnGetDesc1(output6, &desc), S_OK);
    ASSERT_EQ(desc.ColorSpace, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709) << "hidden while VR is active";

    EXPECT_EQ(rig.CreateForHwnd(), S_OK);

    EXPECT_EQ(pfnGetDesc1(output6, &desc), S_OK);
    EXPECT_EQ(desc.ColorSpace, DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020) << "the display's HDR comes through";
}

TEST(DxgiProxyTest, ARefusedSessionLogsOneErrorLineWithTheResultAndPassThroughMode) {
    RefusedSessionRig rig;
    if (!rig.Ready()) GTEST_SKIP() << "no WARP D3D12 device";
    LogCapture capture("fs25vr_refused_session_test.log");

    rig.CreateForHwnd();

    const std::string log = capture.Text();
    size_t errorLines = 0;
    std::string errorLine;
    std::istringstream lines(log);
    for (std::string line; std::getline(lines, line);) {
        if (line.find("[ERROR]") != std::string::npos) {
            ++errorLines;
            errorLine = line;
        }
    }
    EXPECT_EQ(errorLines, 1u) << log;
    EXPECT_NE(errorLine.find("session"), std::string::npos) << errorLine;
    EXPECT_NE(errorLine.find("result " + std::to_string(XR_ERROR_GRAPHICS_DEVICE_INVALID)), std::string::npos) << errorLine;
    EXPECT_NE(errorLine.find("Continuing in Pass-Through Mode"), std::string::npos) << errorLine;
}

TEST(DxgiProxyTest, ARefusedSessionIsNotAttemptedAgainOnLaterPresentsOrSwapChains) {
    RefusedSessionRig rig;
    if (!rig.Ready()) GTEST_SKIP() << "no WARP D3D12 device";
    rig.CreateForHwnd();
    ASSERT_EQ(rig.runtime->createSessionCalls, 1u);

    for (int i = 0; i < 3; ++i) rig.Proxy().OnPresent(nullptr, 1, 0);
    rig.CreateForHwnd();
    rig.Proxy().SetD3D12DeviceAndQueue(rig.device.Get(), rig.queue.Get());

    EXPECT_EQ(rig.runtime->createSessionCalls, 1u);
    EXPECT_TRUE(rig.openXrManager->IsPassThrough());
}

TEST(DxgiProxyTest, WhenTheRuntimeNeedsAnotherAdapterThanTheGamesAWarningNamesBothAndTheSessionIsStillAttempted) {
    RefusedSessionRig rig;  // the runtime names LUID 0x5678:0x1234, which no adapter has; the game renders on WARP
    if (!rig.Ready()) GTEST_SKIP() << "no WARP D3D12 device";
    LogCapture capture("fs25vr_refused_session_adapter_test.log");

    rig.CreateForHwnd();

    const std::string log = capture.Text();
    std::string warning;
    std::istringstream lines(log);
    for (std::string line; std::getline(lines, line);) {
        if (line.find("[WARN]") != std::string::npos && line.find("GPU") != std::string::npos) warning = line;
    }
    ASSERT_FALSE(warning.empty()) << log;
    EXPECT_NE(warning.find("LUID 0x5678:0x1234"), std::string::npos) << "the runtime's adapter, by LUID: " << warning;
    EXPECT_NE(warning.find("Microsoft Basic Render Driver"), std::string::npos) << "the game's adapter, by name: " << warning;
    EXPECT_NE(warning.find("the headset must be on the GPU the game renders on"), std::string::npos) << warning;
    EXPECT_EQ(rig.runtime->createSessionCalls, 1u) << "the runtime decides";
    EXPECT_LT(log.find(warning), log.find("refused to create the session")) << "the warning comes before the attempt";
}

TEST(DxgiProxyTest, WhenTheRuntimeNeedsTheGamesAdapterThereIsNoAdapterWarning) {
    RefusedSessionRig rig(true);
    if (!rig.Ready()) GTEST_SKIP() << "no WARP D3D12 device";
    LogCapture capture("fs25vr_refused_session_adapter_test.log");

    rig.CreateForHwnd();

    const std::string log = capture.Text();
    EXPECT_EQ(log.find("the headset must be on the GPU"), std::string::npos) << log;
    EXPECT_EQ(rig.runtime->createSessionCalls, 1u);
}

TEST(DxgiProxyTest, PresentAndPresent1WithDxgiPresentTestForwardStraightThroughWithoutVrWork) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::SequentialDualPass);
    const uint32_t waitBefore = rig.dispatch->waitFrameCalls;
    const uint32_t beginBefore = rig.dispatch->beginFrameCalls;
    const uint32_t endBefore = rig.dispatch->endFrameCalls;

    EXPECT_EQ(rig.Present(rig.game, 2, DXGI_PRESENT_TEST), S_OK);
    ASSERT_EQ(g_systemPresents.size(), 1u);
    EXPECT_EQ(g_systemPresents[0].syncInterval, 2u);
    EXPECT_EQ(g_systemPresents[0].flags, static_cast<UINT>(DXGI_PRESENT_TEST));
    EXPECT_FALSE(rig.openXrManager->GetEyeSwapchain(0).hasCopiedFrame);
    EXPECT_EQ(rig.vrBridge->GetSubPassIndex(), 0u);
    EXPECT_EQ(rig.vrBridge->GetFrameParity(), 0u);
    EXPECT_EQ(rig.dispatch->waitFrameCalls, waitBefore);
    EXPECT_EQ(rig.dispatch->beginFrameCalls, beginBefore);
    EXPECT_EQ(rig.dispatch->endFrameCalls, endBefore);

    DXGI_PRESENT_PARAMETERS params{};
    EXPECT_EQ(rig.Present1(rig.game, 3, DXGI_PRESENT_TEST | DXGI_PRESENT_DO_NOT_WAIT, &params), S_OK);
    ASSERT_EQ(g_systemPresents1.size(), 1u);
    EXPECT_EQ(g_systemPresents1[0].syncInterval, 3u);
    EXPECT_EQ(g_systemPresents1[0].flags, static_cast<UINT>(DXGI_PRESENT_TEST | DXGI_PRESENT_DO_NOT_WAIT));
    EXPECT_EQ(g_systemPresents1[0].params, &params);
    EXPECT_FALSE(rig.openXrManager->GetEyeSwapchain(0).hasCopiedFrame);
    EXPECT_EQ(rig.vrBridge->GetSubPassIndex(), 0u);
    EXPECT_EQ(rig.dispatch->waitFrameCalls, waitBefore);
    EXPECT_EQ(rig.dispatch->beginFrameCalls, beginBefore);

    EXPECT_EQ(rig.Present(rig.game, 1, 0), S_OK);
    EXPECT_EQ(rig.vrBridge->GetSubPassIndex(), 1u);
    EXPECT_EQ(rig.Present(rig.game, 1, DXGI_PRESENT_TEST), S_OK);
    EXPECT_EQ(g_systemPresents.size(), 2u);
    EXPECT_EQ(rig.vrBridge->GetSubPassIndex(), 1u);
    EXPECT_EQ(rig.Present(rig.game, 1, 0), S_OK);
    EXPECT_EQ(rig.openXrManager->GetSubmittedFramePairCount(), 1u);
    EXPECT_EQ(rig.vrBridge->GetSubPassIndex(), 0u);
}

TEST(DxgiProxyTest, EnteringPassThroughModeImmediatelyReleasesCachedBackBuffers) {
    GameAndOtherSwapChainRig rig(VRRenderingMode::AFR, false);
    HWND gameWindow = rig.MakeWindow("PassThroughReleaseWnd");
    CreatingFactory creating(rig.runtime->GetDxgiProxy());
    BufferedSwapChain chain(rig.vtable);
    creating.CreateForHwnd(chain.Get(), gameWindow);

    rig.Present(chain.Get(), 1, 0);
    ASSERT_EQ(chain.buffer.references, 2);

    rig.dispatch->events.PushSessionState(XR_SESSION_STATE_LOSS_PENDING);
    rig.Present(chain.Get(), 1, 0);

    ASSERT_TRUE(rig.openXrManager->IsPassThrough());
    EXPECT_EQ(chain.buffer.references, 1);
}

namespace {

class MultiFormatOpenXrDispatch : public MockActiveOpenXrDispatch {
public:
    std::vector<int64_t> formats{ DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM };

    XrResult EnumerateSwapchainFormats(XrSession, uint32_t capacity, uint32_t* count, int64_t* out) override {
        if (count) *count = static_cast<uint32_t>(formats.size());
        if (capacity >= formats.size() && out) {
            std::copy(formats.begin(), formats.end(), out);
        }
        return XR_SUCCESS;
    }
};

}

TEST(DxgiProxyTest, ResizeBuffersValidatesNewFormatAgainstRuntimeAndExistingEyeSwapchains) {
    {
        GameAndOtherSwapChainRig rig(VRRenderingMode::AFR);
        rig.runtime->GetWindowController().SetTargetRenderResolution(3840, 2160);
        ASSERT_TRUE(rig.openXrManager->IsActive());

        EXPECT_EQ(rig.game->ResizeBuffers(2, 1280, 720, DXGI_FORMAT_R16G16B16A16_FLOAT, 0), S_OK);
        EXPECT_TRUE(rig.openXrManager->IsPassThrough());
        EXPECT_FALSE(rig.openXrManager->HasSession());
        ASSERT_EQ(g_systemResizes.size(), 1u);
        EXPECT_EQ(g_systemResizes[0].width, 1280u);
        EXPECT_EQ(g_systemResizes[0].height, 720u);
    }

    {
        auto dispatch = std::make_shared<MultiFormatOpenXrDispatch>();
        auto openXrManager = std::make_shared<OpenXrManager>(dispatch);
        ASSERT_TRUE(openXrManager->Initialize());
        ASSERT_TRUE(openXrManager->CreateSession());
        ASSERT_TRUE(openXrManager->CreateTrackingSpaces());
        ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080, DXGI_FORMAT_R8G8B8A8_UNORM));
        auto vrBridge = std::make_shared<VRBridge>(openXrManager, nullptr);
        vrBridge->PerformHandshake();
        auto runtime = MakeRuntime(openXrManager, vrBridge);

        std::vector<void*> vtable(41, nullptr);
        vtable[0] = reinterpret_cast<void*>(&MockSwapChain3QI);
        vtable[1] = reinterpret_cast<void*>(&MockAddRef);
        vtable[2] = reinterpret_cast<void*>(&MockRelease);
        vtable[7] = reinterpret_cast<void*>(&MockGetDevice);
        vtable[kPresentVTableSlot] = reinterpret_cast<void*>(&RecordingPresent);
        vtable[9] = reinterpret_cast<void*>(&MockGetBuffer);
        vtable[12] = reinterpret_cast<void*>(&MockGetDesc);
        vtable[kResizeBuffersVTableSlot] = reinterpret_cast<void*>(&RecordingResizeBuffers);
        vtable[kResizeBuffers1VTableSlot] = reinterpret_cast<void*>(&RecordingResizeBuffers1);
        MockComObject scObj{ vtable.data() };
        auto* sc3 = reinterpret_cast<IDXGISwapChain3*>(&scObj);
        ASSERT_TRUE(runtime->GetDxgiProxy().AttachSwapChain(sc3));

        EXPECT_EQ(sc3->ResizeBuffers(2, 1920, 1080, DXGI_FORMAT_UNKNOWN, 0), S_OK);
        EXPECT_TRUE(openXrManager->IsActive());
        EXPECT_TRUE(openXrManager->HasEyeSwapchains());

        EXPECT_EQ(sc3->ResizeBuffers(2, 1920, 1080, DXGI_FORMAT_B8G8R8A8_UNORM, 0), S_OK);
        EXPECT_TRUE(openXrManager->IsActive());
        EXPECT_FALSE(openXrManager->HasEyeSwapchains());

        ASSERT_TRUE(openXrManager->CreateEyeSwapchains(1920, 1080, DXGI_FORMAT_B8G8R8A8_UNORM));
        const UINT nodeMask[2] = { 1, 1 };
        IUnknown* queues[2] = { nullptr, nullptr };
        EXPECT_EQ(sc3->ResizeBuffers1(2, 1920, 1080, DXGI_FORMAT_R8G8B8A8_UNORM, 0, nodeMask, queues), S_OK);
        EXPECT_TRUE(openXrManager->IsActive());
        EXPECT_FALSE(openXrManager->HasEyeSwapchains());

        EXPECT_EQ(sc3->ResizeBuffers1(2, 1920, 1080, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, nodeMask, queues), S_OK);
        EXPECT_TRUE(openXrManager->IsPassThrough());
        runtime->GetDxgiProxy().DetachAll();
    }
}

}



#include <gtest/gtest.h>
#include "core/injector_version.h"
#include "fidelityfx/fidelityfx_interceptor.h"
#include "luacode.h"
#include "luau/vr_bridge.h"
#include "ngx/ngx_interceptor.h"
#include <memory>
#include <string>

namespace {

int RunLuau(lua_State* L, const std::string& code) {
    size_t bytecodeSize = 0;
    char* bytecode = luau_compile(code.c_str(), code.length(), nullptr, &bytecodeSize);
    if (!bytecode) return -1;
    const int loadResult = luau_load(L, "=upscaler_status_chunk", bytecode, bytecodeSize, 0);
    free(bytecode);
    if (loadResult != 0) return loadResult;
    return lua_pcall(L, 0, 0, 0);
}

__declspec(noinline) fs25vr::NVSDK_NGX_Result DummyNgxCreate(ID3D12GraphicsCommandList*, fs25vr::NVSDK_NGX_Feature,
                                                             fs25vr::NVSDK_NGX_Parameter*,
                                                             fs25vr::NVSDK_NGX_Handle** out) {
    *out = new fs25vr::NVSDK_NGX_Handle();
    return fs25vr::NVSDK_NGX_Result_Success;
}

__declspec(noinline) fs25vr::NVSDK_NGX_Result DummyNgxRelease(fs25vr::NVSDK_NGX_Handle* handle) {
    delete handle;
    return fs25vr::NVSDK_NGX_Result_Success;
}

__declspec(noinline) fs25vr::NVSDK_NGX_Result DummyNgxEvaluate(ID3D12GraphicsCommandList*,
                                                               const fs25vr::NVSDK_NGX_Handle*,
                                                               const fs25vr::NVSDK_NGX_Parameter*,
                                                               fs25vr::PFN_NVSDK_NGX_ProgressCallback) {
    return fs25vr::NVSDK_NGX_Result_Success;
}

__declspec(noinline) fs25vr::ffxReturnCode_t DummyFfxCreate(fs25vr::ffxContext* ctx,
                                                            fs25vr::ffxCreateContextDescHeader*,
                                                            const fs25vr::ffxAllocationCallbacks*) {
    *ctx = reinterpret_cast<fs25vr::ffxContext>(static_cast<uintptr_t>(2));
    return fs25vr::FFX_API_RETURN_OK;
}

__declspec(noinline) fs25vr::ffxReturnCode_t DummyFfxDestroy(fs25vr::ffxContext* ctx,
                                                             const fs25vr::ffxAllocationCallbacks*) {
    *ctx = nullptr;
    return fs25vr::FFX_API_RETURN_OK;
}

fs25vr::NVSDK_NGX_Handle* StartDlss() {
    fs25vr::NgxParameterImpl params;
    params.Set(fs25vr::NVSDK_NGX_Parameter_Width, 1920u);
    params.Set(fs25vr::NVSDK_NGX_Parameter_Height, 1080u);
    fs25vr::NVSDK_NGX_Handle* handle = nullptr;
    DummyNgxCreate(nullptr, fs25vr::NVSDK_NGX_Feature_SuperSampling, &params, &handle);
    return handle;
}

fs25vr::ffxContext StartFsr3() {
    fs25vr::ffxCreateContextDescUpscale desc{};
    desc.header.type = fs25vr::FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
    desc.maxRenderSize = {1280, 1440};
    desc.maxUpscaleSize = {2560, 2880};
    fs25vr::ffxContext context = nullptr;
    fs25vr::PFN_ffxCreateContext volatile create = &DummyFfxCreate;
    create(&context, &desc.header, nullptr);
    return context;
}

void StopFsr3(fs25vr::ffxContext context) {
    fs25vr::PFN_ffxDestroyContext volatile destroy = &DummyFfxDestroy;
    destroy(&context, nullptr);
}

class UpscalerStatusTest : public ::testing::Test {
protected:
    lua_State* L = nullptr;

    void SetUp() override {
        L = luaL_newstate();
        luaL_openlibs(L);
    }

    void TearDown() override {
        if (L) lua_close(L);
    }

    int Run(const std::string& code) { return RunLuau(L, code); }
};

}

TEST_F(UpscalerStatusTest, NeitherUpscalerSeenReportsNoneWithNoCorrectionState) {
    auto ngx = std::make_shared<fs25vr::NgxInterceptor>();
    auto ffx = std::make_shared<fs25vr::FidelityFxInterceptor>();
    fs25vr::VRBridge bridge(nullptr, ngx, std::string(fs25vr::kInjectorVersion), ffx);
    ASSERT_TRUE(bridge.Inject(L));

    EXPECT_EQ(Run(R"(
        local status = VRBridge.getUpscalerStatus()
        assert(type(status) == "table", "a table is returned")
        assert(status.upscaler == "none", tostring(status.upscaler))
        assert(status.mvCorrection == nil, "no correction state")
        assert(status.mvCorrectionReason == nil, "no reason")
        assert(status.autoNear == nil, "no estimate")
    )"), 0);
}

TEST_F(UpscalerStatusTest, WithoutAnyInterceptorTheUpscalerIsNone) {
    fs25vr::VRBridge bridge(nullptr, nullptr);
    ASSERT_TRUE(bridge.Inject(L));

    EXPECT_EQ(Run(R"(
        local status = VRBridge.getUpscalerStatus()
        assert(status.upscaler == "none", tostring(status.upscaler))
        assert(status.mvCorrection == nil)
    )"), 0);
}

TEST_F(UpscalerStatusTest, AnAttachedDlssReportsItsCorrectionAsActive) {
    auto ngx = std::make_shared<fs25vr::NgxInterceptor>();
    fs25vr::VRBridge bridge(nullptr, ngx);
    ASSERT_TRUE(bridge.Inject(L));
    ASSERT_TRUE(ngx->AttachDirect(&DummyNgxCreate, &DummyNgxRelease, &DummyNgxEvaluate));
    fs25vr::NVSDK_NGX_Handle* dlss = StartDlss();
    ngx->SetMvFixEnabled(true);

    EXPECT_EQ(Run(R"(
        local status = VRBridge.getUpscalerStatus()
        assert(status.upscaler == "DLSS", tostring(status.upscaler))
        assert(status.mvCorrection == "active", tostring(status.mvCorrection))
        assert(status.mvCorrectionReason == nil, "an active correction has no reason")
        assert(status.autoNear == nil, "no estimate before the first solution")
    )"), 0);
    DummyNgxRelease(dlss);
    ngx->DetachAll();
}

TEST_F(UpscalerStatusTest, ACorrectionTurnedOffByTheUserReadsDisabledWithThatReason) {
    auto ngx = std::make_shared<fs25vr::NgxInterceptor>();
    fs25vr::VRBridge bridge(nullptr, ngx);
    ASSERT_TRUE(bridge.Inject(L));
    ASSERT_TRUE(ngx->AttachDirect(&DummyNgxCreate, &DummyNgxRelease, &DummyNgxEvaluate));
    fs25vr::NVSDK_NGX_Handle* dlss = StartDlss();
    ngx->SetMvFixEnabled(false);

    EXPECT_EQ(Run(R"(
        local status = VRBridge.getUpscalerStatus()
        assert(status.upscaler == "DLSS", tostring(status.upscaler))
        assert(status.mvCorrection == "disabled", tostring(status.mvCorrection))
        assert(status.mvCorrectionReason == "turned off with vrDlssMvFix", tostring(status.mvCorrectionReason))
    )"), 0);
    DummyNgxRelease(dlss);
    ngx->DetachAll();
}

TEST_F(UpscalerStatusTest, AnAttachedFsr3ReportsItsOwnCorrectionState) {
    auto ffx = std::make_shared<fs25vr::FidelityFxInterceptor>();
    fs25vr::VRBridge bridge(nullptr, nullptr, std::string(fs25vr::kInjectorVersion), ffx);
    ASSERT_TRUE(bridge.Inject(L));
    ASSERT_TRUE(ffx->AttachDirect(&DummyFfxCreate, &DummyFfxDestroy));
    fs25vr::ffxContext fsr3 = StartFsr3();
    ffx->SetMvFixEnabled(true);

    EXPECT_EQ(Run(R"(
        local status = VRBridge.getUpscalerStatus()
        assert(status.upscaler == "FSR3", tostring(status.upscaler))
        assert(status.mvCorrection == "active", tostring(status.mvCorrection))
        assert(status.mvCorrectionReason == nil)
        assert(status.autoNear == nil, "FSR3 has no auto-near estimate")
    )"), 0);

    ffx->SetMvFixEnabled(false);
    EXPECT_EQ(Run(R"(
        local status = VRBridge.getUpscalerStatus()
        assert(status.upscaler == "FSR3", tostring(status.upscaler))
        assert(status.mvCorrection == "disabled", tostring(status.mvCorrection))
        assert(status.mvCorrectionReason == "turned off with vrDlssMvFix", tostring(status.mvCorrectionReason))
    )"), 0);
    StopFsr3(fsr3);
    ffx->DetachAll();
}

TEST_F(UpscalerStatusTest, AGcDueCallKeepsTheCollectorOffDuringTheCallAndRunningAfter) {
    auto ngx = std::make_shared<fs25vr::NgxInterceptor>();
    fs25vr::VRBridge bridge(nullptr, ngx);
    ASSERT_TRUE(bridge.Inject(L));
    ASSERT_TRUE(ngx->AttachDirect(&DummyNgxCreate, &DummyNgxRelease, &DummyNgxEvaluate));
    fs25vr::NVSDK_NGX_Handle* dlss = StartDlss();
    ngx->SetMvFixEnabled(true);

    lua_gc(L, LUA_GCCOLLECT, 0);
    lua_gc(L, LUA_GCSTOP, 0);
    lua_gc(L, LUA_GCSETSTEPMUL, 1000000);
    lua_gc(L, LUA_GCRESTART, 0);

    EXPECT_EQ(Run(R"(
        local status = VRBridge.getUpscalerStatus()
        assert(status.upscaler == "DLSS")
    )"), 0);
    EXPECT_NE(lua_gc(L, LUA_GCISRUNNING, 0), 0);
    DummyNgxRelease(dlss);
    ngx->DetachAll();
}

TEST_F(UpscalerStatusTest, ALoadedDlssModuleWithNothingUpscalingReportsNone) {
    auto ngx = std::make_shared<fs25vr::NgxInterceptor>();
    fs25vr::VRBridge bridge(nullptr, ngx);
    ASSERT_TRUE(bridge.Inject(L));
    ASSERT_TRUE(ngx->AttachDirect(&DummyNgxCreate, &DummyNgxRelease, &DummyNgxEvaluate));
    ngx->SetMvFixEnabled(true);

    EXPECT_EQ(Run(R"(
        local status = VRBridge.getUpscalerStatus()
        assert(status.upscaler == "none", tostring(status.upscaler))
        assert(status.mvCorrection == nil, "no correction state")
    )"), 0);
    ngx->DetachAll();
}

TEST_F(UpscalerStatusTest, BothModulesLoadedReportsTheUpscalerThatIsInUse) {
    auto ngx = std::make_shared<fs25vr::NgxInterceptor>();
    auto ffx = std::make_shared<fs25vr::FidelityFxInterceptor>();
    fs25vr::VRBridge bridge(nullptr, ngx, std::string(fs25vr::kInjectorVersion), ffx);
    ASSERT_TRUE(bridge.Inject(L));
    ASSERT_TRUE(ngx->AttachDirect(&DummyNgxCreate, &DummyNgxRelease, &DummyNgxEvaluate));
    ASSERT_TRUE(ffx->AttachDirect(&DummyFfxCreate, &DummyFfxDestroy));
    bridge.SetMvFixEnabled(true);

    EXPECT_EQ(Run(R"(
        assert(VRBridge.getUpscalerStatus().upscaler == "none")
    )"), 0);

    fs25vr::ffxContext fsr3 = StartFsr3();
    EXPECT_EQ(Run(R"(
        local status = VRBridge.getUpscalerStatus()
        assert(status.upscaler == "FSR3", tostring(status.upscaler))
        assert(status.mvCorrection == "active", tostring(status.mvCorrection))
    )"), 0);
    StopFsr3(fsr3);

    fs25vr::NVSDK_NGX_Handle* dlss = StartDlss();
    EXPECT_EQ(Run(R"(
        assert(VRBridge.getUpscalerStatus().upscaler == "DLSS")
    )"), 0);
    DummyNgxRelease(dlss);
    ffx->DetachAll();
    ngx->DetachAll();
}

TEST_F(UpscalerStatusTest, TheCorrectionStateAgreesWithTheBridgeMvFixState) {
    auto ngx = std::make_shared<fs25vr::NgxInterceptor>();
    auto ffx = std::make_shared<fs25vr::FidelityFxInterceptor>();
    fs25vr::VRBridge bridge(nullptr, ngx, std::string(fs25vr::kInjectorVersion), ffx);
    ASSERT_TRUE(bridge.Inject(L));
    ASSERT_TRUE(ngx->AttachDirect(&DummyNgxCreate, &DummyNgxRelease, &DummyNgxEvaluate));
    ASSERT_TRUE(ffx->AttachDirect(&DummyFfxCreate, &DummyFfxDestroy));
    fs25vr::ffxContext fsr3 = StartFsr3();
    bridge.SetMvFixEnabled(false);

    const auto status = bridge.DescribeUpscaler();
    EXPECT_STREQ(status.upscaler, "FSR3");
    EXPECT_EQ(status.correctionActive, bridge.IsMvFixEnabled());
    EXPECT_STREQ(bridge.DescribeMvFixState(), "off");

    StopFsr3(fsr3);
    ffx->DetachAll();
    ngx->DetachAll();
}

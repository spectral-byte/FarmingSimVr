#include <gtest/gtest.h>
#include "core/camera_records.h"
#include "ngx/mv_pass.h"
#include "ngx/mv_reprojection.h"
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <array>
#include <cmath>
#include <vector>

// The reprojection math the self-check shader mirrors. Every expected value below is worked out by hand
// for a 200x100 render (aspect 2), a 90 degree vertical FOV (tan(fov/2) = 1) and near/far of 1 and 11.

using namespace fs25vr;
using namespace fs25vr::mvreproj;

namespace {

constexpr float kW = 200.0f;
constexpr float kH = 100.0f;

Projection TestProjection() {
    Projection p;
    p.tanHalfFovY = 1.0f;
    p.aspect = 2.0f;
    p.nearClip = 1.0f;
    p.farClip = 11.0f;
    return p;
}

RelativeTransform Identity() {
    RelativeTransform t = {};
    t.m[0][0] = t.m[1][1] = t.m[2][2] = 1.0f;
    return t;
}

// Reverse-Z depth of a point z metres in front of the camera: d = n (f - z) / (z (f - n)).
float DepthAtMetres2() { return 0.45f; } // 1 * (11 - 2) / (2 * 10)

}

TEST(MvReprojectionTest, ReverseZMapsNearToOneAndFarToZero) {
    EXPECT_NEAR(ReverseZToViewDepth(1.0f, 1.0f, 11.0f), 1.0f, 1e-5f);
    EXPECT_NEAR(ReverseZToViewDepth(0.0f, 1.0f, 11.0f), 11.0f, 1e-4f);
    // d = 0.5 -> z = 11 / (1 + 0.5 * 10) = 11 / 6.
    EXPECT_NEAR(ReverseZToViewDepth(0.5f, 1.0f, 11.0f), 11.0f / 6.0f, 1e-5f);
    // d = 0.45 -> z = 11 / (1 + 4.5) = 2.
    EXPECT_NEAR(ReverseZToViewDepth(DepthAtMetres2(), 1.0f, 11.0f), 2.0f, 1e-5f);
}

TEST(MvReprojectionTest, UnprojectPlacesAPixelInFrontOfTheCameraLookingDownMinusZ) {
    // Pixel (150, 25): ndc x = 2*150/200 - 1 = 0.5, ndc y = 1 - 2*25/100 = 0.5, depth 2 m.
    // x = 0.5 * tan * aspect * 2 = 2, y = 0.5 * tan * 2 = 1, z = -2.
    float p[3];
    ASSERT_TRUE(UnprojectPixel(150.0f, 25.0f, DepthAtMetres2(), kW, kH, TestProjection(), p));
    EXPECT_NEAR(p[0], 2.0f, 1e-4f);
    EXPECT_NEAR(p[1], 1.0f, 1e-4f);
    EXPECT_NEAR(p[2], -2.0f, 1e-4f);

    // The image centre sits on the optical axis.
    ASSERT_TRUE(UnprojectPixel(100.0f, 50.0f, DepthAtMetres2(), kW, kH, TestProjection(), p));
    EXPECT_NEAR(p[0], 0.0f, 1e-4f);
    EXPECT_NEAR(p[1], 0.0f, 1e-4f);
    EXPECT_NEAR(p[2], -2.0f, 1e-4f);
}

TEST(MvReprojectionTest, UnprojectRejectsTheSkyAtTheFarPlane) {
    float p[3];
    EXPECT_FALSE(UnprojectPixel(100.0f, 50.0f, 0.0f, kW, kH, TestProjection(), p));
}

TEST(MvReprojectionTest, ProjectIsTheInverseOfUnproject) {
    const float p[3] = {2.0f, 1.0f, -2.0f};
    float px = 0, py = 0;
    ASSERT_TRUE(ProjectToPixel(p, kW, kH, TestProjection(), px, py));
    EXPECT_NEAR(px, 150.0f, 1e-3f);
    EXPECT_NEAR(py, 25.0f, 1e-3f);

    const float behind[3] = {0.0f, 0.0f, 2.0f};
    EXPECT_FALSE(ProjectToPixel(behind, kW, kH, TestProjection(), px, py));
}

TEST(MvReprojectionTest, RelativeTransformOfAnIdenticalCameraIsTheIdentity) {
    CameraRecord cam;
    cam.orientation[3] = 1.0;
    RelativeTransform t = MakeRelativeTransform(ComputeRelativeCamera(cam, cam));
    const float p[3] = {1.0f, -2.0f, -3.0f};
    float out[3];
    ApplyRelativeTransform(t, p, out);
    EXPECT_NEAR(out[0], 1.0f, 1e-6f);
    EXPECT_NEAR(out[1], -2.0f, 1e-6f);
    EXPECT_NEAR(out[2], -3.0f, 1e-6f);
}

TEST(MvReprojectionTest, ASidewaysMovedCameraShiftsTheScenePixelsOppositely) {
    // The other camera is 1 m to the right of the current one (translation expressed in the current
    // camera's axes). The point (2, 1, -2) is then (1, 1, -2) from it: ndc x = 1 / (2 * 2) = 0.25 ->
    // pixel 125, ndc y = 1 / 2 = 0.5 -> pixel 25. Displacement from pixel (150, 25) is (-25, 0).
    CameraRecord current;
    current.orientation[3] = 1.0;
    CameraRecord other = current;
    other.position[0] = 1.0;
    RelativeTransform t = MakeRelativeTransform(ComputeRelativeCamera(current, other));

    SampleResult r = EvaluateSample(150, 25, DepthAtMetres2(), 0.0f, 0.0f, 1.0f, 1.0f, 200, 100,
                                    TestProjection(), TestProjection(), t);
    // With a zero engine vector the error equals the magnitude of the predicted displacement.
    ASSERT_EQ(r.status, static_cast<uint32_t>(SampleStatus::Valid));
    EXPECT_NEAR(r.errToPrevious, 25.0f, 0.51f); // sample centre is half a pixel off the whole-pixel hand case
    EXPECT_NEAR(r.errToCurrent, 25.0f, 0.51f);
}

TEST(MvReprojectionTest, ARotatedCameraProjectsThroughTheInverseRotation) {
    // The other camera is yawed 45 degrees about +Y (it looks to the left of the current one). The
    // centre point (0, 0, -2) is, in its axes, (sqrt2, 0, -sqrt2): ndc x = sqrt2 / (sqrt2 * 2) = 0.5 ->
    // pixel 150. Displacement from the centre (100, 50) is (+50, 0).
    CameraRecord current;
    current.orientation[3] = 1.0;
    CameraRecord other = current;
    const double half = 3.14159265358979323846 / 8.0; // half of 45 degrees
    other.orientation[1] = std::sin(half);
    other.orientation[3] = std::cos(half);
    RelativeTransform t = MakeRelativeTransform(ComputeRelativeCamera(current, other));

    float p[3] = {0.0f, 0.0f, -2.0f};
    float q[3];
    ApplyRelativeTransform(t, p, q);
    EXPECT_NEAR(q[0], std::sqrt(2.0f), 1e-5f);
    EXPECT_NEAR(q[1], 0.0f, 1e-5f);
    EXPECT_NEAR(q[2], -std::sqrt(2.0f), 1e-5f);

    float px = 0, py = 0;
    ASSERT_TRUE(ProjectToPixel(q, kW, kH, TestProjection(), px, py));
    EXPECT_NEAR(px, 150.0f, 1e-3f);
    EXPECT_NEAR(py, 50.0f, 1e-3f);
}

TEST(MvReprojectionTest, TheRelativeTransformUsesTheTranslationInTheCurrentCamerasAxes) {
    // The current camera is yawed 90 degrees about +Y, so its right axis is world -Z. The other camera
    // sits 1 m along world -Z: that is 1 m to the right of the current one, so the point straight ahead
    // of the current camera at 2 m (0, 0, -2) is (-1, 0, -2) from the other camera.
    CameraRecord current;
    const double half = 3.14159265358979323846 / 4.0;
    current.orientation[1] = std::sin(half);
    current.orientation[3] = std::cos(half);
    CameraRecord other = current;
    other.position[2] = -1.0;
    RelativeTransform t = MakeRelativeTransform(ComputeRelativeCamera(current, other));

    const float p[3] = {0.0f, 0.0f, -2.0f};
    float out[3];
    ApplyRelativeTransform(t, p, out);
    EXPECT_NEAR(out[0], -1.0f, 1e-5f);
    EXPECT_NEAR(out[1], 0.0f, 1e-5f);
    EXPECT_NEAR(out[2], -2.0f, 1e-5f);
}

TEST(MvReprojectionTest, SignConventionsAndUnitsAreComparedAgainstTheScaledEngineVector) {
    // Pixel (150, 25) on the whole-pixel grid has centre (150.5, 25.5); use a camera shift that makes the
    // displacement exact at the centre instead: the right camera 1 m aside, point on the optical axis.
    // Centre pixel (99.5, 49.5) is not the optical axis, so build the expectation from the prediction
    // itself: the engine vector equal to the predicted displacement is zero error under "previous
    // minus current", and twice the displacement error under the other convention.
    CameraRecord current;
    current.orientation[3] = 1.0;
    CameraRecord other = current;
    other.position[0] = 1.0;
    RelativeTransform t = MakeRelativeTransform(ComputeRelativeCamera(current, other));

    // Hand case (continuous pixel 150,25): displacement (-25, 0). Pixel centre 150.5, 25.5 unprojects to
    //   x = (2*150.5/200 - 1) * 4 = 2.02, y = (1 - 2*25.5/100) * 2 = 0.98, z = -2
    // -> from the other camera (1.02, 0.98, -2) -> pixel x = (1.02 / 4 + 1) / 2 * 200 = 125.5,
    //    pixel y = (1 - 0.98 / 2) / 2 * 100 = 25.5, so the displacement is exactly (-25, 0).
    const float depth = DepthAtMetres2();

    // Engine vector (-25, 0), scale 1: matches "MV = previous - current".
    SampleResult a = EvaluateSample(150, 25, depth, -25.0f, 0.0f, 1.0f, 1.0f, 200, 100,
                                    TestProjection(), TestProjection(), t);
    EXPECT_NEAR(a.errToPrevious, 0.0f, 1e-2f);
    EXPECT_NEAR(a.errToCurrent, 50.0f, 1e-2f);

    // Engine vector (25, 0), scale 1: matches the opposite convention, "MV = current - previous".
    SampleResult b = EvaluateSample(150, 25, depth, 25.0f, 0.0f, 1.0f, 1.0f, 200, 100,
                                    TestProjection(), TestProjection(), t);
    EXPECT_NEAR(b.errToPrevious, 50.0f, 1e-2f);
    EXPECT_NEAR(b.errToCurrent, 0.0f, 1e-2f);

    // Units: DLSS multiplies the engine vector by the scale it is given. (-12.5, 0) at scale 2 is the
    // same (-25, 0) in pixels; at scale 1 it is 12.5 pixels short.
    SampleResult c = EvaluateSample(150, 25, depth, -12.5f, 0.0f, 2.0f, 2.0f, 200, 100,
                                    TestProjection(), TestProjection(), t);
    EXPECT_NEAR(c.errToPrevious, 0.0f, 1e-2f);
    SampleResult d = EvaluateSample(150, 25, depth, -12.5f, 0.0f, 1.0f, 1.0f, 200, 100,
                                    TestProjection(), TestProjection(), t);
    EXPECT_NEAR(d.errToPrevious, 12.5f, 1e-2f);

    // The error is the length of the 2D difference: a vertical miss of 4 pixels with a horizontal 3
    // pixel miss is 5 pixels.
    SampleResult e = EvaluateSample(150, 25, depth, -22.0f, 4.0f, 1.0f, 1.0f, 200, 100,
                                    TestProjection(), TestProjection(), t);
    EXPECT_NEAR(e.errToPrevious, 5.0f, 1e-2f);
}

TEST(MvReprojectionTest, SkyAndOffScreenSamplesAreSkippedAndSaySo) {
    CameraRecord current;
    current.orientation[3] = 1.0;
    CameraRecord other = current;
    other.position[0] = 1.0;
    RelativeTransform t = MakeRelativeTransform(ComputeRelativeCamera(current, other));

    SampleResult sky = EvaluateSample(150, 25, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 200, 100,
                                      TestProjection(), TestProjection(), t);
    EXPECT_EQ(sky.status, static_cast<uint32_t>(SampleStatus::Sky));

    // A point at the left edge 2 m away moves 25 px left under the shift above and leaves the image.
    SampleResult off = EvaluateSample(5, 50, DepthAtMetres2(), 0.0f, 0.0f, 1.0f, 1.0f, 200, 100,
                                      TestProjection(), TestProjection(), t);
    EXPECT_EQ(off.status, static_cast<uint32_t>(SampleStatus::OffScreen));

    // A previous camera 5 m ahead sees the 2 m point behind it and skips it.
    CameraRecord ahead = current;
    ahead.position[2] = -5.0;
    RelativeTransform behind = MakeRelativeTransform(ComputeRelativeCamera(current, ahead));
    SampleResult back = EvaluateSample(100, 50, DepthAtMetres2(), 0.0f, 0.0f, 1.0f, 1.0f, 200, 100,
                                       TestProjection(), TestProjection(), behind);
    EXPECT_EQ(back.status, static_cast<uint32_t>(SampleStatus::OffScreen));
}

TEST(MvReprojectionTest, GridSamplesAreSpreadAcrossTheImage) {
    // 4 samples across 200 pixels: centres of 50 pixel cells, 25, 75, 125, 175.
    EXPECT_EQ(GridSampleCoordinate(0, 4, 200), 25u);
    EXPECT_EQ(GridSampleCoordinate(1, 4, 200), 75u);
    EXPECT_EQ(GridSampleCoordinate(3, 4, 200), 175u);
    EXPECT_EQ(GridSampleCoordinate(7, 8, 4), 3u);
}

TEST(MvReprojectionTest, SummaryReportsMeanMedianAndSkippedFractionPerConvention) {
    std::vector<SampleResult> samples;
    auto valid = [&](float toPrev, float toCur) {
        SampleResult s = {};
        s.status = static_cast<uint32_t>(SampleStatus::Valid);
        s.errToPrevious = toPrev;
        s.errToCurrent = toCur;
        samples.push_back(s);
    };
    valid(1.0f, 10.0f);
    valid(2.0f, 20.0f);
    valid(3.0f, 30.0f);
    valid(10.0f, 40.0f);
    SampleResult sky = {};
    sky.status = static_cast<uint32_t>(SampleStatus::Sky);
    samples.push_back(sky);
    SampleResult off = {};
    off.status = static_cast<uint32_t>(SampleStatus::OffScreen);
    samples.push_back(off);
    samples.push_back(off);
    samples.push_back(off);

    SelfCheckStats stats = Summarize(samples.data(), samples.size());
    EXPECT_EQ(stats.total, 8u);
    EXPECT_EQ(stats.valid, 4u);
    EXPECT_EQ(stats.skipped, 4u);
    EXPECT_DOUBLE_EQ(stats.skippedFraction, 0.5);
    EXPECT_DOUBLE_EQ(stats.meanToPrevious, 4.0);   // (1+2+3+10)/4
    EXPECT_DOUBLE_EQ(stats.medianToPrevious, 2.5);
    EXPECT_DOUBLE_EQ(stats.meanToCurrent, 25.0);
    EXPECT_DOUBLE_EQ(stats.medianToCurrent, 25.0);
    EXPECT_EQ(BetterConvention(stats), Convention::ToPrevious);

    SelfCheckStats flipped = stats;
    flipped.medianToCurrent = 0.1;
    EXPECT_EQ(BetterConvention(flipped), Convention::ToCurrent);
}

TEST(MvReprojectionTest, SummaryOfNothingValidHasNoVerdict) {
    SampleResult sky = {};
    sky.status = static_cast<uint32_t>(SampleStatus::Sky);
    SelfCheckStats stats = Summarize(&sky, 1);
    EXPECT_EQ(stats.valid, 0u);
    EXPECT_DOUBLE_EQ(stats.skippedFraction, 1.0);
    EXPECT_EQ(BetterConvention(stats), Convention::None);

    SelfCheckStats empty = Summarize(nullptr, 0);
    EXPECT_EQ(empty.total, 0u);
    EXPECT_EQ(BetterConvention(empty), Convention::None);
}

namespace {

// A valid sample whose predicted previous-minus-current displacement is (px, py) and whose engine vector
// is (ex, ey) after the scale, from the raw stored value (rx, ry).
SampleResult AccountedSample(float ex, float ey, float px, float py, float rx, float ry) {
    SampleResult s = {};
    s.status = static_cast<uint32_t>(SampleStatus::Valid);
    s.engineX = ex;
    s.engineY = ey;
    s.predictedX = px;
    s.predictedY = py;
    s.rawX = rx;
    s.rawY = ry;
    return s;
}

}

TEST(MvReprojectionTest, EvaluateSampleRecordsTheEnginePredictedAndRawVectors) {
    CameraRecord current;
    current.orientation[3] = 1.0;
    CameraRecord other = current;
    other.position[0] = 1.0;
    RelativeTransform t = MakeRelativeTransform(ComputeRelativeCamera(current, other));

    // Predicted displacement is exactly (-25, 0) (see the hand case above); raw (-12.5, 3) at scale 2.
    SampleResult r = EvaluateSample(150, 25, DepthAtMetres2(), -12.5f, 3.0f, 2.0f, 2.0f, 200, 100,
                                    TestProjection(), TestProjection(), t);
    EXPECT_NEAR(r.predictedX, -25.0f, 1e-2f);
    EXPECT_NEAR(r.predictedY, 0.0f, 1e-2f);
    EXPECT_FLOAT_EQ(r.engineX, -25.0f);
    EXPECT_FLOAT_EQ(r.engineY, 6.0f);
    EXPECT_FLOAT_EQ(r.rawX, -12.5f);
    EXPECT_FLOAT_EQ(r.rawY, 3.0f);
}

TEST(MvReprojectionTest, RegressionRatioIsOneWhenTheEngineVectorEqualsThePrediction) {
    std::vector<SampleResult> s = {AccountedSample(-25, 0, -25, 0, -25, 0), AccountedSample(0, 10, 0, 10, 0, 10)};
    SelfCheckStats stats = Summarize(s.data(), s.size());
    EXPECT_NEAR(stats.k, 1.0, 1e-12);
    EXPECT_NEAR(stats.engineMean, 17.5, 1e-9);
    EXPECT_NEAR(stats.predictedMean, 17.5, 1e-9);
}

TEST(MvReprojectionTest, RegressionRatioIsZeroWhenTheEngineVectorIgnoresTheCameraOffset) {
    std::vector<SampleResult> s = {AccountedSample(0, 0, -25, 0, 0, 0), AccountedSample(0, 0, 0, 10, 0, 0)};
    SelfCheckStats stats = Summarize(s.data(), s.size());
    EXPECT_NEAR(stats.k, 0.0, 1e-12);
    EXPECT_NEAR(stats.engineMean, 0.0, 1e-12);
    EXPECT_NEAR(stats.predictedMean, 17.5, 1e-9);
}

TEST(MvReprojectionTest, RegressionRatioIsMinusOneWhenTheEngineVectorIsFlipped) {
    std::vector<SampleResult> s = {AccountedSample(25, 0, -25, 0, 25, 0), AccountedSample(0, -10, 0, 10, 0, -10)};
    EXPECT_NEAR(Summarize(s.data(), s.size()).k, -1.0, 1e-12);
}

TEST(MvReprojectionTest, RegressionRatioIsTheLeastSquaresSlopeForAPartialMatch) {
    // e = 0.5 p on one sample and e = 1.5 p on another, same |p|: k = (0.5 + 1.5) * 625 / (2 * 625) = 1.
    // A different weighting: p = 10 with e = 5 and p = 30 with e = 30: (50 + 900) / (100 + 900) = 0.95.
    std::vector<SampleResult> s = {AccountedSample(5, 0, 10, 0, 5, 0), AccountedSample(30, 0, 30, 0, 30, 0)};
    EXPECT_NEAR(Summarize(s.data(), s.size()).k, 0.95, 1e-12);
}

TEST(MvReprojectionTest, RawUnitsAreVisibleWhenTheStoredVectorIsNdcLikeAndScaledByHalfTheExtent) {
    // The engine stores NDC-like values (0.25 for a 25 px move) and FSR3's scale (-w/2, h/2) turns them
    // into pixels: the scaled vector matches (k = 1) but the raw one is nowhere near pixels (kRaw << 1).
    std::vector<SampleResult> s = {AccountedSample(-25, 0, -25, 0, 0.25f, 0.0f)};
    SelfCheckStats stats = Summarize(s.data(), s.size());
    EXPECT_NEAR(stats.k, 1.0, 1e-12);
    EXPECT_NEAR(stats.rawMean, 0.25, 1e-9);
    EXPECT_NEAR(stats.kRaw, -0.01, 1e-9);
    EXPECT_FLOAT_EQ(static_cast<float>(stats.rawMinX), 0.25f);
    EXPECT_FLOAT_EQ(static_cast<float>(stats.rawMaxX), 0.25f);
}

TEST(MvReprojectionTest, RawRangeCoversValidSamplesOnlyAndAccountingSkipsSkippedOnes) {
    std::vector<SampleResult> s = {AccountedSample(0, 0, 3, 4, -2, 7), AccountedSample(0, 0, 3, 4, 5, -1)};
    SampleResult sky = AccountedSample(0, 0, 0, 0, 100, 100);
    sky.status = static_cast<uint32_t>(SampleStatus::Sky);
    s.push_back(sky);
    SelfCheckStats stats = Summarize(s.data(), s.size());
    EXPECT_DOUBLE_EQ(stats.rawMinX, -2.0);
    EXPECT_DOUBLE_EQ(stats.rawMaxX, 5.0);
    EXPECT_DOUBLE_EQ(stats.rawMinY, -1.0);
    EXPECT_DOUBLE_EQ(stats.rawMaxY, 7.0);
    EXPECT_NEAR(stats.predictedMean, 5.0, 1e-9);

    SelfCheckStats none = Summarize(&sky, 1);
    EXPECT_DOUBLE_EQ(none.k, 0.0);
    EXPECT_DOUBLE_EQ(none.rawMinX, 0.0);
}

// ---- Per-eye correction ----
// Scene: pixel (150, 25) of the 200x100 render, centre (150.5, 25.5), 2 m deep: camera-space point
// (2.02, 0.98, -2). Seen from a camera 1 m to the right it lands at pixel (125.5, 25.5), 25 pixels to the
// left, so a static point's engine vector (previous frame = right eye, 1 m aside) is (-25, 0).

namespace {

RelativeTransform Aside(double x) {
    CameraRecord current;
    current.orientation[3] = 1.0;
    CameraRecord other = current;
    other.position[0] = x;
    return MakeRelativeTransform(ComputeRelativeCamera(current, other));
}

RelativeTransform AlongZ(double z) {
    CameraRecord current;
    current.orientation[3] = 1.0;
    CameraRecord other = current;
    other.position[2] = z;
    return MakeRelativeTransform(ComputeRelativeCamera(current, other));
}

CameraRecord Cam(uint32_t eye, double x) {
    CameraRecord r;
    r.eye = eye;
    r.position[0] = x;
    r.fovY = 1.0f;
    r.nearClip = 0.15f;
    r.farClip = 2000.0f;
    return r;
}

struct Corrected {
    bool applied;
    float x, y;
};

Corrected Correct(float mvX, float mvY, float scale, const RelativeTransform& toPrev, const RelativeTransform& toSame,
                  float depth = 0.45f, uint32_t px = 150, uint32_t py = 25) {
    Corrected c = {};
    c.applied = CorrectMotionVector(px, py, depth, mvX, mvY, scale, scale, 200, 100, TestProjection(),
                                    TestProjection(), TestProjection(), toPrev, toSame, c.x, c.y);
    return c;
}

}

TEST(MvCorrectionTest, AStaticPointWithTheHeadStillCorrectsToZeroMotionAgainstTheSameEyesPreviousFrame) {
    // Previous frame = the other eye 1 m aside; the same eye's previous camera is where it is now.
    Corrected c = Correct(-25.0f, 0.0f, 1.0f, Aside(1.0), Aside(0.0));
    ASSERT_TRUE(c.applied);
    EXPECT_NEAR(c.x, 0.0f, 1e-2f);
    EXPECT_NEAR(c.y, 0.0f, 1e-2f);
}

TEST(MvCorrectionTest, TheEnginesObjectMotionSurvivesTheCorrection) {
    Corrected c = Correct(-25.0f + 3.0f, -2.0f, 1.0f, Aside(1.0), Aside(0.0));
    ASSERT_TRUE(c.applied);
    EXPECT_NEAR(c.x, 3.0f, 1e-2f);
    EXPECT_NEAR(c.y, -2.0f, 1e-2f);
}

TEST(MvCorrectionTest, AMovedHeadLandsOnTheSameEyesPreviousCameraNotThePreviousFrames) {
    // The same eye's previous camera was 0.5 m to the left: the point (2.02, 0.98, -2) is (2.52, 0.98, -2)
    // from it, pixel x = (2.52 / 4 + 1) / 2 * 200 = 163, a displacement of +12.5 from 150.5.
    Corrected c = Correct(-25.0f, 0.0f, 1.0f, Aside(1.0), Aside(-0.5));
    ASSERT_TRUE(c.applied);
    EXPECT_NEAR(c.x, 12.5f, 1e-2f);
    EXPECT_NEAR(c.y, 0.0f, 1e-2f);
}

TEST(MvCorrectionTest, TheVectorIsInTheUnitsOfTheScaleDlssWillApply) {
    // At scale 2 the stored vector is half the pixel displacement, and so is the stored correction.
    Corrected c = Correct(-12.5f, 0.0f, 2.0f, Aside(1.0), Aside(-0.5));
    ASSERT_TRUE(c.applied);
    EXPECT_NEAR(c.x, 6.25f, 1e-2f);
}

TEST(MvCorrectionTest, TheSkyIsCorrectedForCameraRotationThroughTheFarPlane) {
    // Depth 0 is the far plane, 11 m. The same eye's previous camera is yawed 45 degrees: a near-centre
    // sky pixel moves about +50 pixels (the 2 m centre case above gives exactly +50). Pixel (99, 49)
    // has centre (99.5, 49.5): the point (-0.11, 0.11, -11) lands at pixel x 149.0.
    CameraRecord current;
    current.orientation[3] = 1.0;
    CameraRecord other = current;
    const double half = 3.14159265358979323846 / 8.0;
    other.orientation[1] = std::sin(half);
    other.orientation[3] = std::cos(half);
    RelativeTransform yawed = MakeRelativeTransform(ComputeRelativeCamera(current, other));
    Corrected c = Correct(0.0f, 0.0f, 1.0f, Identity(), yawed, 0.0f, 99, 49);
    ASSERT_TRUE(c.applied);
    EXPECT_NEAR(c.x, 49.5f, 0.2f);
}

TEST(MvCorrectionTest, APointBehindTheSameEyesPreviousCameraKeepsTheEnginesVector) {
    // A same-eye previous camera 5 m ahead has the 2 m point behind it: no correction is possible.
    RelativeTransform ahead = Identity();
    ahead.c[2] = 5.0f; // p_other = p + (0, 0, 5): z = +3, behind the camera
    Corrected c = Correct(-25.0f, 1.5f, 1.0f, Identity(), ahead);
    EXPECT_FALSE(c.applied);
    EXPECT_FLOAT_EQ(c.x, -25.0f);
    EXPECT_FLOAT_EQ(c.y, 1.5f);
}

TEST(MvCorrectionTest, AZeroScaleCannotBeCorrectedAndKeepsTheEnginesVector) {
    Corrected c = Correct(-25.0f, 0.0f, 0.0f, Aside(1.0), Aside(0.0));
    EXPECT_FALSE(c.applied);
    EXPECT_FLOAT_EQ(c.x, -25.0f);
}

TEST(MvCorrectionTest, CorrectedVectorsPassTheSelfCheckWithSubPixelErrorAgainstTheSameEyesCamera) {
    RelativeTransform toPrev = Aside(1.0);
    RelativeTransform toSame = Aside(-0.5);
    SampleResult engine = EvaluateSample(150, 25, 0.45f, -25.0f, 0.0f, 1.0f, 1.0f, 200, 100, TestProjection(),
                                         TestProjection(), toSame);
    EXPECT_GT(engine.errToPrevious, 10.0f);
    Corrected c = Correct(-25.0f, 0.0f, 1.0f, toPrev, toSame);
    SampleResult corrected = EvaluateSample(150, 25, 0.45f, c.x, c.y, 1.0f, 1.0f, 200, 100, TestProjection(),
                                            TestProjection(), toSame);
    EXPECT_LT(corrected.errToPrevious, 0.5f);
}

// ---- Reverse-Z with an infinite far plane ----
// View depth is near / d, d = 0 is infinitely far. With near = 1, depth 0.5 is 2 m, the same point as
// depth 0.45 in the finite scene above (near 1, far 11), so the scene numbers carry over.

namespace {

Projection InfiniteProjection() {
    Projection p = TestProjection();
    p.farClip = 0.0f; // unused
    p.infiniteDepth = true;
    return p;
}

Corrected CorrectInfinite(float mvX, float mvY, const RelativeTransform& toPrev, const RelativeTransform& toSame,
                          float depth = 0.5f, uint32_t px = 150, uint32_t py = 25) {
    Corrected c = {};
    c.applied = CorrectMotionVector(px, py, depth, mvX, mvY, 1.0f, 1.0f, 200, 100, InfiniteProjection(),
                                    TestProjection(), TestProjection(), toPrev, toSame, c.x, c.y);
    return c;
}

}

namespace {

Corrected CorrectGated(float mvX, float mvY, const RelativeTransform& toPrev, const RelativeTransform& toSame,
                       float depth = 0.45f) {
    Corrected c = {};
    c.applied = CorrectMotionVector(150, 25, depth, mvX, mvY, 1.0f, 1.0f, 200, 100, TestProjection(),
                                    TestProjection(), TestProjection(), toPrev, toSame, c.x, c.y, 1.0f, true);
    return c;
}

}

TEST(MvStaticGateTest, TheGateConstantsAreTwoPixelsOrTwentyPercent) {
    EXPECT_FLOAT_EQ(kStaticGateAbsPx, 2.0f);
    EXPECT_FLOAT_EQ(kStaticGateRelative, 0.2f);
}

TEST(MvStaticGateTest, ConsistencyUsesTheLargerOfTheAbsoluteAndRelativeThreshold) {
    // |d| = 25: the relative threshold is 5 px.
    EXPECT_TRUE(IsStaticConsistent(-20.1f, 0.0f, -25.0f, 0.0f));
    EXPECT_FALSE(IsStaticConsistent(-19.9f, 0.0f, -25.0f, 0.0f));
    // |d| = 5: 20 percent is 1 px, so the 2 px floor applies.
    EXPECT_TRUE(IsStaticConsistent(-3.1f, 0.0f, -5.0f, 0.0f));
    EXPECT_FALSE(IsStaticConsistent(-2.9f, 0.0f, -5.0f, 0.0f));
    // The error is a 2D distance: (3, 4) off a 25 px prediction is 5 px, right at the limit (inclusive).
    EXPECT_TRUE(IsStaticConsistent(-22.0f, 4.0f, -25.0f, 0.0f));
    EXPECT_FALSE(IsStaticConsistent(-22.0f, 4.1f, -25.0f, 0.0f));
}

TEST(MvStaticGateTest, AStaticPixelIsStillCorrected) {
    Corrected c = CorrectGated(-25.0f, 0.0f, Aside(1.0), Aside(0.0));
    ASSERT_TRUE(c.applied);
    EXPECT_NEAR(c.x, 0.0f, 1e-2f);
}

TEST(MvStaticGateTest, ACameraAttachedPixelKeepsTheEnginesVector) {
    // The engine says 0 (it moves with the camera) while the static prediction is -25 px.
    Corrected c = CorrectGated(0.0f, 0.0f, Aside(1.0), Aside(0.0));
    EXPECT_FALSE(c.applied);
    EXPECT_FLOAT_EQ(c.x, 0.0f);
    EXPECT_FLOAT_EQ(c.y, 0.0f);
}

TEST(MvStaticGateTest, AMovingObjectPixelKeepsTheEnginesVector) {
    // 30 px of its own motion on top of the camera's: far outside 5 px.
    Corrected c = CorrectGated(-25.0f + 30.0f, -4.0f, Aside(1.0), Aside(-0.5));
    EXPECT_FALSE(c.applied);
    EXPECT_FLOAT_EQ(c.x, 5.0f);
    EXPECT_FLOAT_EQ(c.y, -4.0f);
}

TEST(MvStaticGateTest, TheRelativeThresholdDecidesForANearPixel) {
    // |d| = 25: 4.9 px of extra motion is corrected (object motion survives), 5.1 px passes through.
    Corrected in = CorrectGated(-25.0f + 4.9f, 0.0f, Aside(1.0), Aside(-0.5));
    ASSERT_TRUE(in.applied);
    EXPECT_NEAR(in.x, 4.9f + 12.5f, 1e-2f);
    Corrected out = CorrectGated(-25.0f + 5.1f, 0.0f, Aside(1.0), Aside(-0.5));
    EXPECT_FALSE(out.applied);
    EXPECT_NEAR(out.x, -19.9f, 1e-4f);
}

TEST(MvStaticGateTest, TheAbsoluteThresholdDecidesForADistantPixel) {
    // z = 10 m: depth 0.01 gives d = -5 px, so the 2 px floor (not 1 px) applies.
    Corrected in = CorrectGated(-5.0f + 1.9f, 0.0f, Aside(1.0), Aside(0.0), 0.01f);
    ASSERT_TRUE(in.applied);
    EXPECT_NEAR(in.x, 1.9f, 1e-2f);
    Corrected out = CorrectGated(-5.0f + 2.1f, 0.0f, Aside(1.0), Aside(0.0), 0.01f);
    EXPECT_FALSE(out.applied);
    EXPECT_NEAR(out.x, -2.9f, 1e-4f);
}

TEST(MvStaticGateTest, GatingIsOffUnlessRequested) {
    Corrected c = Correct(0.0f, 0.0f, 1.0f, Aside(1.0), Aside(0.0));
    ASSERT_TRUE(c.applied);
    EXPECT_NEAR(c.x, 25.0f, 1e-2f);
}

TEST(MvStaticGateTest, TheGateWorksInTheUnitsOfTheScaleDlssWillApply) {
    Corrected c = {};
    c.applied = CorrectMotionVector(150, 25, 0.45f, -12.5f, 0.0f, 2.0f, 2.0f, 200, 100, TestProjection(), TestProjection(),
                                    TestProjection(), Aside(1.0), Aside(-0.5), c.x, c.y, 1.0f, true);
    ASSERT_TRUE(c.applied);
    EXPECT_NEAR(c.x, 6.25f, 1e-2f);
    c.applied = CorrectMotionVector(150, 25, 0.45f, -2.0f, 0.0f, 2.0f, 2.0f, 200, 100, TestProjection(), TestProjection(),
                                    TestProjection(), Aside(1.0), Aside(-0.5), c.x, c.y, 1.0f, true);
    EXPECT_FALSE(c.applied);
    EXPECT_FLOAT_EQ(c.x, -2.0f);
}

TEST(MvStaticGateTest, TheSelfCheckSummaryReportsTheGatedFractionOfValidSamples) {
    std::vector<SampleResult> samples(10);
    for (size_t i = 0; i < samples.size(); ++i) {
        SampleResult& s = samples[i];
        s.status = static_cast<uint32_t>(SampleStatus::Valid);
        s.predictedX = -25.0f;
        s.engineX = i < 3 ? 0.0f : -25.0f;
    }
    samples[9].status = static_cast<uint32_t>(SampleStatus::Sky);
    SelfCheckStats stats = Summarize(samples.data(), samples.size());
    EXPECT_EQ(stats.valid, 9u);
    EXPECT_NEAR(stats.gatedFraction, 3.0 / 9.0, 1e-9);
}
TEST(MvInfiniteDepthTest, ViewDepthIsNearOverDepth) {
    EXPECT_NEAR(ReverseZToViewDepth(1.0f, 1.0f, 0.0f, true), 1.0f, 1e-6f);
    EXPECT_NEAR(ReverseZToViewDepth(0.5f, 1.0f, 0.0f, true), 2.0f, 1e-6f);
    EXPECT_NEAR(ReverseZToViewDepth(0.25f, 0.2f, 0.0f, true), 0.8f, 1e-6f);
}

TEST(MvInfiniteDepthTest, FiniteDepthIsUnchangedByTheFlagBeingOff) {
    // Worked above: d = 0.45 -> 2 m, d = 0 -> the 11 m far plane.
    EXPECT_NEAR(ReverseZToViewDepth(0.45f, 1.0f, 11.0f, false), 2.0f, 1e-5f);
    EXPECT_NEAR(ReverseZToViewDepth(0.0f, 1.0f, 11.0f, false), 11.0f, 1e-4f);
}

TEST(MvInfiniteDepthTest, AnInfiniteDepthDrivenPointLandsWhereTheFiniteOneDoes) {
    float p[3];
    ASSERT_TRUE(UnprojectPixel(150.0f, 25.0f, 0.5f, kW, kH, InfiniteProjection(), p));
    EXPECT_NEAR(p[0], 2.0f, 1e-4f);
    EXPECT_NEAR(p[1], 1.0f, 1e-4f);
    EXPECT_NEAR(p[2], -2.0f, 1e-4f);
    EXPECT_FALSE(UnprojectPixel(100.0f, 50.0f, 0.0f, kW, kH, InfiniteProjection(), p)) << "d = 0 is the sky";
}

TEST(MvInfiniteDepthTest, ASkyPixelHasAFiniteSkyDistanceInsteadOfADivisionByZero) {
    const float z = ReverseZToViewDepth(0.0f, 1.0f, 0.0f, true);
    EXPECT_TRUE(std::isfinite(z));
    EXPECT_NEAR(z, kInfiniteSkyViewDepth, 1.0f);
    // A tiny depth is clamped to the same distance rather than running off to 1e30.
    EXPECT_NEAR(ReverseZToViewDepth(1e-20f, 1.0f, 0.0f, true), kInfiniteSkyViewDepth, 1.0f);
}

TEST(MvInfiniteDepthTest, AStaticPointCorrectsToZeroMotionLikeTheFiniteScene) {
    Corrected c = CorrectInfinite(-25.0f, 0.0f, Aside(1.0), Aside(0.0));
    ASSERT_TRUE(c.applied);
    EXPECT_NEAR(c.x, 0.0f, 1e-2f);
    EXPECT_NEAR(c.y, 0.0f, 1e-2f);
    Corrected moved = CorrectInfinite(-25.0f, 0.0f, Aside(1.0), Aside(-0.5));
    ASSERT_TRUE(moved.applied);
    EXPECT_NEAR(moved.x, 12.5f, 1e-2f);
}

TEST(MvInfiniteDepthTest, TheSkyCarriesRotationButNoTranslation) {
    // Same yaw as the finite sky test: the sky direction is independent of distance, so +49.5.
    CameraRecord current;
    current.orientation[3] = 1.0;
    CameraRecord other = current;
    const double half = 3.14159265358979323846 / 8.0;
    other.orientation[1] = std::sin(half);
    other.orientation[3] = std::cos(half);
    RelativeTransform yawed = MakeRelativeTransform(ComputeRelativeCamera(current, other));
    Corrected c = CorrectInfinite(0.0f, 0.0f, Identity(), yawed, 0.0f, 99, 49);
    ASSERT_TRUE(c.applied);
    EXPECT_NEAR(c.x, 49.5f, 0.2f);

    Corrected aside = CorrectInfinite(0.0f, 0.0f, Identity(), Aside(-0.5), 0.0f, 99, 49);
    ASSERT_TRUE(aside.applied);
    EXPECT_NEAR(aside.x, 0.0f, 1e-2f);
    EXPECT_NEAR(aside.y, 0.0f, 1e-2f);
}

TEST(MvInfiniteDepthTest, TheSelfCheckScoresAnInfiniteDepthPointLikeTheFiniteOne) {
    SampleResult r = EvaluateSample(150, 25, 0.5f, -25.0f, 0.0f, 1.0f, 1.0f, 200, 100, InfiniteProjection(),
                                    TestProjection(), Aside(1.0));
    EXPECT_EQ(r.status, static_cast<uint32_t>(SampleStatus::Valid));
    EXPECT_LT(r.errToPrevious, 0.5f);
    SampleResult sky = EvaluateSample(100, 50, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 200, 100, InfiniteProjection(),
                                      TestProjection(), Aside(1.0));
    EXPECT_EQ(sky.status, static_cast<uint32_t>(SampleStatus::Sky));
}

// ---- A negative motion vector scale ----
// FSR3's dispatch scale in game is (-width/2, +height/2): pixels = stored * scale, so the stored vector is
// the pixel displacement divided by the (signed) scale, and the correction must carry the sign.

TEST(MvCorrectionTest, ANegativeXScaleConvertsTheCorrectionWithItsSign) {
    // Moved-head case at scale 1: the engine's -25 px becomes +12.5 px, a correction of +37.5 px. At scale
    // (-2, 2) the stored engine vector for -25 px is +12.5 and the stored correction is 37.5 / -2 = -18.75,
    // so -6.25 is stored: +12.5 px.
    float x = 0, y = 0;
    ASSERT_TRUE(CorrectMotionVector(150, 25, 0.45f, 12.5f, 0.0f, -2.0f, 2.0f, 200, 100, TestProjection(),
                                    TestProjection(), TestProjection(), Aside(1.0), Aside(-0.5), x, y));
    EXPECT_NEAR(x, -6.25f, 1e-2f);
    EXPECT_NEAR(x * -2.0f, 12.5f, 2e-2f);
    EXPECT_NEAR(y, 0.0f, 1e-2f);
}

TEST(MvCorrectionTest, AStaticPointStillCorrectsToZeroUnderAMixedSignScale) {
    // Scale (-100, +50) like -width/2, +height/2 of the 200x100 render. The engine's stored vector for the
    // static point (-25 px, 0): x = -25 / -100 = 0.25.
    float x = 9, y = 9;
    ASSERT_TRUE(CorrectMotionVector(150, 25, 0.45f, 0.25f, 0.0f, -100.0f, 50.0f, 200, 100, TestProjection(),
                                    TestProjection(), TestProjection(), Aside(1.0), Aside(0.0), x, y));
    EXPECT_NEAR(x, 0.0f, 1e-4f);
    EXPECT_NEAR(y, 0.0f, 1e-4f);
}

namespace {

Corrected CorrectAfr(float mvX, float mvY, float scale, const RelativeTransform& toPrev, const RelativeTransform& toSame,
                     float objectFactor) {
    Corrected c = {};
    c.applied = CorrectMotionVector(150, 25, 0.45f, mvX, mvY, scale, scale, 200, 100, TestProjection(),
                                    TestProjection(), TestProjection(), toPrev, toSame, c.x, c.y, objectFactor);
    return c;
}

}

TEST(MvCorrectionAfrTest, TheEyeStrideFactorIsTwoBecauseTheSameEyesHistoryIsTwoFramesBack) {
    EXPECT_FLOAT_EQ(kAfrEyeStride, 2.0f);
}

TEST(MvCorrectionAfrTest, CameraMotionIsNotScaledByTheEyeStride) {
    // A static point seen from a head that moved: the same eye's previous camera was 0.5 m to the left.
    // The camera displacement already spans the right gap, so a factor of 2 changes nothing.
    Corrected plain = CorrectAfr(-25.0f, 0.0f, 1.0f, Aside(1.0), Aside(-0.5), 1.0f);
    Corrected afr = CorrectAfr(-25.0f, 0.0f, 1.0f, Aside(1.0), Aside(-0.5), kAfrEyeStride);
    ASSERT_TRUE(afr.applied);
    EXPECT_NEAR(afr.x, 12.5f, 1e-2f);
    EXPECT_NEAR(afr.x, plain.x, 1e-3f);
    EXPECT_NEAR(afr.y, plain.y, 1e-3f);
}

TEST(MvCorrectionAfrTest, ObjectMotionIsScaledByTheEyeStride) {
    // Head still; the engine saw the point move by (3, -2) pixels over the one frame it covers. The same
    // eye's previous frame is two frames back, so the motion to it is twice that.
    Corrected c = CorrectAfr(-25.0f + 3.0f, -2.0f, 1.0f, Aside(1.0), Aside(0.0), kAfrEyeStride);
    ASSERT_TRUE(c.applied);
    EXPECT_NEAR(c.x, 6.0f, 1e-2f);
    EXPECT_NEAR(c.y, -4.0f, 1e-2f);
}

TEST(MvCorrectionAfrTest, CameraAndObjectMotionCombineEachWithItsOwnFactor) {
    Corrected c = CorrectAfr(-25.0f + 3.0f, -2.0f, 1.0f, Aside(1.0), Aside(-0.5), kAfrEyeStride);
    ASSERT_TRUE(c.applied);
    EXPECT_NEAR(c.x, 12.5f + 6.0f, 1e-2f);
    EXPECT_NEAR(c.y, -4.0f, 1e-2f);
}

TEST(MvCorrectionAfrTest, TheObjectMotionFactorWorksInTheUnitsOfTheScaleDlssWillApply) {
    // Scale 2: stored vector -12.5 + 1.5 (3 px of object motion). Stored result: 6.25 camera + 3 object.
    Corrected c = CorrectAfr(-12.5f + 1.5f, 0.0f, 2.0f, Aside(1.0), Aside(-0.5), kAfrEyeStride);
    ASSERT_TRUE(c.applied);
    EXPECT_NEAR(c.x, 6.25f + 3.0f, 1e-2f);
}

TEST(MvCorrectionAfrTest, AStaticPointStillScoresSubPixelAgainstTheSameEyesCameraWithTheFactorApplied) {
    RelativeTransform toSame = Aside(-0.5);
    Corrected c = CorrectAfr(-25.0f, 0.0f, 1.0f, Aside(1.0), toSame, kAfrEyeStride);
    SampleResult scored = EvaluateSample(150, 25, 0.45f, c.x, c.y, 1.0f, 1.0f, 200, 100, TestProjection(),
                                         TestProjection(), toSame);
    EXPECT_LT(scored.errToPrevious, 0.5f);
}

TEST(MvCorrectionAfrTest, AfrFramesResolveTheOtherEyeAsPreviousFrameAndTheSameEyeTwoFramesBack) {
    CameraRecordStore store;
    ASSERT_TRUE(store.Report(Cam(0, 9.9)));
    store.AdvanceFrame();
    ASSERT_TRUE(store.Report(Cam(1, 10.064)));
    store.AdvanceFrame();
    ASSERT_TRUE(store.Report(Cam(0, 10.0)));
    ResolvedCameras left = store.Resolve(0);
    ASSERT_TRUE(left.previousFrame.has_value());
    ASSERT_TRUE(left.sameEyePrevious.has_value());
    EXPECT_EQ(left.previousFrame->eye, 1u);
    EXPECT_EQ(left.previousFrame->frame, 1u);
    EXPECT_EQ(left.sameEyePrevious->eye, 0u);
    EXPECT_EQ(left.sameEyePrevious->frame, 0u);
    EXPECT_EQ(PlanCorrection(left).decision, CorrectionDecision::Correct);

    store.AdvanceFrame();
    ASSERT_TRUE(store.Report(Cam(1, 10.07)));
    ResolvedCameras right = store.Resolve(1);
    ASSERT_TRUE(right.previousFrame.has_value());
    ASSERT_TRUE(right.sameEyePrevious.has_value());
    EXPECT_EQ(right.previousFrame->eye, 0u);
    EXPECT_EQ(right.previousFrame->frame, 2u);
    EXPECT_EQ(right.sameEyePrevious->frame, 1u);
    EXPECT_EQ(PlanCorrection(right).decision, CorrectionDecision::Correct);
}

TEST(MvCorrectionPlanTest, ACameraTripleCorrectsAgainstBothPreviousCameras) {
    CameraRecordStore store;
    ASSERT_TRUE(store.Report(Cam(0, 9.9)));
    store.AdvanceFrame();
    ASSERT_TRUE(store.Report(Cam(1, 10.064)));
    store.AdvanceFrame();
    ASSERT_TRUE(store.Report(Cam(0, 10.0)));
    CorrectionPlan plan = PlanCorrection(store.Resolve(0));
    ASSERT_EQ(plan.decision, CorrectionDecision::Correct);
    EXPECT_NEAR(plan.current.tanHalfFovY, std::tan(0.5f), 1e-6f);
    EXPECT_NEAR(plan.toPreviousFrame.c[0], -0.064f, 1e-5f);
    EXPECT_NEAR(plan.toSameEye.c[0], 0.1f, 1e-5f);
}

TEST(MvCorrectionPlanTest, MissingRecordsPassTheEnginesVectorsThrough) {
    CameraRecordStore store;
    EXPECT_EQ(PlanCorrection(store.Resolve(0)).decision, CorrectionDecision::MissingRecords);

    ASSERT_TRUE(store.Report(Cam(0, 10.0)));
    EXPECT_EQ(PlanCorrection(store.Resolve(0)).decision, CorrectionDecision::MissingRecords);

    CameraRecordStore start;
    ASSERT_TRUE(start.Report(Cam(1, 10.064)));
    start.AdvanceFrame();
    ASSERT_TRUE(start.Report(Cam(0, 10.0)));
    EXPECT_EQ(PlanCorrection(start.Resolve(0)).decision, CorrectionDecision::MissingRecords);
}

TEST(MvCorrectionPlanTest, AnUnusableProjectionPassesThrough) {
    CameraRecordStore store;
    ASSERT_TRUE(store.Report(Cam(0, 9.9)));
    store.AdvanceFrame();
    ASSERT_TRUE(store.Report(Cam(1, 10.064)));
    store.AdvanceFrame();
    CameraRecord bad = Cam(0, 10.0);
    bad.fovY = 0.0f;
    ASSERT_TRUE(store.Report(bad));
    EXPECT_EQ(PlanCorrection(store.Resolve(0)).decision, CorrectionDecision::UnusableProjection);
}

namespace {

// n samples cycling through three hand-picked (R, T) pairs, with the engine vector e = R + k T.
std::vector<SampleResult> NearSamples(size_t n, float k) {
    const float R[3][2] = {{10.0f, 5.0f}, {-7.0f, 2.0f}, {0.0f, 0.0f}};
    const float T[3][2] = {{2.0f, 0.0f}, {0.0f, 4.0f}, {-3.0f, 1.0f}};
    std::vector<SampleResult> out(n);
    for (size_t i = 0; i < n; ++i) {
        const size_t j = i % 3;
        SampleResult& s = out[i];
        s.status = static_cast<uint32_t>(SampleStatus::Valid);
        s.rotationX = R[j][0];
        s.rotationY = R[j][1];
        s.predictedX = R[j][0] + T[j][0];
        s.predictedY = R[j][1] + T[j][1];
        s.engineX = R[j][0] + k * T[j][0];
        s.engineY = R[j][1] + k * T[j][1];
    }
    return out;
}

}

TEST(NearEstimateTest, AKnownNearIsRecoveredExactly) {
    // Assumed 0.15, true 0.1: the translation is 1.5x what was assumed, s = 1.5, near = 0.15 / 1.5.
    std::vector<SampleResult> samples = NearSamples(30, 1.5f);
    NearSolution sol = SolveNear(samples.data(), samples.size(), 0.15f);
    ASSERT_TRUE(sol.valid);
    EXPECT_NEAR(sol.scale, 1.5, 1e-9);
    EXPECT_NEAR(sol.nearClip, 0.1f, 1e-6f);
    EXPECT_EQ(sol.used, 30u);
}

TEST(NearEstimateTest, ARightAssumptionGivesAScaleOfOne) {
    std::vector<SampleResult> samples = NearSamples(30, 1.0f);
    NearSolution sol = SolveNear(samples.data(), samples.size(), 0.15f);
    ASSERT_TRUE(sol.valid);
    EXPECT_NEAR(sol.nearClip, 0.15f, 1e-6f);
}

TEST(NearEstimateTest, RotationAloneCarriesNoInformation) {
    std::vector<SampleResult> samples(30);
    for (SampleResult& s : samples) {
        s.status = static_cast<uint32_t>(SampleStatus::Valid);
        s.rotationX = s.engineX = s.predictedX = 40.0f;
        s.rotationY = s.engineY = s.predictedY = -12.0f;
    }
    EXPECT_FALSE(SolveNear(samples.data(), samples.size(), 0.15f).valid);
}

TEST(NearEstimateTest, TheRotationIsSubtractedBeforeFitting) {
    std::vector<SampleResult> samples = NearSamples(30, 1.5f);
    for (SampleResult& s : samples) {
        s.rotationX += 100.0f; s.predictedX += 100.0f; s.engineX += 100.0f;
    }
    NearSolution sol = SolveNear(samples.data(), samples.size(), 0.15f);
    ASSERT_TRUE(sol.valid);
    EXPECT_NEAR(sol.nearClip, 0.1f, 1e-5f);
}

TEST(NearEstimateTest, OutliersFromMovingObjectsAreRejected) {
    std::vector<SampleResult> samples = NearSamples(60, 1.5f);
    for (size_t i = 0; i < 8; ++i) {
        samples[i * 7].engineX += 250.0f;
        samples[i * 7].engineY -= 180.0f;
    }
    NearSolution sol = SolveNear(samples.data(), samples.size(), 0.15f);
    ASSERT_TRUE(sol.valid);
    EXPECT_NEAR(sol.nearClip, 0.1f, 1e-4f);
    EXPECT_EQ(sol.used, 52u);
}

TEST(NearEstimateTest, SkySamplesAreIgnored) {
    std::vector<SampleResult> samples = NearSamples(30, 1.5f);
    SampleResult sky;
    sky.status = static_cast<uint32_t>(SampleStatus::Sky);
    sky.engineX = 999.0f;
    for (int i = 0; i < 20; ++i) samples.push_back(sky);
    NearSolution sol = SolveNear(samples.data(), samples.size(), 0.15f);
    ASSERT_TRUE(sol.valid);
    EXPECT_NEAR(sol.nearClip, 0.1f, 1e-6f);
    EXPECT_EQ(sol.used, 30u);
}

TEST(NearEstimateTest, DegenerateInputsAreRefused) {
    EXPECT_FALSE(SolveNear(nullptr, 0, 0.15f).valid);

    std::vector<SampleResult> samples = NearSamples(30, 1.5f);
    EXPECT_FALSE(SolveNear(samples.data(), samples.size(), 0.0f).valid) << "no assumed near";

    EXPECT_FALSE(SolveNear(samples.data(), 5, 0.15f).valid) << "too few samples";

    // Engine vectors that run against the translation: s <= 0 is not a distance.
    std::vector<SampleResult> opposite = NearSamples(30, -1.0f);
    EXPECT_FALSE(SolveNear(opposite.data(), opposite.size(), 0.15f).valid);

    // Translation below a tenth of a pixel rms: the ratio would be noise.
    std::vector<SampleResult> tiny = NearSamples(30, 1.5f);
    for (SampleResult& s : tiny) {
        s.predictedX = s.rotationX + (s.predictedX - s.rotationX) * 0.01f;
        s.predictedY = s.rotationY + (s.predictedY - s.rotationY) * 0.01f;
    }
    EXPECT_FALSE(SolveNear(tiny.data(), tiny.size(), 0.15f).valid);
}

TEST(NearEstimateTest, EvaluateSampleSplitsTheRotationFromTheTranslation) {
    // The other camera is yawed 45 degrees about +Y and 1 m to the right. At the centre pixel the rotation
    // alone moves the point by +50 px (see ARotatedCameraProjectsThroughTheInverseRotation), whatever its depth.
    CameraRecord current;
    current.orientation[3] = 1.0;
    CameraRecord other = current;
    other.position[0] = 1.0;
    const double half = 3.14159265358979323846 / 8.0;
    other.orientation[1] = std::sin(half);
    other.orientation[3] = std::cos(half);
    RelativeTransform t = MakeRelativeTransform(ComputeRelativeCamera(current, other));

    SampleResult near2 = EvaluateSample(99, 49, DepthAtMetres2(), 0.0f, 0.0f, 1.0f, 1.0f, 200, 100,
                                        TestProjection(), TestProjection(), t);
    SampleResult far5 = EvaluateSample(99, 49, 0.18f, 0.0f, 0.0f, 1.0f, 1.0f, 200, 100,
                                       TestProjection(), TestProjection(), t);
    ASSERT_EQ(near2.status, static_cast<uint32_t>(SampleStatus::Valid));
    ASSERT_EQ(far5.status, static_cast<uint32_t>(SampleStatus::Valid));
    EXPECT_NEAR(near2.rotationX, 50.0f, 1.5f);
    EXPECT_NEAR(near2.rotationY, 0.0f, 1.5f);
    EXPECT_FLOAT_EQ(near2.rotationX, far5.rotationX);
    EXPECT_FLOAT_EQ(near2.rotationY, far5.rotationY);
    EXPECT_GT(std::fabs((near2.predictedX - near2.rotationX) - (far5.predictedX - far5.rotationX)), 1.0f);
}

TEST(NearEstimateTest, AWorkedScenePlusTheSolverRecoversTheRendererNear) {
    // End to end through the CPU mirror: a static scene seen by a camera that is 1 m to the left of the other
    // (and not rotated). The engine's true near is 0.5; the pass assumes 1.0. Depth is infinite reverse-Z,
    // d = near_true / z. The engine vector is the displacement predicted with the true near.
    CameraRecord current;
    current.orientation[3] = 1.0;
    CameraRecord other = current;
    other.position[0] = 1.0;
    RelativeTransform t = MakeRelativeTransform(ComputeRelativeCamera(current, other));
    Projection truth = TestProjection();
    truth.infiniteDepth = true;
    truth.nearClip = 0.5f;
    Projection assumed = truth;
    assumed.nearClip = 1.0f;

    std::vector<SampleResult> samples;
    for (uint32_t y = 10; y < 90; y += 10) {
        for (uint32_t x = 40; x < 160; x += 10) {
            const float z = 2.0f + 0.05f * static_cast<float>(x + y);
            const float depth = truth.nearClip / z;
            SampleResult real = EvaluateSample(x, y, depth, 0.0f, 0.0f, 1.0f, 1.0f, 200, 100, truth, truth, t);
            ASSERT_EQ(real.status, static_cast<uint32_t>(SampleStatus::Valid));
            // What the engine wrote: previous - current, as predicted with the true near.
            SampleResult s = EvaluateSample(x, y, depth, real.predictedX, real.predictedY, 1.0f, 1.0f, 200, 100,
                                            assumed, assumed, t);
            ASSERT_EQ(s.status, static_cast<uint32_t>(SampleStatus::Valid));
            samples.push_back(s);
        }
    }
    NearSolution sol = SolveNear(samples.data(), samples.size(), assumed.nearClip);
    ASSERT_TRUE(sol.valid);
    EXPECT_NEAR(sol.nearClip, 0.5f, 0.01f);
}

namespace {

// One sample with the rotation R, translation T (both at the assumed near), the engine vector e = R + k T and
// the view depth z0 at the assumed near. The true view depth is z0 / s, with s the true scale.
SampleResult Sample(float rx, float ry, float tx, float ty, float k, float z0) {
    SampleResult s;
    s.status = static_cast<uint32_t>(SampleStatus::Valid);
    s.rotationX = rx;
    s.rotationY = ry;
    s.predictedX = rx + tx;
    s.predictedY = ry + ty;
    s.engineX = rx + k * tx;
    s.engineY = ry + k * ty;
    s.viewDepth = z0;
    return s;
}

const float kR[3][2] = {{10.0f, 5.0f}, {-7.0f, 2.0f}, {0.0f, 0.0f}};
const float kT[3][2] = {{2.0f, 0.0f}, {0.0f, 4.0f}, {-3.0f, 1.0f}};

void AddStatic(std::vector<SampleResult>& out, size_t n, float k, float z0Start) {
    for (size_t i = 0; i < n; ++i) {
        const size_t j = i % 3;
        out.push_back(Sample(kR[j][0], kR[j][1], kT[j][0], kT[j][1], k,
                             z0Start + 0.5f * static_cast<float>(i)));
    }
}

void AddCameraAttached(std::vector<SampleResult>& out, size_t n, float z0) {
    for (size_t i = 0; i < n; ++i) {
        const size_t j = i % 3;
        SampleResult s = Sample(kR[j][0], kR[j][1], 4.0f * kT[j][0], 4.0f * kT[j][1], 0.0f, z0);
        s.engineX = 0.0f;
        s.engineY = 0.0f;
        out.push_back(s);
    }
}

void AddMoving(std::vector<SampleResult>& out, size_t n, float k, float z0Start) {
    for (size_t i = 0; i < n; ++i) {
        const size_t j = i % 3;
        SampleResult s = Sample(kR[j][0], kR[j][1], kT[j][0], kT[j][1], k, z0Start + 0.5f * static_cast<float>(i));
        s.engineX += 60.0f;
        s.engineY -= 40.0f;
        out.push_back(s);
    }
}

}

TEST(RobustNearTest, EvaluateSampleRecordsTheViewDepthAtTheAssumedNear) {
    SampleResult s = EvaluateSample(99, 49, DepthAtMetres2(), 0.0f, 0.0f, 1.0f, 1.0f, 200, 100, TestProjection(),
                                    TestProjection(), Identity());
    ASSERT_EQ(s.status, static_cast<uint32_t>(SampleStatus::Valid));
    EXPECT_NEAR(s.viewDepth, 2.0f, 1e-4f);
}

TEST(RobustNearTest, CameraAttachedPixelsInTheNearFieldDoNotCorruptTheFit) {
    // 40 static pixels at the true scale 1.5 (true near 0.1 against an assumed 0.15), and 30 dashboard pixels
    // that move with the camera 0.3 m away (0.2 m at the true near) plus 8 moving ones.
    std::vector<SampleResult> samples;
    AddStatic(samples, 40, 1.5f, 3.0f);
    AddCameraAttached(samples, 30, 0.3f);
    AddMoving(samples, 8, 1.5f, 3.0f);
    NearSolution sol = SolveNear(samples.data(), samples.size(), 0.15f);
    ASSERT_TRUE(sol.valid);
    EXPECT_NEAR(sol.nearClip, 0.1f, 1e-4f);
    EXPECT_EQ(sol.used, 40u);
    // The near-field samples leave the denominator; the 8 moving ones stay in it: 40 of 48.
    EXPECT_NEAR(sol.inlierFraction, 40.0 / 48.0, 1e-9);
}

TEST(RobustNearTest, TheConsistencyTestAloneRejectsCameraAttachedPixelsAwayFromTheCamera) {
    // The camera-attached pixels at 6 m (a far windscreen frame, say): only the residual test can see them.
    std::vector<SampleResult> samples;
    AddStatic(samples, 40, 1.5f, 3.0f);
    AddCameraAttached(samples, 25, 6.0f);
    NearSolution sol = SolveNear(samples.data(), samples.size(), 0.15f);
    ASSERT_TRUE(sol.valid);
    EXPECT_NEAR(sol.nearClip, 0.1f, 1e-4f);
    EXPECT_EQ(sol.used, 40u);
}

TEST(RobustNearTest, ANearFieldMajorityCannotOutvoteTheWorld) {
    // 30 world pixels at s = 1.5 and 50 near-field pixels that are consistent among themselves at s = 3
    // (a camera-relative object whose vectors carry half the camera translation).
    std::vector<SampleResult> samples;
    AddStatic(samples, 30, 1.5f, 4.0f);
    for (size_t i = 0; i < 50; ++i) {
        const size_t j = i % 3;
        samples.push_back(Sample(kR[j][0], kR[j][1], kT[j][0], kT[j][1], 3.0f, 0.4f));
    }
    NearSolution sol = SolveNear(samples.data(), samples.size(), 0.15f);
    ASSERT_TRUE(sol.valid);
    EXPECT_NEAR(sol.nearClip, 0.1f, 1e-4f);
}

TEST(RobustNearTest, ALargeScaleCorrectionDoesNotExcludeTheWorldItself) {
    // The assumed near (0.4) is four times the true one (0.1): s = 4, so world pixels at true depth 2 m and
    // beyond read z0 = 8 m and beyond. The cutoff is taken at the fitted scale, so none is cut.
    std::vector<SampleResult> samples;
    AddStatic(samples, 40, 4.0f, 8.0f);
    NearSolution sol = SolveNear(samples.data(), samples.size(), 0.4f);
    ASSERT_TRUE(sol.valid);
    EXPECT_NEAR(sol.nearClip, 0.1f, 1e-4f);
}

TEST(RobustNearTest, WithoutAViewDepthNothingIsExcludedForBeingNear) {
    std::vector<SampleResult> samples = NearSamples(30, 1.5f);
    NearSolution sol = SolveNear(samples.data(), samples.size(), 0.15f);
    ASSERT_TRUE(sol.valid);
    EXPECT_EQ(sol.used, 30u);
}

TEST(RobustNearTest, TooFewInliersRefuseASolutionAndReportTheFraction) {
    // 20 static pixels among 40 whose vectors scatter over unrelated scales: 20 of 60 informative = 1/3.
    std::vector<SampleResult> samples;
    AddStatic(samples, 20, 1.5f, 3.0f);
    const float scatter[4] = {-2.0f, 4.0f, 7.0f, 11.0f};
    for (size_t i = 0; i < 40; ++i) {
        const size_t j = i % 3;
        samples.push_back(Sample(kR[j][0], kR[j][1], kT[j][0], kT[j][1], scatter[i % 4], 8.0f));
    }
    NearSolution sol = SolveNear(samples.data(), samples.size(), 0.15f);
    EXPECT_FALSE(sol.valid);
    EXPECT_LT(sol.inlierFraction, kMinNearInlierFraction);
    EXPECT_GT(sol.inlierFraction, 0.2);
}

TEST(RobustNearTest, AnEverythingNearFieldSetHasNothingLeftToFit) {
    std::vector<SampleResult> samples;
    AddStatic(samples, 40, 1.5f, 3.0f);
    for (SampleResult& s : samples) s.viewDepth = 0.4f;
    NearSolution sol = SolveNear(samples.data(), samples.size(), 0.15f);
    EXPECT_FALSE(sol.valid);
}
TEST(RobustNearTest, TheMvCheckLineCarriesTheGatedAndInlierFractions) {
    MvSelfCheckReport report;
    report.eye = 1;
    report.evalIndex = 42;
    report.stats.total = 1024;
    report.stats.valid = 900;
    report.stats.gatedFraction = 0.25;
    std::string plain = FormatMvSelfCheckReport("NgxInterceptor", "Eval", report);
    EXPECT_NE(plain.find("Gated=25.0%"), std::string::npos) << plain;
    EXPECT_EQ(plain.find("NearInliers"), std::string::npos) << plain;

    report.nearEstimate = true;
    report.nearSolution.valid = true;
    report.nearSolution.used = 400;
    report.nearSolution.retained = 500;
    report.nearSolution.informative = 700;
    report.nearSolution.total = 900;
    report.nearSolution.inlierFraction = 0.8;
    std::string withNear = FormatMvSelfCheckReport("NgxInterceptor", "Eval", report);
    EXPECT_NE(withNear.find("NearInliers=80.0% (400 of 500"), std::string::npos) << withNear;
    EXPECT_NE(withNear.find("accepted"), std::string::npos) << withNear;
    EXPECT_NE(withNear.find("Eye=1"), std::string::npos) << withNear;
}

TEST(RobustNearTest, TheMvProjectionLineNamesTheStaticGateOnlyWhenItIsOn) {
    MvProjectionDiag d;
    d.used = {0.1f, 1000.0f, 1.0f};
    EXPECT_EQ(FormatMvProjectionLine("NgxInterceptor", "Eval", 0, 1, d).find("staticGate"), std::string::npos);
    d.staticGate = true;
    const std::string line = FormatMvProjectionLine("NgxInterceptor", "Eval", 0, 1, d);
    EXPECT_NE(line.find("staticGate=on(2 px or 20%"), std::string::npos) << line;
}

namespace {

MvSelfCheckReport RecoveryReport() {
    MvSelfCheckReport report;
    report.eye = 1;
    report.evalIndex = 42;
    report.stats.total = 1024;
    report.stats.valid = 900;
    report.stats.recovery.measured = true;
    report.stats.recovery.samples = 1000;
    report.stats.recovery.hit = 500;
    report.stats.recovery.depthRejected = 125;
    report.stats.recovery.outOfSubrect = 60;
    report.stats.recovery.other = 315;
    return report;
}

}

TEST(MvRecoveryLineTest, TheLineNamesTheHitRejectedAndOutOfSubrectCountsWithTheirShareOfTheGrid) {
    const std::string line = FormatMvRecoveryReport("NgxInterceptor", "Eval", RecoveryReport());
    EXPECT_NE(line.find("NgxInterceptor: [Diag] MvCheck Recovery Eye=1 Eval #42"), std::string::npos) << line;
    EXPECT_NE(line.find("hit=500 (50.0%)"), std::string::npos) << line;
    EXPECT_NE(line.find("depthRejected=125 (12.5%)"), std::string::npos) << line;
    EXPECT_NE(line.find("outOfSubrect=60 (6.0%)"), std::string::npos) << line;
    EXPECT_NE(line.find("other=315 (31.5%)"), std::string::npos) << line;
    EXPECT_NE(line.find("of 1000 measured samples"), std::string::npos) << line;
}

TEST(MvRecoveryLineTest, TheUnitAndPrefixFollowTheUpscaler) {
    const std::string line = FormatMvRecoveryReport("FidelityFxInterceptor", "Dispatch", RecoveryReport());
    EXPECT_NE(line.find("FidelityFxInterceptor: [Diag] MvCheck Recovery Eye=1 Dispatch #42"), std::string::npos) << line;
}

TEST(MvRecoveryLineTest, AReportWithoutRecoveryHasNoRecoveryLine) {
    MvSelfCheckReport report = RecoveryReport();
    report.stats.recovery = RecoveryStats{};
    EXPECT_TRUE(FormatMvRecoveryReport("NgxInterceptor", "Eval", report).empty());
}

TEST(MvRecoveryLineTest, TheMvCheckLineItselfIsTheSameWithOrWithoutRecovery) {
    MvSelfCheckReport withRecovery = RecoveryReport();
    MvSelfCheckReport without = RecoveryReport();
    without.stats.recovery = RecoveryStats{};
    EXPECT_EQ(FormatMvSelfCheckReport("NgxInterceptor", "Eval", withRecovery),
              FormatMvSelfCheckReport("NgxInterceptor", "Eval", without));
}

namespace {

constexpr float kSentinelDepth = 0.123f;
constexpr float kSentinelMv = 7777.0f;
constexpr float kDepthZ2 = 0.45f;
constexpr float kDepthZ4 = 0.175f;

struct RegionScene {
    uint32_t texW = 200;
    uint32_t texH = 100;
    RenderRegion region;
    std::vector<float> depth;
    std::vector<float> mv;
    std::vector<float> out;

    RegionScene(const RenderRegion& r, uint32_t splitX, float leftDepth, float leftMv, float rightDepth, float rightMv)
        : region(r),
          depth(static_cast<size_t>(texW) * texH, kSentinelDepth),
          mv(static_cast<size_t>(texW) * texH * 2, kSentinelMv),
          out(static_cast<size_t>(texW) * texH * 2, kSentinelMv) {
        for (uint32_t y = 0; y < r.height; ++y) {
            for (uint32_t x = 0; x < r.width; ++x) {
                const bool left = x < splitX;
                depth[static_cast<size_t>(y + r.depthBaseY) * texW + x + r.depthBaseX] = left ? leftDepth : rightDepth;
                const size_t m = (static_cast<size_t>(y + r.mvBaseY) * texW + x + r.mvBaseX) * 2;
                mv[m] = left ? leftMv : rightMv;
                mv[m + 1] = 0.0f;
            }
        }
    }

    void Correct(float objectMotionFactor = 1.0f, bool gate = false) {
        Projection wrongAspect = TestProjection();
        wrongAspect.aspect = 1.0f;
        CorrectMotionVectorRegion(region, depth.data(), texW, mv.data(), texW, out.data(), 1.0f, 1.0f, wrongAspect,
                                  wrongAspect, wrongAspect, Aside(1.0), Aside(0.0), objectMotionFactor, gate);
    }

    float OutX(uint32_t x, uint32_t y) const {
        return out[(static_cast<size_t>(y + region.mvBaseY) * texW + x + region.mvBaseX) * 2];
    }
    float OutY(uint32_t x, uint32_t y) const {
        return out[(static_cast<size_t>(y + region.mvBaseY) * texW + x + region.mvBaseX) * 2 + 1];
    }

    void ExpectOutsideUntouched() const {
        for (uint32_t y = 0; y < texH; ++y) {
            for (uint32_t x = 0; x < texW; ++x) {
                const bool inside = x >= region.mvBaseX && x < region.mvBaseX + region.width && y >= region.mvBaseY &&
                                    y < region.mvBaseY + region.height;
                if (inside) continue;
                const size_t i = (static_cast<size_t>(y) * texW + x) * 2;
                ASSERT_EQ(out[i], kSentinelMv) << x << "," << y;
                ASSERT_EQ(out[i + 1], kSentinelMv) << x << "," << y;
            }
        }
    }

    void ExpectRegionCorrectedToZero() const {
        for (uint32_t y = 0; y < region.height; ++y) {
            for (uint32_t x = 0; x < region.width; ++x) {
                ASSERT_NEAR(OutX(x, y), 0.0f, 2e-3f) << x << "," << y;
                ASSERT_NEAR(OutY(x, y), 0.0f, 2e-3f) << x << "," << y;
            }
        }
    }
};

RenderRegion MakeRegion(uint32_t w, uint32_t h, uint32_t mvX, uint32_t mvY, uint32_t depthX, uint32_t depthY) {
    RenderRegion r;
    r.width = w;
    r.height = h;
    r.mvBaseX = mvX;
    r.mvBaseY = mvY;
    r.depthBaseX = depthX;
    r.depthBaseY = depthY;
    return r;
}

}

TEST(MvRenderSubrectTest, ACroppedSubrectCorrectsAtTheSubrectsScaleAndLeavesTheRestAlone) {
    RegionScene scene(MakeRegion(100, 50, 0, 0, 0, 0), 100, kDepthZ2, -12.5f, kDepthZ2, -12.5f);
    scene.Correct();
    scene.ExpectRegionCorrectedToZero();
    scene.ExpectOutsideUntouched();
}

TEST(MvRenderSubrectTest, AnOffsetSubrectReadsAndWritesAtItsBase) {
    RegionScene scene(MakeRegion(100, 50, 60, 30, 60, 30), 100, kDepthZ2, -12.5f, kDepthZ2, -12.5f);
    scene.Correct();
    scene.ExpectRegionCorrectedToZero();
    scene.ExpectOutsideUntouched();
}

TEST(MvRenderSubrectTest, DepthAndMotionVectorBasesAreAppliedIndependently) {
    RegionScene scene(MakeRegion(100, 50, 10, 20, 50, 5), 50, kDepthZ2, -12.5f, kDepthZ4, -6.25f);
    scene.Correct();
    scene.ExpectRegionCorrectedToZero();
    scene.ExpectOutsideUntouched();
}

TEST(MvRenderSubrectTest, TheStaticGateKeepsAMovingObjectsVectorAtSubrectPixels) {
    RegionScene scene(MakeRegion(100, 50, 10, 20, 50, 5), 50, kDepthZ2, -12.5f, kDepthZ2, -4.5f);
    scene.Correct(1.0f, true);
    EXPECT_NEAR(scene.OutX(10, 10), 0.0f, 2e-3f);
    EXPECT_FLOAT_EQ(scene.OutX(80, 10), -4.5f);
}

TEST(MvRenderSubrectTest, ObjectMotionBelowTheGateSurvivesTheCorrectionAtSubrectPixels) {
    RegionScene scene(MakeRegion(100, 50, 10, 20, 50, 5), 50, kDepthZ2, -12.5f, kDepthZ2, -11.5f);
    scene.Correct(1.0f, true);
    EXPECT_NEAR(scene.OutX(10, 10), 0.0f, 2e-3f);
    EXPECT_NEAR(scene.OutX(80, 10), 1.0f, 2e-3f);
}

TEST(MvRenderSubrectTest, AFullTextureSubrectMatchesThePerPixelCorrection) {
    RegionScene scene(MakeRegion(200, 100, 0, 0, 0, 0), 100, kDepthZ2, -25.0f, kDepthZ4, -12.5f);
    scene.Correct();
    const uint32_t xs[] = {0, 7, 99, 100, 150, 199};
    const uint32_t ys[] = {0, 25, 99};
    for (uint32_t y : ys) {
        for (uint32_t x : xs) {
            const bool left = x < 100;
            float ex = 0.0f, ey = 0.0f;
            ASSERT_TRUE(CorrectMotionVector(x, y, left ? kDepthZ2 : kDepthZ4, left ? -25.0f : -12.5f, 0.0f, 1.0f, 1.0f,
                                            200, 100, TestProjection(), TestProjection(), TestProjection(), Aside(1.0),
                                            Aside(0.0), ex, ey));
            EXPECT_FLOAT_EQ(scene.OutX(x, y), ex) << x << "," << y;
            EXPECT_FLOAT_EQ(scene.OutY(x, y), ey) << x << "," << y;
        }
    }
}

TEST(MvRenderSubrectTest, TheSelfCheckGridSpansTheSubrectAndReadsAtBothBases) {
    RegionScene scene(MakeRegion(100, 50, 10, 20, 50, 5), 50, kDepthZ2, -12.5f, kDepthZ4, -6.25f);
    Projection wrongAspect = TestProjection();
    wrongAspect.aspect = 1.0f;
    const uint32_t expectedX[] = {12, 37, 62, 87};
    const uint32_t expectedY[] = {6, 18, 31, 43};
    for (uint32_t gy = 0; gy < 4; ++gy) {
        for (uint32_t gx = 0; gx < 4; ++gx) {
            const SampleResult s = EvaluateRegionSample(scene.region, gx, gy, 4, scene.depth.data(), scene.texW,
                                                        scene.mv.data(), scene.texW, 1.0f, 1.0f, wrongAspect,
                                                        wrongAspect, Aside(1.0));
            ASSERT_EQ(s.status, static_cast<uint32_t>(SampleStatus::Valid)) << gx << "," << gy;
            const bool left = expectedX[gx] < 50;
            EXPECT_NEAR(s.viewDepth, left ? 2.0f : 4.0f, 1e-3f) << gx << "," << gy;
            EXPECT_FLOAT_EQ(s.rawX, left ? -12.5f : -6.25f);
            EXPECT_NEAR(s.predictedX, left ? -12.5f : -6.25f, 1e-3f);
            EXPECT_NEAR(s.errToPrevious, 0.0f, 1e-3f);
            const SampleResult direct = EvaluateSample(expectedX[gx], expectedY[gy], left ? kDepthZ2 : kDepthZ4,
                                                       left ? -12.5f : -6.25f, 0.0f, 1.0f, 1.0f, 100, 50,
                                                       TestProjection(), TestProjection(), Aside(1.0));
            EXPECT_FLOAT_EQ(s.predictedY, direct.predictedY);
            EXPECT_FLOAT_EQ(s.rotationX, direct.rotationX);
        }
    }
}

TEST(MvRenderSubrectTest, TheSelfCheckScoresOnlyTheSubrectSoTheSurroundingTextureCannotSpoilIt) {
    RegionScene scene(MakeRegion(100, 50, 60, 30, 60, 30), 100, kDepthZ2, -12.5f, kDepthZ2, -12.5f);
    std::vector<SampleResult> samples;
    for (uint32_t gy = 0; gy < 8; ++gy) {
        for (uint32_t gx = 0; gx < 8; ++gx) {
            samples.push_back(EvaluateRegionSample(scene.region, gx, gy, 8, scene.depth.data(), scene.texW,
                                                   scene.mv.data(), scene.texW, 1.0f, 1.0f, TestProjection(),
                                                   TestProjection(), Aside(1.0)));
        }
    }
    const SelfCheckStats stats = Summarize(samples.data(), samples.size());
    EXPECT_EQ(stats.skipped, 8u);
    EXPECT_EQ(stats.valid, 56u);
    EXPECT_LT(stats.meanToPrevious, 1e-2);
    EXPECT_NEAR(stats.k, 1.0, 1e-3);
}

TEST(MvRenderSubrectTest, TheRegionAspectIsTheSubrectsWidthOverHeight) {
    EXPECT_FLOAT_EQ(RegionAspect(MakeRegion(100, 50, 0, 0, 0, 0)), 2.0f);
    EXPECT_FLOAT_EQ(RegionAspect(MakeRegion(1920, 1080, 4, 4, 0, 0)), 1920.0f / 1080.0f);
}

TEST(MvRenderSubrectTest, ADispatchCoversOnlyTheSubrectInEightByEightGroups) {
    EXPECT_EQ(DispatchGroupCount(100), 13u);
    EXPECT_EQ(DispatchGroupCount(50), 7u);
    EXPECT_EQ(DispatchGroupCount(64), 8u);
    EXPECT_EQ(DispatchGroupCount(1), 1u);
}

TEST(MvRenderSubrectTest, AZeroSizeFallsBackToTheFullTextureAndAnAbsentBaseToZero) {
    const RenderRegion full = ResolveRenderRegion(MakeRegion(0, 0, 0, 0, 0, 0), 200, 100, 200, 100);
    EXPECT_EQ(full.width, 200u);
    EXPECT_EQ(full.height, 100u);
    EXPECT_EQ(full.mvBaseX, 0u);
    EXPECT_EQ(full.depthBaseY, 0u);

    const RenderRegion halfZero = ResolveRenderRegion(MakeRegion(100, 0, 0, 0, 0, 0), 200, 100, 200, 100);
    EXPECT_EQ(halfZero.width, 200u);
    EXPECT_EQ(halfZero.height, 100u);
}

TEST(MvRenderSubrectTest, AZeroSizeTakesTheFullTextureWithZeroBasesWhateverBasesWereGiven) {
    const RenderRegion noSize = ResolveRenderRegion(MakeRegion(0, 0, 16, 8, 32, 24), 200, 100, 200, 100);
    EXPECT_EQ(noSize, MakeRegion(200, 100, 0, 0, 0, 0));
    const RenderRegion noHeight = ResolveRenderRegion(MakeRegion(100, 0, 16, 8, 32, 24), 200, 100, 200, 100);
    EXPECT_EQ(noHeight, MakeRegion(200, 100, 0, 0, 0, 0));
    const RenderRegion noWidth = ResolveRenderRegion(MakeRegion(0, 50, 16, 8, 32, 24), 200, 100, 200, 100);
    EXPECT_EQ(noWidth, MakeRegion(200, 100, 0, 0, 0, 0));
}

TEST(MvRenderSubrectTest, ASizeGivenTakesEachBaseAsGivenAndAZeroBaseIsJustZero) {
    const RenderRegion r = ResolveRenderRegion(MakeRegion(100, 50, 0, 8, 32, 0), 200, 100, 200, 100);
    EXPECT_EQ(r, MakeRegion(100, 50, 0, 8, 32, 0));
}

TEST(MvRenderSubrectTest, ASubrectThatFitsIsKeptAsIs) {
    const RenderRegion r = ResolveRenderRegion(MakeRegion(100, 50, 10, 20, 50, 5), 200, 100, 200, 100);
    EXPECT_EQ(r.width, 100u);
    EXPECT_EQ(r.height, 50u);
    EXPECT_EQ(r.mvBaseX, 10u);
    EXPECT_EQ(r.mvBaseY, 20u);
    EXPECT_EQ(r.depthBaseX, 50u);
    EXPECT_EQ(r.depthBaseY, 5u);
}

TEST(MvRenderSubrectTest, ASubrectThatOverrunsATextureIsClippedToWhatBothTexturesHold) {
    const RenderRegion r = ResolveRenderRegion(MakeRegion(150, 80, 10, 20, 100, 5), 200, 100, 200, 100);
    EXPECT_EQ(r.width, 100u);
    EXPECT_EQ(r.height, 80u);
    EXPECT_EQ(r.mvBaseX, 10u);
    EXPECT_EQ(r.depthBaseX, 100u);
}

TEST(MvRenderSubrectTest, ASizeLargerThanTheTexturesFallsBackToTheFullTexture) {
    const RenderRegion wider = ResolveRenderRegion(MakeRegion(300, 50, 0, 0, 0, 0), 200, 100, 200, 100);
    EXPECT_EQ(wider.width, 200u);
    EXPECT_EQ(wider.height, 100u);
    const RenderRegion taller = ResolveRenderRegion(MakeRegion(100, 150, 0, 0, 0, 0), 200, 100, 200, 100);
    EXPECT_EQ(taller.width, 200u);
    EXPECT_EQ(taller.height, 100u);
    const RenderRegion both = ResolveRenderRegion(MakeRegion(400, 300, 0, 0, 0, 0), 200, 100, 200, 100);
    EXPECT_EQ(both.width, 200u);
    EXPECT_EQ(both.height, 100u);
}

TEST(MvRenderSubrectTest, ABaseOutsideATextureFallsBackToTheFullTexture) {
    const RenderRegion r = ResolveRenderRegion(MakeRegion(100, 50, 200, 0, 0, 0), 200, 100, 200, 100);
    EXPECT_EQ(r.width, 200u);
    EXPECT_EQ(r.height, 100u);
    EXPECT_EQ(r.mvBaseX, 0u);
    EXPECT_EQ(r.depthBaseX, 0u);
}

TEST(MvObjectMotionCaptureTest, AStaticPixelLeavesNoResidualAndRecordsItsViewDepth) {
    const ObjectMotionTexel t = CaptureObjectMotion(150, 25, DepthAtMetres2(), -25.0f, 0.0f, 1.0f, 1.0f, 200, 100,
                                                   TestProjection(), TestProjection(), Aside(1.0));
    EXPECT_EQ(t.residualX, 0.0f);
    EXPECT_EQ(t.residualY, 0.0f);
    EXPECT_NEAR(t.viewDepth, 2.0f, 1e-4f);
}

TEST(MvObjectMotionCaptureTest, AMovingPixelKeepsTheEnginesVectorLessTheStaticPredictionInPixels) {
    const ObjectMotionTexel t = CaptureObjectMotion(150, 25, DepthAtMetres2(), -17.0f, 3.0f, 1.0f, 1.0f, 200, 100,
                                                   TestProjection(), TestProjection(), Aside(1.0));
    EXPECT_NEAR(t.residualX, 8.0f, 1e-3f);
    EXPECT_NEAR(t.residualY, 3.0f, 1e-3f);
    EXPECT_NEAR(t.viewDepth, 2.0f, 1e-4f);
}

TEST(MvObjectMotionCaptureTest, TheResidualIsInPixelsWhateverTheMotionVectorScale) {
    const ObjectMotionTexel t = CaptureObjectMotion(150, 25, DepthAtMetres2(), -8.5f, 1.5f, 2.0f, 2.0f, 200, 100,
                                                   TestProjection(), TestProjection(), Aside(1.0));
    EXPECT_NEAR(t.residualX, 8.0f, 1e-3f);
    EXPECT_NEAR(t.residualY, 3.0f, 1e-3f);
}

TEST(MvObjectMotionCaptureTest, MotionInsideTheStaticGateIsZeroed) {
    const ObjectMotionTexel t = CaptureObjectMotion(150, 25, DepthAtMetres2(), -24.0f, 1.0f, 1.0f, 1.0f, 200, 100,
                                                   TestProjection(), TestProjection(), Aside(1.0));
    EXPECT_EQ(t.residualX, 0.0f);
    EXPECT_EQ(t.residualY, 0.0f);
}

TEST(MvObjectMotionCaptureTest, TheSkyHasNoResidualAndNoDepth) {
    const ObjectMotionTexel t = CaptureObjectMotion(150, 25, 0.0f, 4.0f, 0.0f, 1.0f, 1.0f, 200, 100, TestProjection(),
                                                   TestProjection(), Aside(1.0));
    EXPECT_EQ(t.residualX, 0.0f);
    EXPECT_EQ(t.residualY, 0.0f);
    EXPECT_EQ(t.viewDepth, 0.0f);
}

TEST(MvObjectMotionCaptureTest, TheViewDepthFollowsTheInfiniteReverseZModel) {
    const ObjectMotionTexel t = CaptureObjectMotion(150, 25, 0.5f, -25.0f, 0.0f, 1.0f, 1.0f, 200, 100,
                                                   InfiniteProjection(), TestProjection(), Aside(1.0));
    EXPECT_NEAR(t.viewDepth, 2.0f, 1e-4f);
    EXPECT_EQ(t.residualX, 0.0f);
}

TEST(MvObjectMotionCaptureTest, APixelBehindThePreviousCameraLeavesNoResidual) {
    RelativeTransform behind = Identity();
    behind.c[2] = 5.0f;
    const ObjectMotionTexel t = CaptureObjectMotion(150, 25, DepthAtMetres2(), -2.0f, 0.0f, 1.0f, 1.0f, 200, 100,
                                                   TestProjection(), TestProjection(), behind);
    EXPECT_EQ(t.residualX, 0.0f);
    EXPECT_NEAR(t.viewDepth, 2.0f, 1e-4f);
}

namespace {

std::vector<ObjectMotionTexel> EmptyObjectMotionCache() {
    return std::vector<ObjectMotionTexel>(static_cast<size_t>(kW) * static_cast<size_t>(kH));
}

void PutTexel(std::vector<ObjectMotionTexel>& cache, uint32_t x, uint32_t y, float rx, float ry, float viewDepth) {
    ObjectMotionTexel& t = cache[static_cast<size_t>(y) * 200 + x];
    t.residualX = rx;
    t.residualY = ry;
    t.viewDepth = viewDepth;
}

struct Recovered {
    RecoveryOutcome outcome;
    float x, y;
};

Recovered Recover(uint32_t px, uint32_t py, float depth, float mvX, float mvY, float scale,
                  const std::vector<ObjectMotionTexel>& cache, const RelativeTransform& toPrev,
                  const Projection& current = TestProjection(), const Projection& previous = TestProjection()) {
    Recovered r = {};
    r.outcome = RecoverObjectMotion(px, py, depth, mvX, mvY, scale, scale, 200, 100, current, previous, toPrev,
                                    cache.data(), r.x, r.y);
    return r;
}

float DepthAtMetres6() { return 5.0f / 60.0f; }

}

TEST(MvObjectMotionRecoveryTest, AStaticBackgroundPixelGainsNothing) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 125, 25, 0.0f, 0.0f, 2.0f);
    const Recovered r = Recover(150, 25, DepthAtMetres2(), -25.0f, 0.0f, 1.0f, cache, Aside(1.0));
    EXPECT_EQ(r.outcome, RecoveryOutcome::Applied);
    EXPECT_EQ(r.x, 0.0f);
    EXPECT_EQ(r.y, 0.0f);
}

TEST(MvObjectMotionRecoveryTest, AMovingForegroundPixelGainsTheOtherEyesResidual) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 125, 25, 8.0f, -4.0f, 2.0f);
    const Recovered r = Recover(150, 25, DepthAtMetres2(), -25.0f, 0.0f, 1.0f, cache, Aside(1.0));
    EXPECT_EQ(r.outcome, RecoveryOutcome::Applied);
    EXPECT_NEAR(r.x, 8.0f, 1e-4f);
    EXPECT_NEAR(r.y, -4.0f, 1e-4f);
}

TEST(MvObjectMotionRecoveryTest, TheResidualIsReturnedInTheMotionVectorsUnits) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 125, 25, 8.0f, -4.0f, 2.0f);
    const Recovered r = Recover(150, 25, DepthAtMetres2(), -12.5f, 0.0f, 2.0f, cache, Aside(1.0));
    EXPECT_EQ(r.outcome, RecoveryOutcome::Applied);
    EXPECT_NEAR(r.x, 4.0f, 1e-4f);
    EXPECT_NEAR(r.y, -2.0f, 1e-4f);
}

TEST(MvObjectMotionRecoveryTest, TheResidualIsScaledByTheRatioOfTheTwoEyesFields) {
    Projection otherEye = TestProjection();
    otherEye.tanHalfFovY = 2.0f;
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 112, 37, 3.0f, -1.0f, 2.0f);
    const Recovered r = Recover(150, 25, DepthAtMetres2(), -37.5f, 12.5f, 1.0f, cache, Aside(1.0), TestProjection(),
                                otherEye);
    EXPECT_EQ(r.outcome, RecoveryOutcome::Applied);
    EXPECT_NEAR(r.x, 6.0f, 1e-4f);
    EXPECT_NEAR(r.y, -2.0f, 1e-4f);
}

TEST(MvObjectMotionRecoveryTest, ADisoccludedBackgroundPixelGetsNoForegroundMotion) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 142, 25, 8.0f, -4.0f, 2.0f);
    const Recovered r = Recover(150, 25, DepthAtMetres6(), -8.3333f, 0.0f, 1.0f, cache, Aside(1.0));
    EXPECT_EQ(r.outcome, RecoveryOutcome::DepthRejected);
    EXPECT_EQ(r.x, 0.0f);
    EXPECT_EQ(r.y, 0.0f);
}

TEST(MvObjectMotionRecoveryTest, TheBackgroundItselfStillMatchesItsOwnDepthBehindTheObject) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 142, 25, 0.0f, 0.0f, 6.0f);
    const Recovered r = Recover(150, 25, DepthAtMetres6(), -8.3333f, 0.0f, 1.0f, cache, Aside(1.0));
    EXPECT_EQ(r.outcome, RecoveryOutcome::Applied);
}

TEST(MvObjectMotionRecoveryTest, TheDepthGateIsTwoPercentOfThePredictedDepth) {
    EXPECT_FLOAT_EQ(kObjectMotionDepthGate, 0.02f);
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 125, 25, 8.0f, 0.0f, 2.03f);
    EXPECT_EQ(Recover(150, 25, DepthAtMetres2(), -25.0f, 0.0f, 1.0f, cache, Aside(1.0)).outcome,
              RecoveryOutcome::Applied);
    PutTexel(cache, 125, 25, 8.0f, 0.0f, 2.05f);
    EXPECT_EQ(Recover(150, 25, DepthAtMetres2(), -25.0f, 0.0f, 1.0f, cache, Aside(1.0)).outcome,
              RecoveryOutcome::DepthRejected);
    PutTexel(cache, 125, 25, 8.0f, 0.0f, 1.97f);
    EXPECT_EQ(Recover(150, 25, DepthAtMetres2(), -25.0f, 0.0f, 1.0f, cache, Aside(1.0)).outcome,
              RecoveryOutcome::Applied);
    PutTexel(cache, 125, 25, 8.0f, 0.0f, 1.95f);
    EXPECT_EQ(Recover(150, 25, DepthAtMetres2(), -25.0f, 0.0f, 1.0f, cache, Aside(1.0)).outcome,
              RecoveryOutcome::DepthRejected);
}

TEST(MvObjectMotionRecoveryTest, AnEyeZeroPixelBeyondTheRightEdgeGetsNothing) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 199, 25, 8.0f, 0.0f, 2.0f);
    const Recovered r = Recover(190, 25, DepthAtMetres2(), 25.0f, 0.0f, 1.0f, cache, Aside(-1.0));
    EXPECT_EQ(r.outcome, RecoveryOutcome::OutsideSubrect);
    EXPECT_EQ(r.x, 0.0f);
}

TEST(MvObjectMotionRecoveryTest, AnEyeZeroPixelBeforeTheLeftEdgeGetsNothing) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 0, 25, 8.0f, 0.0f, 2.0f);
    const Recovered r = Recover(3, 25, DepthAtMetres2(), -25.0f, 0.0f, 1.0f, cache, Aside(1.0));
    EXPECT_EQ(r.outcome, RecoveryOutcome::OutsideSubrect);
}

TEST(MvObjectMotionRecoveryTest, TheEyeZeroPixelIsFoundInsideTheSubrectNotTheTexture) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 103, 25, 8.0f, 0.0f, 2.0f);
    float x = 0, y = 0;
    EXPECT_EQ(RecoverObjectMotion(90, 25, DepthAtMetres2(), 12.5f, 0.0f, 1.0f, 1.0f, 100, 100, TestProjection(),
                                  TestProjection(), Aside(-1.0), cache.data(), x, y),
              RecoveryOutcome::OutsideSubrect);
}

TEST(MvObjectMotionRecoveryTest, ASkyPixelGetsNothing) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 150, 25, 8.0f, 0.0f, 2.0f);
    const Recovered r = Recover(150, 25, 0.0f, 0.0f, 0.0f, 1.0f, cache, Identity());
    EXPECT_EQ(r.outcome, RecoveryOutcome::Sky);
    EXPECT_EQ(r.x, 0.0f);
}

TEST(MvObjectMotionRecoveryTest, AForegroundPixelThatLandsOnTheOtherEyesSkyGetsNothing) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 125, 25, 8.0f, 0.0f, 0.0f);
    const Recovered r = Recover(150, 25, DepthAtMetres2(), -25.0f, 0.0f, 1.0f, cache, Aside(1.0));
    EXPECT_EQ(r.outcome, RecoveryOutcome::DepthRejected);
}

TEST(MvObjectMotionRecoveryTest, InfiniteReverseZMatchesTheFiniteSceneAndMixesWithIt) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 125, 25, 8.0f, -4.0f, 2.0f);
    const Recovered infinite = Recover(150, 25, 0.5f, -25.0f, 0.0f, 1.0f, cache, Aside(1.0), InfiniteProjection(),
                                       TestProjection());
    EXPECT_EQ(infinite.outcome, RecoveryOutcome::Applied);
    EXPECT_NEAR(infinite.x, 8.0f, 1e-4f);
    const ObjectMotionTexel captured = CaptureObjectMotion(125, 25, 0.5f, 33.0f, -4.0f, 1.0f, 1.0f, 200, 100,
                                                          InfiniteProjection(), TestProjection(), Aside(-1.0));
    EXPECT_NEAR(captured.viewDepth, 2.0f, 1e-4f);
    EXPECT_NEAR(captured.residualX, 8.0f, 1e-3f);
    EXPECT_NEAR(captured.residualY, -4.0f, 1e-3f);
    PutTexel(cache, 125, 25, captured.residualX, captured.residualY, captured.viewDepth);
    const Recovered mixed = Recover(150, 25, DepthAtMetres2(), -25.0f, 0.0f, 1.0f, cache, Aside(1.0));
    EXPECT_EQ(mixed.outcome, RecoveryOutcome::Applied);
}

TEST(MvObjectMotionRecoveryTest, ASkyAtInfiniteDepthIsNotRecovered) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 150, 25, 8.0f, 0.0f, kInfiniteSkyViewDepth);
    EXPECT_EQ(Recover(150, 25, 0.0f, 0.0f, 0.0f, 1.0f, cache, Identity(), InfiniteProjection()).outcome,
              RecoveryOutcome::Sky);
}

TEST(MvObjectMotionRecoveryTest, ACameraAttachedPixelIsNotStaticConsistentSoItIsLeftAlone) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 125, 25, 30.0f, 0.0f, 2.0f);
    const Recovered r = Recover(150, 25, DepthAtMetres2(), 0.0f, 0.0f, 1.0f, cache, Aside(1.0));
    EXPECT_EQ(r.outcome, RecoveryOutcome::NotStatic);
    EXPECT_EQ(r.x, 0.0f);
    EXPECT_EQ(r.y, 0.0f);
}

TEST(MvObjectMotionRecoveryTest, APixelBehindTheOtherEyeIsUnavailable) {
    RelativeTransform behind = Identity();
    behind.c[2] = 5.0f;
    auto cache = EmptyObjectMotionCache();
    EXPECT_EQ(Recover(150, 25, DepthAtMetres2(), 0.0f, 0.0f, 1.0f, cache, behind).outcome,
              RecoveryOutcome::Unavailable);
}

namespace {

Recovered Final(uint32_t px, uint32_t py, float depth, float mvX, float mvY, const std::vector<ObjectMotionTexel>& cache,
                bool gateNonStatic) {
    Recovered r = {};
    r.outcome = CorrectMotionVectorWithRecovery(px, py, depth, mvX, mvY, 1.0f, 1.0f, 200, 100, TestProjection(),
                                                TestProjection(), TestProjection(), Aside(1.0), Aside(0.0),
                                                cache.data(), r.x, r.y, 1.0f, gateNonStatic);
    return r;
}

float FinalWithoutRecovery(uint32_t px, uint32_t py, float depth, float mvX, float mvY, bool gateNonStatic,
                           float& outY) {
    float x = 0, y = 0;
    CorrectMotionVector(px, py, depth, mvX, mvY, 1.0f, 1.0f, 200, 100, TestProjection(), TestProjection(),
                        TestProjection(), Aside(1.0), Aside(0.0), x, y, 1.0f, gateNonStatic);
    outY = y;
    return x;
}

}

TEST(MvObjectMotionRecoveryTest, AMovingObjectEndsUpWithItsOwnMotionOnTopOfTheCameraCorrection) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 125, 25, 8.0f, -4.0f, 2.0f);
    for (bool gated : {true, false}) {
        const Recovered r = Final(150, 25, DepthAtMetres2(), -25.0f, 0.0f, cache, gated);
        EXPECT_EQ(r.outcome, RecoveryOutcome::Applied);
        EXPECT_NEAR(r.x, 8.0f, 1e-3f);
        EXPECT_NEAR(r.y, -4.0f, 1e-3f);
    }
}

TEST(MvObjectMotionRecoveryTest, ACameraAttachedPixelEndsNoFurtherFromItsSameEyePreviousPositionThanWithoutRecovery) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 125, 25, 30.0f, -12.0f, 2.0f);
    for (bool gated : {true, false}) {
        float offY = 0.0f;
        const float offX = FinalWithoutRecovery(150, 25, DepthAtMetres2(), 0.0f, 0.0f, gated, offY);
        const Recovered on = Final(150, 25, DepthAtMetres2(), 0.0f, 0.0f, cache, gated);
        EXPECT_LE(std::hypot(on.x, on.y), std::hypot(offX, offY) + 1e-4f) << gated;
        EXPECT_EQ(on.x, offX);
        EXPECT_EQ(on.y, offY);
    }
}

TEST(MvObjectMotionRecoveryTest, ADisoccludedBackgroundEndsExactlyWhereTheCameraCorrectionPutsIt) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 142, 25, 8.0f, -4.0f, 2.0f);
    float offY = 0.0f;
    const float offX = FinalWithoutRecovery(150, 25, DepthAtMetres6(), -8.3333f, 0.0f, true, offY);
    const Recovered on = Final(150, 25, DepthAtMetres6(), -8.3333f, 0.0f, cache, true);
    EXPECT_EQ(on.x, offX);
    EXPECT_EQ(on.y, offY);
}

TEST(MvObjectMotionRecoveryTest, AGatedPixelTheCorrectionKeepsIsNotRecovered) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 125, 25, 8.0f, 0.0f, 2.0f);
    const Recovered r = Final(150, 25, DepthAtMetres2(), -10.0f, 0.0f, cache, true);
    EXPECT_EQ(r.outcome, RecoveryOutcome::Unavailable);
    EXPECT_EQ(r.x, -10.0f);
}

namespace {

RecoveryClass ClassOf(uint32_t px, uint32_t py, float depth, float mvX, float mvY,
                      const std::vector<ObjectMotionTexel>& cache, const RelativeTransform& toPrev) {
    return ClassifyRecovery(Recover(px, py, depth, mvX, mvY, 1.0f, cache, toPrev).outcome);
}

SampleResult SampleOf(RecoveryClass c) {
    SampleResult s;
    s.recovery = static_cast<uint32_t>(c);
    return s;
}

}

TEST(MvRecoveryClassTest, TheClassValuesAreWhatTheShaderWritesIntoTheSpareElement) {
    EXPECT_EQ(static_cast<uint32_t>(RecoveryClass::NotMeasured), 0u);
    EXPECT_EQ(static_cast<uint32_t>(RecoveryClass::Hit), 1u);
    EXPECT_EQ(static_cast<uint32_t>(RecoveryClass::DepthRejected), 2u);
    EXPECT_EQ(static_cast<uint32_t>(RecoveryClass::OutOfSubrect), 3u);
    EXPECT_EQ(static_cast<uint32_t>(RecoveryClass::Other), 4u);
}

TEST(MvRecoveryClassTest, EveryOutcomeOfTheRecoveryMapsToOneClass) {
    EXPECT_EQ(ClassifyRecovery(RecoveryOutcome::Applied), RecoveryClass::Hit);
    EXPECT_EQ(ClassifyRecovery(RecoveryOutcome::DepthRejected), RecoveryClass::DepthRejected);
    EXPECT_EQ(ClassifyRecovery(RecoveryOutcome::OutsideSubrect), RecoveryClass::OutOfSubrect);
    EXPECT_EQ(ClassifyRecovery(RecoveryOutcome::Unavailable), RecoveryClass::Other);
    EXPECT_EQ(ClassifyRecovery(RecoveryOutcome::NotStatic), RecoveryClass::Other);
    EXPECT_EQ(ClassifyRecovery(RecoveryOutcome::Sky), RecoveryClass::Other);
}

TEST(MvRecoveryClassTest, AMovingForegroundPixelThatMatchesTheOtherEyesDepthIsAHit) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 125, 25, 8.0f, -4.0f, 2.0f);
    EXPECT_EQ(ClassOf(150, 25, DepthAtMetres2(), -25.0f, 0.0f, cache, Aside(1.0)), RecoveryClass::Hit);
}

TEST(MvRecoveryClassTest, AStaticBackgroundPixelThatMatchesTheOtherEyesDepthIsAlsoAHit) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 142, 25, 0.0f, 0.0f, 6.0f);
    EXPECT_EQ(ClassOf(150, 25, DepthAtMetres6(), -8.3333f, 0.0f, cache, Aside(1.0)), RecoveryClass::Hit);
}

TEST(MvRecoveryClassTest, ADisoccludedBackgroundPixelIsDepthRejected) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 142, 25, 8.0f, -4.0f, 2.0f);
    EXPECT_EQ(ClassOf(150, 25, DepthAtMetres6(), -8.3333f, 0.0f, cache, Aside(1.0)), RecoveryClass::DepthRejected);
}

TEST(MvRecoveryClassTest, APixelWhoseOtherEyePixelHasNoCapturedDepthIsDepthRejected) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 125, 25, 8.0f, 0.0f, 0.0f);
    EXPECT_EQ(ClassOf(150, 25, DepthAtMetres2(), -25.0f, 0.0f, cache, Aside(1.0)), RecoveryClass::DepthRejected);
}

TEST(MvRecoveryClassTest, APixelWhoseOtherEyePixelIsBeyondEitherEdgeIsOutOfSubrect) {
    auto cache = EmptyObjectMotionCache();
    EXPECT_EQ(ClassOf(190, 25, DepthAtMetres2(), 25.0f, 0.0f, cache, Aside(-1.0)), RecoveryClass::OutOfSubrect);
    EXPECT_EQ(ClassOf(3, 25, DepthAtMetres2(), -25.0f, 0.0f, cache, Aside(1.0)), RecoveryClass::OutOfSubrect);
}

TEST(MvRecoveryClassTest, SkyCameraAttachedAndUnprojectablePixelsAreInNoneOfTheThree) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 125, 25, 30.0f, 0.0f, 2.0f);
    EXPECT_EQ(ClassOf(150, 25, 0.0f, 0.0f, 0.0f, cache, Identity()), RecoveryClass::Other);
    EXPECT_EQ(ClassOf(150, 25, DepthAtMetres2(), 0.0f, 0.0f, cache, Aside(1.0)), RecoveryClass::Other);
    RelativeTransform behind = Identity();
    behind.c[2] = 5.0f;
    EXPECT_EQ(ClassOf(150, 25, DepthAtMetres2(), 0.0f, 0.0f, cache, behind), RecoveryClass::Other);
}

TEST(MvRecoverySummaryTest, TheSummaryCountsEachClassOverTheMeasuredSamples) {
    std::vector<SampleResult> samples;
    for (int i = 0; i < 5; ++i) samples.push_back(SampleOf(RecoveryClass::Hit));
    for (int i = 0; i < 3; ++i) samples.push_back(SampleOf(RecoveryClass::DepthRejected));
    for (int i = 0; i < 2; ++i) samples.push_back(SampleOf(RecoveryClass::OutOfSubrect));
    for (int i = 0; i < 4; ++i) samples.push_back(SampleOf(RecoveryClass::Other));
    for (int i = 0; i < 6; ++i) samples.push_back(SampleOf(RecoveryClass::NotMeasured));
    const SelfCheckStats stats = Summarize(samples.data(), samples.size());
    EXPECT_TRUE(stats.recovery.measured);
    EXPECT_EQ(stats.recovery.samples, 14u);
    EXPECT_EQ(stats.recovery.hit, 5u);
    EXPECT_EQ(stats.recovery.depthRejected, 3u);
    EXPECT_EQ(stats.recovery.outOfSubrect, 2u);
    EXPECT_EQ(stats.recovery.other, 4u);
}

TEST(MvRecoverySummaryTest, SamplesThatWereNeverMeasuredLeaveTheSummaryUnmeasured) {
    std::vector<SampleResult> samples(16);
    const SelfCheckStats stats = Summarize(samples.data(), samples.size());
    EXPECT_FALSE(stats.recovery.measured);
    EXPECT_EQ(stats.recovery.samples, 0u);
    EXPECT_EQ(stats.recovery.hit, 0u);
}

TEST(MvRecoverySummaryTest, TheSpareElementOfAGpuSampleCarriesTheClassAfterTheViewDepth) {
    SampleResult s;
    s.viewDepth = 2.0f;
    s.recovery = 3;
    const uint32_t* words = reinterpret_cast<const uint32_t*>(&s);
    EXPECT_EQ(words[12], 0x40000000u);
    EXPECT_EQ(words[13], 3u);
}

TEST(MvRecoverySummaryTest, TheLastTwoWordsOfAGpuSampleCarryTheEngineDifferenceAndTheRecoveryValue) {
    SampleResult s;
    s.engineDiff = 1.0f;
    s.recoveryValue = 2.0f;
    const uint32_t* words = reinterpret_cast<const uint32_t*>(&s);
    EXPECT_EQ(words[14], 0x3F800000u);
    EXPECT_EQ(words[15], 0x40000000u);
}

TEST(MvEngineMotionTest, AStaticPixelDiffersFromTheStaticPredictionByNothing) {
    EXPECT_NEAR(EngineMotionDifference(150, 25, DepthAtMetres2(), -25.0f, 0.0f, 1.0f, 1.0f, 200, 100,
                                       TestProjection(), TestProjection(), Aside(1.0)),
                0.0f, 1e-3f);
}

TEST(MvEngineMotionTest, AMovingPixelDiffersByTheDistanceFromThePredictionInPixels) {
    EXPECT_NEAR(EngineMotionDifference(150, 25, DepthAtMetres2(), -21.0f, 3.0f, 1.0f, 1.0f, 200, 100,
                                       TestProjection(), TestProjection(), Aside(1.0)),
                5.0f, 1e-3f);
}

TEST(MvEngineMotionTest, TheDifferenceIsInPixelsWhateverTheMotionVectorScale) {
    EXPECT_NEAR(EngineMotionDifference(150, 25, DepthAtMetres2(), -10.5f, 1.5f, 2.0f, 2.0f, 200, 100,
                                       TestProjection(), TestProjection(), Aside(1.0)),
                5.0f, 1e-3f);
}

TEST(MvEngineMotionTest, TheSkyAnAbsentScaleAndAPointBehindThePreviousCameraAreNotMeasured) {
    EXPECT_EQ(EngineMotionDifference(150, 25, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 200, 100, TestProjection(),
                                     TestProjection(), Aside(1.0)),
              kNotMeasuredPx);
    EXPECT_EQ(EngineMotionDifference(150, 25, DepthAtMetres2(), -25.0f, 0.0f, 0.0f, 0.0f, 200, 100,
                                     TestProjection(), TestProjection(), Aside(1.0)),
              kNotMeasuredPx);
    RelativeTransform behind = Identity();
    behind.c[2] = 5.0f;
    EXPECT_EQ(EngineMotionDifference(150, 25, DepthAtMetres2(), 0.0f, 0.0f, 1.0f, 1.0f, 200, 100,
                                     TestProjection(), TestProjection(), behind),
              kNotMeasuredPx);
}

TEST(MvEngineMotionTest, ThePredictionIsTowardThePreviousFramesCameraAtItsOwnFieldOfView) {
    Projection wide = TestProjection();
    wide.tanHalfFovY = 2.0f;
    const float narrow = EngineMotionDifference(150, 25, DepthAtMetres2(), -25.0f, 0.0f, 1.0f, 1.0f, 200, 100,
                                                TestProjection(), TestProjection(), Aside(1.0));
    const float other = EngineMotionDifference(150, 25, DepthAtMetres2(), -25.0f, 0.0f, 1.0f, 1.0f, 200, 100,
                                               TestProjection(), wide, Aside(1.0));
    EXPECT_NEAR(narrow, 0.0f, 1e-3f);
    EXPECT_GT(other, 1.0f);
}

namespace {

SampleResult EngineSample(float diff, SampleStatus status = SampleStatus::Valid) {
    SampleResult s;
    s.status = static_cast<uint32_t>(status);
    s.engineDiff = diff;
    return s;
}

}

TEST(MvEngineMotionSummaryTest, TheSummaryCountsValidSamplesAboveHalfAPixelAndTheirMean) {
    EXPECT_FLOAT_EQ(kEngineMotionThresholdPx, 0.5f);
    std::vector<SampleResult> samples = {EngineSample(0.0f), EngineSample(0.2f), EngineSample(0.5f),
                                         EngineSample(0.6f), EngineSample(2.0f), EngineSample(3.0f),
                                         EngineSample(9.0f, SampleStatus::OffScreen),
                                         EngineSample(kNotMeasuredPx)};
    const SelfCheckStats stats = Summarize(samples.data(), samples.size());
    EXPECT_EQ(stats.engineMotion.measured, 6u);
    EXPECT_EQ(stats.engineMotion.above, 3u);
    EXPECT_NEAR(stats.engineMotion.aboveFraction, 0.5, 1e-9);
    EXPECT_NEAR(stats.engineMotion.aboveMean, (0.6 + 2.0 + 3.0) / 3.0, 1e-6);
}

TEST(MvEngineMotionSummaryTest, AGridWithNothingAboveTheThresholdHasAZeroMean) {
    std::vector<SampleResult> samples = {EngineSample(0.1f), EngineSample(0.4f)};
    const SelfCheckStats stats = Summarize(samples.data(), samples.size());
    EXPECT_EQ(stats.engineMotion.measured, 2u);
    EXPECT_EQ(stats.engineMotion.above, 0u);
    EXPECT_EQ(stats.engineMotion.aboveMean, 0.0);
}

TEST(MvEngineMotionSummaryTest, SamplesThatWereNeverMeasuredLeaveTheSummaryUnmeasured) {
    std::vector<SampleResult> samples(16);
    const SelfCheckStats stats = Summarize(samples.data(), samples.size());
    EXPECT_EQ(stats.engineMotion.measured, 0u);
    EXPECT_EQ(stats.engineMotion.above, 0u);
}

namespace {

struct Detailed {
    RecoveryOutcome outcome;
    RecoveryDetail detail;
};

Detailed RecoverWithDetail(uint32_t px, uint32_t py, float depth, float mvX, float mvY, float scale,
                           const std::vector<ObjectMotionTexel>& cache, const RelativeTransform& toPrev,
                           const Projection& previous = TestProjection()) {
    Detailed d = {};
    float addX = 0.0f, addY = 0.0f;
    d.outcome = RecoverObjectMotion(px, py, depth, mvX, mvY, scale, scale, 200, 100, TestProjection(), previous,
                                    toPrev, cache.data(), addX, addY, &d.detail);
    return d;
}

}

TEST(MvRecoveryDetailTest, AHitReportsTheAddedMotionInPixelsAndThePredictedDepth) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 125, 25, 3.0f, 4.0f, 2.0f);
    const Detailed d = RecoverWithDetail(150, 25, DepthAtMetres2(), -25.0f, 0.0f, 1.0f, cache, Aside(1.0));
    ASSERT_EQ(d.outcome, RecoveryOutcome::Applied);
    EXPECT_NEAR(d.detail.addedPx, 5.0f, 1e-4f);
    EXPECT_NEAR(d.detail.predictedDepth, 2.0f, 1e-3f);
}

TEST(MvRecoveryDetailTest, TheAddedMotionIsInPixelsWhateverTheMotionVectorScale) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 125, 25, 3.0f, 4.0f, 2.0f);
    const Detailed d = RecoverWithDetail(150, 25, DepthAtMetres2(), -12.5f, 0.0f, 2.0f, cache, Aside(1.0));
    ASSERT_EQ(d.outcome, RecoveryOutcome::Applied);
    EXPECT_NEAR(d.detail.addedPx, 5.0f, 1e-4f);
}

TEST(MvRecoveryDetailTest, TheAddedMotionIsScaledByTheRatioOfTheTwoEyesFields) {
    Projection otherEye = TestProjection();
    otherEye.tanHalfFovY = 2.0f;
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 112, 37, 3.0f, -1.0f, 2.0f);
    const Detailed d = RecoverWithDetail(150, 25, DepthAtMetres2(), -37.5f, 12.5f, 1.0f, cache, Aside(1.0), otherEye);
    ASSERT_EQ(d.outcome, RecoveryOutcome::Applied);
    EXPECT_NEAR(d.detail.addedPx, std::hypot(6.0f, -2.0f), 1e-4f);
}

TEST(MvRecoveryDetailTest, AStaticHitAddsNothing) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 125, 25, 0.0f, 0.0f, 2.0f);
    const Detailed d = RecoverWithDetail(150, 25, DepthAtMetres2(), -25.0f, 0.0f, 1.0f, cache, Aside(1.0));
    ASSERT_EQ(d.outcome, RecoveryOutcome::Applied);
    EXPECT_EQ(d.detail.addedPx, 0.0f);
}

TEST(MvRecoveryDetailTest, ARejectionWhereTheOtherEyeSawANearerSurfaceHasANegativeRelativeError) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 125, 25, 8.0f, 0.0f, 1.0f);
    const Detailed d = RecoverWithDetail(150, 25, DepthAtMetres2(), -25.0f, 0.0f, 1.0f, cache, Aside(1.0));
    ASSERT_EQ(d.outcome, RecoveryOutcome::DepthRejected);
    EXPECT_NEAR(d.detail.depthError, -0.5f, 1e-3f);
    EXPECT_NEAR(d.detail.predictedDepth, 2.0f, 1e-3f);
    EXPECT_EQ(d.detail.addedPx, 0.0f);
}

TEST(MvRecoveryDetailTest, ARejectionWhereTheOtherEyeSawAFartherSurfaceHasAPositiveRelativeError) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 125, 25, 0.0f, 0.0f, 6.0f);
    const Detailed d = RecoverWithDetail(150, 25, DepthAtMetres2(), -25.0f, 0.0f, 1.0f, cache, Aside(1.0));
    ASSERT_EQ(d.outcome, RecoveryOutcome::DepthRejected);
    EXPECT_NEAR(d.detail.depthError, 2.0f, 1e-3f);
}

TEST(MvRecoveryDetailTest, ARejectionJustPastTheGateKeepsItsSmallRelativeError) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 125, 25, 0.0f, 0.0f, 2.06f);
    const Detailed d = RecoverWithDetail(150, 25, DepthAtMetres2(), -25.0f, 0.0f, 1.0f, cache, Aside(1.0));
    ASSERT_EQ(d.outcome, RecoveryOutcome::DepthRejected);
    EXPECT_NEAR(d.detail.depthError, 0.03f, 1e-3f);
}

TEST(MvRecoveryDetailTest, ARejectionWhereTheOtherEyeCapturedNoDepthSaysSo) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 125, 25, 8.0f, 0.0f, 0.0f);
    const Detailed d = RecoverWithDetail(150, 25, DepthAtMetres2(), -25.0f, 0.0f, 1.0f, cache, Aside(1.0));
    ASSERT_EQ(d.outcome, RecoveryOutcome::DepthRejected);
    EXPECT_EQ(d.detail.depthError, kNoCapturedDepth);
    EXPECT_NEAR(d.detail.predictedDepth, 2.0f, 1e-3f);
}

TEST(MvRecoveryDetailTest, OutcomesThatNeverReachTheDepthGateLeaveTheDetailEmpty) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 125, 25, 8.0f, 0.0f, 2.0f);
    const Detailed sky = RecoverWithDetail(150, 25, 0.0f, 0.0f, 0.0f, 1.0f, cache, Identity());
    EXPECT_EQ(sky.outcome, RecoveryOutcome::Sky);
    EXPECT_EQ(sky.detail.predictedDepth, 0.0f);
    const Detailed notStatic = RecoverWithDetail(150, 25, DepthAtMetres2(), 0.0f, 0.0f, 1.0f, cache, Aside(1.0));
    EXPECT_EQ(notStatic.outcome, RecoveryOutcome::NotStatic);
    EXPECT_EQ(notStatic.detail.predictedDepth, 0.0f);
    const Detailed outside = RecoverWithDetail(190, 25, DepthAtMetres2(), 25.0f, 0.0f, 1.0f, cache, Aside(-1.0));
    EXPECT_EQ(outside.outcome, RecoveryOutcome::OutsideSubrect);
    EXPECT_EQ(outside.detail.predictedDepth, 0.0f);
}

TEST(MvRecoveryDetailTest, TheDetailDoesNotChangeWhatTheRecoveryAdds) {
    auto cache = EmptyObjectMotionCache();
    PutTexel(cache, 125, 25, 8.0f, -4.0f, 2.0f);
    float withX = 0.0f, withY = 0.0f, withoutX = 0.0f, withoutY = 0.0f;
    RecoveryDetail detail;
    EXPECT_EQ(RecoverObjectMotion(150, 25, DepthAtMetres2(), -25.0f, 0.0f, 1.0f, 1.0f, 200, 100, TestProjection(),
                                  TestProjection(), Aside(1.0), cache.data(), withX, withY, &detail),
              RecoverObjectMotion(150, 25, DepthAtMetres2(), -25.0f, 0.0f, 1.0f, 1.0f, 200, 100, TestProjection(),
                                  TestProjection(), Aside(1.0), cache.data(), withoutX, withoutY));
    EXPECT_EQ(withX, withoutX);
    EXPECT_EQ(withY, withoutY);
}

TEST(MvRecoveryPackTest, TheClassSurvivesPackingAndTheDepthIsKeptInSixtyFourthsOfAMetreForHitsAndRejections) {
    EXPECT_EQ(UnpackRecoveryClass(PackRecovery(RecoveryClass::Hit, 6.5f)), RecoveryClass::Hit);
    EXPECT_EQ(UnpackRecoveryClass(PackRecovery(RecoveryClass::DepthRejected, 6.5f)), RecoveryClass::DepthRejected);
    EXPECT_FLOAT_EQ(UnpackPredictedDepth(PackRecovery(RecoveryClass::Hit, 6.5f)), 6.5f);
    EXPECT_NEAR(UnpackPredictedDepth(PackRecovery(RecoveryClass::DepthRejected, 12.3f)), 12.3f, 1.0f / 64.0f);
}

TEST(MvRecoveryPackTest, OtherClassesCarryNoDepthAndTheDepthSaturates) {
    EXPECT_EQ(PackRecovery(RecoveryClass::Other, 5.0f), static_cast<uint32_t>(RecoveryClass::Other));
    EXPECT_EQ(PackRecovery(RecoveryClass::OutOfSubrect, 5.0f), static_cast<uint32_t>(RecoveryClass::OutOfSubrect));
    EXPECT_EQ(UnpackPredictedDepth(PackRecovery(RecoveryClass::Hit, 0.0f)), 0.0f);
    EXPECT_NEAR(UnpackPredictedDepth(PackRecovery(RecoveryClass::Hit, 5000.0f)), 65535.0f / 64.0f, 1e-3f);
    EXPECT_EQ(UnpackRecoveryClass(PackRecovery(RecoveryClass::Hit, 5000.0f)), RecoveryClass::Hit);
}

namespace {

SampleResult HitSample(float addedPx, float depth) {
    SampleResult s;
    s.recovery = PackRecovery(RecoveryClass::Hit, depth);
    s.recoveryValue = addedPx;
    return s;
}

SampleResult RejectedSample(float relativeError, float depth) {
    SampleResult s;
    s.recovery = PackRecovery(RecoveryClass::DepthRejected, depth);
    s.recoveryValue = relativeError;
    return s;
}

}

TEST(MvRecoveryDetailSummaryTest, TheAddedMotionOfTheHitsIsSummarisedInPixels) {
    EXPECT_FLOAT_EQ(kAddedMotionThresholdPx, 0.5f);
    std::vector<SampleResult> samples = {HitSample(0.0f, 4.0f), HitSample(0.4f, 6.0f), HitSample(0.6f, 8.0f),
                                         HitSample(12.0f, 10.0f)};
    const SelfCheckStats stats = Summarize(samples.data(), samples.size());
    EXPECT_EQ(stats.recovery.hit, 4u);
    EXPECT_NEAR(stats.recovery.detail.addedMean, 3.25, 1e-6);
    EXPECT_NEAR(stats.recovery.detail.addedMax, 12.0, 1e-6);
    EXPECT_EQ(stats.recovery.detail.addedAbove, 2u);
    EXPECT_NEAR(stats.recovery.detail.hitMedianDepth, 7.0, 1.0 / 64.0);
}

TEST(MvRecoveryDetailSummaryTest, TheRejectionsAreBucketedByRelativeDepthErrorAndSplitNearerFromFarther) {
    std::vector<SampleResult> samples = {RejectedSample(-0.03f, 3.0f), RejectedSample(0.07f, 5.0f),
                                         RejectedSample(-0.3f, 7.0f),   RejectedSample(0.9f, 9.0f),
                                         RejectedSample(-0.6f, 11.0f),  RejectedSample(kNoCapturedDepth, 13.0f)};
    const SelfCheckStats stats = Summarize(samples.data(), samples.size());
    EXPECT_EQ(stats.recovery.depthRejected, 6u);
    EXPECT_EQ(stats.recovery.detail.errorBuckets[0], 1u);
    EXPECT_EQ(stats.recovery.detail.errorBuckets[1], 1u);
    EXPECT_EQ(stats.recovery.detail.errorBuckets[2], 1u);
    EXPECT_EQ(stats.recovery.detail.errorBuckets[3], 2u);
    EXPECT_EQ(stats.recovery.detail.noCapturedDepth, 1u);
    EXPECT_EQ(stats.recovery.detail.nearer, 3u);
    EXPECT_EQ(stats.recovery.detail.farther, 2u);
    EXPECT_NEAR(stats.recovery.detail.rejectedMedianDepth, 8.0, 1.0 / 64.0);
}

TEST(MvRecoveryDetailSummaryTest, AnErrorOfExactlyHalfIsInTheLastBucket) {
    std::vector<SampleResult> samples = {RejectedSample(0.5f, 4.0f), RejectedSample(-0.5f, 4.0f)};
    const SelfCheckStats stats = Summarize(samples.data(), samples.size());
    EXPECT_EQ(stats.recovery.detail.errorBuckets[2], 0u);
    EXPECT_EQ(stats.recovery.detail.errorBuckets[3], 2u);
}

TEST(MvRecoveryDetailSummaryTest, HitsAndRejectionsKeepTheirOwnMedians) {
    std::vector<SampleResult> samples = {HitSample(0.0f, 2.0f), RejectedSample(0.2f, 20.0f),
                                         RejectedSample(0.2f, 30.0f)};
    const SelfCheckStats stats = Summarize(samples.data(), samples.size());
    EXPECT_NEAR(stats.recovery.detail.hitMedianDepth, 2.0, 1.0 / 64.0);
    EXPECT_NEAR(stats.recovery.detail.rejectedMedianDepth, 25.0, 1.0 / 64.0);
}

TEST(MvRecoveryDetailSummaryTest, TheClassCountsStillWorkWhenThePredictedDepthIsPackedInTheSameWord) {
    std::vector<SampleResult> samples = {HitSample(0.0f, 9.0f), RejectedSample(0.2f, 9.0f), SampleOf(RecoveryClass::Other)};
    const SelfCheckStats stats = Summarize(samples.data(), samples.size());
    EXPECT_EQ(stats.recovery.hit, 1u);
    EXPECT_EQ(stats.recovery.depthRejected, 1u);
    EXPECT_EQ(stats.recovery.other, 1u);
}

TEST(MvRecoveryDetailSummaryTest, ASummaryWithoutHitsOrRejectionsHasEmptyDetail) {
    std::vector<SampleResult> samples(8);
    const SelfCheckStats stats = Summarize(samples.data(), samples.size());
    EXPECT_EQ(stats.recovery.detail.addedMax, 0.0);
    EXPECT_EQ(stats.recovery.detail.hitMedianDepth, 0.0);
    EXPECT_EQ(stats.recovery.detail.rejectedMedianDepth, 0.0);
    EXPECT_EQ(stats.recovery.detail.nearer, 0u);
}

TEST(MvEngineMotionLineTest, TheLineNamesTheShareOfValidSamplesOffTheStaticPredictionAndTheirMean) {
    MvSelfCheckReport report;
    report.eye = 1;
    report.evalIndex = 42;
    report.stats.engineMotion.measured = 800;
    report.stats.engineMotion.above = 100;
    report.stats.engineMotion.aboveFraction = 0.125;
    report.stats.engineMotion.aboveMean = 3.25;
    EXPECT_EQ(FormatMvEngineMotionReport("NgxInterceptor", "Eval", report),
              "NgxInterceptor: [Diag] MvCheck EngineMotion Eye=1 Eval #42 offStatic=12.5% (100 of 800) mean=3.250 px "
              "(engine vector more than 0.5 px from the static prediction toward the previous rendered frame)");
}

TEST(MvEngineMotionLineTest, TheUnitAndPrefixFollowTheUpscaler) {
    MvSelfCheckReport report;
    report.stats.engineMotion.measured = 10;
    EXPECT_NE(FormatMvEngineMotionReport("FidelityFxInterceptor", "Dispatch", report)
                  .find("FidelityFxInterceptor: [Diag] MvCheck EngineMotion Eye=0 Dispatch #0"),
              std::string::npos);
}

TEST(MvEngineMotionLineTest, AReportThatMeasuredNothingHasNoLine) {
    MvSelfCheckReport report;
    EXPECT_TRUE(FormatMvEngineMotionReport("NgxInterceptor", "Eval", report).empty());
}

namespace {

MvSelfCheckReport ObjectMotionReport() {
    MvSelfCheckReport report;
    report.eye = 1;
    report.evalIndex = 42;
    report.stats.recovery.measured = true;
    report.stats.recovery.samples = 1000;
    report.stats.recovery.hit = 304;
    report.stats.recovery.depthRejected = 220;
    RecoveryDetailStats& d = report.stats.recovery.detail;
    d.addedMean = 0.412;
    d.addedMax = 18.3;
    d.addedAbove = 37;
    d.errorBuckets[0] = 100;
    d.errorBuckets[1] = 60;
    d.errorBuckets[2] = 40;
    d.errorBuckets[3] = 15;
    d.noCapturedDepth = 5;
    d.nearer = 130;
    d.farther = 85;
    d.hitMedianDepth = 6.9;
    d.rejectedMedianDepth = 7.5;
    return report;
}

}

TEST(MvObjectMotionLineTest, TheLineCarriesTheAddedMotionTheRejectionBucketsAndTheMedianDepths) {
    EXPECT_EQ(FormatMvObjectMotionReport("NgxInterceptor", "Eval", ObjectMotionReport()),
              "NgxInterceptor: [Diag] MvCheck ObjMotion Eye=1 Eval #42 added: hits=304 mean=0.412 px max=18.300 px "
              ">0.5px=37 | rejected=220 2-5%=100 5-10%=60 10-50%=40 >50%=15 noDepth=5 nearer=130 farther=85 "
              "| median depth hit=6.9 m rejected=7.5 m");
}

TEST(MvObjectMotionLineTest, TheUnitAndPrefixFollowTheUpscaler) {
    EXPECT_NE(FormatMvObjectMotionReport("FidelityFxInterceptor", "Dispatch", ObjectMotionReport())
                  .find("FidelityFxInterceptor: [Diag] MvCheck ObjMotion Eye=1 Dispatch #42"),
              std::string::npos);
}

TEST(MvObjectMotionLineTest, AReportWithoutRecoveryHasNoLine) {
    MvSelfCheckReport report = ObjectMotionReport();
    report.stats.recovery = RecoveryStats{};
    EXPECT_TRUE(FormatMvObjectMotionReport("NgxInterceptor", "Eval", report).empty());
}

TEST(MvObjectMotionLineTest, WithoutHitsOrRejectionsTheLineSaysSoInsteadOfPrintingEmptyStatistics) {
    MvSelfCheckReport report = ObjectMotionReport();
    report.stats.recovery.hit = 0;
    report.stats.recovery.depthRejected = 0;
    report.stats.recovery.detail = RecoveryDetailStats{};
    EXPECT_EQ(FormatMvObjectMotionReport("NgxInterceptor", "Eval", report),
              "NgxInterceptor: [Diag] MvCheck ObjMotion Eye=1 Eval #42 added: hits=0 | rejected=0 "
              "| median depth hit=n/a rejected=n/a");
}

TEST(MvObjectMotionLineTest, TheRecoveryLineAndTheMvCheckLineAreUntouched) {
    MvSelfCheckReport withDetail = ObjectMotionReport();
    MvSelfCheckReport without = ObjectMotionReport();
    without.stats.recovery.detail = RecoveryDetailStats{};
    without.stats.engineMotion = EngineMotionStats{};
    EXPECT_EQ(FormatMvRecoveryReport("NgxInterceptor", "Eval", withDetail),
              FormatMvRecoveryReport("NgxInterceptor", "Eval", without));
    EXPECT_EQ(FormatMvSelfCheckReport("NgxInterceptor", "Eval", withDetail),
              FormatMvSelfCheckReport("NgxInterceptor", "Eval", without));
}

namespace {

using Microsoft::WRL::ComPtr;

class SpyGraphicsCommandList final : public ID3D12GraphicsCommandList {
public:
    explicit SpyGraphicsCommandList(ID3D12GraphicsCommandList* inner) : m_inner(inner) {}

    uint32_t dispatchCount = 0;
    std::vector<std::array<UINT, 3>> dispatchSizes;
    std::vector<ID3D12Resource*> copyDestinations;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override {
        return m_inner->QueryInterface(riid, ppvObject);
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_refCount; }
    ULONG STDMETHODCALLTYPE Release() override { return --m_refCount; }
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
    HRESULT STDMETHODCALLTYPE GetDevice(REFIID riid, void** ppvDevice) override {
        return m_inner->GetDevice(riid, ppvDevice);
    }
    D3D12_COMMAND_LIST_TYPE STDMETHODCALLTYPE GetType() override { return m_inner->GetType(); }
    HRESULT STDMETHODCALLTYPE Close() override { return m_inner->Close(); }
    HRESULT STDMETHODCALLTYPE Reset(ID3D12CommandAllocator* pAllocator, ID3D12PipelineState* pInitialState) override {
        return m_inner->Reset(pAllocator, pInitialState);
    }
    void STDMETHODCALLTYPE ClearState(ID3D12PipelineState* pPipelineState) override { m_inner->ClearState(pPipelineState); }
    void STDMETHODCALLTYPE DrawInstanced(UINT a, UINT b, UINT c, UINT d) override { m_inner->DrawInstanced(a, b, c, d); }
    void STDMETHODCALLTYPE DrawIndexedInstanced(UINT a, UINT b, UINT c, INT d, UINT e) override {
        m_inner->DrawIndexedInstanced(a, b, c, d, e);
    }
    void STDMETHODCALLTYPE Dispatch(UINT x, UINT y, UINT z) override {
        ++dispatchCount;
        dispatchSizes.push_back({x, y, z});
        m_inner->Dispatch(x, y, z);
    }
    void STDMETHODCALLTYPE CopyBufferRegion(ID3D12Resource* dst, UINT64 dstOff, ID3D12Resource* src, UINT64 srcOff, UINT64 n) override {
        m_inner->CopyBufferRegion(dst, dstOff, src, srcOff, n);
    }
    void STDMETHODCALLTYPE CopyTextureRegion(const D3D12_TEXTURE_COPY_LOCATION* dst, UINT x, UINT y, UINT z,
                                             const D3D12_TEXTURE_COPY_LOCATION* src, const D3D12_BOX* box) override {
        m_inner->CopyTextureRegion(dst, x, y, z, src, box);
    }
    void STDMETHODCALLTYPE CopyResource(ID3D12Resource* pDstResource, ID3D12Resource* pSrcResource) override {
        copyDestinations.push_back(pDstResource);
        m_inner->CopyResource(pDstResource, pSrcResource);
    }
    void STDMETHODCALLTYPE CopyTiles(ID3D12Resource* a, const D3D12_TILED_RESOURCE_COORDINATE* b,
                                     const D3D12_TILE_REGION_SIZE* c, ID3D12Resource* d, UINT64 e,
                                     D3D12_TILE_COPY_FLAGS f) override {
        m_inner->CopyTiles(a, b, c, d, e, f);
    }
    void STDMETHODCALLTYPE ResolveSubresource(ID3D12Resource* a, UINT b, ID3D12Resource* c, UINT d, DXGI_FORMAT e) override {
        m_inner->ResolveSubresource(a, b, c, d, e);
    }
    void STDMETHODCALLTYPE IASetPrimitiveTopology(D3D12_PRIMITIVE_TOPOLOGY t) override { m_inner->IASetPrimitiveTopology(t); }
    void STDMETHODCALLTYPE RSSetViewports(UINT n, const D3D12_VIEWPORT* v) override { m_inner->RSSetViewports(n, v); }
    void STDMETHODCALLTYPE RSSetScissorRects(UINT n, const D3D12_RECT* r) override { m_inner->RSSetScissorRects(n, r); }
    void STDMETHODCALLTYPE OMSetBlendFactor(const FLOAT f[4]) override { m_inner->OMSetBlendFactor(f); }
    void STDMETHODCALLTYPE OMSetStencilRef(UINT ref) override { m_inner->OMSetStencilRef(ref); }
    void STDMETHODCALLTYPE SetPipelineState(ID3D12PipelineState* pso) override { m_inner->SetPipelineState(pso); }
    void STDMETHODCALLTYPE ResourceBarrier(UINT n, const D3D12_RESOURCE_BARRIER* b) override { m_inner->ResourceBarrier(n, b); }
    void STDMETHODCALLTYPE ExecuteBundle(ID3D12GraphicsCommandList* b) override { m_inner->ExecuteBundle(b); }
    void STDMETHODCALLTYPE SetDescriptorHeaps(UINT n, ID3D12DescriptorHeap* const* h) override { m_inner->SetDescriptorHeaps(n, h); }
    void STDMETHODCALLTYPE SetComputeRootSignature(ID3D12RootSignature* rs) override { m_inner->SetComputeRootSignature(rs); }
    void STDMETHODCALLTYPE SetGraphicsRootSignature(ID3D12RootSignature* rs) override { m_inner->SetGraphicsRootSignature(rs); }
    void STDMETHODCALLTYPE SetComputeRootDescriptorTable(UINT i, D3D12_GPU_DESCRIPTOR_HANDLE h) override {
        m_inner->SetComputeRootDescriptorTable(i, h);
    }
    void STDMETHODCALLTYPE SetGraphicsRootDescriptorTable(UINT i, D3D12_GPU_DESCRIPTOR_HANDLE h) override {
        m_inner->SetGraphicsRootDescriptorTable(i, h);
    }
    void STDMETHODCALLTYPE SetComputeRoot32BitConstant(UINT i, UINT v, UINT o) override {
        m_inner->SetComputeRoot32BitConstant(i, v, o);
    }
    void STDMETHODCALLTYPE SetGraphicsRoot32BitConstant(UINT i, UINT v, UINT o) override {
        m_inner->SetGraphicsRoot32BitConstant(i, v, o);
    }
    void STDMETHODCALLTYPE SetComputeRoot32BitConstants(UINT i, UINT n, const void* d, UINT o) override {
        m_inner->SetComputeRoot32BitConstants(i, n, d, o);
    }
    void STDMETHODCALLTYPE SetGraphicsRoot32BitConstants(UINT i, UINT n, const void* d, UINT o) override {
        m_inner->SetGraphicsRoot32BitConstants(i, n, d, o);
    }
    void STDMETHODCALLTYPE SetComputeRootConstantBufferView(UINT i, D3D12_GPU_VIRTUAL_ADDRESS a) override {
        m_inner->SetComputeRootConstantBufferView(i, a);
    }
    void STDMETHODCALLTYPE SetGraphicsRootConstantBufferView(UINT i, D3D12_GPU_VIRTUAL_ADDRESS a) override {
        m_inner->SetGraphicsRootConstantBufferView(i, a);
    }
    void STDMETHODCALLTYPE SetComputeRootShaderResourceView(UINT i, D3D12_GPU_VIRTUAL_ADDRESS a) override {
        m_inner->SetComputeRootShaderResourceView(i, a);
    }
    void STDMETHODCALLTYPE SetGraphicsRootShaderResourceView(UINT i, D3D12_GPU_VIRTUAL_ADDRESS a) override {
        m_inner->SetGraphicsRootShaderResourceView(i, a);
    }
    void STDMETHODCALLTYPE SetComputeRootUnorderedAccessView(UINT i, D3D12_GPU_VIRTUAL_ADDRESS a) override {
        m_inner->SetComputeRootUnorderedAccessView(i, a);
    }
    void STDMETHODCALLTYPE SetGraphicsRootUnorderedAccessView(UINT i, D3D12_GPU_VIRTUAL_ADDRESS a) override {
        m_inner->SetGraphicsRootUnorderedAccessView(i, a);
    }
    void STDMETHODCALLTYPE IASetIndexBuffer(const D3D12_INDEX_BUFFER_VIEW* v) override { m_inner->IASetIndexBuffer(v); }
    void STDMETHODCALLTYPE IASetVertexBuffers(UINT s, UINT n, const D3D12_VERTEX_BUFFER_VIEW* v) override {
        m_inner->IASetVertexBuffers(s, n, v);
    }
    void STDMETHODCALLTYPE SOSetTargets(UINT s, UINT n, const D3D12_STREAM_OUTPUT_BUFFER_VIEW* v) override {
        m_inner->SOSetTargets(s, n, v);
    }
    void STDMETHODCALLTYPE OMSetRenderTargets(UINT n, const D3D12_CPU_DESCRIPTOR_HANDLE* rt, BOOL single,
                                              const D3D12_CPU_DESCRIPTOR_HANDLE* ds) override {
        m_inner->OMSetRenderTargets(n, rt, single, ds);
    }
    void STDMETHODCALLTYPE ClearDepthStencilView(D3D12_CPU_DESCRIPTOR_HANDLE h, D3D12_CLEAR_FLAGS f, FLOAT d, UINT8 s,
                                                 UINT n, const D3D12_RECT* r) override {
        m_inner->ClearDepthStencilView(h, f, d, s, n, r);
    }
    void STDMETHODCALLTYPE ClearRenderTargetView(D3D12_CPU_DESCRIPTOR_HANDLE h, const FLOAT c[4], UINT n,
                                                 const D3D12_RECT* r) override {
        m_inner->ClearRenderTargetView(h, c, n, r);
    }
    void STDMETHODCALLTYPE ClearUnorderedAccessViewUint(D3D12_GPU_DESCRIPTOR_HANDLE g, D3D12_CPU_DESCRIPTOR_HANDLE c,
                                                        ID3D12Resource* r, const UINT v[4], UINT n,
                                                        const D3D12_RECT* rects) override {
        m_inner->ClearUnorderedAccessViewUint(g, c, r, v, n, rects);
    }
    void STDMETHODCALLTYPE ClearUnorderedAccessViewFloat(D3D12_GPU_DESCRIPTOR_HANDLE g, D3D12_CPU_DESCRIPTOR_HANDLE c,
                                                         ID3D12Resource* r, const FLOAT v[4], UINT n,
                                                         const D3D12_RECT* rects) override {
        m_inner->ClearUnorderedAccessViewFloat(g, c, r, v, n, rects);
    }
    void STDMETHODCALLTYPE DiscardResource(ID3D12Resource* r, const D3D12_DISCARD_REGION* reg) override {
        m_inner->DiscardResource(r, reg);
    }
    void STDMETHODCALLTYPE BeginQuery(ID3D12QueryHeap* h, D3D12_QUERY_TYPE t, UINT i) override {
        m_inner->BeginQuery(h, t, i);
    }
    void STDMETHODCALLTYPE EndQuery(ID3D12QueryHeap* h, D3D12_QUERY_TYPE t, UINT i) override {
        m_inner->EndQuery(h, t, i);
    }
    void STDMETHODCALLTYPE ResolveQueryData(ID3D12QueryHeap* h, D3D12_QUERY_TYPE t, UINT s, UINT n, ID3D12Resource* dst,
                                            UINT64 off) override {
        m_inner->ResolveQueryData(h, t, s, n, dst, off);
    }
    void STDMETHODCALLTYPE SetPredication(ID3D12Resource* b, UINT64 off, D3D12_PREDICATION_OP op) override {
        m_inner->SetPredication(b, off, op);
    }
    void STDMETHODCALLTYPE SetMarker(UINT m, const void* d, UINT s) override { m_inner->SetMarker(m, d, s); }
    void STDMETHODCALLTYPE BeginEvent(UINT m, const void* d, UINT s) override { m_inner->BeginEvent(m, d, s); }
    void STDMETHODCALLTYPE EndEvent() override { m_inner->EndEvent(); }
    void STDMETHODCALLTYPE ExecuteIndirect(ID3D12CommandSignature* cs, UINT m, ID3D12Resource* a, UINT64 ao,
                                           ID3D12Resource* c, UINT64 co) override {
        m_inner->ExecuteIndirect(cs, m, a, ao, c, co);
    }

private:
    ID3D12GraphicsCommandList* m_inner;
    ULONG m_refCount = 1;
};

struct WarpMvPassContext {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> cmdList;

    bool Init() {
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> warp;
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) ||
            FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) ||
            FAILED(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)))) {
            return false;
        }
        D3D12_COMMAND_QUEUE_DESC qd{};
        qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        if (FAILED(device->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue)))) return false;
        if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)))) return false;
        if (FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr,
                                             IID_PPV_ARGS(&cmdList)))) {
            return false;
        }
        return true;
    }

    ComPtr<ID3D12Resource> CreateTex2D(UINT width, UINT height, DXGI_FORMAT format, UINT16 arraySize = 1) {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width;
        desc.Height = height;
        desc.DepthOrArraySize = arraySize;
        desc.MipLevels = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        ComPtr<ID3D12Resource> res;
        device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                        D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE |
                                            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                                        nullptr, IID_PPV_ARGS(&res));
        return res;
    }

    ComPtr<ID3D12Resource> CreateBuffer(D3D12_HEAP_TYPE type, UINT64 size, D3D12_RESOURCE_STATES state) {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = type;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = size;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> res;
        device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&res));
        return res;
    }

    void Barrier(ID3D12Resource* res, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource = res;
        b.Transition.StateBefore = from;
        b.Transition.StateAfter = to;
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        cmdList->ResourceBarrier(1, &b);
    }

    static constexpr D3D12_RESOURCE_STATES kShaderRead =
        D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;

    void UploadTexels(ID3D12Resource* tex, const std::vector<float>& texels) {
        const D3D12_RESOURCE_DESC desc = tex->GetDesc();
        const UINT floatsPerPixel = desc.Format == DXGI_FORMAT_R32G32_FLOAT ? 2 : 1;
        const UINT rowBytes = static_cast<UINT>(desc.Width) * floatsPerPixel * sizeof(float);
        const UINT pitch = (rowBytes + 255u) & ~255u;
        ComPtr<ID3D12Resource> upload = CreateBuffer(D3D12_HEAP_TYPE_UPLOAD, UINT64(pitch) * desc.Height,
                                                     D3D12_RESOURCE_STATE_GENERIC_READ);
        ASSERT_TRUE(upload);
        uint8_t* mapped = nullptr;
        ASSERT_TRUE(SUCCEEDED(upload->Map(0, nullptr, reinterpret_cast<void**>(&mapped))));
        for (UINT y = 0; y < desc.Height; ++y) {
            memcpy(mapped + UINT64(y) * pitch, reinterpret_cast<const uint8_t*>(texels.data()) + UINT64(y) * rowBytes,
                   rowBytes);
        }
        upload->Unmap(0, nullptr);
        Barrier(tex, kShaderRead, D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION dst{};
        dst.pResource = tex;
        dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        D3D12_TEXTURE_COPY_LOCATION src{};
        src.pResource = upload.Get();
        src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint.Footprint = {desc.Format, static_cast<UINT>(desc.Width), desc.Height, 1, pitch};
        cmdList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        Barrier(tex, D3D12_RESOURCE_STATE_COPY_DEST, kShaderRead);
        ExecuteAndWait();
    }

    std::vector<float> ReadTexels(ID3D12Resource* tex) {
        const D3D12_RESOURCE_DESC desc = tex->GetDesc();
        const UINT floatsPerPixel = desc.Format == DXGI_FORMAT_R32G32_FLOAT ? 2 : 1;
        const UINT rowBytes = static_cast<UINT>(desc.Width) * floatsPerPixel * sizeof(float);
        const UINT pitch = (rowBytes + 255u) & ~255u;
        ComPtr<ID3D12Resource> readback = CreateBuffer(D3D12_HEAP_TYPE_READBACK, UINT64(pitch) * desc.Height,
                                                       D3D12_RESOURCE_STATE_COPY_DEST);
        std::vector<float> texels;
        if (!readback) return texels;
        Barrier(tex, kShaderRead, D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION dst{};
        dst.pResource = readback.Get();
        dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint.Footprint = {desc.Format, static_cast<UINT>(desc.Width), desc.Height, 1, pitch};
        D3D12_TEXTURE_COPY_LOCATION src{};
        src.pResource = tex;
        src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        cmdList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        Barrier(tex, D3D12_RESOURCE_STATE_COPY_SOURCE, kShaderRead);
        ExecuteAndWait();
        uint8_t* mapped = nullptr;
        if (FAILED(readback->Map(0, nullptr, reinterpret_cast<void**>(&mapped)))) return texels;
        texels.resize(static_cast<size_t>(desc.Width) * desc.Height * floatsPerPixel);
        for (UINT y = 0; y < desc.Height; ++y) {
            memcpy(reinterpret_cast<uint8_t*>(texels.data()) + UINT64(y) * rowBytes, mapped + UINT64(y) * pitch,
                   rowBytes);
        }
        D3D12_RANGE none{0, 0};
        readback->Unmap(0, &none);
        return texels;
    }

    void ExecuteAndWait() {
        ASSERT_TRUE(SUCCEEDED(cmdList->Close()));
        ID3D12CommandList* lists[] = {cmdList.Get()};
        queue->ExecuteCommandLists(1, lists);
        ComPtr<ID3D12Fence> fence;
        ASSERT_TRUE(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))));
        HANDLE evt = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        ASSERT_NE(evt, nullptr);
        ASSERT_TRUE(SUCCEEDED(queue->Signal(fence.Get(), 1)));
        ASSERT_TRUE(SUCCEEDED(fence->SetEventOnCompletion(1, evt)));
        EXPECT_EQ(WaitForSingleObject(evt, 10000), WAIT_OBJECT_0);
        CloseHandle(evt);
        ASSERT_TRUE(SUCCEEDED(allocator->Reset()));
        ASSERT_TRUE(SUCCEEDED(cmdList->Reset(allocator.Get(), nullptr)));
    }
};

MvSelfCheckRequest MakeSelfCheckRequest(uint64_t evalIndex) {
    MvSelfCheckRequest req;
    req.eye = 0;
    req.evalIndex = evalIndex;
    req.mvScaleX = 1.0f;
    req.mvScaleY = 1.0f;
    req.current = TestProjection();
    req.previous = TestProjection();
    req.toPrevious = Identity();
    return req;
}

}

TEST(D3D12MotionVectorPassTest, RejectsMismatchedDimensionsAndTextureArrays) {
    WarpMvPassContext gpu;
    ASSERT_TRUE(gpu.Init());

    auto pass = CreateD3D12MotionVectorPass();
    auto mv = gpu.CreateTex2D(64, 64, DXGI_FORMAT_R16G16_FLOAT);
    auto depthSame = gpu.CreateTex2D(64, 64, DXGI_FORMAT_R32_FLOAT);
    auto depthMismatch = gpu.CreateTex2D(32, 64, DXGI_FORMAT_R32_FLOAT);
    auto mvArray = gpu.CreateTex2D(64, 64, DXGI_FORMAT_R16G16_FLOAT, 2);
    auto depthArray = gpu.CreateTex2D(64, 64, DXGI_FORMAT_R32_FLOAT, 2);
    ASSERT_TRUE(mv && depthSame && depthMismatch && mvArray && depthArray);

    MvPassInputs mismatchInputs;
    mismatchInputs.cmdList = gpu.cmdList.Get();
    mismatchInputs.depth = depthMismatch.Get();
    mismatchInputs.motionVectors = mv.Get();
    MvPassResult mismatchRes = pass->Record(mismatchInputs);
    EXPECT_FALSE(mismatchRes.ok);
    EXPECT_FALSE(mismatchRes.failureReason.empty());

    MvPassInputs mvArrayInputs;
    mvArrayInputs.cmdList = gpu.cmdList.Get();
    mvArrayInputs.depth = depthSame.Get();
    mvArrayInputs.motionVectors = mvArray.Get();
    MvPassResult mvArrayRes = pass->Record(mvArrayInputs);
    EXPECT_FALSE(mvArrayRes.ok);
    EXPECT_FALSE(mvArrayRes.failureReason.empty());

    MvPassInputs depthArrayInputs;
    depthArrayInputs.cmdList = gpu.cmdList.Get();
    depthArrayInputs.depth = depthArray.Get();
    depthArrayInputs.motionVectors = mv.Get();
    MvPassResult depthArrayRes = pass->Record(depthArrayInputs);
    EXPECT_FALSE(depthArrayRes.ok);
    EXPECT_FALSE(depthArrayRes.failureReason.empty());
}

TEST(D3D12MotionVectorPassTest, SkipsComputeDispatchWhenNeitherCorrectionNorSelfCheckIsRequested) {
    WarpMvPassContext gpu;
    ASSERT_TRUE(gpu.Init());

    auto pass = CreateD3D12MotionVectorPass();
    auto mv = gpu.CreateTex2D(64, 64, DXGI_FORMAT_R16G16_FLOAT);
    auto depth = gpu.CreateTex2D(64, 64, DXGI_FORMAT_R32_FLOAT);
    ASSERT_TRUE(mv && depth);

    SpyGraphicsCommandList spy(gpu.cmdList.Get());
    MvPassInputs inputs;
    inputs.cmdList = &spy;
    inputs.depth = depth.Get();
    inputs.motionVectors = mv.Get();
    MvPassResult res = pass->Record(inputs);
    EXPECT_TRUE(res.ok) << res.failureReason;
    EXPECT_EQ(res.output, mv.Get());
    EXPECT_EQ(spy.dispatchCount, 0u);
    EXPECT_TRUE(spy.copyDestinations.empty());
}

TEST(D3D12MotionVectorPassTest, RecordSelfCheckGuardsActiveReadbackSlotsAgainstOverwrite) {
    WarpMvPassContext gpu;
    ASSERT_TRUE(gpu.Init());

    auto pass = CreateD3D12MotionVectorPass();
    auto mv = gpu.CreateTex2D(64, 64, DXGI_FORMAT_R16G16_FLOAT);
    auto depth = gpu.CreateTex2D(64, 64, DXGI_FORMAT_R32_FLOAT);
    ASSERT_TRUE(mv && depth);

    SpyGraphicsCommandList spy(gpu.cmdList.Get());
    for (uint64_t i = 0; i < 8; ++i) {
        MvSelfCheckRequest req = MakeSelfCheckRequest(i);
        MvPassInputs inputs;
        inputs.cmdList = &spy;
        inputs.depth = depth.Get();
        inputs.motionVectors = mv.Get();
        inputs.selfCheck = &req;
        MvPassResult res = pass->Record(inputs);
        ASSERT_TRUE(res.ok) << res.failureReason;
    }
    ASSERT_EQ(spy.copyDestinations.size(), 8u);

    MvSelfCheckRequest ninthReq = MakeSelfCheckRequest(99);
    MvPassInputs ninthInputs;
    ninthInputs.cmdList = &spy;
    ninthInputs.depth = depth.Get();
    ninthInputs.motionVectors = mv.Get();
    ninthInputs.selfCheck = &ninthReq;
    MvPassResult ninthRes = pass->Record(ninthInputs);
    EXPECT_TRUE(ninthRes.ok) << ninthRes.failureReason;
    EXPECT_EQ(spy.copyDestinations.size(), 8u);

    gpu.ExecuteAndWait();

    std::vector<MvSelfCheckReport> collected;
    for (int poll = 0; poll < 10; ++poll) {
        auto batch = pass->PollSelfCheck();
        collected.insert(collected.end(), batch.begin(), batch.end());
    }
    ASSERT_EQ(collected.size(), 8u);
    for (size_t i = 0; i < collected.size(); ++i) {
        EXPECT_EQ(collected[i].evalIndex, i);
    }

    MvSelfCheckRequest afterDrainReq = MakeSelfCheckRequest(100);
    MvPassInputs afterDrainInputs;
    afterDrainInputs.cmdList = &spy;
    afterDrainInputs.depth = depth.Get();
    afterDrainInputs.motionVectors = mv.Get();
    afterDrainInputs.selfCheck = &afterDrainReq;
    MvPassResult afterDrainRes = pass->Record(afterDrainInputs);
    ASSERT_TRUE(afterDrainRes.ok) << afterDrainRes.failureReason;
    EXPECT_EQ(spy.copyDestinations.size(), 9u);
}

namespace {

MvCorrectionRequest MakeCorrectionRequest(const RenderRegion& region) {
    MvCorrectionRequest req;
    req.current = TestProjection();
    req.previousFrame = TestProjection();
    req.sameEye = TestProjection();
    req.toPreviousFrame = Aside(1.0);
    req.toSameEye = Aside(0.0);
    req.region = region;
    return req;
}

}

TEST(D3D12MotionVectorPassTest, CorrectionDispatchesOnlyOverTheSubrect) {
    WarpMvPassContext gpu;
    ASSERT_TRUE(gpu.Init());

    auto pass = CreateD3D12MotionVectorPass();
    auto mv = gpu.CreateTex2D(200, 100, DXGI_FORMAT_R32G32_FLOAT);
    auto depth = gpu.CreateTex2D(200, 100, DXGI_FORMAT_R32_FLOAT);
    ASSERT_TRUE(mv && depth);

    SpyGraphicsCommandList spy(gpu.cmdList.Get());
    MvCorrectionRequest correction = MakeCorrectionRequest(MakeRegion(100, 50, 10, 20, 50, 5));
    MvPassInputs inputs;
    inputs.cmdList = &spy;
    inputs.depth = depth.Get();
    inputs.motionVectors = mv.Get();
    inputs.correction = &correction;
    MvPassResult res = pass->Record(inputs);
    ASSERT_TRUE(res.ok) << res.failureReason;
    ASSERT_EQ(spy.dispatchSizes.size(), 1u);
    EXPECT_EQ(spy.dispatchSizes[0][0], 13u);
    EXPECT_EQ(spy.dispatchSizes[0][1], 7u);
}

TEST(D3D12MotionVectorPassTest, ASubrectLargerThanTheTexturesDispatchesOverTheWholeTexture) {
    WarpMvPassContext gpu;
    ASSERT_TRUE(gpu.Init());

    auto pass = CreateD3D12MotionVectorPass();
    auto mv = gpu.CreateTex2D(200, 100, DXGI_FORMAT_R32G32_FLOAT);
    auto depth = gpu.CreateTex2D(200, 100, DXGI_FORMAT_R32_FLOAT);
    ASSERT_TRUE(mv && depth);

    SpyGraphicsCommandList spy(gpu.cmdList.Get());
    MvCorrectionRequest correction = MakeCorrectionRequest(MakeRegion(1280, 1440, 0, 0, 0, 0));
    MvPassInputs inputs;
    inputs.cmdList = &spy;
    inputs.depth = depth.Get();
    inputs.motionVectors = mv.Get();
    inputs.correction = &correction;
    MvPassResult res = pass->Record(inputs);
    ASSERT_TRUE(res.ok) << res.failureReason;
    ASSERT_EQ(spy.dispatchSizes.size(), 1u);
    EXPECT_EQ(spy.dispatchSizes[0][0], 25u);
    EXPECT_EQ(spy.dispatchSizes[0][1], 13u);
}

TEST(D3D12MotionVectorPassTest, AnUnsetSubrectDispatchesOverTheWholeTexture) {
    WarpMvPassContext gpu;
    ASSERT_TRUE(gpu.Init());

    auto pass = CreateD3D12MotionVectorPass();
    auto mv = gpu.CreateTex2D(200, 100, DXGI_FORMAT_R32G32_FLOAT);
    auto depth = gpu.CreateTex2D(200, 100, DXGI_FORMAT_R32_FLOAT);
    ASSERT_TRUE(mv && depth);

    SpyGraphicsCommandList spy(gpu.cmdList.Get());
    MvCorrectionRequest correction = MakeCorrectionRequest(RenderRegion{});
    MvPassInputs inputs;
    inputs.cmdList = &spy;
    inputs.depth = depth.Get();
    inputs.motionVectors = mv.Get();
    inputs.correction = &correction;
    MvPassResult res = pass->Record(inputs);
    ASSERT_TRUE(res.ok) << res.failureReason;
    ASSERT_EQ(spy.dispatchSizes.size(), 1u);
    EXPECT_EQ(spy.dispatchSizes[0][0], 25u);
    EXPECT_EQ(spy.dispatchSizes[0][1], 13u);
}

TEST(D3D12MotionVectorPassTest, TheCorrectShaderMatchesTheCpuMirrorOnAnOffsetSubrectWithDifferentBases) {
    WarpMvPassContext gpu;
    ASSERT_TRUE(gpu.Init());

    auto pass = CreateD3D12MotionVectorPass();
    auto mv = gpu.CreateTex2D(200, 100, DXGI_FORMAT_R32G32_FLOAT);
    auto depth = gpu.CreateTex2D(200, 100, DXGI_FORMAT_R32_FLOAT);
    ASSERT_TRUE(mv && depth);
    RegionScene scene(MakeRegion(100, 50, 10, 20, 50, 5), 50, kDepthZ2, -12.5f, kDepthZ4, -6.25f);
    gpu.UploadTexels(depth.Get(), scene.depth);
    gpu.UploadTexels(mv.Get(), scene.mv);

    SpyGraphicsCommandList spy(gpu.cmdList.Get());
    MvCorrectionRequest correction = MakeCorrectionRequest(scene.region);
    MvPassInputs inputs;
    inputs.cmdList = &spy;
    inputs.depth = depth.Get();
    inputs.motionVectors = mv.Get();
    inputs.correction = &correction;
    MvPassResult res = pass->Record(inputs);
    ASSERT_TRUE(res.ok) << res.failureReason;
    ASSERT_NE(res.output, mv.Get());

    const std::vector<float> corrected = gpu.ReadTexels(res.output);
    ASSERT_EQ(corrected.size(), scene.out.size());
    scene.out = corrected;
    scene.ExpectRegionCorrectedToZero();
}

TEST(D3D12MotionVectorPassTest, TheSelfCheckShaderScoresTheSubrectAtBothBases) {
    WarpMvPassContext gpu;
    ASSERT_TRUE(gpu.Init());

    auto pass = CreateD3D12MotionVectorPass();
    auto mv = gpu.CreateTex2D(200, 100, DXGI_FORMAT_R32G32_FLOAT);
    auto depth = gpu.CreateTex2D(200, 100, DXGI_FORMAT_R32_FLOAT);
    ASSERT_TRUE(mv && depth);
    RegionScene scene(MakeRegion(100, 50, 10, 20, 50, 5), 50, kDepthZ2, -12.5f, kDepthZ4, -6.25f);
    gpu.UploadTexels(depth.Get(), scene.depth);
    gpu.UploadTexels(mv.Get(), scene.mv);

    SpyGraphicsCommandList spy(gpu.cmdList.Get());
    MvSelfCheckRequest check = MakeSelfCheckRequest(1);
    check.toPrevious = Aside(1.0);
    check.region = scene.region;
    MvPassInputs inputs;
    inputs.cmdList = &spy;
    inputs.depth = depth.Get();
    inputs.motionVectors = mv.Get();
    inputs.selfCheck = &check;
    MvPassResult res = pass->Record(inputs);
    ASSERT_TRUE(res.ok) << res.failureReason;
    gpu.ExecuteAndWait();

    std::vector<MvSelfCheckReport> reports;
    for (int poll = 0; poll < 10 && reports.empty(); ++poll) reports = pass->PollSelfCheck();
    ASSERT_EQ(reports.size(), 1u);

    std::vector<SampleResult> expected;
    for (uint32_t gy = 0; gy < 32; ++gy) {
        for (uint32_t gx = 0; gx < 32; ++gx) {
            expected.push_back(EvaluateRegionSample(scene.region, gx, gy, 32, scene.depth.data(), scene.texW,
                                                    scene.mv.data(), scene.texW, 1.0f, 1.0f, TestProjection(),
                                                    TestProjection(), Aside(1.0)));
        }
    }
    const SelfCheckStats want = Summarize(expected.data(), expected.size());
    const SelfCheckStats& got = reports[0].stats;
    EXPECT_EQ(got.valid, want.valid);
    EXPECT_EQ(got.skipped, want.skipped);
    EXPECT_NEAR(got.meanToPrevious, want.meanToPrevious, 1e-3);
    EXPECT_NEAR(got.k, want.k, 1e-3);
    EXPECT_NEAR(got.rawMinX, -12.5, 1e-6);
    EXPECT_NEAR(got.rawMaxX, -6.25, 1e-6);
}

namespace {

constexpr float kStereoShift = 0.9f;
constexpr float kStaticShiftZ2 = 11.25f;
constexpr float kStaticShiftZ6 = 3.75f;
constexpr float kHalfFloatResidualTolerance = 1e-2f;

struct ObjectMotionGpuScene {
    uint32_t texW = 200;
    uint32_t texH = 100;
    RenderRegion region = MakeRegion(100, 50, 10, 20, 50, 5);
    std::vector<float> depth0;
    std::vector<float> mv0;
    std::vector<float> depth1;
    std::vector<float> mv1;

    ObjectMotionGpuScene()
        : depth0(static_cast<size_t>(texW) * texH, kSentinelDepth),
          mv0(static_cast<size_t>(texW) * texH * 2, kSentinelMv),
          depth1(static_cast<size_t>(texW) * texH, kSentinelDepth),
          mv1(static_cast<size_t>(texW) * texH * 2, kSentinelMv) {
        for (uint32_t y = 0; y < region.height; ++y) {
            for (uint32_t x = 0; x < region.width; ++x) {
                const bool sky = x < 5;
                const bool moving = x >= 30 && x < 60 && y >= 10 && y < 30;
                Put0(x, y, sky ? 0.0f : kDepthZ2, sky ? 0.0f : (moving ? kStaticShiftZ2 + 8.0f : kStaticShiftZ2),
                     moving ? -4.0f : 0.0f);
                const bool background = x >= 60 && x < 70;
                const bool cab = x >= 45 && x < 55 && y >= 15 && y < 25;
                Put1(x, y, background ? DepthAtMetres6Gpu() : kDepthZ2,
                     cab ? 0.0f : (background ? -kStaticShiftZ6 : -kStaticShiftZ2));
            }
        }
    }

    static float DepthAtMetres6Gpu() { return 5.0f / 60.0f; }

    void Put0(uint32_t x, uint32_t y, float depth, float mvX, float mvY) {
        depth0[static_cast<size_t>(y + region.depthBaseY) * texW + x + region.depthBaseX] = depth;
        const size_t m = (static_cast<size_t>(y + region.mvBaseY) * texW + x + region.mvBaseX) * 2;
        mv0[m] = mvX;
        mv0[m + 1] = mvY;
    }

    void Put1(uint32_t x, uint32_t y, float depth, float mvX) {
        depth1[static_cast<size_t>(y + region.depthBaseY) * texW + x + region.depthBaseX] = depth;
        const size_t m = (static_cast<size_t>(y + region.mvBaseY) * texW + x + region.mvBaseX) * 2;
        mv1[m] = mvX;
        mv1[m + 1] = 0.0f;
    }

    MvCorrectionRequest Request(const RelativeTransform& toPrevious, ObjectMotionMode mode, uint64_t frame,
                                const RelativeTransform& toSameEye = Aside(0.0)) const {
        MvCorrectionRequest req = MakeCorrectionRequest(region);
        req.toPreviousFrame = toPrevious;
        req.toSameEye = toSameEye;
        req.gateNonStatic = true;
        req.objectMotion.mode = mode;
        req.objectMotion.frame = frame;
        return req;
    }

    std::vector<ObjectMotionTexel> Cache() const {
        Projection proj = TestProjection();
        proj.aspect = RegionAspect(region);
        std::vector<ObjectMotionTexel> cache(static_cast<size_t>(region.width) * region.height);
        for (uint32_t y = 0; y < region.height; ++y) {
            for (uint32_t x = 0; x < region.width; ++x) {
                const size_t m = (static_cast<size_t>(y + region.mvBaseY) * texW + x + region.mvBaseX) * 2;
                const float d = depth0[static_cast<size_t>(y + region.depthBaseY) * texW + x + region.depthBaseX];
                cache[static_cast<size_t>(y) * region.width + x] = CaptureObjectMotion(
                    x, y, d, mv0[m], mv0[m + 1], 1.0f, 1.0f, region.width, region.height, proj, proj,
                    Aside(-kStereoShift));
            }
        }
        return cache;
    }

    std::vector<float> Expected(bool recover) const {
        Projection proj = TestProjection();
        proj.aspect = RegionAspect(region);
        const std::vector<ObjectMotionTexel> cache = Cache();
        std::vector<ObjectMotionTexel> none(cache.size());
        std::vector<float> out(static_cast<size_t>(texW) * texH * 2, kSentinelMv);
        for (uint32_t y = 0; y < region.height; ++y) {
            for (uint32_t x = 0; x < region.width; ++x) {
                const size_t m = (static_cast<size_t>(y + region.mvBaseY) * texW + x + region.mvBaseX) * 2;
                const float d = depth1[static_cast<size_t>(y + region.depthBaseY) * texW + x + region.depthBaseX];
                CorrectMotionVectorWithRecovery(x, y, d, mv1[m], mv1[m + 1], 1.0f, 1.0f, region.width, region.height,
                                                proj, proj, proj, Aside(kStereoShift), Aside(0.0),
                                                recover ? cache.data() : none.data(), out[m], out[m + 1], 1.0f, true);
            }
        }
        return out;
    }

    float At(const std::vector<float>& texels, uint32_t x, uint32_t y, uint32_t axis) const {
        return texels[(static_cast<size_t>(y + region.mvBaseY) * texW + x + region.mvBaseX) * 2 + axis];
    }

    void ExpectRegionNear(const std::vector<float>& got, const std::vector<float>& want) const {
        ASSERT_EQ(got.size(), want.size());
        for (uint32_t y = 0; y < region.height; ++y) {
            for (uint32_t x = 0; x < region.width; ++x) {
                for (uint32_t axis = 0; axis < 2; ++axis) {
                    ASSERT_NEAR(At(got, x, y, axis), At(want, x, y, axis), kHalfFloatResidualTolerance) << x << "," << y << "," << axis;
                }
            }
        }
    }
};

struct ObjectMotionGpuRig {
    WarpMvPassContext gpu;
    std::unique_ptr<IMotionVectorPass> pass = CreateD3D12MotionVectorPass();
    ComPtr<ID3D12Resource> mv0, depth0, mv1, depth1;
    std::unique_ptr<SpyGraphicsCommandList> spy;

    bool Init(const ObjectMotionGpuScene& scene) {
        if (!gpu.Init()) return false;
        mv0 = gpu.CreateTex2D(scene.texW, scene.texH, DXGI_FORMAT_R32G32_FLOAT);
        depth0 = gpu.CreateTex2D(scene.texW, scene.texH, DXGI_FORMAT_R32_FLOAT);
        mv1 = gpu.CreateTex2D(scene.texW, scene.texH, DXGI_FORMAT_R32G32_FLOAT);
        depth1 = gpu.CreateTex2D(scene.texW, scene.texH, DXGI_FORMAT_R32_FLOAT);
        if (!mv0 || !depth0 || !mv1 || !depth1) return false;
        gpu.UploadTexels(mv0.Get(), scene.mv0);
        gpu.UploadTexels(depth0.Get(), scene.depth0);
        gpu.UploadTexels(mv1.Get(), scene.mv1);
        gpu.UploadTexels(depth1.Get(), scene.depth1);
        spy = std::make_unique<SpyGraphicsCommandList>(gpu.cmdList.Get());
        return true;
    }

    MvPassResult RecordEye(int eye, const MvCorrectionRequest& request) {
        MvPassInputs inputs;
        inputs.cmdList = spy.get();
        inputs.depth = eye == 0 ? depth0.Get() : depth1.Get();
        inputs.motionVectors = eye == 0 ? mv0.Get() : mv1.Get();
        inputs.correction = &request;
        return pass->Record(inputs);
    }
};

}

TEST(D3D12MotionVectorPassTest, TheCaptureAndRecoveryShadersMatchTheCpuMirrorOnAnOffsetSubrect) {
    ObjectMotionGpuScene scene;
    ObjectMotionGpuRig rig;
    ASSERT_TRUE(rig.Init(scene));

    const MvCorrectionRequest capture = scene.Request(Aside(-kStereoShift), ObjectMotionMode::Capture, 7);
    MvPassResult first = rig.RecordEye(0, capture);
    ASSERT_TRUE(first.ok) << first.failureReason;
    EXPECT_EQ(first.objectMotion, ObjectMotionOutcome::Captured);
    EXPECT_TRUE(first.objectMotionFailure.empty());
    EXPECT_EQ(rig.spy->dispatchCount, 1u);

    const MvCorrectionRequest recover = scene.Request(Aside(kStereoShift), ObjectMotionMode::Recover, 7);
    MvPassResult second = rig.RecordEye(1, recover);
    ASSERT_TRUE(second.ok) << second.failureReason;
    EXPECT_EQ(second.objectMotion, ObjectMotionOutcome::Recovered);
    EXPECT_EQ(rig.spy->dispatchCount, 2u);

    const std::vector<float> got = rig.gpu.ReadTexels(second.output);
    scene.ExpectRegionNear(got, scene.Expected(true));
    EXPECT_NEAR(scene.At(got, 42, 12, 0), 8.0f, kHalfFloatResidualTolerance);
    EXPECT_NEAR(scene.At(got, 42, 12, 1), -4.0f, kHalfFloatResidualTolerance);
    EXPECT_NEAR(scene.At(got, 30, 35, 0), 0.0f, 3e-3f);
    EXPECT_NEAR(scene.At(got, 65, 20, 0), 0.0f, 3e-3f);
    EXPECT_NEAR(scene.At(got, 50, 20, 0), 0.0f, 3e-3f);
}

TEST(D3D12MotionVectorPassTest, TheResultNamesTheRegionTheDispatchUsed) {
    ObjectMotionGpuScene scene;
    ObjectMotionGpuRig rig;
    ASSERT_TRUE(rig.Init(scene));

    const struct {
        RenderRegion requested;
        RenderRegion used;
    } cases[] = {
        {MakeRegion(100, 50, 10, 20, 50, 5), MakeRegion(100, 50, 10, 20, 50, 5)},
        {MakeRegion(0, 0, 0, 0, 0, 0), MakeRegion(200, 100, 0, 0, 0, 0)},
        {MakeRegion(0, 0, 16, 8, 32, 24), MakeRegion(200, 100, 0, 0, 0, 0)},
        {MakeRegion(5000, 3000, 0, 0, 0, 0), MakeRegion(200, 100, 0, 0, 0, 0)},
        {MakeRegion(0, 3000, 0, 0, 0, 0), MakeRegion(200, 100, 0, 0, 0, 0)},
    };
    for (const auto& c : cases) {
        MvCorrectionRequest request = scene.Request(Aside(kStereoShift), ObjectMotionMode::Off, 0);
        request.region = c.requested;
        MvPassResult res = rig.RecordEye(1, request);
        ASSERT_TRUE(res.ok) << res.failureReason;
        EXPECT_TRUE(res.regionResolved);
        EXPECT_EQ(res.region, c.used) << c.requested.width << "x" << c.requested.height;
    }

    MvSelfCheckRequest check = MakeSelfCheckRequest(1);
    check.region = MakeRegion(5000, 3000, 0, 0, 0, 0);
    MvPassInputs inputs;
    inputs.cmdList = rig.spy.get();
    inputs.depth = rig.depth0.Get();
    inputs.motionVectors = rig.mv0.Get();
    inputs.selfCheck = &check;
    MvPassResult checked = rig.pass->Record(inputs);
    ASSERT_TRUE(checked.ok) << checked.failureReason;
    EXPECT_TRUE(checked.regionResolved);
    EXPECT_EQ(checked.region, MakeRegion(200, 100, 0, 0, 0, 0));
}

TEST(D3D12MotionVectorPassTest, ARecordThatResolvedNoRegionSaysSo) {
    ObjectMotionGpuScene scene;
    ObjectMotionGpuRig rig;
    ASSERT_TRUE(rig.Init(scene));
    MvPassInputs inputs;
    inputs.cmdList = rig.spy.get();
    inputs.depth = rig.depth0.Get();
    inputs.motionVectors = rig.mv0.Get();
    MvPassResult res = rig.pass->Record(inputs);
    ASSERT_TRUE(res.ok) << res.failureReason;
    EXPECT_FALSE(res.regionResolved);
}

TEST(D3D12MotionVectorPassTest, RecoveryOffLeavesTheCameraCorrectionAlone) {
    ObjectMotionGpuScene scene;
    ObjectMotionGpuRig rig;
    ASSERT_TRUE(rig.Init(scene));
    MvPassResult res = rig.RecordEye(1, scene.Request(Aside(kStereoShift), ObjectMotionMode::Off, 0));
    ASSERT_TRUE(res.ok) << res.failureReason;
    EXPECT_EQ(res.objectMotion, ObjectMotionOutcome::None);
    scene.ExpectRegionNear(rig.gpu.ReadTexels(res.output), scene.Expected(false));
}

TEST(D3D12MotionVectorPassTest, ARecoveryWithoutACaptureOfTheSameFrameIsSkipped) {
    ObjectMotionGpuScene scene;
    ObjectMotionGpuRig rig;
    ASSERT_TRUE(rig.Init(scene));

    MvPassResult none = rig.RecordEye(1, scene.Request(Aside(kStereoShift), ObjectMotionMode::Recover, 7));
    ASSERT_TRUE(none.ok) << none.failureReason;
    EXPECT_EQ(none.objectMotion, ObjectMotionOutcome::Skipped);

    ASSERT_TRUE(rig.RecordEye(0, scene.Request(Aside(-kStereoShift), ObjectMotionMode::Capture, 7)).ok);
    MvPassResult otherFrame = rig.RecordEye(1, scene.Request(Aside(kStereoShift), ObjectMotionMode::Recover, 9));
    ASSERT_TRUE(otherFrame.ok) << otherFrame.failureReason;
    EXPECT_EQ(otherFrame.objectMotion, ObjectMotionOutcome::Skipped);
    scene.ExpectRegionNear(rig.gpu.ReadTexels(otherFrame.output), scene.Expected(false));
}

TEST(D3D12MotionVectorPassTest, InvalidatingTheCacheStopsTheRecovery) {
    ObjectMotionGpuScene scene;
    ObjectMotionGpuRig rig;
    ASSERT_TRUE(rig.Init(scene));
    ASSERT_TRUE(rig.RecordEye(0, scene.Request(Aside(-kStereoShift), ObjectMotionMode::Capture, 7)).ok);
    rig.pass->InvalidateObjectMotion();
    MvPassResult res = rig.RecordEye(1, scene.Request(Aside(kStereoShift), ObjectMotionMode::Recover, 7));
    ASSERT_TRUE(res.ok) << res.failureReason;
    EXPECT_EQ(res.objectMotion, ObjectMotionOutcome::Skipped);
}

TEST(D3D12MotionVectorPassTest, ASubrectThatChangedBetweenTheCaptureAndTheRecoveryStopsIt) {
    ObjectMotionGpuScene scene;
    ObjectMotionGpuRig rig;
    ASSERT_TRUE(rig.Init(scene));
    ASSERT_TRUE(rig.RecordEye(0, scene.Request(Aside(-kStereoShift), ObjectMotionMode::Capture, 7)).ok);
    MvCorrectionRequest smaller = scene.Request(Aside(kStereoShift), ObjectMotionMode::Recover, 7);
    smaller.region = MakeRegion(80, 40, 10, 20, 50, 5);
    MvPassResult res = rig.RecordEye(1, smaller);
    ASSERT_TRUE(res.ok) << res.failureReason;
    EXPECT_EQ(res.objectMotion, ObjectMotionOutcome::Skipped);
}

TEST(D3D12MotionVectorPassTest, ATextureSizeChangeDropsTheCache) {
    ObjectMotionGpuScene scene;
    ObjectMotionGpuRig rig;
    ASSERT_TRUE(rig.Init(scene));
    ASSERT_TRUE(rig.RecordEye(0, scene.Request(Aside(-kStereoShift), ObjectMotionMode::Capture, 7)).ok);

    auto smallMv = rig.gpu.CreateTex2D(128, 64, DXGI_FORMAT_R32G32_FLOAT);
    auto smallDepth = rig.gpu.CreateTex2D(128, 64, DXGI_FORMAT_R32_FLOAT);
    ASSERT_TRUE(smallMv && smallDepth);
    MvCorrectionRequest request = scene.Request(Aside(kStereoShift), ObjectMotionMode::Recover, 7);
    request.region = RenderRegion{};
    MvPassInputs inputs;
    inputs.cmdList = rig.spy.get();
    inputs.depth = smallDepth.Get();
    inputs.motionVectors = smallMv.Get();
    inputs.correction = &request;
    MvPassResult res = rig.pass->Record(inputs);
    ASSERT_TRUE(res.ok) << res.failureReason;
    EXPECT_EQ(res.objectMotion, ObjectMotionOutcome::Skipped);

    MvPassInputs back = inputs;
    back.depth = rig.depth1.Get();
    back.motionVectors = rig.mv1.Get();
    request.region = scene.region;
    MvPassResult after = rig.pass->Record(back);
    ASSERT_TRUE(after.ok) << after.failureReason;
    EXPECT_EQ(after.objectMotion, ObjectMotionOutcome::Skipped);
}

TEST(D3D12MotionVectorPassTest, ACaptureAddsNoDispatchBesideTheCorrection) {
    ObjectMotionGpuScene scene;
    ObjectMotionGpuRig rig;
    ASSERT_TRUE(rig.Init(scene));
    MvSelfCheckRequest check = MakeSelfCheckRequest(1);
    check.region = scene.region;
    const MvCorrectionRequest capture = scene.Request(Aside(-kStereoShift), ObjectMotionMode::Capture, 7);
    MvPassInputs inputs;
    inputs.cmdList = rig.spy.get();
    inputs.depth = rig.depth0.Get();
    inputs.motionVectors = rig.mv0.Get();
    inputs.correction = &capture;
    ASSERT_TRUE(rig.pass->Record(inputs).ok);
    EXPECT_EQ(rig.spy->dispatchCount, 1u);
    inputs.selfCheck = &check;
    ASSERT_TRUE(rig.pass->Record(inputs).ok);
    EXPECT_EQ(rig.spy->dispatchCount, 3u);
}

namespace {

MvSelfCheckRequest SubPassOneCheck(const ObjectMotionGpuScene& scene) {
    MvSelfCheckRequest check = MakeSelfCheckRequest(5);
    check.eye = 1;
    check.region = scene.region;
    return check;
}

bool RecordWithCheck(ObjectMotionGpuRig& rig, int eye, const MvCorrectionRequest* correction,
                     const MvSelfCheckRequest& check, MvPassResult& result) {
    MvPassInputs inputs;
    inputs.cmdList = rig.spy.get();
    inputs.depth = eye == 0 ? rig.depth0.Get() : rig.depth1.Get();
    inputs.motionVectors = eye == 0 ? rig.mv0.Get() : rig.mv1.Get();
    inputs.correction = correction;
    inputs.selfCheck = &check;
    result = rig.pass->Record(inputs);
    return result.ok;
}

std::vector<MvSelfCheckReport> PollReports(ObjectMotionGpuRig& rig) {
    rig.gpu.ExecuteAndWait();
    std::vector<MvSelfCheckReport> reports;
    for (int poll = 0; poll < 10 && reports.empty(); ++poll) reports = rig.pass->PollSelfCheck();
    return reports;
}

RecoveryStats ExpectedRecoveryOnTheGrid(const ObjectMotionGpuScene& scene,
                                        const RelativeTransform& toSameEye = Aside(0.0)) {
    Projection proj = TestProjection();
    const std::vector<ObjectMotionTexel> cache = scene.Cache();
    RecoveryStats stats;
    for (uint32_t gy = 0; gy < 32; ++gy) {
        for (uint32_t gx = 0; gx < 32; ++gx) {
            const RecoveryClass c = EvaluateRegionRecovery(
                scene.region, gx, gy, 32, scene.depth1.data(), scene.texW, scene.mv1.data(), scene.texW, 1.0f, 1.0f,
                proj, proj, proj, Aside(kStereoShift), toSameEye, cache.data(), true);
            ++stats.samples;
            if (c == RecoveryClass::Hit) ++stats.hit;
            else if (c == RecoveryClass::DepthRejected) ++stats.depthRejected;
            else if (c == RecoveryClass::OutOfSubrect) ++stats.outOfSubrect;
            else ++stats.other;
        }
    }
    stats.measured = true;
    return stats;
}

}

TEST(D3D12MotionVectorPassTest, TheSelfCheckShaderClassifiesRecoveryLikeTheCpuMirrorOnTheGrid) {
    ObjectMotionGpuScene scene;
    ObjectMotionGpuRig rig;
    ASSERT_TRUE(rig.Init(scene));
    ASSERT_TRUE(rig.RecordEye(0, scene.Request(Aside(-kStereoShift), ObjectMotionMode::Capture, 7)).ok);

    const MvCorrectionRequest recover = scene.Request(Aside(kStereoShift), ObjectMotionMode::Recover, 7);
    MvPassResult result;
    ASSERT_TRUE(RecordWithCheck(rig, 1, &recover, SubPassOneCheck(scene), result)) << result.failureReason;
    ASSERT_EQ(result.objectMotion, ObjectMotionOutcome::Recovered);
    const std::vector<MvSelfCheckReport> reports = PollReports(rig);
    ASSERT_EQ(reports.size(), 1u);

    const RecoveryStats want = ExpectedRecoveryOnTheGrid(scene);
    const RecoveryStats& got = reports[0].stats.recovery;
    EXPECT_TRUE(got.measured);
    EXPECT_EQ(got.samples, 1024u);
    EXPECT_EQ(got.hit, want.hit);
    EXPECT_EQ(got.depthRejected, want.depthRejected);
    EXPECT_EQ(got.outOfSubrect, want.outOfSubrect);
    EXPECT_EQ(got.other, want.other);
    EXPECT_GT(got.hit, 0u);
    EXPECT_GT(got.depthRejected, 0u);
    EXPECT_GT(got.outOfSubrect, 0u);
    EXPECT_GT(got.other, 0u);
}

TEST(D3D12MotionVectorPassTest, TheSelfCheckShaderCountsNoHitWhereTheSameEyeCameraCannotProjectThePoint) {
    for (const double sameEyeZ : {-3.0, -7.0}) {
        ObjectMotionGpuScene scene;
        ObjectMotionGpuRig rig;
        ASSERT_TRUE(rig.Init(scene));
        ASSERT_TRUE(rig.RecordEye(0, scene.Request(Aside(-kStereoShift), ObjectMotionMode::Capture, 7)).ok);

        const RelativeTransform sameEye = AlongZ(sameEyeZ);
        const MvCorrectionRequest recover =
            scene.Request(Aside(kStereoShift), ObjectMotionMode::Recover, 7, sameEye);
        MvSelfCheckRequest check = SubPassOneCheck(scene);
        check.toPrevious = sameEye;
        MvPassResult result;
        ASSERT_TRUE(RecordWithCheck(rig, 1, &recover, check, result)) << result.failureReason;
        ASSERT_EQ(result.objectMotion, ObjectMotionOutcome::Recovered);
        const std::vector<MvSelfCheckReport> reports = PollReports(rig);
        ASSERT_EQ(reports.size(), 1u);

        const RecoveryStats want = ExpectedRecoveryOnTheGrid(scene, sameEye);
        EXPECT_GT(want.other, ExpectedRecoveryOnTheGrid(scene).other) << sameEyeZ;
        const RecoveryStats& got = reports[0].stats.recovery;
        EXPECT_TRUE(got.measured);
        EXPECT_EQ(got.hit, want.hit) << sameEyeZ;
        EXPECT_EQ(got.depthRejected, want.depthRejected) << sameEyeZ;
        EXPECT_EQ(got.outOfSubrect, want.outOfSubrect) << sameEyeZ;
        EXPECT_EQ(got.other, want.other) << sameEyeZ;
    }
}

TEST(D3D12MotionVectorPassTest, TheSelfCheckKeepsItsSameEyeSampleAccountingWhileItMeasuresRecovery) {
    ObjectMotionGpuScene scene;
    ObjectMotionGpuRig rig;
    ASSERT_TRUE(rig.Init(scene));
    const MvSelfCheckRequest check = SubPassOneCheck(scene);

    MvPassResult plain;
    const MvCorrectionRequest off = scene.Request(Aside(kStereoShift), ObjectMotionMode::Off, 0);
    ASSERT_TRUE(RecordWithCheck(rig, 1, &off, check, plain));
    const std::vector<MvSelfCheckReport> without = PollReports(rig);
    ASSERT_EQ(without.size(), 1u);

    ASSERT_TRUE(rig.RecordEye(0, scene.Request(Aside(-kStereoShift), ObjectMotionMode::Capture, 7)).ok);
    const MvCorrectionRequest recover = scene.Request(Aside(kStereoShift), ObjectMotionMode::Recover, 7);
    MvPassResult recovered;
    ASSERT_TRUE(RecordWithCheck(rig, 1, &recover, check, recovered));
    const std::vector<MvSelfCheckReport> with = PollReports(rig);
    ASSERT_EQ(with.size(), 1u);
    EXPECT_EQ(with[0].stats.valid, without[0].stats.valid);
    EXPECT_EQ(with[0].stats.skipped, without[0].stats.skipped);
    EXPECT_NEAR(with[0].stats.predictedMean, without[0].stats.predictedMean, 1e-6);
}

namespace {

SelfCheckStats ExpectedDiagnosticsOnTheGrid(const ObjectMotionGpuScene& scene, const float* depth, const float* mv,
                                            const RelativeTransform& toPreviousFrame, const RelativeTransform& toSameEye,
                                            const ObjectMotionTexel* cache) {
    Projection proj = TestProjection();
    std::vector<SampleResult> samples;
    for (uint32_t gy = 0; gy < 32; ++gy) {
        for (uint32_t gx = 0; gx < 32; ++gx) {
            samples.push_back(EvaluateRegionSelfCheck(scene.region, gx, gy, 32, depth, scene.texW, mv, scene.texW,
                                                      1.0f, 1.0f, proj, proj, proj, toPreviousFrame, toSameEye, cache,
                                                      true));
        }
    }
    return Summarize(samples.data(), samples.size());
}

void ExpectEngineMotionMatches(const EngineMotionStats& got, const EngineMotionStats& want) {
    EXPECT_EQ(got.measured, want.measured);
    EXPECT_EQ(got.above, want.above);
    EXPECT_NEAR(got.aboveFraction, want.aboveFraction, 1e-6);
    EXPECT_NEAR(got.aboveMean, want.aboveMean, 1e-2);
}

}

TEST(D3D12MotionVectorPassTest, TheSelfCheckShaderMeasuresEngineMotionAndRecoveryDetailLikeTheCpuMirrorOnTheGrid) {
    ObjectMotionGpuScene scene;
    ObjectMotionGpuRig rig;
    ASSERT_TRUE(rig.Init(scene));
    ASSERT_TRUE(rig.RecordEye(0, scene.Request(Aside(-kStereoShift), ObjectMotionMode::Capture, 7)).ok);

    const MvCorrectionRequest recover = scene.Request(Aside(kStereoShift), ObjectMotionMode::Recover, 7);
    MvPassResult result;
    ASSERT_TRUE(RecordWithCheck(rig, 1, &recover, SubPassOneCheck(scene), result)) << result.failureReason;
    ASSERT_EQ(result.objectMotion, ObjectMotionOutcome::Recovered);
    const std::vector<MvSelfCheckReport> reports = PollReports(rig);
    ASSERT_EQ(reports.size(), 1u);

    const std::vector<ObjectMotionTexel> cache = scene.Cache();
    const SelfCheckStats want = ExpectedDiagnosticsOnTheGrid(scene, scene.depth1.data(), scene.mv1.data(),
                                                             Aside(kStereoShift), Aside(0.0), cache.data());
    const SelfCheckStats& got = reports[0].stats;
    ExpectEngineMotionMatches(got.engineMotion, want.engineMotion);
    EXPECT_GT(got.engineMotion.measured, 0u);
    EXPECT_GT(got.engineMotion.above, 0u);

    const RecoveryDetailStats& g = got.recovery.detail;
    const RecoveryDetailStats& w = want.recovery.detail;
    EXPECT_EQ(got.recovery.hit, want.recovery.hit);
    EXPECT_EQ(got.recovery.depthRejected, want.recovery.depthRejected);
    EXPECT_NEAR(g.addedMean, w.addedMean, kHalfFloatResidualTolerance);
    EXPECT_NEAR(g.addedMax, w.addedMax, kHalfFloatResidualTolerance);
    EXPECT_EQ(g.addedAbove, w.addedAbove);
    for (size_t i = 0; i < kDepthErrorBuckets; ++i) EXPECT_EQ(g.errorBuckets[i], w.errorBuckets[i]) << i;
    EXPECT_EQ(g.noCapturedDepth, w.noCapturedDepth);
    EXPECT_EQ(g.nearer, w.nearer);
    EXPECT_EQ(g.farther, w.farther);
    EXPECT_NEAR(g.hitMedianDepth, w.hitMedianDepth, 2.0 / kRecoveryDepthStepsPerMetre);
    EXPECT_NEAR(g.rejectedMedianDepth, w.rejectedMedianDepth, 2.0 / kRecoveryDepthStepsPerMetre);
    EXPECT_GT(g.addedMax, 1.0);
    EXPECT_GT(g.addedAbove, 0u);
    EXPECT_GT(got.recovery.depthRejected, 0u);
    EXPECT_EQ(g.nearer + g.farther + g.noCapturedDepth, got.recovery.depthRejected);
    EXPECT_GT(g.nearer + g.farther, 0u);
}

TEST(D3D12MotionVectorPassTest, TheSelfCheckShaderMeasuresEngineMotionInTheFirstSubPassAgainstThePreviousRenderedFrame) {
    ObjectMotionGpuScene scene;
    ObjectMotionGpuRig rig;
    ASSERT_TRUE(rig.Init(scene));
    const MvCorrectionRequest capture = scene.Request(Aside(-kStereoShift), ObjectMotionMode::Capture, 7);
    MvSelfCheckRequest check = SubPassOneCheck(scene);
    check.eye = 0;
    MvPassResult result;
    ASSERT_TRUE(RecordWithCheck(rig, 0, &capture, check, result)) << result.failureReason;
    const std::vector<MvSelfCheckReport> reports = PollReports(rig);
    ASSERT_EQ(reports.size(), 1u);

    const SelfCheckStats want = ExpectedDiagnosticsOnTheGrid(scene, scene.depth0.data(), scene.mv0.data(),
                                                             Aside(-kStereoShift), Aside(0.0), nullptr);
    ExpectEngineMotionMatches(reports[0].stats.engineMotion, want.engineMotion);
    EXPECT_GT(reports[0].stats.engineMotion.measured, 0u);
    EXPECT_GT(reports[0].stats.engineMotion.above, 0u);
    EXPECT_FALSE(reports[0].stats.recovery.measured);
}

TEST(D3D12MotionVectorPassTest, TheEngineMotionOfAStaticSceneIsBelowTheThresholdWhereTheCameraPredictsIt) {
    ObjectMotionGpuScene scene;
    ObjectMotionGpuRig rig;
    ASSERT_TRUE(rig.Init(scene));
    const MvCorrectionRequest off = scene.Request(Aside(kStereoShift), ObjectMotionMode::Off, 0);
    MvPassResult result;
    ASSERT_TRUE(RecordWithCheck(rig, 1, &off, SubPassOneCheck(scene), result));
    const std::vector<MvSelfCheckReport> reports = PollReports(rig);
    ASSERT_EQ(reports.size(), 1u);
    const EngineMotionStats& e = reports[0].stats.engineMotion;
    EXPECT_GT(e.measured, 0u);
    EXPECT_GT(e.above, 0u);
    EXPECT_LT(e.aboveFraction, 0.2);
    EXPECT_FALSE(reports[0].stats.recovery.measured);
}

TEST(D3D12MotionVectorPassTest, ACheckWithoutACorrectionMeasuresEngineMotionAgainstItsOwnPreviousCamera) {
    ObjectMotionGpuScene scene;
    ObjectMotionGpuRig rig;
    ASSERT_TRUE(rig.Init(scene));
    MvSelfCheckRequest check = SubPassOneCheck(scene);
    check.toPrevious = Aside(kStereoShift);
    MvPassResult result;
    ASSERT_TRUE(RecordWithCheck(rig, 1, nullptr, check, result)) << result.failureReason;
    const std::vector<MvSelfCheckReport> reports = PollReports(rig);
    ASSERT_EQ(reports.size(), 1u);

    const SelfCheckStats want = ExpectedDiagnosticsOnTheGrid(scene, scene.depth1.data(), scene.mv1.data(),
                                                             Aside(kStereoShift), Aside(kStereoShift), nullptr);
    ExpectEngineMotionMatches(reports[0].stats.engineMotion, want.engineMotion);
    EXPECT_GT(reports[0].stats.engineMotion.measured, 0u);
}

TEST(D3D12MotionVectorPassTest, ANearEstimateCheckMeasuresEngineMotionAgainstItsOwnPreviousCameraNotTheCorrections) {
    ObjectMotionGpuScene scene;
    ObjectMotionGpuRig rig;
    ASSERT_TRUE(rig.Init(scene));
    const MvCorrectionRequest off = scene.Request(Aside(-kStereoShift), ObjectMotionMode::Off, 0);
    MvSelfCheckRequest check = SubPassOneCheck(scene);
    check.nearEstimate = true;
    check.toPrevious = Aside(kStereoShift);
    MvPassResult result;
    ASSERT_TRUE(RecordWithCheck(rig, 1, &off, check, result)) << result.failureReason;
    const std::vector<MvSelfCheckReport> reports = PollReports(rig);
    ASSERT_EQ(reports.size(), 1u);

    const SelfCheckStats want = ExpectedDiagnosticsOnTheGrid(scene, scene.depth1.data(), scene.mv1.data(),
                                                             Aside(kStereoShift), Aside(kStereoShift), nullptr);
    ExpectEngineMotionMatches(reports[0].stats.engineMotion, want.engineMotion);
}

TEST(D3D12MotionVectorPassTest, ASubPassZeroCaptureMeasuresNoRecovery) {
    ObjectMotionGpuScene scene;
    ObjectMotionGpuRig rig;
    ASSERT_TRUE(rig.Init(scene));
    const MvCorrectionRequest capture = scene.Request(Aside(-kStereoShift), ObjectMotionMode::Capture, 7);
    MvPassResult result;
    ASSERT_TRUE(RecordWithCheck(rig, 0, &capture, SubPassOneCheck(scene), result));
    const std::vector<MvSelfCheckReport> reports = PollReports(rig);
    ASSERT_EQ(reports.size(), 1u);
    EXPECT_FALSE(reports[0].stats.recovery.measured);
    EXPECT_EQ(reports[0].stats.recovery.samples, 0u);
}

TEST(D3D12MotionVectorPassTest, RecoveryOffMeasuresNoRecovery) {
    ObjectMotionGpuScene scene;
    ObjectMotionGpuRig rig;
    ASSERT_TRUE(rig.Init(scene));
    const MvCorrectionRequest off = scene.Request(Aside(kStereoShift), ObjectMotionMode::Off, 0);
    MvPassResult result;
    ASSERT_TRUE(RecordWithCheck(rig, 1, &off, SubPassOneCheck(scene), result));
    const std::vector<MvSelfCheckReport> reports = PollReports(rig);
    ASSERT_EQ(reports.size(), 1u);
    EXPECT_FALSE(reports[0].stats.recovery.measured);
}

TEST(D3D12MotionVectorPassTest, AMissingCacheMeasuresNoRecovery) {
    ObjectMotionGpuScene scene;
    ObjectMotionGpuRig rig;
    ASSERT_TRUE(rig.Init(scene));
    const MvCorrectionRequest recover = scene.Request(Aside(kStereoShift), ObjectMotionMode::Recover, 7);
    MvPassResult result;
    ASSERT_TRUE(RecordWithCheck(rig, 1, &recover, SubPassOneCheck(scene), result));
    EXPECT_EQ(result.objectMotion, ObjectMotionOutcome::Skipped);
    const std::vector<MvSelfCheckReport> reports = PollReports(rig);
    ASSERT_EQ(reports.size(), 1u);
    EXPECT_FALSE(reports[0].stats.recovery.measured);
}

TEST(D3D12MotionVectorPassTest, ACheckWithoutACorrectionMeasuresNoRecovery) {
    ObjectMotionGpuScene scene;
    ObjectMotionGpuRig rig;
    ASSERT_TRUE(rig.Init(scene));
    ASSERT_TRUE(rig.RecordEye(0, scene.Request(Aside(-kStereoShift), ObjectMotionMode::Capture, 7)).ok);
    MvPassResult result;
    ASSERT_TRUE(RecordWithCheck(rig, 1, nullptr, SubPassOneCheck(scene), result));
    const std::vector<MvSelfCheckReport> reports = PollReports(rig);
    ASSERT_EQ(reports.size(), 1u);
    EXPECT_FALSE(reports[0].stats.recovery.measured);
}

TEST(D3D12MotionVectorPassTest, ANearEstimateCheckMeasuresNoRecovery) {
    ObjectMotionGpuScene scene;
    ObjectMotionGpuRig rig;
    ASSERT_TRUE(rig.Init(scene));
    ASSERT_TRUE(rig.RecordEye(0, scene.Request(Aside(-kStereoShift), ObjectMotionMode::Capture, 7)).ok);
    MvSelfCheckRequest check = SubPassOneCheck(scene);
    check.nearEstimate = true;
    const MvCorrectionRequest recover = scene.Request(Aside(kStereoShift), ObjectMotionMode::Recover, 7);
    MvPassResult result;
    ASSERT_TRUE(RecordWithCheck(rig, 1, &recover, check, result));
    const std::vector<MvSelfCheckReport> reports = PollReports(rig);
    ASSERT_EQ(reports.size(), 1u);
    EXPECT_FALSE(reports[0].stats.recovery.measured);
}

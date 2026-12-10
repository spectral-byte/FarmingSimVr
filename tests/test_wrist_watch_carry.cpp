#include "object_grab_test_support.h"
#include "wrist_watch_test_support.h"
#include <string>

namespace {

using namespace hand_tools_test;
using namespace object_grab_test;

constexpr float kHandX = 0.4f, kHandY = -0.2f, kHandZ = -0.3f;
constexpr const char* kBaleOnTheLeft = "_G.bale = StubHandTool.looseObject(0.4, -0.2, 1.5, 0.05, { name = 'bale' })";

double WatchOffsetFromHolder(lua_State* L, int component) {
    return std::stod(EvalLua(L, "watchInHolderFrame('left')[" + std::to_string(component) + "]"));
}

}

TEST_F(VirtualGamepadObjectGrabTest, TheWristWatchStaysOnTheWristWhileItsHandCarriesAHeldObject) {
    const std::string stubs = wrist_watch_test::WatchStubs();
    StartOptions options;
    options.extraStubs = stubs.c_str();
    ASSERT_NO_FATAL_FAILURE(Start(options));
    ASSERT_EQ(RunLuauChunk(L, kBaleOnTheLeft, "=bale"), 0);

    POINT_HAND(kLeft, -kHandX, kHandY, kHandZ);
    ASSERT_EQ(EvalLua(L, "tostring(watchIsShown()) .. tostring(watchParent() == handNode('left'))"), "truetrue");
    double free[6];
    for (int component = 1; component <= 6; ++component) free[component - 1] = WatchOffsetFromHolder(L, component);
    ASSERT_NE(free[3] * free[3] + free[4] * free[4] + free[5] * free[5], 0.0);

    Squeeze(kLeft, 1.0f);
    FRAMES(3);
    ASSERT_EQ(PickUps(), 1) << "the watch hand carries the bale";
    EXPECT_EQ(EvalLua(L, "tostring(watchIsShown()) .. tostring(watchParent() == handNode('left'))"), "truetrue");

    headset.SetHandPointing(kLeft, HandAt(-0.1f, 0.2f, -0.5f, 0.6f, 0.7f));
    FRAMES(3);
    EXPECT_EQ(EvalLua(L, "tostring(watchIsShown()) .. tostring(watchParent() == handNode('left'))"), "truetrue") << "while the hand moves";
    for (int component = 1; component <= 6; ++component) {
        EXPECT_NEAR(WatchOffsetFromHolder(L, component), free[component - 1], 1e-6) << "component " << component;
    }
    EXPECT_EQ(EvalLua(L, "StubWatchText.shown(1)"), "14:35");
}

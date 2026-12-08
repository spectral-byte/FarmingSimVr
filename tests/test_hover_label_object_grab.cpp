#define HAND_TOOLS_PRE_FRAME_EXTRA_LUA "if StubIC and StubIC.tick then StubIC.tick() end"

#include "animated_object_test_support.h"
#include <string>

namespace {

using namespace hand_tools_test;
using namespace animated_object_test;

constexpr const char* kObjectAhead = "_G.object = StubHandTool.looseObject(-0.4, -0.2, 1.5, 0.05, { name = 'object', gameObject = %s })";

std::string ObjectAhead(const char* gameObject = "nil") {
    char buffer[300];
    snprintf(buffer, sizeof(buffer), kObjectAhead, gameObject);
    return buffer;
}

}

class HoverLabelObjectGrabTest : public VirtualGamepadAnimatedObjectsTest {
protected:
    void StartWithLabelStubs(bool withDoor = false) {
        ASSERT_NO_FATAL_FAILURE(StartWithDoor("ok", withDoor));
        ASSERT_EQ(RunLuauChunk(L, StubInstalled("text_draw", "StubText.install()").c_str(), "=textDraw"), 0);
        ASSERT_EQ(RunLuauChunk(L, "VRCompanion.pointerLabelsEnabled = true", "=labelsOn"), 0);
    }

    void PutObjectAhead(const char* gameObject = "nil") { ASSERT_EQ(RunLuauChunk(L, ObjectAhead(gameObject).c_str(), "=object"), 0); }

    int Calls() { return static_cast<int>(Number(L, "#StubText.drawPass()")); }
    std::string Texts() { return EvalLua(L, "(function() StubText.drawPass(); return StubText.texts() end)()"); }
    double Field(const char* field) { return Number(L, std::string("StubText.last().") + field); }
};

TEST_F(HoverLabelObjectGrabTest, AimingAtAnObjectWithNoNameDrawsTheGamesPickUpPromptAboveTheRayEndOnceWithAShadowBehindIt) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    PutObjectAhead();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.35");

    EXPECT_EQ(Texts(), "Pick up|Pick up") << "the shadow, then the text, both the game's own pick-up prompt";
    EXPECT_NEAR(Field("x"), -0.40, 0.01);
    EXPECT_NEAR(Field("z"), 1.35, 0.01);
    EXPECT_GT(Field("y"), -0.20) << "above the end point";
}

TEST_F(HoverLabelObjectGrabTest, AnObjectTheGameNamesIsLabelledWithItsName) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    PutObjectAhead("{ getName = function() return 'Seed pallet' end }");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.35");

    EXPECT_EQ(Texts(), "Seed pallet|Seed pallet");
}

TEST_F(HoverLabelObjectGrabTest, ABaleIsLabelledWithTheTitleOfItsFillType) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    ASSERT_EQ(RunLuauChunk(L, R"luau(
        _G.g_fillTypeManager = { getFillTypeByIndex = function(_, index) return index == 7 and { title = "Straw" } or nil end }
    )luau", "=fillTypes"), 0);
    PutObjectAhead("{ getFillType = function() return 7 end }");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.35");

    EXPECT_EQ(Texts(), "Straw|Straw");
}

TEST_F(HoverLabelObjectGrabTest, AnObjectWhoseNameTheGameCannotGiveFallsBackToThePickUpPrompt) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    PutObjectAhead("{ getName = function() error('no name') end }");
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.35");

    EXPECT_EQ(Texts(), "Pick up|Pick up");
}

TEST_F(HoverLabelObjectGrabTest, TheLabelFollowsTheRayFromOneObjectToTheNextAndGoesWhenTheRayLeaves) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    PutObjectAhead("{ getName = function() return 'Seed pallet' end }");
    ASSERT_EQ(RunLuauChunk(L, "_G.other = StubHandTool.looseObject(-0.4, 1.0, 1.5, 0.05, { name = 'other', gameObject = { getName = function() return 'Log' end } })", "=other"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(Texts(), "Seed pallet|Seed pallet");

    POINT_HAND(kRight, kHandX, 1.0f, kHandZ);
    FRAMES(2);
    EXPECT_EQ(Texts(), "Log|Log");

    POINT_HAND(kRight, kHandX, 3.0f, kHandZ);
    EXPECT_EQ(Calls(), 0) << "the ray is on nothing";

    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(Texts(), "Seed pallet|Seed pallet");
}

TEST_F(HoverLabelObjectGrabTest, NoLabelOnAnObjectTheHandsCannotPickUp) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    ASSERT_EQ(RunLuauChunk(L, "_G.object = StubHandTool.looseObject(-0.4, -0.2, 1.5, 0.5, { name = 'heavy' })", "=heavy"), 0);
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    EXPECT_EQ(DrawnEnd(), "none");
    EXPECT_EQ(Calls(), 0);

    ASSERT_EQ(RunLuauChunk(L, "_G.object = StubHandTool.looseObject(-0.4, -0.2, 0.9, 0.05, { name = 'refuses' }); object.canBePickedUp = false", "=refuses"), 0);
    FRAMES(2);
    EXPECT_EQ(Calls(), 0) << "an object that refuses the pick-up";
}

TEST_F(HoverLabelObjectGrabTest, NoLabelWhileCarryingAHeldObject) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    PutObjectAhead();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(Calls(), 2);

    Squeeze(kRight, 1.0f);
    FRAMES(3);
    ASSERT_EQ(PickUps(), 1);
    FRAMES(2);
    EXPECT_EQ(Calls(), 0) << "the hand carries the object: no ray, no label";
}

TEST_F(HoverLabelObjectGrabTest, TheSettingGateDropsTheLabelWhileTheRayStays) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs());
    PutObjectAhead();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(Calls(), 2);

    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.pointerLabelsEnabled = false", "=gateOff"), 0);
    FRAMES(2);
    EXPECT_EQ(DrawnEnd(), "-0.40 -0.20 1.35");
    EXPECT_EQ(Calls(), 0);
}

TEST_F(HoverLabelObjectGrabTest, AnAnimatedObjectNearerAlongTheRayTakesTheLabelAsItTakesTheRay) {
    ASSERT_NO_FATAL_FAILURE(StartWithLabelStubs(true));
    ASSERT_EQ(RunLuauChunk(L, "_G.object = StubHandTool.looseObject(-0.4, -0.2, 2.6, 0.05, { name = 'object' })", "=objectBehindTheDoor"), 0);
    EnterZone();
    POINT_HAND(kRight, kHandX, kHandY, kHandZ);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.95") << "the ray ends on the door, not on the object behind it";
    EXPECT_EQ(Texts(), "Open|Open");

    ASSERT_EQ(RunLuauChunk(L, "table.remove(StubHandTool.looseObjectList, 1); _G.object = StubHandTool.looseObject(-0.4, -0.2, 1.5, 0.05, { name = 'near' })", "=objectInFrontOfTheDoor"), 0);
    FRAMES(3);
    ASSERT_EQ(DrawnEnd(), "-0.40 -0.20 1.35") << "the object is nearer: the ray is its";
    EXPECT_EQ(Texts(), "Pick up|Pick up");
}

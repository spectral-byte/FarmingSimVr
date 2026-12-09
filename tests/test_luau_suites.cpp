#include <gtest/gtest.h>
#include "luau_test_runner.h"

TEST(LuauTestRunnerTest, ExecutesTrivialChunkSuccessfully) {
    LuauTestRunner runner;
    auto result = runner.ExecuteCode("local x = 1 + 2; assert(x == 3)");
    EXPECT_TRUE(result.success);
    EXPECT_EQ(result.exitCode, 0);
    EXPECT_TRUE(result.errorMessage.empty());
}

TEST(LuauTestRunnerTest, CapturesPrintOutput) {
    LuauTestRunner runner;
    auto result = runner.ExecuteCode("print('Hello', 'Luau')");
    EXPECT_TRUE(result.success);
    ASSERT_EQ(result.capturedLogs.size(), 1u);
    EXPECT_EQ(result.capturedLogs[0], "Hello\tLuau");
}

TEST(LuauTestRunnerTest, ProvidesLoadstring) {
    LuauTestRunner runner;
    auto result = runner.ExecuteCode("local f = loadstring('return 42'); assert(f() == 42)");
    EXPECT_TRUE(result.success);
}

TEST(LuauTestRunnerTest, ProvidesLuneFsModuleAndReadsFiles) {
    LuauTestRunner runner;
    auto result = runner.ExecuteCode(
        "local fs = require('@lune/fs')\n"
        "local content = fs.readFile('mods/FS25_VRCompanion/modDesc.xml')\n"
        "assert(type(content) == 'string' and #content > 0)\n"
    );
    EXPECT_TRUE(result.success);
}

TEST(LuauTestRunnerTest, FailsOnAssertionWithDescriptiveTraceback) {
    LuauTestRunner runner;
    auto result = runner.ExecuteCode("assert(false, 'custom_assertion_error')", "=my_chunk.luau");
    EXPECT_FALSE(result.success);
    EXPECT_NE(result.errorMessage.find("custom_assertion_error"), std::string::npos);
    EXPECT_NE(result.traceback.find("my_chunk.luau"), std::string::npos);
}

TEST(LuauTestRunnerTest, FailsOnSyntaxError) {
    LuauTestRunner runner;
    auto result = runner.ExecuteCode("local bad syntax !!!", "=syntax_err.luau");
    EXPECT_FALSE(result.success);
    EXPECT_FALSE(result.errorMessage.empty());
}

TEST(LuauTestRunnerTest, DetectsFailedLogsAsFailure) {
    LuauTestRunner runner;
    auto result = runner.ExecuteCode("print('  [FAIL] TestExample: Expected true got false')");
    EXPECT_FALSE(result.success);
    EXPECT_NE(result.errorMessage.find("assertions failed"), std::string::npos);
}

TEST(LuauTestRunnerTest, MissingFileFailureIsNotCachedAcrossCalls) {
    LuauTestRunner runner;
    auto first = runner.ExecuteFile("tests/no_such_suite_file.luau");
    auto second = runner.ExecuteFile("tests/no_such_suite_file.luau");
    EXPECT_FALSE(first.success);
    EXPECT_FALSE(second.success);
    EXPECT_EQ(first.errorMessage, "File not found: tests/no_such_suite_file.luau");
    EXPECT_EQ(second.errorMessage, "File not found: tests/no_such_suite_file.luau");
}

TEST(LuauTestRunnerTest, RepeatedIdenticalSourcePreservesCallerChunkNameInTraceback) {
    const std::string code = "assert(false, 'boom')";
    LuauTestRunner firstRunner;
    auto first = firstRunner.ExecuteCode(code, "=first_chunk.luau");
    EXPECT_FALSE(first.success);
    EXPECT_NE(first.traceback.find("first_chunk.luau"), std::string::npos);
    EXPECT_EQ(first.traceback.find("second_chunk.luau"), std::string::npos);

    LuauTestRunner secondRunner;
    auto second = secondRunner.ExecuteCode(code, "=second_chunk.luau");
    EXPECT_FALSE(second.success);
    EXPECT_NE(second.traceback.find("second_chunk.luau"), std::string::npos);
    EXPECT_EQ(second.traceback.find("first_chunk.luau"), std::string::npos);
}

TEST(LuauTestRunnerTest, RepeatedSyntaxErrorsAreNotCachedAndPreserveChunkNames) {
    const std::string badCode = "local bad syntax !!!";
    LuauTestRunner firstRunner;
    auto first = firstRunner.ExecuteCode(badCode, "=bad_one.luau");
    EXPECT_FALSE(first.success);
    EXPECT_NE(first.errorMessage.find("bad_one.luau"), std::string::npos);

    LuauTestRunner secondRunner;
    auto second = secondRunner.ExecuteCode(badCode, "=bad_two.luau");
    EXPECT_FALSE(second.success);
    EXPECT_NE(second.errorMessage.find("bad_two.luau"), std::string::npos);
    EXPECT_EQ(second.errorMessage.find("bad_one.luau"), std::string::npos);
}

TEST(LuauTestRunnerTest, RepeatedLoadstringCallsIsolateStateAcrossRunners) {
    const std::string script = "local f = loadstring('sharedMarker = (sharedMarker or 0) + 1; assert(sharedMarker == 1)')\nassert(type(f) == 'function')\nf()";
    LuauTestRunner firstRunner;
    EXPECT_TRUE(firstRunner.ExecuteCode(script, "=loadstring1.luau").success);
    LuauTestRunner secondRunner;
    EXPECT_TRUE(secondRunner.ExecuteCode(script, "=loadstring2.luau").success);
}

class LuauTestSuiteTest : public ::testing::Test {
protected:
    LuauTestRunner runner;

    void RunSuite(const std::string& suitePath) {
        auto result = runner.ExecuteFile(suitePath);
        if (!result.success) {
            std::string diagnostics = "Luau test suite execution failed for: " + suitePath + "\n";
            diagnostics += "Error: " + result.errorMessage + "\n";
            if (!result.traceback.empty()) {
                diagnostics += "Traceback:\n" + result.traceback + "\n";
            }
            diagnostics += "Captured output (" + std::to_string(result.capturedLogs.size()) + " lines):\n";
            for (const auto& line : result.capturedLogs) {
                diagnostics += "  " + line + "\n";
            }
            FAIL() << diagnostics;
        }
        EXPECT_TRUE(result.success);
    }
};

TEST_F(LuauTestSuiteTest, TestActionEvents) {
    RunSuite("tests/test_action_events.luau");
}

TEST_F(LuauTestSuiteTest, Test2dViewMode) {
    RunSuite("tests/test_2d_view_mode.luau");
}

TEST_F(LuauTestSuiteTest, TestCameraSwitchFlush) {
    RunSuite("tests/test_camera_switch_flush.luau");
}

TEST_F(LuauTestSuiteTest, TestDualPassPacing) {
    RunSuite("tests/test_dual_pass_pacing.luau");
}

TEST_F(LuauTestSuiteTest, TestHeadRotation) {
    RunSuite("tests/test_head_rotation.luau");
}

TEST_F(LuauTestSuiteTest, TestHudConvergence) {
    RunSuite("tests/test_hud_convergence.luau");
}

TEST_F(LuauTestSuiteTest, TestHudInsets) {
    RunSuite("tests/test_hud_insets.luau");
}

TEST_F(LuauTestSuiteTest, TestHudStateMachine) {
    RunSuite("tests/test_hud_state_machine.luau");
}

TEST_F(LuauTestSuiteTest, TestOutsideCamera) {
    RunSuite("tests/test_outside_camera.luau");
}

TEST_F(LuauTestSuiteTest, TestRenderingCamera) {
    RunSuite("tests/test_rendering_camera.luau");
}

TEST_F(LuauTestSuiteTest, TestPerUpdateAllocations) {
    RunSuite("tests/test_per_update_allocations.luau");
}

TEST_F(LuauTestSuiteTest, TestReusableTables) {
    RunSuite("tests/test_reusable_tables.luau");
}

TEST_F(LuauTestSuiteTest, TestSeatOffset) {
    RunSuite("tests/test_seat_offset.luau");
}

TEST_F(LuauTestSuiteTest, TestSeatSet) {
    RunSuite("tests/test_seat_set.luau");
}

TEST_F(LuauTestSuiteTest, TestSeatOffsetSave) {
    RunSuite("tests/test_seat_offset_save.luau");
}

TEST_F(LuauTestSuiteTest, TestSnapTurn) {
    RunSuite("tests/test_snap_turn.luau");
}

TEST_F(LuauTestSuiteTest, TestStereoDialogDepth) {
    RunSuite("tests/test_stereo_dialog_depth.luau");
}

TEST_F(LuauTestSuiteTest, TestVehicleCameraYaw) {
    RunSuite("tests/test_vehicle_camera_yaw.luau");
}

TEST_F(LuauTestSuiteTest, TestStatus) {
    RunSuite("tests/test_status.luau");
}

TEST_F(LuauTestSuiteTest, TestPerfTrace) {
    RunSuite("tests/test_perf_trace.luau");
}

TEST_F(LuauTestSuiteTest, TestGameWraps) {
    RunSuite("tests/test_game_wraps.luau");
}

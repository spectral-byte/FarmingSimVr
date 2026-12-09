#include <gtest/gtest-spi.h>
#include "companion_mod_fixture.h"
#include "companion_mod_stubs.h"

namespace {

void LoadAMissingStub() {
    StubChunk("no_such_stub");
}

}

TEST_F(CompanionModTest, AStubLoadedByNameRunsAsLua) {
    ASSERT_EQ(RunLuauChunk(L, StubChunk("scene_graph"), "=sceneGraph"), 0);
    EXPECT_EQ(EvalLua(L, "type(StubScene.newNode)"), "function");
}

TEST_F(CompanionModTest, AStubThatCannotBeFoundFailsTheTestNamingTheFile) {
    EXPECT_NONFATAL_FAILURE(LoadAMissingStub(), "tests/stubs/no_such_stub.luau");
}

TEST_F(CompanionModTest, AStubThatCannotBeFoundRaisesWhenRun) {
    std::string chunk;
    EXPECT_NONFATAL_FAILURE(chunk = StubChunk("no_such_stub"), "no_such_stub");
    EXPECT_NE(RunLuauChunk(L, chunk, "=missing"), 0);
}

TEST_F(CompanionModTest, AMissingStubIsNeverCachedAndFailsOnRepeatedCalls) {
    std::string firstChunk;
    std::string secondChunk;
    EXPECT_NONFATAL_FAILURE(firstChunk = StubChunk("no_such_stub"), "tests/stubs/no_such_stub.luau");
    EXPECT_NONFATAL_FAILURE(secondChunk = StubChunk("no_such_stub"), "tests/stubs/no_such_stub.luau");
    EXPECT_EQ(firstChunk, secondChunk);
    EXPECT_NE(RunLuauChunk(L, firstChunk, "=missing1"), 0);
    EXPECT_NE(RunLuauChunk(L, secondChunk, "=missing2"), 0);
}

TEST_F(CompanionModTest, RepeatedStubChunkCallsIsolateGlobalsAcrossLuaStates) {
    ASSERT_EQ(RunLuauChunk(L, StubChunk("scene_graph"), "=sceneGraph"), 0);
    ASSERT_EQ(RunLuauChunk(L, "StubScene.testIsolationMarker = 42", "=mutateStub"), 0);
    EXPECT_EQ(EvalLua(L, "StubScene.testIsolationMarker"), "42");

    lua_State* second = luaL_newstate();
    ASSERT_NE(second, nullptr);
    luaL_openlibs(second);
    lua_pushcclosure(second, &MockPrint, "print", 0);
    lua_setglobal(second, "print");

    EXPECT_EQ(RunLuauChunk(second, StubChunk("scene_graph"), "=sceneGraph"), 0);
    EXPECT_EQ(EvalLua(second, "type(StubScene.newNode)"), "function");
    EXPECT_EQ(EvalLua(second, "StubScene.testIsolationMarker"), "nil");
    lua_close(second);
}

TEST_F(CompanionModTest, RepeatedLoadCompanionModCallsIsolateGlobalsAndKeepChunkNames) {
    ASSERT_EQ(LoadCompanionModChecked(L), 0);
    ASSERT_EQ(RunLuauChunk(L, "VRCompanion.testIsolationMarker = 99", "=mutateMod"), 0);
    EXPECT_EQ(EvalLua(L, "VRCompanion.testIsolationMarker"), "99");

    lua_State* second = luaL_newstate();
    ASSERT_NE(second, nullptr);
    luaL_openlibs(second);
    lua_pushcclosure(second, &MockPrint, "print", 0);
    lua_setglobal(second, "print");
    ASSERT_EQ(RunLuauChunk(second, R"luau(
        _G.__creators = {}
        setmetatable(_G, {
            __newindex = function(t, k, v)
                if _G.__creators[k] == nil then
                    _G.__creators[k] = string.gsub(debug.info(2, "s") or "?", "^[=@]", "")
                end
                rawset(t, k, v)
            end,
        })
    )luau", "=trackCreators"), 0);

    EXPECT_EQ(LoadCompanionModChecked(second), 0);
    EXPECT_EQ(EvalLua(second, "VRCompanion.testIsolationMarker"), "nil");
    EXPECT_EQ(EvalLua(second, "__creators.VRCompanion"), "VRCompanionConfig.lua");
    lua_close(second);
}

#pragma once

#include "companion_mod_stubs.h"
#include <string>

namespace wrist_watch_test {

inline constexpr const char* kWatchHelpers = R"luau(
    function _G.handNode(which) return StubModel.hands()[which] end
    function _G.handIsShown(which)
        local node = StubModel.hands()[which]
        return node ~= nil and StubModel.isShown(node)
    end
    function _G.watchNode() return StubModel.watch() end
    function _G.watchParent()
        local watch = StubModel.watch()
        return watch ~= nil and getParent(watch) or nil
    end
    function _G.watchIsShown()
        local watch = StubModel.watch()
        return watch ~= nil and StubModel.isShown(watch) and StubModel.isLinkedToScene(watch)
    end
    function _G.watchInHolderFrame(which)
        local holder = StubModel.hands()[which]
        local watch = StubModel.watch()
        if holder == nil or watch == nil then return nil end
        local x, y, z = StubModel.pointInAncestor(watch, holder, 0, 0, 0)
        local ax, ay, az = StubModel.pointInAncestor(watch, holder, 0, 0, 1)
        return { x, y, z, ax - x, ay - y, az - z }
    end
)luau";

inline std::string WatchStubs(int hour = 14, int minute = 35) {
    return StubChunk("wrist_watch_text") + "\n" + StubChunk("mission_environment") + "\n" + kWatchHelpers + "\nStubEnvironment.set(" +
           std::to_string(hour) + ", " + std::to_string(minute) + ")\n";
}

}

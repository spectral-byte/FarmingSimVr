_G.g_currentModName = "FS25_VRCompanion"
_G.g_hudAnchorLeft = 0.0
_G.g_hudAnchorRight = 1.0
_G.g_hudAnchorBottom = 0.0
_G.g_hudAnchorTop = 1.0

local HAND_FIELDS = { "tracked", "x", "y", "z", "pitch", "yaw", "roll", "qx", "qy", "qz", "qw",
    "isValid", "isPositionTracked", "isOrientationTracked", "gripPoseTracked",
    "gripPoseX", "gripPoseY", "gripPoseZ", "gripPosePitch", "gripPoseYaw", "gripPoseRoll",
    "gripPoseQx", "gripPoseQy", "gripPoseQz", "gripPoseQw",
    "trigger", "grip", "thumbX", "thumbY", "thumbClick", "buttonLower", "buttonUpper", "menu",
    "trackpadTouch", "trackpadX", "trackpadY", "trackpadPress" }
local function hasAllFields(t)
    if type(t) ~= "table" then return false end
    for _, k in ipairs(HAND_FIELDS) do
        if t[k] == nil then return false end
    end
    return true
end
local HEAD_POSE_FIELDS = { "x", "y", "z", "pitch", "yaw", "roll", "qx", "qy", "qz", "qw",
    "isValid", "isPositionTracked", "isOrientationTracked" }
local PANEL_HIT_FIELDS = { "hit", "u", "v" }
local function hasFields(t, fields)
    if type(t) ~= "table" then return false end
    for _, k in ipairs(fields) do
        if t[k] == nil then return false end
    end
    return true
end
local reads = 0
local panelHits = 0
local menuCursorCalls = 0
local virtualGamepadReads = 0
_G.VRBridge = {
    version = "1.0.0.0",
    isReady = function() return true end,
    handshake = function() return { success = true, version = "1.0.0.0", mode = "OpenXR" } end,
    getHeadPose = function(out)
        if not hasFields(out, HEAD_POSE_FIELDS) then
            out = { x = 0.1, y = 0.05, z = -0.1, pitch = 0.15, yaw = 0.2, roll = 0.0,
                qx = 0.0, qy = 0.0, qz = 0.0, qw = 1.0,
                isValid = true, isPositionTracked = true, isOrientationTracked = true }
        end
        return out
    end,
    getEyeProjection = function() return { isValid = true, fovY = 1.8326, xOffset = 0.0, yOffset = 0.0 } end,
    getHandState = function(hand, out)
        if not hasAllFields(out) then
            out = { gripPoseTracked = true, thumbClick = false, buttonLower = false, buttonUpper = false, menu = false,
                    trackpadTouch = false, trackpadX = 0, trackpadY = 0, trackpadPress = false,
                    grip = 0, thumbX = 0, thumbY = 0, gripPoseX = 0, gripPoseY = 0, gripPoseZ = 0,
                    gripPosePitch = 0, gripPoseYaw = 0, gripPoseRoll = 0,
                    gripPoseQx = 0, gripPoseQy = 0, gripPoseQz = 0, gripPoseQw = 1,
                    pitch = 0, yaw = 0, roll = 0 }
        end
        reads = reads + 1
        local t = reads * 0.01
        out.tracked = true
        out.isValid, out.isPositionTracked, out.isOrientationTracked = true, true, true
        out.gripPoseTracked = true
        out.x, out.y, out.z = 0.2 * (hand + 1) + t, 1.0, -0.4
        out.qx, out.qy, out.qz, out.qw = 0.0, 0.0, 0.0, 1.0
        out.gripPoseX, out.gripPoseY, out.gripPoseZ = out.x, out.y, out.z
        out.gripPoseQx, out.gripPoseQy, out.gripPoseQz, out.gripPoseQw = 0.0, 0.0, 0.0, 1.0
        out.trigger = 0
        return out
    end,
    getFrameParity = function() return 0 end,
    getIpd = function() return 0.064 end,
    setMenuVisible = function() end,
    alignMenuQuad = function() end,
    setMenuCursor = function(shown, u, v) menuCursorCalls = menuCursorCalls + 1 end,
    getPanelHit = function(hand, out)
        if not hasFields(out, PANEL_HIT_FIELDS) then
            out = { hit = true, u = 0.5, v = 0.5 }
        end
        panelHits = panelHits + 1
        out.hit = true
        out.u = 0.4 + (panelHits % 10) * 0.01
        out.v = 0.5
        return out
    end,
    getVirtualGamepad = function()
        virtualGamepadReads = virtualGamepadReads + 1
        return true, 3, "present", false, false
    end,
    setVirtualGamepad = function() end,
    setVirtualGamepadUse = function() end,
    pulseHaptic = function() return true end,
    recenter = function() end,
    resetTemporalHistory = function() end,
    onMapUnload = function() end,
}
VRBridge = _G.VRBridge

local mouseX = 0.5
_G.g_inputBinding = {
    getMousePosition = function(self)
        mouseX = mouseX + 0.0001
        return mouseX, 0.5
    end,
}

local function newGui()
    return {
        currentGuiName = "",
        currentDialogName = "",
        dialogs = {},
        getIsGuiVisible = function(self) return self.currentGuiName ~= "" or #self.dialogs > 0 end,
    }
end
_G.g_gui = newGui()

loadCompanionMod()

local passed = 0
local failed = 0

local function test(name, fn)
    local ok, err = pcall(fn)
    if ok then
        passed = passed + 1
        print(string.format("  [PASS] %s", name))
    else
        failed = failed + 1
        print(string.format("  [FAIL] %s: %s", name, tostring(err)))
    end
    g_gui = newGui()
    _G.g_gui = g_gui
end

VRCompanion.handshakeComplete = true
VRCompanion.passThroughMode = false
VRCompanion.headTrackingEnabled = true
VRCompanion.motionControllersEnabled = true

-- Bytes the Luau state grows by across `updates` calls of fn, after a warm-up that lets lazily made state settle.
-- One table is 56 bytes or more, so a table made per update shows as at least 56 * updates.
local function bytesAllocatedOver(updates, fn)
    for _ = 1, 20 do fn() end
    collectgarbage("collect")
    collectgarbage("stop")  -- nothing is freed while counting, so every allocation shows
    fn()
    local before = collectgarbage("count") * 1024
    for _ = 1, updates do fn() end
    local after = collectgarbage("count") * 1024
    collectgarbage("restart")
    return after - before
end

local UPDATES = 300
-- Slack for the odd string or number the engine of the test makes; a table or closure per update is 300 times more
local SLACK_BYTES = 512

print("Running Per-Update Allocation Tests...")

local DOWNSTREAM_UPDATES = { "updateVirtualGamepad", "updateWheelGrab", "updateCabControls", "updateHandTools", "updateObjectGrab",
    "updateInteractiveControl", "updateAnimatedObjects", "updateMenuPointer", "updateVirtualHands",
    "updateVirtualGamepadUse" }

test("TheMotionControllerPollAllocatesNothingWhileBothHandsMove", function()
    local originals = {}
    for _, name in ipairs(DOWNSTREAM_UPDATES) do
        originals[name] = VRCompanion[name]
        VRCompanion[name] = function() end
    end
    local moved = 0
    local ok, bytes = pcall(bytesAllocatedOver, UPDATES, function()
        VRCompanion:updateMotionControllers(16.6)
        if VRCompanion:isHandInUse(0) and VRCompanion:isHandInUse(1) then moved = moved + 1 end
    end)
    for name, original in pairs(originals) do VRCompanion[name] = original end
    assert(ok, tostring(bytes))
    assert(moved >= UPDATES, "both hands must count as moving (in use) every update, got " .. moved)
    assert(bytes <= SLACK_BYTES,
        string.format("the Motion Controller poll allocated %d bytes over %d updates", bytes, UPDATES))
end)

test("TheGuiVisibilityPollAllocatesNothingWhileAMenuIsOpen", function()
    g_gui.currentGuiName = "ingameMenu"
    VRCompanion:pollGuiVisibility()
    assert(VRCompanion:isMenuQuadShown() == true, "the menu shows as the quad")
    local bytes = bytesAllocatedOver(UPDATES, function() VRCompanion:pollGuiVisibility() end)
    assert(bytes <= SLACK_BYTES,
        string.format("the GUI visibility poll allocated %d bytes over %d polls with a menu open", bytes, UPDATES))
end)

test("TheGuiVisibilityPollAllocatesNothingWhileAStereoDialogShows", function()
    local root = { target = {}, elements = {} }
    table.insert(g_gui.dialogs, root)
    g_gui.currentDialogName = "FishDialog"
    VRCompanion:pollGuiVisibility()
    assert(VRCompanion:isStereoDialogShowing() == true, "the fish catch dialog is a Stereo Dialog")
    assert(VRCompanion:findStereoDialog() == root, "the dialog root is found")
    local bytes = bytesAllocatedOver(UPDATES, function() VRCompanion:pollGuiVisibility() end)
    assert(bytes <= SLACK_BYTES,
        string.format("the GUI visibility poll allocated %d bytes over %d polls with a Stereo Dialog showing", bytes, UPDATES))
end)

loadstring(require("@lune/fs").readFile("tests/stubs/text_draw.luau"), "=textDraw")()
local TEXT_STUB_GLOBALS = { "RenderText", "renderText3D", "setTextAlignment", "setTextVerticalAlignment", "setTextBold",
    "setTextColor", "setTextDepthTestEnabled", "utf8Strlen", "utf8Substr", "getText3DWidth" }

local function withGlobals(overrides, fn, withTextStubs)
    local saved, savedText, savedLabels = {}, {}, VRCompanion.pointerLabelsEnabled
    if withTextStubs then
        for _, name in ipairs(TEXT_STUB_GLOBALS) do savedText[name] = _G[name] end
        StubText.install({ countOnly = true })
        VRCompanion.pointerLabelsEnabled = true
    end
    for k, v in pairs(overrides) do
        saved[k] = _G[k]
        _G[k] = v
    end
    local ok, err = pcall(fn)
    for k, v in pairs(saved) do
        _G[k] = v
    end
    for k in pairs(overrides) do
        if saved[k] == nil then _G[k] = nil end
    end
    if withTextStubs then
        for _, name in ipairs(TEXT_STUB_GLOBALS) do _G[name] = savedText[name] end
        VRCompanion.pointerLabelsEnabled = savedLabels
    end
    assert(ok, tostring(err))
end

test("TheVisibleHudUpdateAndMapRenderAllocateNothing", function()
    local renderedCount = 0
    local overlayObj = { x = 0.1, y = 0.1, width = 0.05, height = 0.05 }
    local mapObj = {
        isFullscreen = false,
        x = 0.0, y = 0.0, width = 0.2, height = 0.2,
        setPosition = function(self, x, y) self.x, self.y = x, y end,
        setScale = function() end,
        storeScaledValues = function() end,
        reposition = function() end,
        updatePosition = function() end,
        getWidth = function() return 0.2 end,
        getHeight = function() return 0.2 end,
        draw = function(self)
            _G.Overlay.render(overlayObj, 0.1, 0.1, 0.2, 0.2)
            _G.IngameMapLayoutCircle:drawBefore()
            self:drawHotspots()
        end,
        drawHotspots = function(self)
            _G.Overlay.render(overlayObj)
        end,
        getIsVisible = function() return true end,
    }
    local fillLevelsObj = {
        x = 0.8, y = 0.1, width = 0.1, height = 0.04,
        fillLevelData = { { fillLevel = 100 } },
        setPosition = function(self, x, y) self.x, self.y = x, y end,
        setScale = function() end,
        storeScaledValues = function() end,
        reposition = function() end,
        updatePosition = function() end,
        getWidth = function() return 0.1 end,
        getHeight = function() return 0.04 end,
        draw = function() end,
        getIsVisible = function() return true end,
    }
    local simpleDisplay = function()
        return {
            x = 0.5, y = 0.5, width = 0.1, height = 0.1,
            setPosition = function(self, x, y) self.x, self.y = x, y end,
            setScale = function() end,
            storeScaledValues = function() end,
            reposition = function() end,
            updatePosition = function() end,
            getWidth = function() return 0.1 end,
            getHeight = function() return 0.1 end,
            draw = function() end,
            getIsVisible = function() return true end,
        }
    end
    local speedMeterObj = simpleDisplay()
    local inputHelpObj = simpleDisplay()
    local gameInfoObj = simpleDisplay()
    local contextActionObj = simpleDisplay()
    local layoutCircleCls = {
        mapPosX = 0.05, mapPosY = 0.05,
        drawBefore = function(self) end,
        getMapObjectPosition = function() return 0.1, 0.1, 0, true end,
    }
    local ingameMapCls = {
        draw = mapObj.draw,
        drawHotspots = mapObj.drawHotspots,
        getIsVisible = mapObj.getIsVisible,
        getMapObjectPosition = function() return 0.1, 0.1, 0, true end,
    }
    local fillLevelsCls = { draw = fillLevelsObj.draw, getIsVisible = fillLevelsObj.getIsVisible }
    local speedMeterCls = { draw = function() end, getIsVisible = function() return true end }
    local inputHelpCls = { draw = function() end, getIsVisible = function() return true end, setVisible = function() end }
    local gameInfoCls = { draw = function() end, getIsVisible = function() return true end }
    local contextActionCls = { draw = function() end, getIsVisible = function() return true end }
    local hudCls = {
        draw = function(self)
            self.ingameMap:draw()
            self.fillLevels:draw()
        end,
        setIsVisible = function() end,
        setInputHelpVisible = function() end,
        setIngameMapVisible = function() end,
        setGameInfoVisible = function() end,
    }
    local hudInst = setmetatable({
        speedMeter = speedMeterObj,
        fillLevels = fillLevelsObj,
        inputHelp = inputHelpObj,
        gameInfo = gameInfoObj,
        ingameMap = mapObj,
        contextAction = contextActionObj,
    }, { __index = hudCls })
    setmetatable(mapObj, { __index = ingameMapCls })
    setmetatable(fillLevelsObj, { __index = fillLevelsCls })
    local overlayCls = {
        render = function(overlay, c1, c2, c3, c4) renderedCount = renderedCount + 1 end,
    }
    local guiCls = {
        draw = function() end,
    }
    withGlobals({
        g_currentMission = { hud = hudInst },
        HUD = hudCls,
        IngameMap = ingameMapCls,
        IngameMapLayoutCircle = layoutCircleCls,
        FillLevelsDisplay = fillLevelsCls,
        SpeedMeterDisplay = speedMeterCls,
        InputHelpDisplay = inputHelpCls,
        GameInfoDisplay = gameInfoCls,
        ContextActionDisplay = contextActionCls,
        Overlay = overlayCls,
        Gui = guiCls,
        g_safeFrameOffsetX = 0.02,
        g_safeFrameOffsetY = 0.02,
    }, function()
        VRCompanion.is2DViewActive = false
        VRCompanion:hookHud()
        VRCompanion:hookGuiDraw()
        VRCompanion:setHudState(VRCompanion.HUD_STATE_FULL)
        local root = { absPosition = { 0, 0 }, setAbsolutePosition = function(self, x, y) self.absPosition[1], self.absPosition[2] = x, y end }
        table.insert(g_gui.dialogs, root)
        g_gui.currentDialogName = "FishDialog"
        VRCompanion:pollGuiVisibility()
        local bytes = bytesAllocatedOver(UPDATES, function()
            VRCompanion.frameTicks = (VRCompanion.frameTicks or 0) + 1
            VRCompanion:updateHudConvergence(16.6)
            hudInst:draw()
            guiCls.draw(g_gui)
        end)
        VRCompanion:unhookGuiDraw()
        VRCompanion:unhookHud()
        VRCompanion:setHudState(VRCompanion.HUD_STATE_HIDDEN)
        assert(renderedCount >= UPDATES * 2, "map and hotspot overlays must render each update")
        assert(bytes <= SLACK_BYTES,
            string.format("visible HUD + map + Stereo Dialog allocated %d bytes over %d updates", bytes, UPDATES))
    end)
end)

test("TheMenuPointerAllocatesNothingWhileActive", function()
    withGlobals({
        g_time = 10000,
        g_inputBinding = { getMousePosition = function() return 0.5, 0.5 end },
        entityExists = function(node) return node ~= nil and node ~= 0 end,
        getWorldTranslation = function() return 0, 1.7, 0 end,
        getWorldQuaternion = function() return 0, 0, 0, 1 end,
        worldToLocal = function(_, x, y, z) return x, y - 1.7, z end,
        localToWorld = function(_, x, y, z) return x, y + 1.7, z end,
        getParent = function() return 1 end,
        getRootNode = function() return 1 end,
    }, function()
        VRCompanion.cyclopeanAudioListenerNode = 10
        g_gui.currentGuiName = "ingameMenu"
        g_gui.mouseEvent = function() end
        VRCompanion:pollGuiVisibility()
        VRCompanion:updateMotionControllers(16.6)
        VRCompanion:notePointerRayMoved()
        local beforeHits = panelHits
        local bytes = bytesAllocatedOver(UPDATES, function()
            g_time = g_time + 16
            VRCompanion:updateMotionControllers(16.6)
        end)
        VRCompanion:resetMenuPointer()
        VRCompanion:resetMotionControllers()
        VRCompanion:resetVirtualGamepad()
        assert(panelHits - beforeHits >= UPDATES, "Menu Pointer must hit the panel each update")
        assert(bytes <= SLACK_BYTES,
            string.format("active Menu Pointer allocated %d bytes over %d updates", bytes, UPDATES))
    end)
end)

test("ObjectGrabAllocatesNothingWhileActive", function()
    local handToolHandsCls = {
        TARGET_MASK = 1,
        onDraw = function(tool) end,
        updateKinematicNode = function(tool) end,
        onHeldItemJointBroken = function(tool, jointIndex) end,
        getCanPickUpNode = function(tool, node) return true end,
    }
    local handsInst = setmetatable({
        spec_hands = { pickupDistance = 2.0 },
        getIsHeld = function(self) return true end,
        getIsHoldingItem = function(self) return false end,
        getCarryingPlayer = function(self) return _G.g_localPlayer end,
    }, { __index = handToolHandsCls })
    local grabbableTarget = { node = 42, x = 0.2, y = 1.0, z = -1.0, distance = 1.2 }
    local localPlayerObj = {
        isOwner = true,
        camera = { isFirstPerson = true },
        hands = handsInst,
        getHeldHandTool = function(self) return nil end,
        getLookRay = function(player) return 0, 1.7, 0, 0, 0, -1 end,
        targeter = { closestTargetsByKey = { [handToolHandsCls] = grabbableTarget } },
    }
    withGlobals({
        g_time = 10000,
        g_inputBinding = { getMousePosition = function() return 0.5, 0.5 end },
        g_localPlayer = localPlayerObj,
        g_currentMission = { player = localPlayerObj },
        Player = { getLookRay = localPlayerObj.getLookRay },
        HandToolHands = handToolHandsCls,
        entityExists = function(node) return node ~= nil and node ~= 0 end,
        getWorldTranslation = function() return 0, 1.7, 0 end,
        getWorldQuaternion = function() return 0, 0, 0, 1 end,
        worldToLocal = function(_, x, y, z) return x, y - 1.7, z end,
        localToWorld = function(_, x, y, z) return x, y + 1.7, z end,
        getParent = function() return 1 end,
        getRootNode = function() return 1 end,
        raycastClosest = function(ox, oy, oz, dx, dy, dz, dist, cbName, cbTarget)
            cbTarget[cbName](cbTarget, 42, 0.2, 1.0, -1.0, 1.2)
            return true
        end,
    }, function()
        VRCompanion.cyclopeanAudioListenerNode = 10
        VRCompanion.is2DViewActive = false
        VRCompanion.trackedCameraShown = true
        VRCompanion:pollGuiVisibility()
        VRCompanion:runSubsystemMapLoad()
        VRCompanion:updateMotionControllers(16.6)
        VRCompanion:notePointerRayMoved()
        local peekCalls = 0
        local bytes = bytesAllocatedOver(UPDATES, function()
            g_time = g_time + 16
            VRCompanion:updateMotionControllers(16.6)
            if VRCompanion:getPointerHand() ~= nil and VRCompanion:getAimedLookRay(localPlayerObj) ~= nil then
                peekCalls = peekCalls + 1
            end
        end)
        VRCompanion:runSubsystemMapUnload()
        assert(peekCalls >= UPDATES, "Object Grab must actively aim each update")
        assert(bytes <= SLACK_BYTES,
            string.format("active Object Grab allocated %d bytes over %d updates", bytes, UPDATES))
    end)
end)

test("TheFishingRodOverlaysAllocateNothingWhileRendering", function()
    local rodSpecName = "spec_pdlc_highlandsFishingPack.fishingRod"
    local rodClass = {}
    local lastRenderedX = nil
    local overlayRenderOrig = function(overlay) lastRenderedX = overlay.x end
    local function makeOverlay(x, y)
        return {
            x = x, y = y, width = 0.05, height = 0.04, offsetX = 0, offsetY = 0, filename = "bar.png",
            setPosition = function(self, nx, ny) self.x, self.y = nx, ny end,
            render = function(self) _G.Overlay.render(self) end,
        }
    end
    local reelingState = {
        posX = 0.65, posY = 0.40, width = 0.10, height = 0.32,
        fishYMin = 0.41, fishYMax = 0.69,
        targetLineXStart = 0.69, targetLineXEnd = 0.73,
        hookLineX = 0.76, hookStatusLineXStart = 0.746, hookStatusLineXEnd = 0.7474,
        progressBarOverlay = makeOverlay(0.655, 0.41),
        fishTargetBarOverlay = makeOverlay(0.685, 0.41),
        fishOverlay = makeOverlay(0.69, 0.41),
        hookOverlay = makeOverlay(0.755, 0.37),
        caughtOverlay = makeOverlay(0.657, 0.672),
        lostOverlay = makeOverlay(0.658, 0.419),
    }
    local rodTool = {
        rootNode = 20,
        isHeld = true,
        getIsHeld = function(self) return self.isHeld end,
        getCarryingPlayer = function() return _G.g_localPlayer end,
        getBobberPosition = function() return 0, 0, 0 end,
        specializationNames = { "pdlc_highlandsFishingPack.fishingRod" },
        specializations = { rodClass },
        actionEvents = {},
    }
    rodTool[rodSpecName] = {
        state = reelingState,
        states = { reelingState },
        fishingLine = { isInitialized = true },
        rodBendFactor = 0.5,
    }
    reelingState.fishingRod = rodTool
    rodClass.onActivateAction = function(self, action, val) end
    rodClass.onDraw = function(self)
        local s = self[rodSpecName].state
        s.progressBarOverlay:render()
        s.fishOverlay:setPosition(s.fishOverlay.x, s.fishYMin)
        s.fishOverlay:render()
    end
    local localPlayerObj = {
        isOwner = true,
        camera = { isFirstPerson = true },
        getHeldHandTool = function(self) return rodTool end,
        getLookRay = function(player) return 0, 1.7, 0, 0, 0, -1 end,
    }
    withGlobals({
        g_time = 10000,
        g_localPlayer = localPlayerObj,
        g_currentMission = { player = localPlayerObj },
        Overlay = { render = overlayRenderOrig },
        HandTool = { attachToolToCamera = function(tool) end },
        Player = { getLookRay = localPlayerObj.getLookRay },
        PlayerCamera = { getRotation = function(camera) return 0, 0, 0 end },
        HandToolChainsaw = { onUpdate = function(tool, dt) end, onRollAction = function(tool, action, inputDelta) end, onDraw = function(tool) end },
        HandToolFlashlight = { onUpdate = function(flashlight, dt) end },
        HandToolSprayCan = { onDraw = function(tool) end },
        HandToolHorseBrush = { onDraw = function(tool) end, getHusbandryAndClusterFromNode = function(player, node) end, onBrushAction = function(tool, action, inputValue) end },
        entityExists = function(node) return node ~= nil and node ~= 0 end,
        getParent = function() return 1 end,
        getRootNode = function() return 1 end,
        getWorldTranslation = function() return 0, 1.7, 0 end,
        getWorldQuaternion = function() return 0, 0, 0, 1 end,
        localDirectionToWorld = function() return 0, 0, -1 end,
        link = function() end,
        setTranslation = function() end,
        setQuaternion = function() end,
    }, function()
        VRCompanion.is2DViewActive = false
        VRCompanion.trackedCameraShown = true
        VRCompanion:pollGuiVisibility()
        VRCompanion:runSubsystemMapLoad()
        _G.HandTool.attachToolToCamera(rodTool)
        VRCompanion:updateHandTools(16.6)
        local draws = 0
        local bytes = bytesAllocatedOver(UPDATES, function()
            VRCompanion:updateHandTools(16.6)
            rodClass.onDraw(rodTool)
            if lastRenderedX ~= nil and lastRenderedX < 0.69 then
                draws = draws + 1
            end
        end)
        local globalOverlayUnwrapped = (_G.Overlay.render == overlayRenderOrig)
        local restoredX = reelingState.posX
        VRCompanion:runSubsystemMapUnload()
        assert(draws >= UPDATES, "fishing overlays must render pulled in each frame")
        assert(math.abs(restoredX - 0.65) < 1e-6, "layout posX must be restored after draw")
        assert(globalOverlayUnwrapped, "global Overlay.render must not be wrapped outside active diagnostics/tracing")
        assert(bytes <= SLACK_BYTES,
            string.format("fishing rod overlay draw allocated %d bytes over %d frames", bytes, UPDATES))
    end)
end)

test("ActionEventPollingAllocatesNothingWhenEventsAreActive", function()
    local events = {}
    local id = 0
    local inputBinding = {
        events = events,
        registerActionEvent = function(self, actionId, target, fn)
            id = id + 1
            local evId = "ev_" .. tostring(id)
            events[evId] = { actionName = actionId }
            return true, evId
        end,
        beginActionEventsModification = function() end,
        endActionEventsModification = function() end,
        removeActionEvent = function(self, evId) events[evId] = nil end,
    }
    withGlobals({
        g_inputBinding = inputBinding,
    }, function()
        VRCompanion:registerActionEvents(true)
        local bytes = bytesAllocatedOver(UPDATES, function()
            VRCompanion.frameTicks = 30
            VRCompanion:updateActionEvents()
        end)
        assert(bytes <= SLACK_BYTES,
            string.format("active action event polling allocated %d bytes over %d polls", bytes, UPDATES))
    end)
end)

test("VirtualHandsAnimatedObjectsAndChainsawAllocateNothing", function()
    local nextNode = 100
    local parents = { [1] = 0, [10] = 2, [2] = 1 }
    local names = { [1] = "RootNode", [2] = "PlayerRoot", [10] = "Listener" }
    local visibilities = { [1] = true, [2] = true, [10] = true }
    local function newNode(name, parent)
        nextNode = nextNode + 1
        parents[nextNode] = parent or 0
        names[nextNode] = name
        visibilities[nextNode] = true
        return nextNode
    end
    local function makeHandTree()
        local fileRoot = newNode("fileRoot", 0)
        local handRoot = newNode("HandRoot", fileRoot)
        for _, f in ipairs(VRCompanion.VIRTUAL_HAND_FINGERS) do
            local base = newNode(f.base, handRoot)
            for _, j in ipairs(f.joints) do
                newNode(j, base)
            end
        end
        return fileRoot
    end
    local animatedObjCls = {
        triggerCallback = function(object, triggerId, otherId, onEnter, onLeave, onStay) end,
        getCanBeTriggered = function(object) return true end,
    }
    local animatedActivatableCls = {
        onAnimationInputToggle = function(activatable) end,
    }
    local doorPartNode = newNode("doorPart", 1)
    local doorObj = {
        isDeleted = false,
        controls = { posAction = "ACTIVATE", posActionEventId = "ev1" },
        activatable = { onAnimationInputToggle = animatedActivatableCls.onAnimationInputToggle },
        animation = { parts = { { node = doorPartNode } } },
        getCanBeTriggered = animatedObjCls.getCanBeTriggered,
    }
    local sawTool = {
        rootNode = newNode("chainsawRoot", 1),
        graphicalNode = newNode("chainsawVis", 1),
        isHeld = true,
        getIsHeld = function(self) return self.isHeld end,
        getCarryingPlayer = function() return _G.g_localPlayer end,
        spec_chainsaw = {
            currentCutState = 0,
            rollInput = 0,
            currentCutRoll = 0,
            cutNode = nil,
        },
    }
    local sawClass = {
        MINIMUM_CUT_DISTANCE = 0.5,
        onUpdate = function(tool, dt) end,
        onRollAction = function(tool, action, inputDelta) end,
        onDraw = function(tool) end,
    }
    local localPlayerObj = {
        isOwner = true,
        rootNode = 2,
        camera = { isFirstPerson = true, getRotation = function() return 0, 0, 0 end },
        getHeldHandTool = function() return sawTool end,
        getLookRay = function(player) return 0, 1.7, 0, 0, 0, -1 end,
    }
    withGlobals({
        g_time = 10000,
        g_inputBinding = { getMousePosition = function() return 0.5, 0.5 end },
        g_localPlayer = localPlayerObj,
        g_currentMission = {
            player = localPlayerObj,
            missionInfo = { isa = function() return true end },
        },
        FSCareerMissionInfo = {},
        CollisionMask = { ALL = 0xFFFFFFFF },
        CollisionFlag = { TRIGGER = 1, PLAYER = 2, TERRAIN = 4, TERRAIN_DELTA = 8, TERRAIN_DISPLACEMENT = 16 },
        AnimatedObject = animatedObjCls,
        AnimatedObjectActivatable = animatedActivatableCls,
        HandTool = { attachToolToCamera = function(tool) end },
        Player = { getLookRay = localPlayerObj.getLookRay },
        PlayerCamera = { getRotation = function(camera) return 0, 0, 0 end },
        HandToolChainsaw = sawClass,
        ChainsawCutState = { IDLE = 0, CUTTING = 1, DELIMBING = 2 },
        HandToolFlashlight = { onUpdate = function(flashlight, dt) end },
        HandToolSprayCan = { onDraw = function(tool) end },
        HandToolHorseBrush = { onDraw = function(tool) end, getHusbandryAndClusterFromNode = function(player, node) end, onBrushAction = function(tool, action, inputValue) end },
        loadI3DFile = function() return makeHandTree() end,
        clone = function() return makeHandTree() end,
        createTransformGroup = function(name) return newNode(name, 0) end,
        link = function(parent, child) parents[child] = parent end,
        delete = function() end,
        fileExists = function() return true end,
        entityExists = function(node) return node ~= nil and node ~= 0 end,
        getParent = function(node) return parents[node] or 0 end,
        getRootNode = function() return 1 end,
        getName = function(node) return names[node] or "" end,
        getNumOfChildren = function(node)
            local n = 0
            for _, p in pairs(parents) do if p == node then n = n + 1 end end
            return n
        end,
        getChildAt = function(node, idx)
            local i = 0
            for child, p in pairs(parents) do
                if p == node then
                    if i == idx then return child end
                    i = i + 1
                end
            end
            return 0
        end,
        getVisibility = function(node) return visibilities[node] ~= false end,
        setVisibility = function() end,
        getHasClassId = function() return false end,
        setShapeCastShadowmap = function() end,
        getQuaternion = function() return 0, 0, 0, 1 end,
        setQuaternion = function() end,
        setTranslation = function() end,
        setRotation = function() end,
        getWorldTranslation = function() return 0, 1.7, 0 end,
        getWorldQuaternion = function() return 0, 0, 0, 1 end,
        worldToLocal = function(_, x, y, z) return x, y - 1.7, z end,
        localToWorld = function(_, x, y, z) return x, y + 1.7, z end,
        localDirectionToWorld = function() return 0, 0, -1 end,
        raycastClosest = function(ox, oy, oz, dx, dy, dz, dist, cbName, cbTarget)
            cbTarget[cbName](cbTarget, doorPartNode, 0, 1.7, -1.0, 1.0)
            return true
        end,
    }, function()
        VRCompanion.cyclopeanAudioListenerNode = 10
        VRCompanion.is2DViewActive = false
        VRCompanion.trackedCameraShown = true
        VRCompanion:pollGuiVisibility()
        VRCompanion:runSubsystemMapLoad()
        animatedObjCls.triggerCallback(doorObj, 1, localPlayerObj.rootNode, true, false, false)
        _G.HandTool.attachToolToCamera(sawTool)
        local bytes = bytesAllocatedOver(UPDATES, function()
            g_time = g_time + 16
            VRCompanion:updateMotionControllers(16.6)
            VRCompanion:placeVirtualHandsForRender()
            sawClass.onUpdate(sawTool, 16.6)
            VRCompanion:updateAnimatedObjects(16.6, false)
        end)
        VRCompanion:runSubsystemMapUnload()
        assert(bytes <= SLACK_BYTES,
            string.format("Virtual Hands + Animated Objects + Chainsaw allocated %d bytes over %d updates", bytes, UPDATES))
    end)
end)

test("TheHoverLabelAllocatesNothingWhileShowingOnAnAnimatedObject", function()
    local animatedObjCls = {
        triggerCallback = function(object, triggerId, otherId, onEnter, onLeave, onStay) end,
        getCanBeTriggered = function(object) return true end,
    }
    local animatedActivatableCls = {
        onAnimationInputToggle = function(activatable) end,
    }
    local doorPartNode = 101
    local doorObj = {
        isDeleted = false,
        controls = { posAction = "ACTIVATE", posActionEventId = "ev1", posActionText = "Open the barn door", negActionText = "Close the barn door" },
        activatable = { onAnimationInputToggle = animatedActivatableCls.onAnimationInputToggle },
        animation = { parts = { { node = doorPartNode } }, time = 0, direction = 0 },
        getCanBeTriggered = animatedObjCls.getCanBeTriggered,
    }
    local localPlayerObj = {
        isOwner = true,
        rootNode = 2,
        camera = { isFirstPerson = true, getRotation = function() return 0, 0, 0 end },
        getHeldHandTool = function() return nil end,
        getLookRay = function(player) return 0, 1.7, 0, 0, 0, -1 end,
    }
    withGlobals({
        g_time = 10000,
        g_inputBinding = { getMousePosition = function() return 0.5, 0.5 end },
        g_localPlayer = localPlayerObj,
        g_currentMission = {
            player = localPlayerObj,
            missionInfo = { isa = function() return true end },
        },
        FSCareerMissionInfo = {},
        CollisionMask = { ALL = 0xFFFFFFFF },
        CollisionFlag = { TRIGGER = 1, PLAYER = 2, TERRAIN = 4, TERRAIN_DELTA = 8, TERRAIN_DISPLACEMENT = 16 },
        AnimatedObject = animatedObjCls,
        AnimatedObjectActivatable = animatedActivatableCls,
        Player = { getLookRay = localPlayerObj.getLookRay },
        drawDebugLine = function() end,
        drawDebugPoint = function() end,
        entityExists = function(node) return node ~= nil and node ~= 0 end,
        getParent = function() return 1 end,
        getRootNode = function() return 1 end,
        getWorldTranslation = function() return 0, 1.7, 0 end,
        getWorldQuaternion = function() return 0, 0, 0, 1 end,
        worldToLocal = function(_, x, y, z) return x, y - 1.7, z end,
        localToWorld = function(_, x, y, z) return x, y + 1.7, z end,
        raycastClosest = function(ox, oy, oz, dx, dy, dz, dist, cbName, cbTarget)
            cbTarget[cbName](cbTarget, doorPartNode, 0, 1.7, -1.0, 1.0)
            return true
        end,
    }, function()
        VRCompanion.cyclopeanAudioListenerNode = 10
        VRCompanion.is2DViewActive = false
        VRCompanion.trackedCameraShown = true
        VRCompanion:pollGuiVisibility()
        VRCompanion:runSubsystemMapLoad()
        animatedObjCls.triggerCallback(doorObj, 1, localPlayerObj.rootNode, true, false, false)
        VRCompanion:updateMotionControllers(16.6)
        VRCompanion:notePointerRayMoved()
        for _ = 1, 3 do
            g_time = g_time + 16
            VRCompanion:updateMotionControllers(16.6)
        end
        VRCompanion:placePointerRayForRender()
        assert(StubText.rendered > 0, "the label must be showing before the allocations are counted")
        StubText.rendered = 0
        local bytes = bytesAllocatedOver(UPDATES, function()
            g_time = g_time + 16
            VRCompanion:updateMotionControllers(16.6)
            VRCompanion:placePointerRayForRender()
            VRCompanion:placePointerRayForRender()
        end)
        local labelled = VRCompanion:getPointerRay().label
        VRCompanion:runSubsystemMapUnload()
        assert(labelled == "Open the barn door", "the label is the door's text, not " .. tostring(labelled))
        assert(StubText.rendered >= UPDATES * 4, "a label is drawn twice (shadow and text) for each placed frame")
        assert(bytes <= SLACK_BYTES,
            string.format("the Hover Label allocated %d bytes over %d updates", bytes, UPDATES))
    end, true)
end)

test("TheHoverLabelAllocatesNothingWhileShowingOnACouplingPoint", function()
    local info = { id = 1, text = "Detach", priority = 1, visibility = true, isExtraInfo = false }
    local hidden = { id = 2, text = nil, priority = 1, visibility = false, isExtraInfo = false }
    local plow = { getName = function(self) return "Plow" end }
    local implements = { { object = plow, jointDescIndex = 1 } }
    local vehicle = {
        rootNode = 3,
        spec_attacherJoints = { attacherJoints = { { jointTransform = 201, jointIndex = 0 } } },
        getAttachedImplements = function(self) return implements end,
        getName = function(self) return "Tractor" end,
    }
    local function attachment(shown)
        return {
            getActionEventInfo = function(self, attacherVehicle, attachable, attachedImplement, jointDescIndex, playerCanPerform) return shown end,
            performAttachment = function(self, a, b, c, d, e, f, g) end,
        }
    end
    local handler = {
        detectedVehicles = { vehicle },
        playerCanPerformManualAttachment = true,
        executeAttachment = function(self, which) end,
        vehicleJointAttachment = attachment(info),
        powerTakeOffAttachment = attachment(hidden),
        connectionHosesAttachment = attachment(hidden),
    }
    local handlerClass = {
        MAX_ATTACH_DISTANCE_SQ = 0.49, MAX_ATTACH_ANGLE = 0.34, PLAYER_MIN_DISTANCE_SQ = 8,
        getAttachableInJointRange = function(a, b, c, d, e, f) return nil, nil end,
        isVehicleValid = function(candidate) return true end,
        updateCandidates = function(self) end,
    }
    local localPlayerObj = {
        isOwner = true,
        rootNode = 2,
        camera = { isFirstPerson = true, getRotation = function() return 0, 0, 0 end },
        getHeldHandTool = function() return nil end,
        getLookRay = function(player) return 0, 1.7, 0, 0, 0, -1 end,
    }
    withGlobals({
        g_time = 10000,
        g_inputBinding = { getMousePosition = function() return 0.5, 0.5 end },
        g_localPlayer = localPlayerObj,
        g_currentMission = { player = localPlayerObj },
        g_manualAttach = { vehicleAttachmentHandler = handler, canPlayerPerformManualAttachment = true },
        VehicleAttachmentHandler = handlerClass,
        Player = { getLookRay = localPlayerObj.getLookRay },
        drawDebugLine = function() end,
        drawDebugPoint = function() end,
        entityExists = function(node) return node ~= nil and node ~= 0 end,
        getParent = function() return 1 end,
        getRootNode = function() return 1 end,
        localToLocal = function() return 0, 0, 0 end,
        getWorldTranslation = function(node)
            if node == 201 then
                local ray = VRCompanion:getPointerRay()
                if ray ~= nil then return ray.ox + ray.dx, ray.oy + ray.dy, ray.oz + ray.dz end
            end
            return 0, 1.7, 0
        end,
        getWorldQuaternion = function() return 0, 0, 0, 1 end,
        worldToLocal = function(_, x, y, z) return x, y - 1.7, z end,
        localToWorld = function(_, x, y, z) return x, y + 1.7, z end,
    }, function()
        VRCompanion.cyclopeanAudioListenerNode = 10
        VRCompanion.is2DViewActive = false
        VRCompanion.trackedCameraShown = true
        VRCompanion:pollGuiVisibility()
        VRCompanion:runSubsystemMapLoad()
        VRCompanion:updateMotionControllers(16.6)
        VRCompanion:notePointerRayMoved()
        for _ = 1, 3 do
            g_time = g_time + 16
            VRCompanion:updateMotionControllers(16.6)
        end
        VRCompanion:placePointerRayForRender()
        assert(StubText.rendered > 0, "the label must be showing before the allocations are counted")
        StubText.rendered = 0
        local bytes = bytesAllocatedOver(UPDATES, function()
            g_time = g_time + 16
            VRCompanion:updateMotionControllers(16.6)
            VRCompanion:placePointerRayForRender()
            VRCompanion:placePointerRayForRender()
        end)
        local ray = VRCompanion:getPointerRay()
        local labelled, kind = ray.label, ray.targetKind
        VRCompanion:runSubsystemMapUnload()
        assert(kind == "couplingPoint", "the ray is on the Coupling Point, not " .. tostring(kind))
        assert(labelled == "Detach: Plow", "the label is Manual Attach's text and the Implement's name, not " .. tostring(labelled))
        assert(StubText.rendered >= UPDATES * 4, "a label is drawn twice (shadow and text) for each placed frame")
        assert(bytes <= SLACK_BYTES,
            string.format("the Hover Label on a Coupling Point allocated %d bytes over %d updates", bytes, UPDATES))
    end, true)
end)

test("TheHoverLabelAllocatesNothingWhileShowingOnAnObjectGrabTarget", function()
    local handToolHandsCls = {
        TARGET_MASK = 1,
        onDraw = function(tool) end,
        updateKinematicNode = function(tool) end,
        onHeldItemJointBroken = function(tool, jointIndex) end,
        getCanPickUpNode = function(tool, node) return true end,
    }
    local handsInst = setmetatable({
        spec_hands = { pickupDistance = 2.0, pickupText = "Pick up" },
        getIsHeld = function(self) return true end,
        getIsHoldingItem = function(self) return false end,
        getCarryingPlayer = function(self) return _G.g_localPlayer end,
    }, { __index = handToolHandsCls })
    local grabbableTarget = { node = 42, x = 0.2, y = 1.0, z = -1.0, distance = 1.2 }
    local localPlayerObj = {
        isOwner = true,
        camera = { isFirstPerson = true },
        hands = handsInst,
        getHeldHandTool = function(self) return nil end,
        getLookRay = function(player) return 0, 1.7, 0, 0, 0, -1 end,
        targeter = { closestTargetsByKey = { [handToolHandsCls] = grabbableTarget } },
    }
    local gameObject = { getName = function(self) return "Seed pallet" end }
    withGlobals({
        g_time = 10000,
        g_inputBinding = { getMousePosition = function() return 0.5, 0.5 end },
        g_localPlayer = localPlayerObj,
        g_currentMission = { player = localPlayerObj, getNodeObject = function(mission, node) return gameObject end },
        Player = { getLookRay = localPlayerObj.getLookRay },
        HandToolHands = handToolHandsCls,
        drawDebugLine = function() end,
        drawDebugPoint = function() end,
        entityExists = function(node) return node ~= nil and node ~= 0 end,
        getWorldTranslation = function() return 0, 1.7, 0 end,
        getWorldQuaternion = function() return 0, 0, 0, 1 end,
        worldToLocal = function(_, x, y, z) return x, y - 1.7, z end,
        localToWorld = function(_, x, y, z) return x, y + 1.7, z end,
        getParent = function() return 1 end,
        getRootNode = function() return 1 end,
        raycastClosest = function(ox, oy, oz, dx, dy, dz, dist, cbName, cbTarget)
            cbTarget[cbName](cbTarget, 42, 0.2, 1.0, -1.0, 1.2)
            return true
        end,
    }, function()
        VRCompanion.cyclopeanAudioListenerNode = 10
        VRCompanion.is2DViewActive = false
        VRCompanion.trackedCameraShown = true
        VRCompanion:pollGuiVisibility()
        VRCompanion:runSubsystemMapLoad()
        VRCompanion:updateMotionControllers(16.6)
        VRCompanion:notePointerRayMoved()
        for _ = 1, 3 do
            g_time = g_time + 16
            VRCompanion:updateMotionControllers(16.6)
        end
        VRCompanion:placePointerRayForRender()
        assert(StubText.rendered > 0, "the label must be showing before the allocations are counted")
        StubText.rendered = 0
        local bytes = bytesAllocatedOver(UPDATES, function()
            g_time = g_time + 16
            VRCompanion:updateMotionControllers(16.6)
            VRCompanion:placePointerRayForRender()
            VRCompanion:placePointerRayForRender()
        end)
        local ray = VRCompanion:getPointerRay()
        local kind, labelled = ray.targetKind, ray.label
        VRCompanion:runSubsystemMapUnload()
        assert(kind == "objectGrab", "the ray is on the Object Grab target, not " .. tostring(kind))
        assert(labelled == "Seed pallet", "the label is the object's name, not " .. tostring(labelled))
        assert(StubText.rendered >= UPDATES * 4, "a label is drawn twice (shadow and text) for each placed frame")
        assert(bytes <= SLACK_BYTES,
            string.format("the Hover Label allocated %d bytes over %d updates", bytes, UPDATES))
    end, true)
end)

test("TheHoverLabelAllocatesNothingWhileShowingOnAClickPoint", function()
    local pointNode = 301
    local clickPointCls = {}
    function clickPointCls.setActivated(point, activated) point.activated = activated end
    function clickPointCls.isExecutable(point) return point.activated end
    function clickPointCls.setClickable(point, clickable) point.clickable = clickable end
    function clickPointCls.isClickable(point) return point.clickable end
    function clickPointCls.updateClickable(point, mx, my) end
    function clickPointCls.updateScreenPosition(point, mx, my) end
    function clickPointCls.update(point) point:setActivated(true) end
    local managerCls = {
        getActiveInteractiveController = function() return nil end,
        onActionEventExecute = function() end,
    }
    local controller = {
        stateValue = 0,
        getActionText = function(self) return self.stateValue > 0.5 and "Stop the engine" or "Start the engine" end,
    }
    local point = setmetatable({ node = pointNode, interactiveController = controller }, { __index = clickPointCls })
    local localPlayerObj = {
        isOwner = true,
        rootNode = 2,
        camera = { isFirstPerson = true, getRotation = function() return 0, 0, 0 end },
        getHeldHandTool = function() return nil end,
        getLookRay = function(player) return 0, 1.7, 0, 0, 0, -1 end,
    }
    withGlobals({
        g_time = 10000,
        g_inputBinding = { getMousePosition = function() return 0.5, 0.5 end },
        g_localPlayer = localPlayerObj,
        g_currentMission = {
            player = localPlayerObj,
            interactiveControl = managerCls,
            missionInfo = { isa = function() return true end },
        },
        g_modIsLoaded = { FS25_interactiveControl = true },
        FS25_interactiveControl = { InteractiveClickPoint = clickPointCls, InteractiveControlManager = managerCls },
        FSCareerMissionInfo = {},
        CollisionMask = { ALL = 0xFFFFFFFF },
        CollisionFlag = { TRIGGER = 1, PLAYER = 2, TERRAIN = 4, TERRAIN_DELTA = 8, TERRAIN_DISPLACEMENT = 16 },
        Player = { getLookRay = localPlayerObj.getLookRay },
        drawDebugLine = function() end,
        drawDebugPoint = function() end,
        entityExists = function(node) return node ~= nil and node ~= 0 end,
        getParent = function() return 1 end,
        getRootNode = function() return 1 end,
        getWorldTranslation = function(node)
            if node == pointNode then
                local ray = VRCompanion:getPointerRay()
                if ray ~= nil then return ray.ox + ray.dx * 1.5, ray.oy + ray.dy * 1.5, ray.oz + ray.dz * 1.5 end
            end
            return 0, 1.7, 0
        end,
        getWorldQuaternion = function() return 0, 0, 0, 1 end,
        worldToLocal = function(_, x, y, z) return x, y - 1.7, z end,
        localToWorld = function(_, x, y, z) return x, y + 1.7, z end,
        raycastClosest = function() return false end,
    }, function()
        VRCompanion.cyclopeanAudioListenerNode = 10
        VRCompanion.is2DViewActive = false
        VRCompanion.trackedCameraShown = true
        VRCompanion:pollGuiVisibility()
        VRCompanion:runSubsystemMapLoad()
        VRCompanion:notePointerRayMoved()
        local function frame()
            g_time = g_time + 16
            point:update()
            VRCompanion:updateMotionControllers(16.6)
        end
        for _ = 1, 5 do frame() end
        VRCompanion:placePointerRayForRender()
        assert(StubText.rendered > 0, "the label must be showing before the allocations are counted")
        StubText.rendered = 0
        local bytes = bytesAllocatedOver(UPDATES, function()
            frame()
            VRCompanion:placePointerRayForRender()
            VRCompanion:placePointerRayForRender()
        end)
        local labelled = VRCompanion:getPointerRay().label
        controller.stateValue = 1
        frame()
        local changed = VRCompanion:getPointerRay().label
        local asked = 0
        controller.getActionText = function(self)
            asked = asked + 1
            return string.format("Window: %d percent", asked)
        end
        for _ = 1, UPDATES do frame() end
        VRCompanion:runSubsystemMapUnload()
        assert(labelled == "Start the engine", "the label is the Click Point's text, not " .. tostring(labelled))
        assert(changed == "Stop the engine", "and follows its state, not " .. tostring(changed))
        assert(asked >= 1 and asked <= UPDATES / 10,
            string.format("a text built on every call was asked for %d times over %d updates", asked, UPDATES))
        assert(StubText.rendered >= UPDATES * 4, "a label is drawn twice (shadow and text) for each placed frame")
        assert(bytes <= SLACK_BYTES,
            string.format("the Hover Label on a Click Point allocated %d bytes over %d updates", bytes, UPDATES))
    end, true)
end)

local function withWristWatchScene(run)
    local nextNode, parents, names = 100, {}, {}
    local function newNode(name, parent)
        nextNode = nextNode + 1
        parents[nextNode], names[nextNode] = parent or 0, name
        return nextNode
    end
    local function makeWatchTree()
        local fileRoot = newNode("wristWatchFile", 0)
        local root = newNode("wristWatch", fileRoot)
        for index = 1, 3 do newNode("textLine" .. index, root) end
        return fileRoot
    end
    local function childrenOf(node)
        local list = {}
        for child, parent in pairs(parents) do
            if parent == node then table.insert(list, child) end
        end
        table.sort(list)
        return list
    end
    local function copyTree(node, parent)
        local copy = newNode(names[node], parent)
        for _, child in ipairs(childrenOf(node)) do copyTree(child, copy) end
        return copy
    end
    local holder = newNode("virtualHand_left", 0)
    local written = {}
    local environment = { currentHour = 14, currentMinute = 35 }
    local mission = { environment = environment, timeScale = 5 }
    function mission:getEffectiveTimeScale() return self.timeScale end
    local lineClass = {}
    lineClass.__index = lineClass
    function lineClass:setSizeAndScale() end
    function lineClass:setTextAlignment() end
    function lineClass:setTextVerticalAlignment() end
    function lineClass:setColor() end
    function lineClass:setText(text) table.insert(written, text) end
    withGlobals({
        loadI3DFile = function() return makeWatchTree(), 0 end,
        clone = function(node) return copyTree(node, 0) end,
        createTransformGroup = function(name) return newNode(name, 0) end,
        link = function(parent, child) parents[child] = parent end,
        delete = function(node) parents[node] = nil end,
        fileExists = function() return true end,
        entityExists = function(node) return node ~= nil and parents[node] ~= nil end,
        getParent = function(node) return parents[node] or 0 end,
        getName = function(node) return names[node] or "" end,
        getNumOfChildren = function(node) return #childrenOf(node) end,
        getChildAt = function(node, index) return childrenOf(node)[index + 1] or 0 end,
        setTranslation = function() end,
        setQuaternion = function() end,
        setVisibility = function() end,
        unlink = function(node) parents[node] = 0 end,
        RenderText = { ALIGN_CENTER = 1, VERTICAL_ALIGN_MIDDLE = 2 },
        CharacterLine = { new = function() return setmetatable({}, lineClass) end },
        g_materialManager = { getFontMaterial = function() return {} end },
        g_currentMission = mission,
    }, function()
        local originalHolder = VRCompanion.getVirtualHandHolder
        VRCompanion.getVirtualHandHolder = function() return holder end
        VRCompanion:runSubsystemMapLoad()
        local ok, err = pcall(run, { written = written, environment = environment, mission = mission, parents = parents, holder = holder })
        VRCompanion.getVirtualHandHolder = originalHolder
        VRCompanion:runSubsystemMapUnload()
        VRCompanion.wristWatchWrist = VRCompanion.DEFAULT_WRIST_WATCH_WRIST
        assert(ok, tostring(err))
    end)
end

test("TheWristWatchAllocatesNothingWhileTheTimeAndItsScaleStandStillAndOnAChangeItWritesTheNewTime", function()
    withWristWatchScene(function(scene)
        local written, environment = scene.written, scene.environment
        VRCompanion:updateWristWatch(16.6)
        assert(written[#written] == "14:35 x5", "the face shows the time and its scale: " .. tostring(written[#written]))
        local writes = #written
        local bytes = bytesAllocatedOver(UPDATES, function() VRCompanion:updateWristWatch(16.6) end)
        assert(#written == writes, "nothing is written while the time stands")
        assert(bytes <= SLACK_BYTES, string.format("the Wrist Watch allocated %d bytes over %d updates with the time standing still", bytes, UPDATES))
        environment.currentMinute = 36
        VRCompanion:updateWristWatch(16.6)
        assert(written[#written] == "14:36 x5", "and the new minute is written: " .. tostring(written[#written]))
        scene.mission.timeScale = 15
        VRCompanion:updateWristWatch(16.6)
        assert(written[#written] == "14:36 x15", "and the new scale is written: " .. tostring(written[#written]))
    end)
end)

test("TheWristWatchSwitchedOffAllocatesNothingAndIsUnlinkedAndWritesNothingEvenWhenTheTimeMoves", function()
    withWristWatchScene(function(scene)
        local written, environment = scene.written, scene.environment
        VRCompanion:updateWristWatch(16.6)
        local writes = #written
        VRCompanion:setWristWatchWrist("off", false)
        local bytes = bytesAllocatedOver(UPDATES, function()
            environment.currentMinute = (environment.currentMinute + 1) % 60
            VRCompanion:updateWristWatch(16.6)
        end)
        assert(#written == writes, "nothing is written while the watch is off")
        assert(bytes <= SLACK_BYTES, string.format("the switched-off Wrist Watch allocated %d bytes over %d updates", bytes, UPDATES))
        local linked = 0
        for node, parent in pairs(scene.parents) do
            if parent == scene.holder then linked = linked + 1 end
        end
        assert(linked == 0, "nothing hangs below the hand")
    end)
end)

test("TheWristWatchAllocatesNothingOnFootOrInAVehicleWhileTheMoneyStandsStillAndOnAChangeItWritesTheNewAmount", function()
    local nextNode, parents, names = 100, {}, {}
    local function newNode(name, parent)
        nextNode = nextNode + 1
        parents[nextNode], names[nextNode] = parent or 0, name
        return nextNode
    end
    local function makeWatchTree()
        local fileRoot = newNode("wristWatchFile", 0)
        local root = newNode("wristWatch", fileRoot)
        for index = 1, 3 do newNode("textLine" .. index, root) end
        return fileRoot
    end
    local function childrenOf(node)
        local list = {}
        for child, parent in pairs(parents) do
            if parent == node then table.insert(list, child) end
        end
        table.sort(list)
        return list
    end
    local function copyTree(node, parent)
        local copy = newNode(names[node], parent)
        for _, child in ipairs(childrenOf(node)) do copyTree(child, copy) end
        return copy
    end
    local holder = newNode("virtualHand_left", 0)
    local written = {}
    local balance = 1234567
    local mission = { environment = { currentHour = 14, currentMinute = 35 } }
    function mission:getFarmId() return 1 end
    local farm = {}
    function farm:getBalance() return balance end
    local farmManager = {}
    function farmManager:getFarmById(id) return farm end
    local i18n = {}
    function i18n:formatMoney(value, decimals, addCurrency)
        return tostring(math.floor(value + 0.5))
    end
    local lineClass = {}
    lineClass.__index = lineClass
    function lineClass:setSizeAndScale() end
    function lineClass:setTextAlignment() end
    function lineClass:setTextVerticalAlignment() end
    function lineClass:setColor() end
    function lineClass:setText(text) table.insert(written, text) end
    withGlobals({
        loadI3DFile = function() return makeWatchTree(), 0 end,
        clone = function(node) return copyTree(node, 0) end,
        createTransformGroup = function(name) return newNode(name, 0) end,
        link = function(parent, child) parents[child] = parent end,
        delete = function(node) parents[node] = nil end,
        fileExists = function() return true end,
        entityExists = function(node) return node ~= nil and parents[node] ~= nil end,
        getParent = function(node) return parents[node] or 0 end,
        getName = function(node) return names[node] or "" end,
        getNumOfChildren = function(node) return #childrenOf(node) end,
        getChildAt = function(node, index) return childrenOf(node)[index + 1] or 0 end,
        setTranslation = function() end,
        setQuaternion = function() end,
        RenderText = { ALIGN_CENTER = 1, VERTICAL_ALIGN_MIDDLE = 2 },
        CharacterLine = { new = function() return setmetatable({}, lineClass) end },
        g_materialManager = { getFontMaterial = function() return {} end },
        g_currentMission = mission,
        g_farmManager = farmManager,
        g_i18n = i18n,
        FarmManager = { SPECTATOR_FARM_ID = 0 },
    }, function()
        local originalHolder = VRCompanion.getVirtualHandHolder
        VRCompanion.getVirtualHandHolder = function() return holder end
        VRCompanion:runSubsystemMapLoad()
        local ok, err = pcall(function()
            VRCompanion:updateWristWatch(16.6)
            assert(written[#written] == "1234567", "the face shows the money: " .. tostring(written[#written]))
            local writes = #written
            local bytes = bytesAllocatedOver(UPDATES, function() VRCompanion:updateWristWatch(16.6) end)
            assert(#written == writes, "nothing is written while the money stands")
            assert(bytes <= SLACK_BYTES, string.format("the Wrist Watch allocated %d bytes over %d updates with the money standing still", bytes, UPDATES))
            balance = 1234568
            VRCompanion:updateWristWatch(16.6)
            assert(written[#written] == "1234568", "and the new amount is written: " .. tostring(written[#written]))

            mission.controlledVehicle = {}
            VRCompanion:updateWristWatch(16.6)
            assert(written[#written] == "", "a vehicle takes the money line off: " .. tostring(written[#written]))
            writes = #written
            bytes = bytesAllocatedOver(UPDATES, function() VRCompanion:updateWristWatch(16.6) end)
            assert(#written == writes, "nothing is written in a vehicle while nothing changed")
            assert(bytes <= SLACK_BYTES, string.format("the Wrist Watch allocated %d bytes over %d updates in a vehicle", bytes, UPDATES))
        end)
        VRCompanion.getVirtualHandHolder = originalHolder
        VRCompanion:runSubsystemMapUnload()
        assert(ok, tostring(err))
    end)
end)

test("TheWristWatchInAVehicleAllocatesNothingWhileTheFuelAndTheFillLevelStandStillAndWritesTheNewFillLevelWhenItChanges", function()
    local nextNode, parents, names = 100, {}, {}
    local function newNode(name, parent)
        nextNode = nextNode + 1
        parents[nextNode], names[nextNode] = parent or 0, name
        return nextNode
    end
    local function makeWatchTree()
        local fileRoot = newNode("wristWatchFile", 0)
        local root = newNode("wristWatch", fileRoot)
        for index = 1, 3 do newNode("textLine" .. index, root) end
        return fileRoot
    end
    local function childrenOf(node)
        local list = {}
        for child, parent in pairs(parents) do
            if parent == node then table.insert(list, child) end
        end
        table.sort(list)
        return list
    end
    local function copyTree(node, parent)
        local copy = newNode(names[node], parent)
        for _, child in ipairs(childrenOf(node)) do copyTree(child, copy) end
        return copy
    end
    local holder = newNode("virtualHand_left", 0)
    local written = {}
    local lineClass = {}
    lineClass.__index = lineClass
    function lineClass:setSizeAndScale() end
    function lineClass:setTextAlignment() end
    function lineClass:setTextVerticalAlignment() end
    function lineClass:setColor() end
    function lineClass:setText(text) table.insert(written, self.name .. text) end
    local lineCount = 0
    local fillType = { UNKNOWN = 0, DIESEL = 1, DEF = 2, WHEAT = 3, FERTILIZER = 4 }
    local fuel = { level = 78, capacity = 100 }
    local grain = { level = 640, capacity = 1000 }
    local fertilizer = { level = 300, capacity = 0 }
    local trailer = {
        getFillLevelInformation = function(self, display)
            display:addFillLevel(fillType.WHEAT, grain.level, grain.capacity, 1, false, nil, nil, nil)
            display:addFillLevel(fillType.FERTILIZER, fertilizer.level, fertilizer.capacity, 1, false, nil, nil, nil)
        end,
    }
    local vehicle = {
        getConsumerFillUnitIndex = function(self, type) return (type == fillType.DIESEL and 1) or (type == fillType.DEF and 2) or nil end,
        getFillUnitFillLevel = function(self, unit) return fuel.level end,
        getFillUnitCapacity = function(self, unit) return fuel.capacity end,
        getFillLevelInformation = function(self, display)
            display:addFillLevel(fillType.DIESEL, fuel.level, fuel.capacity, 1, false, nil, nil, nil)
            display:addFillLevel(fillType.DEF, 5, 20, 1, false, nil, nil, nil)
            trailer:getFillLevelInformation(display)
        end,
    }
    local titles = { [1] = "Diesel", [2] = "DEF", [3] = "Wheat" }
    withGlobals({
        loadI3DFile = function() return makeWatchTree(), 0 end,
        clone = function(node) return copyTree(node, 0) end,
        createTransformGroup = function(name) return newNode(name, 0) end,
        link = function(parent, child) parents[child] = parent end,
        delete = function(node) parents[node] = nil end,
        fileExists = function() return true end,
        entityExists = function(node) return node ~= nil and parents[node] ~= nil end,
        getParent = function(node) return parents[node] or 0 end,
        getName = function(node) return names[node] or "" end,
        getNumOfChildren = function(node) return #childrenOf(node) end,
        getChildAt = function(node, index) return childrenOf(node)[index + 1] or 0 end,
        setTranslation = function() end,
        setQuaternion = function() end,
        RenderText = { ALIGN_CENTER = 1, VERTICAL_ALIGN_MIDDLE = 2 },
        CharacterLine = { new = function()
            lineCount = lineCount + 1
            return setmetatable({ name = "line" .. lineCount .. ":" }, lineClass)
        end },
        g_materialManager = { getFontMaterial = function() return {} end },
        g_currentMission = { environment = { currentHour = 14, currentMinute = 35 }, controlledVehicle = vehicle },
        FillType = fillType,
        g_fillTypeManager = { getFillTypeTitleByIndex = function(self, index) return titles[index] end },
    }, function()
        local originalHolder = VRCompanion.getVirtualHandHolder
        VRCompanion.getVirtualHandHolder = function() return holder end
        VRCompanion:runSubsystemMapLoad()
        local ok, err = pcall(function()
            VRCompanion:updateWristWatch(16.6)
            local text = table.concat(written, "|")
            assert(text:find("line2:78%%", 1, false) ~= nil, "the fuel is on the second line: " .. text)
            assert(text:find("line3:Wheat 64%%", 1, false) ~= nil, "the fill level is on the third line: " .. text)
            local writes = #written
            local bytes = bytesAllocatedOver(UPDATES, function() VRCompanion:updateWristWatch(16.6) end)
            assert(#written == writes, "nothing is written while the levels stand")
            assert(bytes <= SLACK_BYTES, string.format("the Wrist Watch in a vehicle allocated %d bytes over %d updates with the levels standing still", bytes, UPDATES))
            grain.level = 650
            VRCompanion:updateWristWatch(16.6)
            assert(written[#written] == "line3:Wheat 65%", "and the new fill level is written: " .. tostring(written[#written]))

            fertilizer.capacity = 1000
            VRCompanion:updateWristWatch(16.6)
            assert(written[#written] == "line2:78% 30%", "a second fill level goes beside the fuel: " .. tostring(written[#written]))
            writes = #written
            bytes = bytesAllocatedOver(UPDATES, function() VRCompanion:updateWristWatch(16.6) end)
            assert(#written == writes, "nothing is written while two levels stand")
            assert(bytes <= SLACK_BYTES, string.format("the Wrist Watch with two fill levels allocated %d bytes over %d updates with the levels standing still", bytes, UPDATES))
            fertilizer.level = 310
            VRCompanion:updateWristWatch(16.6)
            assert(written[#written] == "line2:78% 31%", "and a new second level is written: " .. tostring(written[#written]))
        end)
        VRCompanion.getVirtualHandHolder = originalHolder
        VRCompanion:runSubsystemMapUnload()
        assert(ok, tostring(err))
    end)
end)

print(string.format("Summary: %d passed, %d failed", passed, failed))
assert(failed == 0, string.format("%d tests failed in test_per_update_allocations.luau", failed))

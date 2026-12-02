VRCompanion = VRCompanion or {}

VRCompanion.DEFAULT_CAB_CONTROLS_ENABLED = false
VRCompanion.cabControlsEnabled = VRCompanion.DEFAULT_CAB_CONTROLS_ENABLED

VRCompanion.CAB_CONTROLS_GRAB_RADIUS = 0.18
VRCompanion.CAB_CONTROLS_MIN_SWING_RADIUS = 0.02
VRCompanion.CAB_CONTROLS_DEFAULT_FULL_DEFLECTION = math.rad(20)
VRCompanion.CAB_CONTROLS_INPUT_FAILURES_BEFORE_GIVING_UP = 3
VRCompanion.CAB_CONTROLS_PULL_AWAY_DISTANCE = 0.30

VRCompanion.CAB_CONTROLS_GRAB_PULSE_MS = 30
VRCompanion.CAB_CONTROLS_GRAB_PULSE_STRENGTH = 0.4
VRCompanion.CAB_CONTROLS_END_STOP_PULSE_MS = 70
VRCompanion.CAB_CONTROLS_END_STOP_PULSE_STRENGTH = 0.8
VRCompanion.CAB_CONTROLS_END_STOP_EPSILON = 0.0005

local HANDS = { 0, 1 }
local HAND_NAMES = { [0] = "left", [1] = "right" }

local MOVING_TOOL_VALUE_TYPE = "cylindered.movingTool"
local PITCH_AXIS = 1
local INPUT_FUNCTION = "actionEventInput"
local INPUT_PARAMETERS = 6
local INPUT_DESCRIBE = "(vehicle, actionName, value, toolIndex, isAnalog, isMouse)"

local engine = VRCompanion.getEngineGlobal
local Grab = VRCompanion.Grab

local state

local function isHeldFor(owner, toolIndex)
    if state.sending or VRCompanion.cabControlsEnabled == false or VRCompanion.motionControllersEnabled == false then
        return false
    end
    for hand = 0, 1 do
        local entry = state.hands[hand]
        if entry.holding and entry.owner == owner and entry.toolIndex == toolIndex then return true end
    end
    return false
end

local function makeWrapper(original)
    return function(owner, actionName, value, toolIndex, ...)
        if isHeldFor(owner, toolIndex) then return end
        return original(owner, actionName, value, toolIndex, ...)
    end
end

local wraps = VRCompanion.GameWraps.newSet({
    owner = "cabControls",
    giveUp = "Cab Controls disabled: %s. Loader and crane controls from the keyboard, a gamepad or a joystick are unchanged.",
    nameAsSubject = true,
    functions = {
        [INPUT_FUNCTION] = {
            class = "Cylindered", parameters = INPUT_PARAMETERS, describe = INPUT_DESCRIBE, make = makeWrapper,
            missingClass = "Cylindered is missing",
        },
    },
})

local function newHold()
    return { holding = false, node = nil, owner = nil, toolIndex = nil, axis = nil, reference = nil, move = 0, value = nil,
        vehicle = nil, dashboard = nil, pin = nil }
end

local function newState()
    return {
        grips = Grab.newGrips(),
        hands = { [0] = newHold(), [1] = newHold() },
        joysticks = {},
        joystickCount = 0,
        byNode = {},
        seen = {},
        reason = "not updated yet",
        reported = nil,
        lastEnd = {},
        scratch = nil,
        sending = false,
        eventsPredateWrap = false,
        inputFailures = 0,
        problemText = nil,
        problemFor = nil,
    }
end

state = newState()

local function askVehicle(vehicle, method, ...)
    if type(vehicle[method]) ~= "function" then return nil end
    local ok, answer = pcall(vehicle[method], vehicle, ...)
    if ok then return answer end
    return nil
end

local function isEasyArmControlOn(owner)
    local settings, gameSettings = engine("g_gameSettings"), engine("GameSettings")
    if type(settings) == "table" and type(settings.getValue) == "function" and type(gameSettings) == "table"
        and type(gameSettings.SETTING) == "table" and gameSettings.SETTING.EASY_ARM_CONTROL ~= nil then
        local ok, value = pcall(settings.getValue, settings, gameSettings.SETTING.EASY_ARM_CONTROL)
        if ok and value ~= nil then return value == true end
    end
    local easyArm = owner.spec_cylindered.easyArmControl
    return easyArm ~= nil and easyArm.state == true
end

local function armSensitivity()
    local settings, gameSettings = engine("g_gameSettings"), engine("GameSettings")
    if type(settings) ~= "table" or type(settings.getValue) ~= "function" or type(gameSettings) ~= "table"
        or type(gameSettings.SETTING) ~= "table" or gameSettings.SETTING.VEHICLE_ARM_SENSITIVITY == nil then
        return 1
    end
    local ok, value = pcall(settings.getValue, settings, gameSettings.SETTING.VEHICLE_ARM_SENSITIVITY)
    if ok and type(value) == "number" and value > 0 then return value end
    return 1
end

local function isMovingToolDashboard(dashboard)
    local valueType = dashboard.valueType
    return type(valueType) == "table" and valueType.fullName == MOVING_TOOL_VALUE_TYPE
end

local function implementAt(vehicle, index)
    local implement = askVehicle(vehicle, "getImplementFromAttacherJointIndex", index)
    if type(implement) == "table" then return implement.object end
    return nil
end

local function ownerOfDashboard(vehicle, dashboard)
    local indices, nodes = dashboard.attacherJointIndices, dashboard.attacherJointNodes
    if indices == nil and nodes == nil then return vehicle end
    if indices ~= nil then
        for _, index in ipairs(indices) do
            local owner = implementAt(vehicle, index)
            if owner ~= nil then return owner end
        end
    end
    if nodes ~= nil then
        for _, node in ipairs(nodes) do
            local index = askVehicle(vehicle, "getAttacherJointIndexByNode", node)
            if index ~= nil then
                local owner = implementAt(vehicle, index)
                if owner ~= nil then return owner end
            end
        end
    end
    return nil
end

local function toolFor(owner, axis)
    local spec = owner.spec_cylindered
    if type(spec) ~= "table" or type(spec.movingTools) ~= "table" then return nil, nil end
    local easyArm = isEasyArmControlOn(owner)
    for index, tool in ipairs(spec.movingTools) do
        if tool.axis == axis then
            local selected = tool.controlGroupIndex == 0 or tool.controlGroupIndex == spec.currentControlGroupIndex
            local controllable
            if easyArm then controllable = tool.easyArmControlActive == true else controllable = tool.isEasyControlTarget ~= true end
            if selected and controllable then return index, tool end
        end
    end
    return nil, nil
end

local function toolProblem(owner, tool)
    if askVehicle(owner, "getIsMovingToolActive", tool) == false then return "the moving tool is not active" end
    if tool.requiresPower ~= false and askVehicle(owner, "getIsPowered") == false then return "the vehicle is not powered" end
    return nil
end

local function resolveTool(joystick, vehicle)
    local dashboard = joystick.dashboard
    joystick.owner, joystick.toolIndex, joystick.tool, joystick.why = nil, nil, nil, nil
    local owner = ownerOfDashboard(vehicle, dashboard)
    if owner == nil then
        joystick.why = "no implement is attached to its attacher joint"
        return
    end
    local index, tool = toolFor(owner, dashboard.axis)
    if tool == nil then
        joystick.owner = owner
        joystick.why = "no moving tool for its axis is in the selected control group and allowed by Easy Arm Control"
        return
    end
    joystick.owner, joystick.toolIndex, joystick.tool = owner, index, tool
    joystick.why = toolProblem(owner, tool)
end

local function scoreOf(joystick)
    return (joystick.why == nil and 2 or 0) + (joystick.rotAxis == PITCH_AXIS and 1 or 0)
end

local function fillJoystick(joystick, node, dashboard, vehicle)
    joystick.node = node
    joystick.dashboard = dashboard
    joystick.axis = dashboard.axis
    joystick.rotAxis = dashboard.rotAxis or PITCH_AXIS
    local low, high = dashboard.minRot, dashboard.maxRot
    joystick.rangeAssumed = false
    if type(low) ~= "number" or type(high) ~= "number" or low == high then
        low, high = -VRCompanion.CAB_CONTROLS_DEFAULT_FULL_DEFLECTION, VRCompanion.CAB_CONTROLS_DEFAULT_FULL_DEFLECTION
        joystick.rangeAssumed = true
    end
    joystick.minRot, joystick.maxRot = low, high
    resolveTool(joystick, vehicle)
end

local function dashboardScore(vehicle, dashboard)
    local score = (dashboard.rotAxis or PITCH_AXIS) == PITCH_AXIS and 1 or 0
    local owner = ownerOfDashboard(vehicle, dashboard)
    if owner == nil then return score end
    local _, tool = toolFor(owner, dashboard.axis)
    if tool ~= nil and toolProblem(owner, tool) == nil then score = score + 2 end
    return score
end

local function considerDashboard(vehicle, dashboard)
    local node = dashboard.node
    if not VRCompanion.nodeExists(node) then return end
    local existing = state.byNode[node]
    if existing == nil then
        local count = state.joystickCount + 1
        local joystick = state.joysticks[count]
        if joystick == nil then
            joystick = {}
            state.joysticks[count] = joystick
        end
        state.joystickCount = count
        state.byNode[node] = joystick
        fillJoystick(joystick, node, dashboard, vehicle)
        return
    end
    if dashboardScore(vehicle, dashboard) > scoreOf(existing) then fillJoystick(existing, node, dashboard, vehicle) end
end

local function collectDashboards(vehicle, list, depth)
    if type(list) ~= "table" then return end
    for _, dashboard in pairs(list) do
        if type(dashboard) == "table" and not state.seen[dashboard] then
            if dashboard.valueType ~= nil then
                state.seen[dashboard] = true
                if isMovingToolDashboard(dashboard) then considerDashboard(vehicle, dashboard) end
            elseif depth > 1 then
                collectDashboards(vehicle, dashboard, depth - 1)
            end
        end
    end
end

local function clearTable(table_)
    for key in pairs(table_) do table_[key] = nil end
end

local function discoverJoysticks(vehicle)
    state.joystickCount = 0
    clearTable(state.byNode)
    clearTable(state.seen)
    local spec = vehicle.spec_dashboard
    if type(spec) ~= "table" then return end
    collectDashboards(vehicle, spec.criticalDashboards, 1)
    collectDashboards(vehicle, spec.tickDashboards, 1)
    collectDashboards(vehicle, spec.groupDashboards, 2)
    local byType = spec.dashboardsByValueType
    if type(byType) == "table" then collectDashboards(vehicle, byType[MOVING_TOOL_VALUE_TYPE], 1) end
end

local function installWrap()
    local wasWrapped = wraps:isWrapped(INPUT_FUNCTION)
    wraps:wrapAll()
    if not wasWrapped and wraps:isWrapped(INPUT_FUNCTION) and type(VRCompanion.getControlledVehicle) == "function"
        and VRCompanion:getControlledVehicle() ~= nil then
        state.eventsPredateWrap = true
    end
end

local function movingToolInputProblem(vehicle)
    if wraps:problem() ~= nil then return wraps:problem() end
    installWrap()
    local problem = wraps:check()
    if problem == nil and state.eventsPredateWrap then
        state.eventsPredateWrap = false
        askVehicle(vehicle, "requestActionEventUpdate")
    end
    return problem
end

local function availability(self)
    if self.cabControlsEnabled == false then return nil, "Cab Controls are off" end
    if self.motionControllersEnabled == false then return nil, "Motion Controllers are off" end
    if self:doesMenuTakeInput() then return nil, "a menu is open" end
    if self.is2DViewActive == true then return nil, "2D Floating Window Mode is on" end
    local vehicle = self:getControlledVehicle()
    if vehicle == nil then return nil, "not driving a vehicle" end
    local camera = self:getVehicleActiveCamera(vehicle)
    if camera == nil or camera.isInside ~= true or camera.isPassengerCamera == true then
        return vehicle, "not in the in-cab camera"
    end
    if askVehicle(vehicle, "getIsEntered") == false then return vehicle, "the vehicle is not entered" end
    if askVehicle(vehicle, "getIsAIActive") == true then return vehicle, "a hired helper is driving" end
    if askVehicle(vehicle, "getIsPlayerVehicleControlAllowed") == false then
        return vehicle, "controlling the vehicle is not allowed right now"
    end
    return vehicle, nil
end

local function inputProblemReason(vehicle)
    local problem = movingToolInputProblem(vehicle)
    if problem == nil then return nil end
    if state.problemFor ~= problem then
        state.problemFor = problem
        state.problemText = "moving tool input is not supported (" .. problem .. ")"
    end
    return state.problemText
end

local function locateHand(self, hand)
    state.scratch = state.scratch or {}
    return Grab.locateHand(self, hand, state.scratch)
end

local function distanceTo(joystick)
    local getWorldTranslation = engine("getWorldTranslation")
    if type(getWorldTranslation) ~= "function" then return nil end
    local ok, x, y, z = pcall(getWorldTranslation, joystick.node)
    if not ok or type(x) ~= "number" then return nil end
    local world = state.scratch
    local dx, dy, dz = world.x - x, world.y - y, world.z - z
    return math.sqrt(dx * dx + dy * dy + dz * dz)
end

local function swingOf(joystick)
    local getParent, worldToLocal, getTranslation = engine("getParent"), engine("worldToLocal"), engine("getTranslation")
    if type(getParent) ~= "function" or type(worldToLocal) ~= "function" or type(getTranslation) ~= "function" then return nil end
    local okParent, parent = pcall(getParent, joystick.node)
    if not okParent or parent == nil or parent == 0 then return nil end
    local world = state.scratch
    local okLocal, x, y, z = pcall(worldToLocal, parent, world.x, world.y, world.z)
    local okPivot, cx, cy, cz = pcall(getTranslation, joystick.node)
    if not okLocal or not okPivot or type(x) ~= "number" or type(cx) ~= "number" then return nil end
    local dx, dy, dz = x - cx, y - cy, z - cz
    local axis = joystick.rotAxis
    if axis == 1 then return math.atan2(dz, dy), math.sqrt(dy * dy + dz * dz) end
    if axis == 2 then return math.atan2(-dz, dx), math.sqrt(dx * dx + dz * dz) end
    return math.atan2(dy, dx), math.sqrt(dx * dx + dy * dy)
end

local function wrapAngle(angle)
    return (angle + math.pi) % (2 * math.pi) - math.pi
end

local function deflectionFor(joystick, delta)
    local move = 2 * delta / (joystick.maxRot - joystick.minRot)
    return math.max(-1, math.min(1, move))
end

local function inputValueFor(joystick, move)
    local sign = joystick.tool.invertAxis == true and -1 or 1
    return move / (armSensitivity() * sign)
end

local function isHeldByOtherHand(hand, joystick)
    for _, other in ipairs(HANDS) do
        if other ~= hand and state.hands[other].holding and state.hands[other].node == joystick.node then return true end
    end
    return false
end

local function nearestJoystick()
    local best, bestDistance = nil, nil
    for index = 1, state.joystickCount do
        local joystick = state.joysticks[index]
        local distance = distanceTo(joystick)
        if distance ~= nil and (bestDistance == nil or distance < bestDistance) then
            best, bestDistance = joystick, distance
        end
    end
    return best, bestDistance
end

local function nearestGrabbable(self, hand)
    local best, bestDistance = nil, nil
    for index = 1, state.joystickCount do
        local joystick = state.joysticks[index]
        if joystick.why == nil and not isHeldByOtherHand(hand, joystick) then
            local distance = distanceTo(joystick)
            if distance ~= nil and distance <= self.CAB_CONTROLS_GRAB_RADIUS and (bestDistance == nil or distance < bestDistance) then
                best, bestDistance = joystick, distance
            end
        end
    end
    return best, bestDistance
end

local function anyHolding()
    return state.hands[0].holding or state.hands[1].holding
end

local function sendInput(owner, axis, toolIndex, value)
    local class = engine("Cylindered")
    state.sending = true
    local ok, failure = pcall(class[INPUT_FUNCTION], owner, axis, value, toolIndex, true, false)
    state.sending = false
    return ok, failure
end

local function isAtLimit(value, low, high, epsilon)
    if type(value) ~= "number" then return false end
    if type(low) == "number" and type(high) == "number" and low < high then
        return value <= low + epsilon or value >= high - epsilon
    end
    return false
end

local function isAtEndStop(self, entry)
    local spec = entry.owner ~= nil and entry.owner.spec_cylindered or nil
    local tool = type(spec) == "table" and type(spec.movingTools) == "table" and spec.movingTools[entry.toolIndex] or nil
    if type(tool) ~= "table" then return false end
    local epsilon = self.CAB_CONTROLS_END_STOP_EPSILON
    local rotation = type(tool.curRot) == "table" and tool.curRot[tool.rotationAxis or 1] or nil
    local translation = type(tool.curTrans) == "table" and tool.curTrans[tool.translationAxis or 3] or nil
    return isAtLimit(rotation, tool.rotMin, tool.rotMax, epsilon) or isAtLimit(translation, tool.transMin, tool.transMax, epsilon)
end

local function pulseOnEndStop(self, hand, entry)
    local atStop = isAtEndStop(self, entry)
    if atStop and not entry.atEndStop then
        self:pulseHand(hand, self.CAB_CONTROLS_END_STOP_PULSE_MS, self.CAB_CONTROLS_END_STOP_PULSE_STRENGTH)
    end
    entry.atEndStop = atStop
end

local function clearHold(entry)
    entry.holding = false
    entry.node, entry.owner, entry.toolIndex, entry.axis, entry.reference, entry.pin = nil, nil, nil, nil, nil, nil
    entry.vehicle, entry.dashboard = nil, nil
    entry.move, entry.value = 0, nil
    entry.atEndStop = false
end

local function whyNothingIsSent(vehicle, entry)
    if vehicle == nil or entry.vehicle ~= vehicle then return "the vehicle is no longer controlled" end
    if askVehicle(vehicle, "getIsEntered") == false then return "the vehicle is not entered" end
    if entry.owner == nil or entry.dashboard == nil or ownerOfDashboard(vehicle, entry.dashboard) ~= entry.owner then
        return "the implement is detached"
    end
    if type(engine("Cylindered")) ~= "table" then return "the game's moving tool input is gone" end
    return nil
end

local function endHold(hand, vehicle, reason)
    local entry = state.hands[hand]
    if not entry.holding then return end
    local notSent = whyNothingIsSent(vehicle, entry)
    if notSent == nil then sendInput(entry.owner, entry.axis, entry.toolIndex, 0) end
    local text = reason .. (notSent == nil and "; neutral sent" or ("; nothing sent (" .. notSent .. ")"))
    state.lastEnd[hand] = text
    print(string.format("[FS25_VR] Cab Controls: %s hand let go of the Cab Joystick: %s", HAND_NAMES[hand], text))
    clearHold(entry)
end

local function endAllHolds(vehicle, reason)
    for _, hand in ipairs(HANDS) do endHold(hand, vehicle, reason) end
end

local function endHoldsUnavailable(vehicle, reason)
    for _, hand in ipairs(HANDS) do
        local entry = state.hands[hand]
        if entry.holding then
            local text
            if vehicle == nil then
                text = "the player left the vehicle"
            elseif entry.vehicle ~= vehicle then
                text = "the controlled vehicle changed"
            else
                text = "Cab Controls became unavailable (" .. reason .. ")"
            end
            endHold(hand, vehicle, text)
        end
    end
end

local function dropAllHoldsWithoutSending()
    for _, hand in ipairs(HANDS) do clearHold(state.hands[hand]) end
end

local function reportAvailability(reason)
    local text = reason ~= nil and ("unavailable (" .. reason .. ")") or "available"
    if text ~= state.reported then
        state.reported = text
        print("[FS25_VR] Cab Controls: " .. text)
    end
    state.reason = reason
end

local function reportSqueeze(self, hand, inUse, located, why, joystick, taken, distance, nearest, nearestDistance)
    local outcome
    if not inUse then
        outcome = "not taken: the hand has not moved in the last few seconds, so it is not in use"
    elseif not located then
        outcome = "not taken: the hand is not located (" .. tostring(why) .. ")"
    elseif why == "wheel" then
        outcome = "not taken: the hand holds the Steering Wheel"
    elseif joystick ~= nil and taken then
        outcome = string.format("taken (%.2f m from the joystick)", distance)
    elseif joystick ~= nil then
        outcome = "not taken: its grip is held for a game binding"
    elseif nearest ~= nil then
        outcome = string.format("not taken: %.2f m from the nearest Cab Joystick, reach is %.2f m", nearestDistance, self.CAB_CONTROLS_GRAB_RADIUS)
    else
        outcome = "not taken: there is no Cab Joystick"
    end
    print(string.format("[FS25_VR] Cab Controls: %s grip squeezed, Cab Joystick %s", HAND_NAMES[hand], outcome))
end

local function beginHold(self, hand, joystick, vehicle)
    local entry = state.hands[hand]
    entry.holding = true
    entry.node, entry.owner, entry.toolIndex, entry.axis = joystick.node, joystick.owner, joystick.toolIndex, joystick.axis
    entry.vehicle, entry.dashboard = vehicle, joystick.dashboard
    entry.move, entry.value = 0, nil
    entry.reference = nil
    entry.pin = Grab.pin(joystick.node, state.scratch)
    entry.atEndStop = isAtEndStop(self, entry)
    self:pulseHand(hand, self.CAB_CONTROLS_GRAB_PULSE_MS, self.CAB_CONTROLS_GRAB_PULSE_STRENGTH)
    local angle, radial = swingOf(joystick)
    if angle ~= nil and radial >= VRCompanion.CAB_CONTROLS_MIN_SWING_RADIUS then entry.reference = angle end
end

local function tryGrab(self, hand, vehicle)
    local inUse = self:isHandInUse(hand)
    local located, why = locateHand(self, hand)
    local joystick, distance, nearest, nearestDistance
    if located then
        joystick, distance = nearestGrabbable(self, hand)
        nearest, nearestDistance = nearestJoystick(hand)
    end
    if joystick ~= nil and self:isHandHoldingSteeringWheel(hand) == true then
        joystick, why = nil, "wheel"
    end
    local mayGrab = inUse and joystick ~= nil and Grab.reserveGrip(self, hand)
    reportSqueeze(self, hand, inUse, located, why, joystick, mayGrab, distance, nearest, nearestDistance)
    if mayGrab then beginHold(self, hand, joystick, vehicle) end
end

local function reserveOnHover(self, hand)
    if not Grab.isHoverCandidate(self, hand, state.grips) then return end
    if not locateHand(self, hand) then return end
    local joystick = nearestGrabbable(self, hand)
    if joystick ~= nil then Grab.reserveGrip(self, hand) end
end

local function joystickProblem(entry, joystick)
    if joystick == nil then return "its dashboard is gone" end
    if joystick.owner ~= entry.owner then
        if joystick.owner == nil then return "the implement that owns the moving tool was detached" end
        return "a different implement is attached at its joint"
    end
    if joystick.tool == nil or joystick.toolIndex ~= entry.toolIndex then
        return "the control group was switched or Easy Arm Control was toggled, so the player can no longer move its tool"
    end
    if joystick.why ~= nil then return "the moving tool can no longer be moved (" .. joystick.why .. ")" end
    return nil
end

local function holdEndReason(self, hand, entry, joystick, vehicle)
    if entry.vehicle ~= vehicle then return "the controlled vehicle changed" end
    if not state.grips[hand].tracked then return "the hand lost tracking" end
    if not state.grips[hand].gripDown then return "the grip was let go" end
    local problem = joystickProblem(entry, joystick)
    if problem ~= nil then return problem end
    if not Grab.reserveGrip(self, hand) then return "the Virtual Gamepad took the grip" end
    local located, why = locateHand(self, hand)
    if not located then return "the hand is not located (" .. tostring(why) .. ")" end
    if Grab.isPulledAway(entry.pin, state.scratch, self.CAB_CONTROLS_PULL_AWAY_DISTANCE) then
        return string.format("the hand was pulled more than %.2f m away from where it took hold", self.CAB_CONTROLS_PULL_AWAY_DISTANCE)
    end
    return nil
end

local function sendHold(self, hand, joystick)
    local entry = state.hands[hand]
    local value = inputValueFor(joystick, entry.move)
    entry.value = value
    local ok, failure = sendInput(entry.owner, entry.axis, entry.toolIndex, value)
    if ok then
        state.inputFailures = 0
        return false
    end
    state.inputFailures = state.inputFailures + 1
    if state.inputFailures < self.CAB_CONTROLS_INPUT_FAILURES_BEFORE_GIVING_UP then return false end
    wraps:giveUp("Cylindered.actionEventInput raised: " .. tostring(failure))
    return true
end

local function updateHold(self, hand, vehicle)
    local entry = state.hands[hand]
    local joystick = state.byNode[entry.node]
    local ending = holdEndReason(self, hand, entry, joystick, vehicle)
    if ending ~= nil then
        endHold(hand, vehicle, ending)
        return false
    end
    local angle, radial = swingOf(joystick)
    if angle ~= nil and radial >= self.CAB_CONTROLS_MIN_SWING_RADIUS then
        if entry.reference == nil then entry.reference = angle end
        entry.move = deflectionFor(joystick, wrapAngle(angle - entry.reference))
    end
    local gaveUp = sendHold(self, hand, joystick)
    if not gaveUp then pulseOnEndStop(self, hand, entry) end
    return gaveUp
end

function VRCompanion:updateCabControls(dt)
    local grips = state.grips
    Grab.updateGrips(self, grips)
    local vehicle, reason = availability(self)
    if reason == nil then
        discoverJoysticks(vehicle)
        if state.joystickCount == 0 then
            reason = "the vehicle has no Cab Joysticks"
        else
            reason = inputProblemReason(vehicle)
        end
    else
        state.joystickCount = 0
        clearTable(state.byNode)
    end
    reportAvailability(reason)
    if reason ~= nil then
        endHoldsUnavailable(self:getControlledVehicle(), reason)
        return
    end
    for _, hand in ipairs(HANDS) do
        local entry = state.hands[hand]
        if entry.holding then
            if updateHold(self, hand, vehicle) then
                dropAllHoldsWithoutSending()
                return
            end
        elseif grips[hand].pressed then
            tryGrab(self, hand, vehicle)
        else
            reserveOnHover(self, hand)
        end
    end
end

function VRCompanion:isHandHoldingCabJoystick(hand)
    local entry = state.hands[hand]
    return entry ~= nil and entry.holding
end

function VRCompanion:getCabJoystickHandPose(hand)
    local entry = state.hands[hand]
    if entry == nil or not entry.holding then return nil end
    return Grab.pinInTheWorld(entry.pin)
end

function VRCompanion:isCabJoystickHeld()
    return anyHolding()
end

function VRCompanion:isCabControlsAvailable()
    return state.reason == nil, state.reason
end

local SETTING_KEY_ENABLED = "vrSettings.cabControls"

function VRCompanion:setCabControlsEnabled(enabled, save)
    self.cabControlsEnabled = (enabled == true)
    if save then
        self:saveConfiguration()
    end
end

function VRCompanion:saveCabControlsSetting(xmlFile, xml)
    if type(xml.setBool) == "function" then
        xml.setBool(xmlFile, SETTING_KEY_ENABLED, self.cabControlsEnabled == true)
    end
end

function VRCompanion:loadCabControlsSetting(xmlFile, xml)
    local loaded = nil
    if type(xml.getBool) == "function" then
        loaded = xml.getBool(xmlFile, SETTING_KEY_ENABLED)
    end
    if loaded == nil and type(xml.getString) == "function" then
        local str = xml.getString(xmlFile, SETTING_KEY_ENABLED)
        if str ~= nil then loaded = VRCompanion.parseOnOffArgument(str) end
    end
    if loaded ~= nil then
        self.cabControlsEnabled = loaded
    end
end

function VRCompanion:consoleCommandSetCabControls(arg)
    local enabled = VRCompanion.parseOnOffArgument(arg)
    if arg == nil or arg == "" or string.lower(tostring(arg)) == "status" then
        return string.format("Cab Controls are %s. Usage: vrCabControls <on|off> (saved)", self.cabControlsEnabled == true and "on" or "off")
    end
    if enabled == nil then
        return "Usage: vrCabControls <on|off>"
    end
    self:setCabControlsEnabled(enabled, true)
    local mission = g_currentMission or _G.g_currentMission
    if mission ~= nil and type(mission.showBlinkingWarning) == "function" then
        pcall(function()
            mission:showBlinkingWarning(VRCompanion.formatLocalisedText("vrCabControls_set", "VR Cab Controls: %s (Saved)",
                VRCompanion.onOffText(enabled)), 2500)
        end)
    end
    print(string.format("[FS25_VR] Cab Controls set to: %s", enabled and "on" or "off"))
    return string.format("Cab Controls set to: %s (Saved)", enabled and "on" or "off")
end

local function nodeName(node)
    local getName = engine("getName")
    if type(getName) == "function" then
        local ok, name = pcall(getName, node)
        if ok and type(name) == "string" then return name end
    end
    return tostring(node)
end

local function ownerName(vehicle, owner)
    if owner == nil then return "none" end
    if owner == vehicle then return "the vehicle" end
    local name = askVehicle(owner, "getName")
    return type(name) == "string" and name or "an attached implement"
end

local AXIS_NAMES = { [1] = "X", [2] = "Y", [3] = "Z" }

local function describeJoystick(vehicle, index, joystick)
    local text = string.format("Cab Joystick %d: %s (node %s), axis %s, tilts about %s, range %.2f to %.2f rad%s, owner %s",
        index, nodeName(joystick.node), tostring(joystick.node), tostring(joystick.axis),
        AXIS_NAMES[joystick.rotAxis] or tostring(joystick.rotAxis), joystick.minRot, joystick.maxRot,
        joystick.rangeAssumed and " (assumed)" or "", ownerName(vehicle, joystick.owner))
    if joystick.toolIndex ~= nil then text = text .. string.format(", tool %d", joystick.toolIndex) end
    if joystick.why ~= nil then text = text .. " (not usable: " .. joystick.why .. ")" end
    return text
end

local function describeHand(self, hand)
    local pose = self:getHandState(hand)
    local name = (HAND_NAMES[hand]:gsub("^%l", string.upper))
    local holding = state.hands[hand].holding and "holding" or "not holding"
    local located, why = locateHand(self, hand)
    local where
    if not located then
        where = "not located (" .. tostring(why) .. ")"
    elseif state.joystickCount == 0 then
        where = "no Cab Joystick to measure from"
    else
        local nearest, distance = nearestJoystick(hand)
        if nearest == nil then
            where = "no Cab Joystick to measure from"
        else
            where = string.format("%.2f m from the nearest Cab Joystick (%s)%s", distance, nodeName(nearest.node),
                distance <= self.CAB_CONTROLS_GRAB_RADIUS and ", in reach" or "")
        end
    end
    local sent = state.hands[hand].value
    local sentText = sent ~= nil and string.format(", input sent %.2f", sent) or ""
    local ended = state.lastEnd[hand] ~= nil and (", last hold ended: " .. state.lastEnd[hand]) or ""
    return string.format("%s hand: %s, grip %.2f, %s%s%s", name, where, pose.grip or 0, holding, sentText, ended)
end

local function diagnosticFields(self)
    local vehicle = self:getControlledVehicle()
    local count = 0
    if vehicle ~= nil then
        discoverJoysticks(vehicle)
        count = state.joystickCount
    else
        state.joystickCount = 0
        clearTable(state.byNode)
    end
    local _, reason = availability(self)
    if reason == nil and count == 0 then reason = "the vehicle has no Cab Joysticks" end
    local fields = {
        string.format("Cab Controls: %s", self.cabControlsEnabled == true and "on" or "off"),
        reason == nil and "available: yes" or ("available: no (" .. reason .. ")"),
        string.format("Cab Joysticks: %d found", count),
    }
    for index = 1, count do
        table.insert(fields, describeJoystick(vehicle, index, state.joysticks[index]))
    end
    table.insert(fields, describeHand(self, 0))
    table.insert(fields, describeHand(self, 1))
    local wrapText = "moving tool input wrap: not installed"
    if wraps:problem() ~= nil then
        wrapText = "moving tool input wrap: gave up (" .. wraps:problem() .. ")"
    elseif wraps:isWrapped(INPUT_FUNCTION) then
        wrapText = "moving tool input wrap: installed"
    end
    table.insert(fields, wrapText)
    return fields
end

function VRCompanion:getCabControlsDiagnostics()
    return table.concat(diagnosticFields(self), " | ")
end

function VRCompanion:consoleCommandCabControlsDiagnostics()
    for _, field in ipairs(diagnosticFields(self)) do
        print("[FS25_VR] " .. field)
    end
    return self:getCabControlsDiagnostics()
end

function VRCompanion:loadCabControls()
    installWrap()
end

function VRCompanion:resetCabControls()
    endAllHolds(self:getControlledVehicle(), "the map was unloaded")
    wraps:reset()
    state = newState()
end

wraps:wrapAll()

VRCompanion:registerSubsystem("cabControls", {
    mapLoad = function(self) self:loadCabControls() end,
    mapUnload = function(self) self:resetCabControls() end,
    saveSettings = function(self, xmlFile, xml) self:saveCabControlsSetting(xmlFile, xml) end,
    loadSettings = function(self, xmlFile, xml) self:loadCabControlsSetting(xmlFile, xml) end,
    resetSettings = function(self) self.cabControlsEnabled = self.DEFAULT_CAB_CONTROLS_ENABLED end,
    consoleCommands = {
        { name = "vrCabControls", description = "Turn Cab Controls, grabbing a loader or crane joystick in the cab with a Motion Controller, on or off (saved): vrCabControls [on|off]", method = "consoleCommandSetCabControls" },
        { name = "vrCabControlsDiagnostics", description = "Report the Cab Joysticks found in the vehicle and each hand's distance to the nearest one: vrCabControlsDiagnostics", method = "consoleCommandCabControlsDiagnostics" },
    },
})

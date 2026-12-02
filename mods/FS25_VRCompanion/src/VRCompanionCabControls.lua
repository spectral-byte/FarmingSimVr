VRCompanion = VRCompanion or {}

VRCompanion.DEFAULT_CAB_CONTROLS_ENABLED = false
VRCompanion.cabControlsEnabled = VRCompanion.DEFAULT_CAB_CONTROLS_ENABLED

VRCompanion.CAB_CONTROLS_GRAB_RADIUS = 0.18
VRCompanion.CAB_CONTROLS_MIN_SWING_RADIUS = 0.02
VRCompanion.CAB_CONTROLS_ASSUMED_RANGE = math.rad(20)
VRCompanion.CAB_CONTROLS_INPUT_FAILURES_BEFORE_GIVING_UP = 3
VRCompanion.CAB_CONTROLS_PULL_AWAY_DISTANCE = 0.30

VRCompanion.DEFAULT_CAB_CONTROLS_DEADZONE_DEGREES = 2
VRCompanion.DEFAULT_CAB_CONTROLS_FULL_DEFLECTION_DEGREES = 20
VRCompanion.CAB_CONTROLS_DEADZONE_LIMITS = { 0, 15 }
VRCompanion.CAB_CONTROLS_FULL_DEFLECTION_LIMITS = { 5, 60 }
VRCompanion.CAB_CONTROLS_MIN_TRAVEL_DEGREES = 1
VRCompanion.cabControlsDeadzoneDegrees = VRCompanion.DEFAULT_CAB_CONTROLS_DEADZONE_DEGREES
VRCompanion.cabControlsFullDeflectionDegrees = VRCompanion.DEFAULT_CAB_CONTROLS_FULL_DEFLECTION_DEGREES
VRCompanion.CAB_CONTROLS_GRAB_PULSE_MS = 30
VRCompanion.CAB_CONTROLS_GRAB_PULSE_STRENGTH = 0.4
VRCompanion.CAB_CONTROLS_END_STOP_PULSE_MS = 70
VRCompanion.CAB_CONTROLS_END_STOP_PULSE_STRENGTH = 0.8
VRCompanion.CAB_CONTROLS_END_STOP_EPSILON = 0.0005

local HANDS = { 0, 1 }
local HAND_NAMES = { [0] = "left", [1] = "right" }

local MOVING_TOOL_VALUE_TYPE = "cylindered.movingTool"
local PITCH_AXIS = 1
local TWIST_AXIS = 2
local MAX_NESTING = 16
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
        if entry.holding then
            for index = 1, entry.axisCount do
                local held = entry.axes[index]
                if held.owner == owner and held.toolIndex == toolIndex then return true end
            end
        end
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
    return { holding = false, node = nil, axes = {}, axisCount = 0, vehicle = nil, pin = nil }
end

local function newState()
    return {
        grips = Grab.newGrips(),
        hands = { [0] = newHold(), [1] = newHold() },
        joysticks = {},
        joystickCount = 0,
        slots = {},
        slotCount = 0,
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

local function resolveTool(slot, vehicle)
    local dashboard = slot.dashboard
    slot.owner, slot.toolIndex, slot.tool, slot.why = nil, nil, nil, nil
    local owner = ownerOfDashboard(vehicle, dashboard)
    if owner == nil then
        slot.why = "no implement is attached to its attacher joint"
        return
    end
    local index, tool = toolFor(owner, dashboard.axis)
    if tool == nil then
        slot.owner = owner
        slot.why = "no moving tool for its axis is in the selected control group and allowed by Easy Arm Control"
        return
    end
    slot.owner, slot.toolIndex, slot.tool = owner, index, tool
    slot.why = toolProblem(owner, tool)
end


local function fillSlot(slot, node, dashboard, vehicle)
    slot.node = node
    slot.dashboard = dashboard
    slot.axis = dashboard.axis
    slot.rotAxis = dashboard.rotAxis or PITCH_AXIS
    local low, high = dashboard.minRot, dashboard.maxRot
    slot.rangeAssumed = false
    if type(low) ~= "number" or type(high) ~= "number" or low == high then
        low, high = -VRCompanion.CAB_CONTROLS_ASSUMED_RANGE, VRCompanion.CAB_CONTROLS_ASSUMED_RANGE
        slot.rangeAssumed = true
    end
    slot.minRot, slot.maxRot = low, high
    resolveTool(slot, vehicle)
end

local function dashboardScore(vehicle, dashboard)
    local owner = ownerOfDashboard(vehicle, dashboard)
    if owner == nil then return 0 end
    local _, tool = toolFor(owner, dashboard.axis)
    if tool ~= nil and toolProblem(owner, tool) == nil then return 2 end
    return 0
end

local function findSlot(node, rotAxis)
    for index = 1, state.slotCount do
        local slot = state.slots[index]
        if slot.node == node and slot.rotAxis == rotAxis then return slot end
    end
    return nil
end

local function considerDashboard(vehicle, dashboard)
    local node = dashboard.node
    if not VRCompanion.nodeExists(node) then return end
    local rotAxis = dashboard.rotAxis or PITCH_AXIS
    if rotAxis == TWIST_AXIS then return end
    local existing = findSlot(node, rotAxis)
    if existing == nil then
        local count = state.slotCount + 1
        local slot = state.slots[count]
        if slot == nil then
            slot = {}
            state.slots[count] = slot
        end
        state.slotCount = count
        fillSlot(slot, node, dashboard, vehicle)
        return
    end
    if dashboardScore(vehicle, dashboard) > (existing.why == nil and 2 or 0) then
        fillSlot(existing, node, dashboard, vehicle)
    end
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

local function isSlotNode(node)
    for index = 1, state.slotCount do
        if state.slots[index].node == node then return true end
    end
    return false
end

local function handleOf(node)
    local getParent = engine("getParent")
    if type(getParent) ~= "function" then return node end
    local handle, current = node, node
    for _ = 1, MAX_NESTING do
        local ok, parent = pcall(getParent, current)
        if not ok or parent == nil or parent == 0 then break end
        if isSlotNode(parent) then handle = parent end
        current = parent
    end
    return handle
end

local function joystickFor(handle)
    local joystick = state.byNode[handle]
    if joystick ~= nil then return joystick end
    local count = state.joystickCount + 1
    joystick = state.joysticks[count]
    if joystick == nil then
        joystick = { axes = {} }
        state.joysticks[count] = joystick
    end
    state.joystickCount = count
    joystick.node = handle
    joystick.axisCount = 0
    state.byNode[handle] = joystick
    return joystick
end

local function groupSlots()
    for index = 1, state.slotCount do
        local slot = state.slots[index]
        local joystick = joystickFor(handleOf(slot.node))
        joystick.axisCount = joystick.axisCount + 1
        joystick.axes[joystick.axisCount] = slot
    end
    for index = 1, state.joystickCount do
        local joystick = state.joysticks[index]
        joystick.why = joystick.axes[1].why
        for axisIndex = 1, joystick.axisCount do
            if joystick.axes[axisIndex].why == nil then
                joystick.why = nil
                break
            end
        end
    end
end

local function discoverJoysticks(vehicle)
    state.joystickCount = 0
    state.slotCount = 0
    clearTable(state.byNode)
    clearTable(state.seen)
    local spec = vehicle.spec_dashboard
    if type(spec) ~= "table" then return end
    collectDashboards(vehicle, spec.criticalDashboards, 1)
    collectDashboards(vehicle, spec.tickDashboards, 1)
    collectDashboards(vehicle, spec.groupDashboards, 2)
    local byType = spec.dashboardsByValueType
    if type(byType) == "table" then collectDashboards(vehicle, byType[MOVING_TOOL_VALUE_TYPE], 1) end
    groupSlots()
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

local function handOffset(joystick)
    local getParent, worldToLocal, getTranslation = engine("getParent"), engine("worldToLocal"), engine("getTranslation")
    if type(getParent) ~= "function" or type(worldToLocal) ~= "function" or type(getTranslation) ~= "function" then return nil end
    local okParent, parent = pcall(getParent, joystick.node)
    if not okParent or parent == nil or parent == 0 then return nil end
    local world = state.scratch
    local okLocal, x, y, z = pcall(worldToLocal, parent, world.x, world.y, world.z)
    local okPivot, cx, cy, cz = pcall(getTranslation, joystick.node)
    if not okLocal or not okPivot or type(x) ~= "number" or type(cx) ~= "number" then return nil end
    return x - cx, y - cy, z - cz
end

local function swingAbout(rotAxis, dx, dy, dz)
    if rotAxis == 1 then return math.atan2(dz, dy), math.sqrt(dy * dy + dz * dz) end
    if rotAxis == 2 then return math.atan2(-dz, dx), math.sqrt(dx * dx + dz * dz) end
    return math.atan2(dy, dx), math.sqrt(dx * dx + dy * dy)
end

local function wrapAngle(angle)
    return (angle + math.pi) % (2 * math.pi) - math.pi
end

local function deflectionFor(self, axis, delta)
    local deadzone = math.rad(self.cabControlsDeadzoneDegrees)
    local full = math.rad(self.cabControlsFullDeflectionDegrees)
    local size = math.abs(delta)
    if size <= deadzone then return 0 end
    local fraction = math.min(1, (size - deadzone) / (full - deadzone))
    local direction = (delta < 0 and -1 or 1) * (axis.maxRot > axis.minRot and 1 or -1)
    return direction * fraction
end

local function inputValueFor(axis, move)
    local sign = axis.tool ~= nil and axis.tool.invertAxis == true and -1 or 1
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
    local arrived = false
    for index = 1, entry.axisCount do
        local held = entry.axes[index]
        local atStop = isAtEndStop(self, held)
        if atStop and not held.atEndStop then arrived = true end
        held.atEndStop = atStop
    end
    if arrived then
        self:pulseHand(hand, self.CAB_CONTROLS_END_STOP_PULSE_MS, self.CAB_CONTROLS_END_STOP_PULSE_STRENGTH)
    end
end

local function clearHold(entry)
    entry.holding = false
    entry.node = nil
    entry.pin = nil
    entry.vehicle = nil
    entry.axisCount = 0
end

local function whyNothingIsSent(vehicle, entry, held)
    if vehicle == nil or entry.vehicle ~= vehicle then return "the vehicle is no longer controlled" end
    if askVehicle(vehicle, "getIsEntered") == false then return "the vehicle is not entered" end
    if held.owner == nil or held.dashboard == nil or ownerOfDashboard(vehicle, held.dashboard) ~= held.owner then
        return "the implement is detached"
    end
    if type(engine("Cylindered")) ~= "table" then return "the game's moving tool input is gone" end
    return nil
end

local function sendNeutral(vehicle, entry, held)
    local notSent = whyNothingIsSent(vehicle, entry, held)
    if notSent == nil then sendInput(held.owner, held.axis, held.toolIndex, 0) end
    return notSent
end

local function describeNeutrals(sent, total, firstNotSent)
    if sent == total and total > 0 then return "neutral sent" end
    if sent == 0 then return "nothing sent (" .. tostring(firstNotSent) .. ")" end
    return string.format("neutral sent to %d of %d axes, nothing sent to the rest (%s)", sent, total, tostring(firstNotSent))
end

local function logRelease(hand, what, reason, outcome)
    local text = reason .. "; " .. outcome
    state.lastEnd[hand] = text
    print(string.format("[FS25_VR] Cab Controls: %s hand let go of %s: %s", HAND_NAMES[hand], what, text))
end

local function releaseAxis(hand, entry, held, vehicle, reason)
    local notSent = sendNeutral(vehicle, entry, held)
    logRelease(hand, "the " .. tostring(held.axis) .. " axis of the Cab Joystick", reason, describeNeutrals(notSent == nil and 1 or 0, 1, notSent))
end

local function endHold(hand, vehicle, reason)
    local entry = state.hands[hand]
    if not entry.holding then return end
    local sent, firstNotSent = 0, nil
    for index = 1, entry.axisCount do
        local notSent = sendNeutral(vehicle, entry, entry.axes[index])
        if notSent == nil then sent = sent + 1 elseif firstNotSent == nil then firstNotSent = notSent end
    end
    logRelease(hand, "the Cab Joystick", reason, describeNeutrals(sent, entry.axisCount, firstNotSent))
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
    entry.vehicle = vehicle
    entry.node = joystick.node
    entry.pin = Grab.pin(joystick.node, state.scratch)
    entry.axisCount = 0
    local dx, dy, dz = handOffset(joystick)
    for index = 1, joystick.axisCount do
        local slot = joystick.axes[index]
        if slot.why == nil then
            local count = entry.axisCount + 1
            local held = entry.axes[count]
            if held == nil then
                held = {}
                entry.axes[count] = held
            end
            entry.axisCount = count
            held.node, held.rotAxis = slot.node, slot.rotAxis
            held.owner, held.toolIndex, held.axis, held.dashboard = slot.owner, slot.toolIndex, slot.axis, slot.dashboard
            held.reference, held.tilt, held.move, held.value, held.slot = nil, 0, 0, nil, slot
            held.atEndStop = isAtEndStop(self, held)
            if dx ~= nil then
                local angle, radial = swingAbout(slot.rotAxis, dx, dy, dz)
                if radial >= VRCompanion.CAB_CONTROLS_MIN_SWING_RADIUS then held.reference = angle end
            end
        end
    end
    self:pulseHand(hand, self.CAB_CONTROLS_GRAB_PULSE_MS, self.CAB_CONTROLS_GRAB_PULSE_STRENGTH)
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

local function axisProblem(joystick, held)
    if joystick == nil then return "its dashboard is gone", nil end
    for index = 1, joystick.axisCount do
        local slot = joystick.axes[index]
        if slot.node == held.node and slot.rotAxis == held.rotAxis then
            if slot.owner ~= held.owner then
                if slot.owner == nil then return "the implement that owns the moving tool was detached", nil end
                return "a different implement is attached at its joint", nil
            end
            if slot.tool == nil or slot.toolIndex ~= held.toolIndex then
                return "the control group was switched or Easy Arm Control was toggled, so the player can no longer move its tool", nil
            end
            if slot.why ~= nil then return "the moving tool can no longer be moved (" .. slot.why .. ")", nil end
            return nil, slot
        end
    end
    return "its dashboard is gone", nil
end

local function dropLostAxes(hand, entry, joystick, vehicle)
    local firstProblem, lost = nil, 0
    for index = 1, entry.axisCount do
        local held = entry.axes[index]
        local problem, slot = axisProblem(joystick, held)
        held.problem, held.slot = problem, slot
        if problem ~= nil then
            lost = lost + 1
            firstProblem = firstProblem or problem
        end
    end
    if lost == entry.axisCount then return false, firstProblem end
    local kept = 0
    for index = 1, entry.axisCount do
        local held = entry.axes[index]
        if held.problem ~= nil then
            releaseAxis(hand, entry, held, vehicle, held.problem)
        else
            kept = kept + 1
            entry.axes[kept], entry.axes[index] = held, entry.axes[kept]
        end
    end
    entry.axisCount = kept
    return true, nil
end

local function sendAxis(self, held)
    local value = inputValueFor(held.slot, held.move)
    held.value = value
    local ok, failure = sendInput(held.owner, held.axis, held.toolIndex, value)
    if ok then
        state.inputFailures = 0
        return false
    end
    state.inputFailures = state.inputFailures + 1
    if state.inputFailures < self.CAB_CONTROLS_INPUT_FAILURES_BEFORE_GIVING_UP then return false end
    wraps:giveUp("Cylindered.actionEventInput raised: " .. tostring(failure))
    return true
end

local function holdEndReason(self, hand, entry, vehicle)
    if entry.vehicle ~= vehicle then return "the controlled vehicle changed" end
    if not state.grips[hand].tracked then return "the hand lost tracking" end
    if not state.grips[hand].gripDown then return "the grip was let go" end
    local operable, problem = dropLostAxes(hand, entry, state.byNode[entry.node], vehicle)
    if not operable then return problem end
    if not Grab.reserveGrip(self, hand) then return "the Virtual Gamepad took the grip" end
    local located, why = locateHand(self, hand)
    if not located then return "the hand is not located (" .. tostring(why) .. ")" end
    if Grab.isPulledAway(entry.pin, state.scratch, self.CAB_CONTROLS_PULL_AWAY_DISTANCE) then
        return string.format("the hand was pulled more than %.2f m away from where it took hold", self.CAB_CONTROLS_PULL_AWAY_DISTANCE)
    end
    return nil
end

local function updateHold(self, hand, vehicle)
    local entry = state.hands[hand]
    local ending = holdEndReason(self, hand, entry, vehicle)
    if ending ~= nil then
        endHold(hand, vehicle, ending)
        return false
    end
    local joystick = state.byNode[entry.node]
    local dx, dy, dz = handOffset(joystick)
    for index = 1, entry.axisCount do
        local held = entry.axes[index]
        if dx ~= nil then
            local angle, radial = swingAbout(held.rotAxis, dx, dy, dz)
            if radial >= self.CAB_CONTROLS_MIN_SWING_RADIUS then
                if held.reference == nil then held.reference = angle end
                held.tilt = wrapAngle(angle - held.reference)
                held.move = deflectionFor(self, held.slot, held.tilt)
            end
        end
        if sendAxis(self, held) then return true end
    end
    pulseOnEndStop(self, hand, entry)
    return false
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

function VRCompanion:getCabJoystickGrabDistance(hand)
    if state.reason ~= nil or state.hands[hand] == nil or not locateHand(self, hand) then return nil end
    local _, distance = nearestGrabbable(self, hand)
    return distance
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

local SETTING_KEY_DEADZONE = "vrSettings.cabControlsDeadzone"
local SETTING_KEY_FULL_DEFLECTION = "vrSettings.cabControlsFullDeflection"
local DEADZONE_USAGE = "Usage: vrCabControlsDeadzone [degrees|default] (0 to 15, saved)"
local FULL_DEFLECTION_USAGE = "Usage: vrCabControlsFullDeflection [degrees|default] (5 to 60, saved)"

local function tiltProblem(deadzone, full)
    local deadLimits, fullLimits = VRCompanion.CAB_CONTROLS_DEADZONE_LIMITS, VRCompanion.CAB_CONTROLS_FULL_DEFLECTION_LIMITS
    if type(deadzone) ~= "number" or deadzone < deadLimits[1] or deadzone > deadLimits[2] then
        return string.format("the deadzone must be %d to %d degrees", deadLimits[1], deadLimits[2])
    end
    if type(full) ~= "number" or full < fullLimits[1] or full > fullLimits[2] then
        return string.format("the full deflection angle must be %d to %d degrees", fullLimits[1], fullLimits[2])
    end
    if deadzone + VRCompanion.CAB_CONTROLS_MIN_TRAVEL_DEGREES > full then
        return string.format("the full deflection angle must be at least %d degree more than the deadzone",
            VRCompanion.CAB_CONTROLS_MIN_TRAVEL_DEGREES)
    end
    return nil
end

function VRCompanion:setCabControlsTilt(deadzone, full, save)
    local problem = tiltProblem(deadzone, full)
    if problem ~= nil then return false, problem end
    self.cabControlsDeadzoneDegrees = deadzone
    self.cabControlsFullDeflectionDegrees = full
    if save then self:saveConfiguration() end
    return true
end

function VRCompanion:saveCabControlsTiltSetting(xmlFile, xml)
    if type(xml.setFloat) ~= "function" then return end
    xml.setFloat(xmlFile, SETTING_KEY_DEADZONE, self.cabControlsDeadzoneDegrees)
    xml.setFloat(xmlFile, SETTING_KEY_FULL_DEFLECTION, self.cabControlsFullDeflectionDegrees)
end

function VRCompanion:loadCabControlsTiltSetting(xmlFile, xml)
    if type(xml.getFloat) ~= "function" then return end
    local deadzone = xml.getFloat(xmlFile, SETTING_KEY_DEADZONE) or self.cabControlsDeadzoneDegrees
    local full = xml.getFloat(xmlFile, SETTING_KEY_FULL_DEFLECTION) or self.cabControlsFullDeflectionDegrees
    self:setCabControlsTilt(deadzone, full, false)
end

local function tiltCommand(self, arg, which)
    local isDeadzone = which == "deadzone"
    local label = isDeadzone and "Cab Controls deadzone" or "Cab Controls full deflection angle"
    local usage = isDeadzone and DEADZONE_USAGE or FULL_DEFLECTION_USAGE
    local current = isDeadzone and self.cabControlsDeadzoneDegrees or self.cabControlsFullDeflectionDegrees
    if arg == nil or arg == "" then
        return string.format("%s is %.1f degrees. %s", label, current, usage)
    end
    local requested
    if string.lower(tostring(arg)) == "default" then
        requested = isDeadzone and self.DEFAULT_CAB_CONTROLS_DEADZONE_DEGREES or self.DEFAULT_CAB_CONTROLS_FULL_DEFLECTION_DEGREES
    else
        requested = tonumber(arg)
        if requested == nil then return usage end
    end
    local ok, problem
    if isDeadzone then
        ok, problem = self:setCabControlsTilt(requested, self.cabControlsFullDeflectionDegrees, true)
    else
        ok, problem = self:setCabControlsTilt(self.cabControlsDeadzoneDegrees, requested, true)
    end
    if not ok then return string.format("%s not changed: %s. %s", label, problem, usage) end
    print(string.format("[FS25_VR] %s set to: %.1f degrees", label, requested))
    return string.format("%s set to: %.1f degrees (Saved)", label, requested)
end

function VRCompanion:consoleCommandCabControlsDeadzone(arg)
    return tiltCommand(self, arg, "deadzone")
end

function VRCompanion:consoleCommandCabControlsFullDeflection(arg)
    return tiltCommand(self, arg, "full")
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

local function describeJoystick(index, joystick)
    return string.format("Cab Joystick %d: %s (node %s), %d %s", index, nodeName(joystick.node), tostring(joystick.node),
        joystick.axisCount, joystick.axisCount == 1 and "axis" or "axes")
end

local function describeAxis(vehicle, slot)
    local text = string.format("axis %s, tilts about %s, range %.2f to %.2f rad%s, owner %s",
        tostring(slot.axis), AXIS_NAMES[slot.rotAxis] or tostring(slot.rotAxis), slot.minRot, slot.maxRot,
        slot.rangeAssumed and " (assumed)" or "", ownerName(vehicle, slot.owner))
    if slot.toolIndex ~= nil then text = text .. string.format(", tool %d", slot.toolIndex) end
    if slot.why ~= nil then text = text .. " (not usable: " .. slot.why .. ")" end
    return text
end

local function describeHold(entry)
    local parts = {}
    for index = 1, entry.axisCount do
        local held = entry.axes[index]
        table.insert(parts, string.format("%s tilt %.1f deg, sent %.2f", tostring(held.axis), math.deg(held.tilt),
            held.value or 0))
    end
    return table.concat(parts, "; ")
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
    local entry = state.hands[hand]
    local sentText = ""
    if entry.holding and entry.axisCount > 0 then
        local joystick = state.byNode[entry.node]
        sentText = string.format(" %s (%s)", joystick ~= nil and nodeName(joystick.node) or tostring(entry.node),
            describeHold(entry))
    end
    local ended = state.lastEnd[hand] ~= nil and (", last hold ended: " .. state.lastEnd[hand]) or ""
    return string.format("%s hand: %s, grip %.2f, %s%s%s", name, where, pose.grip or 0, holding, sentText, ended)
end

local function joystickCandidate(self, hand, reason)
    if reason ~= nil then return nil, nil, reason end
    local located, why = locateHand(self, hand)
    if not located then return nil, nil, "the hand is not located (" .. tostring(why) .. ")" end
    local joystick, distance = nearestGrabbable(self, hand)
    if joystick ~= nil then return joystick, distance, nil end
    local nearest, nearestDistance = nearestJoystick()
    if nearest == nil then return nil, nil, "there is none" end
    if nearestDistance > self.CAB_CONTROLS_GRAB_RADIUS then
        return nil, nil, string.format("the nearest is %.2f m away, reach is %.2f m", nearestDistance, self.CAB_CONTROLS_GRAB_RADIUS)
    end
    if nearest.why ~= nil then return nil, nil, "the nearest cannot be used: " .. nearest.why end
    return nil, nil, "the nearest is held by the other hand"
end

local function wheelCandidate(self, hand)
    if type(self.getSteeringWheelGrabDistance) ~= "function" then return nil, "Wheel Grab is not loaded" end
    return self:getSteeringWheelGrabDistance(hand)
end

local function describeChoice(self, hand, reason)
    local name = (HAND_NAMES[hand]:gsub("^%l", string.upper))
    if state.hands[hand].holding then return name .. " hand would take: nothing (it holds a Cab Joystick)" end
    if self:isHandHoldingSteeringWheel(hand) == true then return name .. " hand would take: nothing (it holds the Steering Wheel)" end
    local joystick, joystickDistance, joystickWhy = joystickCandidate(self, hand, reason)
    local wheelDistance, wheelWhy = wheelCandidate(self, hand)
    local rim = wheelDistance ~= nil and string.format("%.2f m from the ring's centre line", wheelDistance) or nil
    local choice = Grab.chooseControl(wheelDistance, joystickDistance)
    local unused = self:isHandInUse(hand) and "" or ", but the hand has not moved in the last few seconds, so it is not in use"
    if choice == "joystick" then
        local over = rim ~= nil and (", nearer than the Steering Wheel at " .. rim) or ""
        return string.format("%s hand would take: Cab Joystick %s (%.2f m%s)%s", name, nodeName(joystick.node), joystickDistance, over, unused)
    end
    if choice == "wheel" then
        local over = joystick ~= nil and string.format(", nearer than the Cab Joystick %s at %.2f m", nodeName(joystick.node), joystickDistance) or ""
        return string.format("%s hand would take: the Steering Wheel (%s%s)%s", name, rim, over, unused)
    end
    return string.format("%s hand would take: nothing (the Steering Wheel: %s; Cab Joystick: %s)", name, tostring(wheelWhy), tostring(joystickWhy))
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
        string.format("Deadzone: %.1f degrees, full deflection: %.1f degrees", self.cabControlsDeadzoneDegrees,
            self.cabControlsFullDeflectionDegrees),
        string.format("Cab Joysticks: %d found", count),
    }
    for index = 1, count do
        local joystick = state.joysticks[index]
        table.insert(fields, describeJoystick(index, joystick))
        for axisIndex = 1, joystick.axisCount do
            table.insert(fields, "  " .. describeAxis(vehicle, joystick.axes[axisIndex]))
        end
    end
    table.insert(fields, describeHand(self, 0))
    table.insert(fields, describeHand(self, 1))
    table.insert(fields, describeChoice(self, 0, reason))
    table.insert(fields, describeChoice(self, 1, reason))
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
    saveSettings = function(self, xmlFile, xml)
        self:saveCabControlsSetting(xmlFile, xml)
        self:saveCabControlsTiltSetting(xmlFile, xml)
    end,
    loadSettings = function(self, xmlFile, xml)
        self:loadCabControlsSetting(xmlFile, xml)
        self:loadCabControlsTiltSetting(xmlFile, xml)
    end,
    resetSettings = function(self)
        self.cabControlsEnabled = self.DEFAULT_CAB_CONTROLS_ENABLED
        self.cabControlsDeadzoneDegrees = self.DEFAULT_CAB_CONTROLS_DEADZONE_DEGREES
        self.cabControlsFullDeflectionDegrees = self.DEFAULT_CAB_CONTROLS_FULL_DEFLECTION_DEGREES
    end,
    consoleCommands = {
        { name = "vrCabControls", description = "Turn Cab Controls, grabbing a loader or crane joystick in the cab with a Motion Controller, on or off (saved): vrCabControls [on|off]", method = "consoleCommandSetCabControls" },
        { name = "vrCabControlsDeadzone", description = "How far, in degrees, a hand must tilt a Cab Joystick before it moves the loader or crane (0 to 15, saved, 2 by default): vrCabControlsDeadzone [degrees|default]", method = "consoleCommandCabControlsDeadzone" },
        { name = "vrCabControlsFullDeflection", description = "How far, in degrees, a hand tilts a Cab Joystick for full movement of the loader or crane (5 to 60, saved, 20 by default): vrCabControlsFullDeflection [degrees|default]", method = "consoleCommandCabControlsFullDeflection" },
        { name = "vrCabControlsDiagnostics", description = "Report the Cab Joysticks found in the vehicle and each hand's distance to the nearest one: vrCabControlsDiagnostics", method = "consoleCommandCabControlsDiagnostics" },
    },
})

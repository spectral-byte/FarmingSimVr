VRCompanion = VRCompanion or {}

VRCompanion.DEFAULT_CAB_CONTROLS_ENABLED = false
VRCompanion.cabControlsEnabled = VRCompanion.DEFAULT_CAB_CONTROLS_ENABLED

VRCompanion.CAB_CONTROLS_GRAB_RADIUS = 0.18
VRCompanion.CAB_CONTROLS_MIN_SWING_RADIUS = 0.02
VRCompanion.CAB_CONTROLS_ASSUMED_RANGE = math.rad(20)
VRCompanion.CAB_CONTROLS_INPUT_FAILURES_BEFORE_GIVING_UP = 3
VRCompanion.CAB_CONTROLS_PULL_AWAY_DISTANCE = 0.30
VRCompanion.CAB_CONTROLS_MAX_HANDLE_DISTANCE = 0.6
VRCompanion.CAB_CONTROLS_DRIVE_JOYSTICK_MAX_ROTATION = math.rad(30)
VRCompanion.CAB_CONTROLS_DRIVE_JOYSTICK_MAX_ELEVATION = math.rad(45)
VRCompanion.CAB_CONTROLS_STOPPED_SPEED_KMH = 0.5
VRCompanion.CAB_CONTROLS_DIRECTION_RETRY_MS = 500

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
local HAND_CHAINS = { "rightArm", "leftArm" }

local MOVING_TOOL_VALUE_TYPE = "cylindered.movingTool"
local SOURCE_VALUE_FUNCTION = "getSourceValue"
local SET_VALUE_FUNCTION = "setValue"
local SET_VALUE_PARAMETERS = 3
local SET_VALUE_DESCRIBE = "(valueType, object, func)"
local SPEED_DIRECTION_VALUE_TYPE = "motorized.speedDir"
local PITCH_AXIS = 1
local TWIST_AXIS = 2
local ACCELERATE_FUNCTION = "setAccelerationPedalInput"
local BRAKE_FUNCTION = "setBrakePedalInput"
local DIRECTION_EVENT_CLASS = "MotorGearShiftEvent"
local DIRECTION_EVENT_TYPES = { [1] = "TYPE_DIRECTION_CHANGE_POS", [-1] = "TYPE_DIRECTION_CHANGE_NEG" }
local PEDAL_PARAMETERS = 2
local PEDAL_DESCRIBE = "(vehicle, value)"
local MAX_NESTING = 16
local TOOL_RESPONDS = 2
local TOOL_SILENT = 0
local NO_JOYSTICKS = "the vehicle has no Cab Joysticks"
local INPUT_FUNCTION = "actionEventInput"
local INPUT_PARAMETERS = 6
local INPUT_DESCRIBE = "(vehicle, actionName, value, toolIndex, isAnalog, isMouse)"
local OWNER = VRCompanion.STEERING_OWNER_CAB_CONTROLS
local CAB_JOYSTICK = "Cab Joystick"
local DRIVE_JOYSTICK = "Drive Joystick"

local engine = VRCompanion.getEngineGlobal
local Grab = VRCompanion.Grab
local askVehicle = Grab.askVehicle

local state

local function newHold()
    return { holding = false, node = nil, axes = {}, axisCount = 0, vehicle = nil, pin = nil, noun = CAB_JOYSTICK }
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
        found = {},
        grabPoints = {},
        grabPointsFor = nil,
        driveRecords = setmetatable({}, { __mode = "k" }),
        currentDrive = nil,
        driveEntry = { axes = { {}, {} } },
        pedalCheck = {},
        pedalProblemFor = nil,
        pedalProblemText = nil,
        reason = "not updated yet",
        reported = nil,
        lastEnd = {},
        scratch = nil,
        squeeze = {},
        sending = false,
        eventsPredateWrap = false,
        valueTypesFor = nil,
        problemText = nil,
        problemFor = nil,
    }
end

state = newState()

local function clearTable(table_)
    for key in pairs(table_) do table_[key] = nil end
end

local function newSlot()
    local count = state.slotCount + 1
    local slot = state.slots[count]
    if slot == nil then
        slot = {}
        state.slots[count] = slot
    end
    state.slotCount = count
    return slot
end

local function findSlot(node, rotAxis)
    for index = 1, state.slotCount do
        local slot = state.slots[index]
        if slot.node == node and slot.rotAxis == rotAxis then return slot end
    end
    return nil
end

local function setRange(slot, low, high)
    slot.rangeAssumed = false
    if type(low) ~= "number" or type(high) ~= "number" or low == high then
        low, high = -VRCompanion.CAB_CONTROLS_ASSUMED_RANGE, VRCompanion.CAB_CONTROLS_ASSUMED_RANGE
        slot.rangeAssumed = true
    end
    slot.minRot, slot.maxRot = low, high
end

local function drawnDegrees(low, high)
    local span
    if type(low) == "number" and type(high) == "number" then
        span = math.abs(high - low)
    elseif type(low) == "table" and type(high) == "table" then
        span = 0
        for index = 1, 3 do
            if type(low[index]) == "number" and type(high[index]) == "number" then
                span = math.max(span, math.abs(high[index] - low[index]))
            end
        end
    end
    if span == nil or span == 0 then return nil end
    return math.deg(span / 2)
end

local function fullDeflectionDegrees(self, slot)
    local full = self.cabControlsFullDeflectionDegrees
    local drawn = slot.drawnDegrees
    if drawn ~= nil and drawn < full then full = drawn end
    return math.max(full, self.cabControlsDeadzoneDegrees + self.CAB_CONTROLS_MIN_TRAVEL_DEGREES)
end

local Output = {}
local function newOutput()
    return setmetatable({}, { __index = Output })
end

local MovingTool = newOutput()
local DriveSteering = newOutput()
local DrivePedals = newOutput()

function Output.begin(self, held)
    held.failures = 0
    held.atEndStop = false
end

function Output.problem(self, slot)
    return slot.why
end

function Output.discover() end

function Output.claim()
    return true
end

function Output.release() end

function Output.isAtEndStop()
    return false
end

function Output.inputProblem()
    return nil
end

function Output.diagnostic()
    return nil
end

function Output.detail()
    return nil
end

function Output.load() end

function Output.wrapAtLoad() end

function Output.reset() end

local function gameSetting(name)
    local settings, gameSettings = engine("g_gameSettings"), engine("GameSettings")
    if type(settings) ~= "table" or type(settings.getValue) ~= "function" or type(gameSettings) ~= "table"
        or type(gameSettings.SETTING) ~= "table" or gameSettings.SETTING[name] == nil then
        return nil
    end
    local ok, value = pcall(settings.getValue, settings, gameSettings.SETTING[name])
    if ok then return value end
    return nil
end

local function isEasyArmControlOn(owner)
    local value = gameSetting("EASY_ARM_CONTROL")
    if value ~= nil then return value == true end
    local easyArm = owner.spec_cylindered.easyArmControl
    return easyArm ~= nil and easyArm.state == true
end

local function armSensitivity()
    local value = gameSetting("VEHICLE_ARM_SENSITIVITY")
    if type(value) == "number" and value > 0 then return value end
    return 1
end

local function scanList(list, depth, fullName, visit, first)
    if type(list) ~= "table" then return nil end
    for _, dashboard in pairs(list) do
        if type(dashboard) == "table" then
            local valueType = dashboard.valueType
            if valueType ~= nil then
                if type(valueType) == "table" and valueType.fullName == fullName then
                    local found = visit(dashboard, first)
                    if found ~= nil then return found end
                end
            elseif depth > 1 then
                local found = scanList(dashboard, depth - 1, fullName, visit, first)
                if found ~= nil then return found end
            end
        end
    end
    return nil
end

local function scanDashboards(vehicle, fullName, visit, first)
    local spec = vehicle.spec_dashboard
    if type(spec) ~= "table" then return nil end
    local found = scanList(spec.criticalDashboards, 1, fullName, visit, first)
    if found == nil then found = scanList(spec.tickDashboards, 1, fullName, visit, first) end
    if found == nil then found = scanList(spec.groupDashboards, 2, fullName, visit, first) end
    local byType = spec.dashboardsByValueType
    if found == nil and type(byType) == "table" then found = scanList(byType[fullName], 1, fullName, visit, first) end
    return found
end

local function implementAt(vehicle, index)
    local implement = askVehicle(vehicle, "getImplementFromAttacherJointIndex", index)
    if type(implement) == "table" then return implement.object end
    return nil
end

local function hasToolFor(owner, axis)
    local spec = owner.spec_cylindered
    if type(spec) ~= "table" or type(spec.movingTools) ~= "table" then return false end
    for _, tool in ipairs(spec.movingTools) do
        if tool.axis == axis then return true end
    end
    return false
end

local function noteImplement(owner, axis, found)
    if owner == nil then return end
    if found.first == nil then found.first = owner end
    if found.withTool == nil and hasToolFor(owner, axis) then found.withTool = owner end
end

local function implementsAtJoints(vehicle, dashboard, found)
    local indices, nodes = dashboard.attacherJointIndices, dashboard.attacherJointNodes
    if indices ~= nil then
        for _, index in ipairs(indices) do
            noteImplement(implementAt(vehicle, index), dashboard.axis, found)
        end
    end
    if nodes ~= nil then
        for _, node in ipairs(nodes) do
            local index = askVehicle(vehicle, "getAttacherJointIndexByNode", node)
            if index ~= nil then noteImplement(implementAt(vehicle, index), dashboard.axis, found) end
        end
    end
end

local function ownerOfDashboard(vehicle, dashboard)
    if dashboard.attacherJointIndices == nil and dashboard.attacherJointNodes == nil then return vehicle end
    local found = state.found
    found.first, found.withTool = nil, nil
    implementsAtJoints(vehicle, dashboard, found)
    if found.withTool ~= nil then return found.withTool end
    if hasToolFor(vehicle, dashboard.axis) then return vehicle end
    return found.first
end

local function isPlayerControllable(spec, tool, easyArm)
    local selected = tool.controlGroupIndex == 0 or tool.controlGroupIndex == spec.currentControlGroupIndex
    if not selected then return false end
    if easyArm then return tool.easyArmControlActive == true end
    return tool.isEasyControlTarget ~= true
end

local function toolFor(owner, axis)
    local spec = owner.spec_cylindered
    if type(spec) ~= "table" or type(spec.movingTools) ~= "table" then return nil, nil end
    local easyArm = isEasyArmControlOn(owner)
    for index, tool in ipairs(spec.movingTools) do
        if tool.axis == axis and isPlayerControllable(spec, tool, easyArm) then return index, tool end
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
        slot.why = "no implement is attached to its attacher joint, and the vehicle has no moving tool of its own for its axis"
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
    slot.output = MovingTool
    slot.paired = false
    slot.node = node
    slot.dashboard = dashboard
    slot.axis = dashboard.axis
    slot.rotAxis = dashboard.rotAxis or PITCH_AXIS
    setRange(slot, dashboard.minRot, dashboard.maxRot)
    slot.drawnDegrees = (not slot.rangeAssumed) and drawnDegrees(slot.minRot, slot.maxRot) or nil
    resolveTool(slot, vehicle)
end

local function dashboardScore(vehicle, dashboard)
    local owner = ownerOfDashboard(vehicle, dashboard)
    if owner == nil then return TOOL_SILENT end
    local _, tool = toolFor(owner, dashboard.axis)
    if tool ~= nil and toolProblem(owner, tool) == nil then return TOOL_RESPONDS end
    return TOOL_SILENT
end

local function considerDashboard(vehicle, dashboard)
    local node = dashboard.node
    if not VRCompanion.nodeExists(node) then return end
    local rotAxis = dashboard.rotAxis or PITCH_AXIS
    if rotAxis == TWIST_AXIS then return end
    local existing = findSlot(node, rotAxis)
    if existing == nil then
        fillSlot(newSlot(), node, dashboard, vehicle)
        return
    end
    local existingScore = existing.why == nil and TOOL_RESPONDS or TOOL_SILENT
    if dashboardScore(vehicle, dashboard) > existingScore then
        fillSlot(existing, node, dashboard, vehicle)
    end
end

local function visitMovingToolDashboard(dashboard, vehicle)
    if not state.seen[dashboard] then
        state.seen[dashboard] = true
        considerDashboard(vehicle, dashboard)
    end
    return nil
end

local function anyHeldAxis(matches, first, second)
    if state.sending or VRCompanion.cabControlsEnabled == false or VRCompanion.motionControllersEnabled == false then
        return false
    end
    for hand = 0, 1 do
        local entry = state.hands[hand]
        if entry.holding then
            for index = 1, entry.axisCount do
                if matches(entry.axes[index], first, second) then return true end
            end
        end
    end
    return false
end

local function holdsTool(held, owner, toolIndex)
    return held.output == MovingTool and held.owner == owner and held.toolIndex == toolIndex
end

local function makeWrapper(original)
    return function(owner, actionName, value, toolIndex, ...)
        if anyHeldAxis(holdsTool, owner, toolIndex) then return end
        return original(owner, actionName, value, toolIndex, ...)
    end
end

local wraps = VRCompanion.GameWraps.newSet({
    owner = OWNER,
    giveUp = "Cab Controls disabled: %s. Loader and crane controls from the keyboard, a gamepad or a joystick are unchanged.",
    nameAsSubject = true,
    functions = {
        [INPUT_FUNCTION] = {
            class = "Cylindered", parameters = INPUT_PARAMETERS, describe = INPUT_DESCRIBE, make = makeWrapper,
            missingClass = "Cylindered is missing",
        },
    },
})

local function pairedToolOf(vehicle, dashboard)
    for index = 1, state.slotCount do
        local slot = state.slots[index]
        if slot.paired and slot.dashboard == dashboard and slot.owner == vehicle then return slot.tool end
    end
    return nil
end

local function ownToolDashboardState(vehicle, dashboard)
    local axis = dashboard.axis
    if type(vehicle) ~= "table" or axis == nil then return nil end
    local paired = pairedToolOf(vehicle, dashboard)
    if paired ~= nil then
        if type(paired.smoothedMove) ~= "number" then return nil end
        return (paired.smoothedMove + 1) / 2
    end
    if dashboard.attacherJointIndices == nil and dashboard.attacherJointNodes == nil then return nil end
    if ownerOfDashboard(vehicle, dashboard) ~= vehicle then return nil end
    local _, tool = toolFor(vehicle, axis)
    if tool == nil or type(tool.smoothedMove) ~= "number" then return nil end
    return (tool.smoothedMove + 1) / 2
end

local function makeSourceValueWrapper(original)
    return function(valueType, dashboard, ...)
        if VRCompanion.cabControlsEnabled == true and type(dashboard) == "table" then
            local ok, value = pcall(ownToolDashboardState, valueType.valueObject, dashboard)
            if ok and value ~= nil then return value end
        end
        return original(valueType, dashboard, ...)
    end
end

local sourceValueWraps = VRCompanion.GameWraps.newGroup({ weakTargets = true })

local function wrapMovingToolValueType(valueType)
    if type(valueType) == "table" and valueType.fullName == MOVING_TOOL_VALUE_TYPE then
        sourceValueWraps:wrap(valueType, SOURCE_VALUE_FUNCTION, makeSourceValueWrapper)
    end
end

local function makeSetValueWrapper(original)
    return function(valueType, ...)
        original(valueType, ...)
        pcall(wrapMovingToolValueType, valueType)
    end
end

local valueTypeWraps = VRCompanion.GameWraps.newSet({
    owner = OWNER,
    giveUp = "Cab Controls disabled drawing the loader sticks from the vehicle's own tools: %s. The sticks are drawn as the game does.",
    nameAsSubject = true,
    functions = {
        [SET_VALUE_FUNCTION] = {
            class = "DashboardValueType", parameters = SET_VALUE_PARAMETERS, describe = SET_VALUE_DESCRIBE, make = makeSetValueWrapper,
        },
    },
})

local function wrapLoadedValueTypes(vehicle)
    if state.valueTypesFor == vehicle then return end
    state.valueTypesFor = vehicle
    local spec = vehicle.spec_dashboard
    if type(spec) ~= "table" or type(spec.dashboardValueTypes) ~= "table" then return end
    for _, valueType in ipairs(spec.dashboardValueTypes) do wrapMovingToolValueType(valueType) end
end

local PEDAL_FUNCTIONS = { ACCELERATE_FUNCTION, BRAKE_FUNCTION }

local function holdsPedals(held, vehicle)
    return held.output == DrivePedals and held.vehicle == vehicle
end

local function makePedalWrapper(original)
    return function(vehicle, inputValue, ...)
        if anyHeldAxis(holdsPedals, vehicle) then return end
        return original(vehicle, inputValue, ...)
    end
end

local pedalWraps = VRCompanion.GameWraps.newSet({
    owner = OWNER,
    giveUp = "Driving with the Drive Joystick disabled: %s. Pedals from the keyboard, a gamepad or a joystick are unchanged.",
    nameAsSubject = true,
    functions = {
        [ACCELERATE_FUNCTION] = {
            class = "Drivable", parameters = PEDAL_PARAMETERS, describe = PEDAL_DESCRIBE, make = makePedalWrapper,
            missingClass = "Drivable is missing",
        },
        [BRAKE_FUNCTION] = {
            class = "Drivable", parameters = PEDAL_PARAMETERS, describe = PEDAL_DESCRIBE, make = makePedalWrapper,
            missingClass = "Drivable is missing",
        },
    },
})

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

local function inputProblemReason(vehicle)
    local problem = movingToolInputProblem(vehicle)
    if problem == nil then return nil end
    if state.problemFor ~= problem then
        state.problemFor = problem
        state.problemText = "moving tool input is not supported (" .. problem .. ")"
    end
    return state.problemText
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

function MovingTool.isAtEndStop(self, held)
    local spec = held.owner ~= nil and held.owner.spec_cylindered or nil
    local tool = type(spec) == "table" and type(spec.movingTools) == "table" and spec.movingTools[held.toolIndex] or nil
    if type(tool) ~= "table" then return false end
    local epsilon = self.CAB_CONTROLS_END_STOP_EPSILON
    local rotation = type(tool.curRot) == "table" and tool.curRot[tool.rotationAxis or 1] or nil
    local translation = type(tool.curTrans) == "table" and tool.curTrans[tool.translationAxis or 3] or nil
    return isAtLimit(rotation, tool.rotMin, tool.rotMax, epsilon) or isAtLimit(translation, tool.transMin, tool.transMax, epsilon)
end

local function inputValueFor(axis, move)
    local sign = axis.tool ~= nil and axis.tool.invertAxis == true and -1 or 1
    return move / (armSensitivity() * sign)
end

local function ownerName(vehicle, owner)
    if owner == nil then return "none" end
    if owner == vehicle then return "the vehicle" end
    local name = askVehicle(owner, "getName")
    return type(name) == "string" and name or "an attached implement"
end

local AXIS_NAMES = { [1] = "X", [2] = "Y", [3] = "Z" }

function MovingTool.discover(self, vehicle)
    wrapLoadedValueTypes(vehicle)
    clearTable(state.seen)
    scanDashboards(vehicle, MOVING_TOOL_VALUE_TYPE, visitMovingToolDashboard, vehicle)
end

function MovingTool.begin(self, held, slot)
    held.owner, held.toolIndex, held.dashboard = slot.owner, slot.toolIndex, slot.dashboard
    held.axis = slot.tool ~= nil and slot.tool.axis or slot.axis
    held.failures = 0
    held.atEndStop = MovingTool.isAtEndStop(self, held)
end

function MovingTool.problem(self, slot, held)
    if slot.owner ~= held.owner then
        if slot.owner == nil then return "the implement that owns the moving tool was detached" end
        return "a different implement is attached at its joint"
    end
    if slot.tool == nil or slot.toolIndex ~= held.toolIndex then
        return "the control group was switched or Easy Arm Control was toggled, so the player can no longer move its tool"
    end
    if slot.why ~= nil then return "the moving tool can no longer be moved (" .. slot.why .. ")" end
    return nil
end

function MovingTool.send(self, held)
    local value = inputValueFor(held.slot, held.move)
    held.value = value
    local ok, failure = sendInput(held.owner, held.axis, held.toolIndex, value)
    if ok then
        held.failures = 0
        return false
    end
    held.failures = held.failures + 1
    if held.failures < self.CAB_CONTROLS_INPUT_FAILURES_BEFORE_GIVING_UP then return false end
    wraps:giveUp("Cylindered.actionEventInput raised: " .. tostring(failure))
    return true
end

function MovingTool.neutral(self, vehicle, held)
    if held.owner == nil or held.dashboard == nil then return "the implement is detached" end
    if held.owner ~= vehicle and ownerOfDashboard(vehicle, held.dashboard) ~= held.owner then
        return "the implement is detached"
    end
    if type(engine("Cylindered")) ~= "table" then return "the game's moving tool input is gone" end
    sendInput(held.owner, held.axis, held.toolIndex, 0)
    return nil
end

function MovingTool.name(self, held)
    return tostring(held.axis)
end

function MovingTool.describe(self, vehicle, slot)
    local text = string.format("axis %s, tilts about %s, range %.2f to %.2f rad%s, owner %s",
        tostring(slot.axis), AXIS_NAMES[slot.rotAxis] or tostring(slot.rotAxis), slot.minRot, slot.maxRot,
        slot.rangeAssumed and " (assumed)" or "", ownerName(vehicle, slot.owner))
    if slot.toolIndex ~= nil then text = text .. string.format(", tool %d", slot.toolIndex) end
    if slot.paired then
        text = text .. string.format(", paired with the vehicle's moving tool %d (%s) because no moving tool has this axis",
            slot.toolIndex, tostring(slot.tool.axis))
    end
    text = text .. string.format(", full input at %.1f degrees", fullDeflectionDegrees(self, slot))
    if slot.why ~= nil then text = text .. " (not usable: " .. slot.why .. ")" end
    return text
end

function MovingTool.diagnostic(self)
    if wraps:problem() ~= nil then return "moving tool input wrap: gave up (" .. wraps:problem() .. ")" end
    if wraps:isWrapped(INPUT_FUNCTION) then return "moving tool input wrap: installed" end
    return "moving tool input wrap: not installed"
end

function MovingTool.inputProblem(self, vehicle)
    if state.slotCount == 0 then return nil end
    return inputProblemReason(vehicle)
end

function MovingTool.load(self)
    installWrap()
    valueTypeWraps:wrapAll()
end

function MovingTool.wrapAtLoad(self)
    wraps:wrapAll()
    valueTypeWraps:wrapAll()
end

function MovingTool.reset(self)
    wraps:reset()
    valueTypeWraps:reset()
    sourceValueWraps:liftAll()
end

local OUTPUTS = { MovingTool, DriveSteering, DrivePedals }

local function isSlotNode(node)
    for index = 1, state.slotCount do
        if state.slots[index].node == node then return true end
    end
    return false
end

local function handleOf(node)
    local getParent = engine("getParent")
    if type(getParent) ~= "function" then return node, 0 end
    local handle, current, depth = node, node, 0
    for _ = 1, MAX_NESTING do
        local ok, parent = pcall(getParent, current)
        if not ok or parent == nil or parent == 0 then break end
        depth = depth + 1
        if isSlotNode(parent) then handle = parent end
        current = parent
    end
    return handle, depth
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
    joystick.pinNode = handle
    joystick.pinDepth = -1
    joystick.axisCount = 0
    joystick.noun = CAB_JOYSTICK
    state.byNode[handle] = joystick
    return joystick
end

local function isBelow(node, ancestor)
    local getParent = engine("getParent")
    if type(getParent) ~= "function" then return false end
    local current = node
    for _ = 1, MAX_NESTING do
        local ok, parent = pcall(getParent, current)
        if not ok or parent == nil or parent == 0 then return false end
        if parent == ancestor then return true end
        current = parent
    end
    return false
end

local function handTargetOf(vehicle, joystick)
    local enterable = vehicle.spec_enterable
    if type(enterable) ~= "table" then return nil end
    local byReference = enterable.characterTargetNodeReferenceToState
    if type(byReference) == "table" then
        for index = 1, joystick.axisCount do
            local states = byReference[joystick.axes[index].node]
            if type(states) == "table" then
                for _, entry in ipairs(states) do
                    if type(entry) == "table" and entry.node ~= nil and isBelow(entry.node, joystick.node) then return entry.node end
                end
            end
        end
    end
    local character = enterable.vehicleCharacter
    local targets = type(character) == "table" and character.ikChainTargets or nil
    if type(targets) ~= "table" then return nil end
    for _, chain in ipairs(HAND_CHAINS) do
        local target = targets[chain]
        if type(target) == "table" and target.targetNode ~= nil and isBelow(target.targetNode, joystick.node) then
            return target.targetNode
        end
    end
    return nil
end

local function distanceBetween(first, second)
    local getWorldTranslation = engine("getWorldTranslation")
    if type(getWorldTranslation) ~= "function" then return nil end
    local okFirst, ax, ay, az = pcall(getWorldTranslation, first)
    local okSecond, bx, by, bz = pcall(getWorldTranslation, second)
    if not okFirst or not okSecond or type(ax) ~= "number" or type(bx) ~= "number" then return nil end
    local dx, dy, dz = ax - bx, ay - by, az - bz
    return math.sqrt(dx * dx + dy * dy + dz * dz)
end

local function findGrabPoint(vehicle, joystick)
    local target = handTargetOf(vehicle, joystick)
    local offset = target ~= nil and distanceBetween(target, joystick.node) or nil
    if offset ~= nil and offset <= VRCompanion.CAB_CONTROLS_MAX_HANDLE_DISTANCE then return target, offset end
    return joystick.node, 0
end

local function grabPointFor(vehicle, joystick)
    local grab = state.grabPoints[joystick.node]
    if grab ~= nil then return grab end
    grab = {}
    grab.node, grab.offset = findGrabPoint(vehicle, joystick)
    state.grabPoints[joystick.node] = grab
    return grab
end

local function axisDirection(vehicle, node)
    local localToLocal = engine("localToLocal")
    if type(localToLocal) ~= "function" or not VRCompanion.nodeExists(vehicle.rootNode) then return nil end
    local okBase, bx, by, bz = pcall(localToLocal, node, vehicle.rootNode, 0, 0, 0)
    local okTip, tx, ty, tz = pcall(localToLocal, node, vehicle.rootNode, 0, 1, 0)
    if not okBase or not okTip or type(bx) ~= "number" or type(tx) ~= "number" then return nil end
    local dx, dy, dz = tx - bx, ty - by, tz - bz
    local length = math.sqrt(dx * dx + dy * dy + dz * dz)
    if length == 0 then return nil end
    return math.asin(math.min(1, math.abs(dy) / length)), dz / length
end

local function parentOf(node)
    local getParent = engine("getParent")
    if type(getParent) ~= "function" then return nil end
    local ok, parent = pcall(getParent, node)
    if not ok or parent == nil or parent == 0 then return nil end
    return parent
end

local function offsetFromPivot(node, below, world)
    local worldToLocal, getWorldTranslation = engine("worldToLocal"), engine("getWorldTranslation")
    if type(worldToLocal) ~= "function" or type(getWorldTranslation) ~= "function" then return nil end
    local frame = parentOf(below)
    if frame == nil then return nil end
    local okPivot, px, py, pz = pcall(getWorldTranslation, node)
    if not okPivot or type(px) ~= "number" then return nil end
    local okHand, x, y, z = pcall(worldToLocal, frame, world.x, world.y, world.z)
    local okBase, cx, cy, cz = pcall(worldToLocal, frame, px, py, pz)
    if not okHand or not okBase or type(x) ~= "number" or type(cx) ~= "number" then return nil end
    return x - cx, y - cy, z - cz
end

local function swingAbout(rotAxis, dx, dy, dz)
    if rotAxis == 1 then return math.atan2(dz, dy), math.sqrt(dy * dy + dz * dz) end
    if rotAxis == 2 then return math.atan2(-dz, dx), math.sqrt(dx * dx + dz * dz) end
    return math.atan2(dy, dx), math.sqrt(dx * dx + dy * dy)
end

function Output.swing(self, held, joystick, world)
    local dx, dy, dz = offsetFromPivot(joystick.node, joystick.node, world)
    if dx == nil then return nil end
    return swingAbout(held.rotAxis, dx, dy, dz)
end

Output.neutralAfterLeaving = false

local function visitSpeedDirection(dashboard, node)
    local tilted = dashboard.node
    if tilted ~= nil and (tilted == node or isBelow(node, tilted)) then return dashboard end
    return nil
end

local function classifySteeringNode(vehicle, wheel)
    local node = wheel.node
    local rotation = type(wheel.indoorRotation) == "number" and math.abs(wheel.indoorRotation) or nil
    if rotation == nil or rotation == 0 or rotation > VRCompanion.CAB_CONTROLS_DRIVE_JOYSTICK_MAX_ROTATION then
        return { steeringNode = node, isDrive = false }
    end
    local elevation = axisDirection(vehicle, node)
    if elevation == nil then return nil end
    if elevation > VRCompanion.CAB_CONTROLS_DRIVE_JOYSTICK_MAX_ELEVATION then return { steeringNode = node, isDrive = false } end
    local tiltDashboard = scanDashboards(vehicle, SPEED_DIRECTION_VALUE_TYPE, visitSpeedDirection, node)
    local tiltNode = tiltDashboard ~= nil and tiltDashboard.node or nil
    local forwardSign = 1
    if tiltNode ~= nil then
        local frame = parentOf(tiltNode)
        local frameElevation, forward
        if frame ~= nil then frameElevation, forward = axisDirection(vehicle, frame) end
        if frameElevation == nil then return nil end
        forwardSign = forward <= 0 and -1 or 1
    end
    local record = {
        steeringNode = node, isDrive = true, node = node, axisCount = 1, axes = { { node = node } },
        tiltNode = tiltNode, hasDriveAxis = tiltNode ~= nil, forwardSign = forwardSign,
        drawnDegrees = tiltDashboard ~= nil and drawnDegrees(tiltDashboard.minRot, tiltDashboard.maxRot) or nil,
    }
    record.grabNode, record.grabOffset = findGrabPoint(vehicle, record)
    return record
end

local function driveJoystickOf(vehicle)
    if type(vehicle) ~= "table" then return nil end
    local drivable = vehicle.spec_drivable
    local wheel = type(drivable) == "table" and drivable.steeringWheel or nil
    if type(wheel) ~= "table" or not VRCompanion.nodeExists(wheel.node) then return nil end
    local record = state.driveRecords[vehicle]
    if record == nil or record.steeringNode ~= wheel.node then
        record = classifySteeringNode(vehicle, wheel)
        state.driveRecords[vehicle] = record
    end
    if record ~= nil and record.isDrive then return record end
    return nil
end

function VRCompanion:findDriveJoystick(vehicle)
    return driveJoystickOf(vehicle)
end

local function instancePedalProblem(vehicle)
    for index = 1, #PEDAL_FUNCTIONS do
        local name = PEDAL_FUNCTIONS[index]
        local problem = VRCompanion.GameWraps.shapeProblem(vehicle[name], PEDAL_PARAMETERS, PEDAL_DESCRIBE)
        if problem ~= nil then return "the vehicle's " .. name .. ": " .. problem end
    end
    return nil
end

local function pedalInputProblem(vehicle)
    local problem = pedalWraps:problem()
    local checked = state.pedalCheck
    local accelerate, brake = vehicle[ACCELERATE_FUNCTION], vehicle[BRAKE_FUNCTION]
    if problem == nil and (checked.vehicle ~= vehicle or checked.accelerate ~= accelerate or checked.brake ~= brake) then
        checked.vehicle, checked.accelerate, checked.brake = vehicle, accelerate, brake
        pedalWraps:wrapAll()
        problem = pedalWraps:check()
        if problem == nil then
            problem = instancePedalProblem(vehicle)
            if problem ~= nil then pedalWraps:giveUp(problem) end
        end
    end
    if problem == nil then return nil end
    if state.pedalProblemFor ~= problem then
        state.pedalProblemFor = problem
        state.pedalProblemText = "driving is not supported (" .. problem .. ")"
    end
    return state.pedalProblemText
end

local function fillDriveEntry(drive)
    local entry = state.driveEntry
    local steer = entry.axes[1]
    entry.node, entry.pinNode, entry.pinDepth = drive.node, drive.node, 0
    entry.axisCount = 1
    entry.grabNode, entry.grabOffset = drive.grabNode, drive.grabOffset
    entry.why, entry.noun = nil, DRIVE_JOYSTICK
    entry.tiltNode = drive.tiltNode
    steer.output, steer.node, steer.rotAxis, steer.why, steer.drawnDegrees = DriveSteering, drive.node, TWIST_AXIS, nil, nil
    steer.minRot, steer.maxRot, steer.rangeAssumed = -1, 1, false
    return entry
end

DriveSteering.neutralAfterLeaving = true
DrivePedals.neutralAfterLeaving = true

function DriveSteering.discover(self, vehicle)
    local drive = driveJoystickOf(vehicle)
    state.currentDrive = drive
    if drive ~= nil then state.byNode[drive.node] = fillDriveEntry(drive) end
end

function DriveSteering.claim(self, hand, vehicle)
    return self:claimSteering(OWNER, hand, vehicle)
end

function DriveSteering.send(self, held)
    local value = nil
    if held.move ~= 0 then value = self:steeringValueForDeflection(held.vehicle, held.move) end
    held.value = value
    return self:sendSteering(OWNER, held.vehicle, value)
end

function DriveSteering.neutral(self, vehicle)
    self:sendSteering(OWNER, vehicle, 0)
    return nil
end

function DriveSteering.release(self, held)
    self:releaseSteering(OWNER, held.hand)
end

function DriveSteering.isAtEndStop(self, held)
    return math.abs(held.move) >= 1
end

function DriveSteering.name()
    return "steering"
end

function DrivePedals.discover(self, vehicle)
    local drive = state.currentDrive
    if drive == nil or not drive.hasDriveAxis then return end
    local entry = state.driveEntry
    local pedals = entry.axes[2]
    entry.axisCount = 2
    pedals.output, pedals.node, pedals.rotAxis = DrivePedals, drive.node, nil
    pedals.why = pedalInputProblem(vehicle)
    pedals.minRot, pedals.maxRot, pedals.rangeAssumed = -1, 1, false
    pedals.forwardSign = drive.forwardSign
    pedals.drawnDegrees = drive.drawnDegrees
end

function DrivePedals.begin(self, held)
    Output.begin(self, held)
    held.accelerator, held.brake, held.directionAskedFor, held.directionAskedAt = 0, 0, nil, 0
    pedalWraps:wrapInstance(held.vehicle, PEDAL_FUNCTIONS)
end

function DrivePedals.swing(self, held, joystick, world)
    local dx, dy, dz = offsetFromPivot(joystick.node, joystick.tiltNode, world)
    if dx == nil then return nil end
    local flat = math.sqrt(dx * dx + dz * dz)
    return held.slot.forwardSign * math.atan2(dy, flat), math.sqrt(flat * flat + dy * dy)
end

local function sendPedal(vehicle, name, value)
    state.sending = true
    local ok, failure = pcall(vehicle[name], vehicle, value)
    state.sending = false
    return ok, failure
end

local function selectedDirection(vehicle)
    local spec = vehicle.spec_motorized
    local motor = type(spec) == "table" and spec.motor or nil
    if type(motor) ~= "table" or type(motor.currentDirection) ~= "number" then return nil end
    return motor.currentDirection < 0 and -1 or 1
end

local function directionProblem(direction)
    local class = engine(DIRECTION_EVENT_CLASS)
    if type(class) ~= "table" or type(class.sendToServer) ~= "function" then
        return "the game's direction change event is missing"
    end
    if type(class[DIRECTION_EVENT_TYPES[direction]]) ~= "number" then
        return "the game's direction change event has no " .. DIRECTION_EVENT_TYPES[direction]
    end
    return nil
end

local function isManualDirectionChange(vehicle)
    return askVehicle(vehicle, "getIsManualDirectionChangeActive") == true
end

local function isStopped(vehicle)
    local speed = askVehicle(vehicle, "getLastSpeed")
    return type(speed) ~= "number" or math.abs(speed) < VRCompanion.CAB_CONTROLS_STOPPED_SPEED_KMH
end

local function requestDirection(self, held, vehicle, direction)
    local now = self:getCurrentTimeMs()
    if held.directionAskedFor == direction and now - held.directionAskedAt < self.CAB_CONTROLS_DIRECTION_RETRY_MS then
        return true
    end
    local class = engine(DIRECTION_EVENT_CLASS)
    local ok, failure = pcall(class.sendToServer, vehicle, class[DIRECTION_EVENT_TYPES[direction]])
    if ok then held.directionAskedFor, held.directionAskedAt = direction, now end
    return ok, failure
end

function DrivePedals.send(self, held)
    local move = held.move
    held.value = move
    held.accelerator, held.brake = 0, 0
    local vehicle = held.vehicle
    pedalWraps:wrapInstance(vehicle, PEDAL_FUNCTIONS)
    if move == 0 then return false end
    local wanted = move > 0 and 1 or -1
    local pedal = wanted > 0 and ACCELERATE_FUNCTION or BRAKE_FUNCTION
    local ok, failure = true, nil
    local current = selectedDirection(vehicle)
    if current ~= nil and isManualDirectionChange(vehicle) and directionProblem(wanted) == nil then
        if current == wanted then
            pedal = ACCELERATE_FUNCTION
        else
            pedal = BRAKE_FUNCTION
            if isStopped(vehicle) then ok, failure = requestDirection(self, held, vehicle, wanted) end
        end
    end
    local size = math.abs(move)
    if ok then ok, failure = sendPedal(vehicle, pedal, size) end
    if ok then
        held.failures = 0
        if pedal == ACCELERATE_FUNCTION then held.accelerator = size else held.brake = size end
        return false
    end
    held.failures = held.failures + 1
    if held.failures < self.CAB_CONTROLS_INPUT_FAILURES_BEFORE_GIVING_UP then return false end
    pedalWraps:giveUp("driving raised: " .. tostring(failure))
    return true
end

function DrivePedals.detail(self, held)
    local vehicle = held.vehicle
    local current = selectedDirection(vehicle)
    local text = "direction unknown"
    if current ~= nil then
        local manual = isManualDirectionChange(vehicle)
        text = string.format("direction %s selected (%s direction change)", current > 0 and "forward" or "reverse",
            manual and "manual" or "automatic")
        local problem = manual and directionProblem(1) or nil
        if problem ~= nil then text = text .. ", direction cannot be selected (" .. problem .. ")" end
    end
    return string.format("%s, accelerator %.2f, brake %.2f", text, held.accelerator or 0, held.brake or 0)
end

function DrivePedals.neutral(self, vehicle)
    for index = 1, #PEDAL_FUNCTIONS do
        local name = PEDAL_FUNCTIONS[index]
        if type(vehicle[name]) == "function" then sendPedal(vehicle, name, 0) end
    end
    return nil
end

function DrivePedals.release()
    pedalWraps:liftInstance()
end

function DrivePedals.name()
    return "drive"
end

function DrivePedals.wrapAtLoad()
    pedalWraps:wrapAll()
end

DrivePedals.load = DrivePedals.wrapAtLoad

function DrivePedals.reset()
    pedalWraps:reset()
end

local function isUnmatched(vehicle, slot)
    return slot.owner == vehicle and slot.tool == nil and not hasToolFor(vehicle, slot.axis)
end

local function isStickUnmatched(vehicle, joystick)
    for index = 1, joystick.axisCount do
        if not isUnmatched(vehicle, joystick.axes[index]) then return false end
    end
    return true
end

local function isToolTaken(vehicle, toolIndex)
    for index = 1, state.slotCount do
        local slot = state.slots[index]
        if slot.owner == vehicle and slot.toolIndex == toolIndex then return true end
    end
    return false
end

local function firstFreeTool(vehicle)
    local spec = vehicle.spec_cylindered
    if type(spec) ~= "table" or type(spec.movingTools) ~= "table" then return nil, nil end
    local easyArm = isEasyArmControlOn(vehicle)
    for index, tool in ipairs(spec.movingTools) do
        if tool.axis ~= nil and isPlayerControllable(spec, tool, easyArm) and not isToolTaken(vehicle, index) then
            return index, tool
        end
    end
    return nil, nil
end

local function pairUnmatchedSticks(vehicle)
    for index = 1, state.joystickCount do
        local joystick = state.joysticks[index]
        if isStickUnmatched(vehicle, joystick) then
            for axisIndex = 1, joystick.axisCount do
                local toolIndex, tool = firstFreeTool(vehicle)
                if tool == nil then break end
                local slot = joystick.axes[axisIndex]
                slot.toolIndex, slot.tool, slot.paired = toolIndex, tool, true
                slot.why = toolProblem(vehicle, tool)
            end
        end
    end
end

local function groupSlots(vehicle)
    for index = 1, state.slotCount do
        local slot = state.slots[index]
        local handle, depth = handleOf(slot.node)
        local joystick = joystickFor(handle)
        joystick.axisCount = joystick.axisCount + 1
        joystick.axes[joystick.axisCount] = slot
        if depth > joystick.pinDepth then joystick.pinNode, joystick.pinDepth = slot.node, depth end
    end
    pairUnmatchedSticks(vehicle)
    for index = 1, state.joystickCount do
        local joystick = state.joysticks[index]
        local grab = grabPointFor(vehicle, joystick)
        joystick.grabNode, joystick.grabOffset = grab.node, grab.offset
        joystick.why = joystick.axes[1].why
        for axisIndex = 1, joystick.axisCount do
            if joystick.axes[axisIndex].why == nil then
                joystick.why = nil
                break
            end
        end
    end
end

local function discoverJoysticks(self, vehicle)
    state.joystickCount = 0
    state.slotCount = 0
    clearTable(state.byNode)
    if state.grabPointsFor ~= vehicle then
        clearTable(state.grabPoints)
        state.grabPointsFor = vehicle
    end
    for _, output in ipairs(OUTPUTS) do output.discover(self, vehicle) end
    groupSlots(vehicle)
end

local function outputsProblem(self, vehicle)
    for _, output in ipairs(OUTPUTS) do
        local problem = output.inputProblem(self, vehicle)
        if problem ~= nil then return problem end
    end
    return nil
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

local function refreshJoysticks(self)
    local vehicle, reason = availability(self)
    if reason ~= nil then
        state.joystickCount = 0
        state.currentDrive = nil
        clearTable(state.byNode)
        return vehicle, reason
    end
    discoverJoysticks(self, vehicle)
    if state.joystickCount == 0 and state.currentDrive == nil then return vehicle, NO_JOYSTICKS end
    return vehicle, outputsProblem(self, vehicle)
end

local function locateHand(self, hand)
    state.scratch = state.scratch or {}
    local located, why = Grab.locateHand(self, hand, state.scratch)
    if located then return state.scratch end
    return nil, why
end

local function distanceTo(joystick, world)
    local getWorldTranslation = engine("getWorldTranslation")
    if type(getWorldTranslation) ~= "function" then return nil end
    local ok, x, y, z = pcall(getWorldTranslation, joystick.grabNode)
    if not ok or type(x) ~= "number" then return nil end
    local dx, dy, dz = world.x - x, world.y - y, world.z - z
    return math.sqrt(dx * dx + dy * dy + dz * dz)
end

local function deflectionFor(self, axis, delta)
    local deadzone = math.rad(self.cabControlsDeadzoneDegrees)
    local full = math.rad(fullDeflectionDegrees(self, axis))
    local size = math.abs(delta)
    if size <= deadzone then return 0 end
    local fraction = math.min(1, (size - deadzone) / (full - deadzone))
    local direction = (delta < 0 and -1 or 1) * (axis.maxRot > axis.minRot and 1 or -1)
    return direction * fraction
end

local function isHeldByOtherHand(hand, joystick)
    for _, other in ipairs(HANDS) do
        if other ~= hand and state.hands[other].holding and state.hands[other].node == joystick.node then return true end
    end
    return false
end

local function nounOf(joystick)
    return joystick ~= nil and joystick.noun or CAB_JOYSTICK
end

local function driveEntryFound()
    local drive = state.currentDrive
    if drive ~= nil and state.byNode[drive.node] == state.driveEntry then return state.driveEntry end
    return nil
end

local function refusalOf(hand, joystick, distance)
    local why = "is held by the other hand"
    if joystick.why ~= nil then why = "cannot be moved (" .. joystick.why .. ")" end
    return string.format("the nearest %s, %.2f m away, %s", nounOf(joystick), distance, why)
end

local function closerJoystick(joystick, world, hand, reach, best, bestDistance)
    if hand ~= nil and (joystick.why ~= nil or isHeldByOtherHand(hand, joystick)) then return best, bestDistance end
    local distance = distanceTo(joystick, world)
    if distance ~= nil and (reach == nil or distance <= reach) and (bestDistance == nil or distance < bestDistance) then
        return joystick, distance
    end
    return best, bestDistance
end

local function nearestJoystick(world, hand, reach)
    local best, bestDistance = nil, nil
    for index = 1, state.joystickCount do
        best, bestDistance = closerJoystick(state.joysticks[index], world, hand, reach, best, bestDistance)
    end
    local drive = driveEntryFound()
    if drive ~= nil then best, bestDistance = closerJoystick(drive, world, hand, reach, best, bestDistance) end
    return best, bestDistance
end

local function nearestGrabbable(self, hand, world)
    return nearestJoystick(world, hand, self.CAB_CONTROLS_GRAB_RADIUS)
end

local function pulseOnEndStop(self, hand, entry)
    local arrived = false
    for index = 1, entry.axisCount do
        local held = entry.axes[index]
        local atStop = held.output.isAtEndStop(self, held)
        if atStop and not held.atEndStop then arrived = true end
        held.atEndStop = atStop
    end
    if arrived then
        self:pulseHand(hand, self.CAB_CONTROLS_END_STOP_PULSE_MS, self.CAB_CONTROLS_END_STOP_PULSE_STRENGTH)
    end
end

local function clearHold(self, entry)
    for index = 1, entry.axisCount do
        local held = entry.axes[index]
        held.output.release(self, held)
    end
    entry.holding = false
    entry.node = nil
    entry.pin = nil
    entry.vehicle = nil
    entry.axisCount = 0
end

local function sendNeutral(self, vehicle, entry, held)
    local output = held.output
    if output.neutralAfterLeaving then return output.neutral(self, entry.vehicle, held) end
    if vehicle == nil or entry.vehicle ~= vehicle then return "the vehicle is no longer controlled" end
    if askVehicle(vehicle, "getIsEntered") == false then return "the vehicle is not entered" end
    return output.neutral(self, vehicle, held)
end

local function describeNeutrals(sent, total, firstNotSent)
    if sent == total and total > 0 then return "neutral sent" end
    if sent == 0 then return "nothing sent (" .. tostring(firstNotSent) .. ")" end
    return string.format("neutral sent to %d of %d axes, nothing sent to the rest (%s)", sent, total, tostring(firstNotSent))
end

local function logRelease(hand, noun, reason, outcome)
    local text = reason .. "; " .. outcome
    state.lastEnd[hand] = text
    print(string.format("[FS25_VR] Cab Controls: %s hand let go of the %s: %s", Grab.HAND_NAMES[hand], noun, text))
end

local function endHold(self, hand, vehicle, reason)
    local entry = state.hands[hand]
    if not entry.holding then return end
    local sent, firstNotSent = 0, nil
    for index = 1, entry.axisCount do
        local notSent = sendNeutral(self, vehicle, entry, entry.axes[index])
        if notSent == nil then sent = sent + 1 elseif firstNotSent == nil then firstNotSent = notSent end
    end
    logRelease(hand, entry.noun, reason, describeNeutrals(sent, entry.axisCount, firstNotSent))
    clearHold(self, entry)
end

local function endAllHolds(self, vehicle, reason)
    for _, hand in ipairs(HANDS) do endHold(self, hand, vehicle, reason) end
end

local function endHoldsUnavailable(self, vehicle, reason)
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
            endHold(self, hand, vehicle, text)
        end
    end
end

local function reportSqueeze(self, squeeze)
    local outcome
    local noun = nounOf(squeeze.joystick or squeeze.nearest)
    if not squeeze.inUse then
        outcome = "not taken: the hand has not moved in the last few seconds, so it is not in use"
    elseif not squeeze.located then
        outcome = "not taken: the hand is not located (" .. tostring(squeeze.why) .. ")"
    elseif squeeze.holdsWheel then
        outcome = "not taken: the hand holds the Steering Wheel"
    elseif squeeze.joystick ~= nil and squeeze.taken then
        outcome = string.format("taken (%.2f m from the joystick)", squeeze.distance)
    elseif squeeze.claimWhy ~= nil then
        outcome = "not taken: steering cannot be taken over (" .. tostring(squeeze.claimWhy) .. ")"
    elseif squeeze.joystick ~= nil then
        outcome = "not taken: its grip is held for a game binding"
    elseif squeeze.nearest ~= nil and squeeze.nearestDistance <= self.CAB_CONTROLS_GRAB_RADIUS then
        outcome = "not taken: " .. refusalOf(squeeze.hand, squeeze.nearest, squeeze.nearestDistance)
    elseif squeeze.nearest ~= nil then
        outcome = string.format("not taken: %.2f m from the nearest %s, reach is %.2f m", squeeze.nearestDistance, noun,
            self.CAB_CONTROLS_GRAB_RADIUS)
    else
        outcome = "not taken: there is no Cab Joystick"
    end
    print(string.format("[FS25_VR] Cab Controls: %s grip squeezed, %s %s", Grab.HAND_NAMES[squeeze.hand], noun, outcome))
end

local function beginHold(self, hand, joystick, vehicle, world)
    local entry = state.hands[hand]
    entry.holding = true
    entry.vehicle = vehicle
    entry.node = joystick.node
    entry.noun = nounOf(joystick)
    entry.pin = Grab.pin(joystick.pinNode, world)
    entry.axisCount = 0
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
            held.node, held.rotAxis, held.output = slot.node, slot.rotAxis, slot.output
            held.reference, held.tilt, held.move, held.value, held.slot = nil, 0, 0, nil, slot
            held.vehicle, held.hand = vehicle, hand
            slot.output.begin(self, held, slot)
            local angle, radial = slot.output.swing(self, held, joystick, world)
            if angle ~= nil and radial >= VRCompanion.CAB_CONTROLS_MIN_SWING_RADIUS then held.reference = angle end
        end
    end
    self:pulseHand(hand, self.CAB_CONTROLS_GRAB_PULSE_MS, self.CAB_CONTROLS_GRAB_PULSE_STRENGTH)
end

local function claimControls(self, hand, joystick, vehicle)
    for index = 1, joystick.axisCount do
        local slot = joystick.axes[index]
        if slot.why == nil then
            local claimed, why = slot.output.claim(self, hand, vehicle)
            if not claimed then return false, why end
        end
    end
    return true
end

local function tryGrab(self, hand, vehicle)
    local squeeze = state.squeeze
    squeeze.hand = hand
    squeeze.inUse = self:isHandInUse(hand)
    local world, why = locateHand(self, hand)
    squeeze.located, squeeze.why = world ~= nil, why
    squeeze.joystick, squeeze.distance, squeeze.nearest, squeeze.nearestDistance = nil, nil, nil, nil
    squeeze.holdsWheel, squeeze.taken, squeeze.claimWhy = false, false, nil
    if world ~= nil then
        squeeze.joystick, squeeze.distance = nearestGrabbable(self, hand, world)
        squeeze.nearest, squeeze.nearestDistance = nearestJoystick(world)
    end
    if squeeze.joystick ~= nil and self:isHandHoldingSteeringWheel(hand) == true then
        squeeze.joystick, squeeze.holdsWheel = nil, true
    end
    squeeze.taken = squeeze.inUse and squeeze.joystick ~= nil and Grab.reserveGrip(self, hand)
    if squeeze.taken then
        local claimed, why = claimControls(self, hand, squeeze.joystick, vehicle)
        if not claimed then squeeze.taken, squeeze.claimWhy = false, why end
    end
    reportSqueeze(self, squeeze)
    if squeeze.taken then beginHold(self, hand, squeeze.joystick, vehicle, world) end
end

local function reserveOnHover(self, hand)
    if not Grab.isHoverCandidate(self, hand, state.grips) then return end
    local world = locateHand(self, hand)
    if world == nil then return end
    local joystick = nearestGrabbable(self, hand, world)
    if joystick ~= nil then Grab.reserveGrip(self, hand) end
end

local function axisProblem(self, joystick, held)
    if joystick == nil then return "its dashboard is gone", nil end
    for index = 1, joystick.axisCount do
        local slot = joystick.axes[index]
        if slot.node == held.node and slot.rotAxis == held.rotAxis and slot.output == held.output then
            local problem = held.output.problem(self, slot, held)
            if problem ~= nil then return problem, nil end
            return nil, slot
        end
    end
    return "its dashboard is gone", nil
end

local function heldAxesProblem(self, entry, joystick)
    for index = 1, entry.axisCount do
        local held = entry.axes[index]
        local problem, slot = axisProblem(self, joystick, held)
        if problem ~= nil then return problem end
        held.slot = slot
    end
    return nil
end

local function holdEndReason(self, hand, entry, vehicle)
    if entry.vehicle ~= vehicle then return "the controlled vehicle changed" end
    if not state.grips[hand].tracked then return "the hand lost tracking" end
    if not state.grips[hand].gripDown then return "the grip was let go" end
    local problem = heldAxesProblem(self, entry, state.byNode[entry.node])
    if problem ~= nil then return problem end
    if not Grab.reserveGrip(self, hand) then return "the Virtual Gamepad took the grip" end
    local world, why = locateHand(self, hand)
    if world == nil then return "the hand is not located (" .. tostring(why) .. ")" end
    if Grab.isPulledAway(entry.pin, world, self.CAB_CONTROLS_PULL_AWAY_DISTANCE) then
        return string.format("the hand was pulled more than %.2f m away from where it took hold", self.CAB_CONTROLS_PULL_AWAY_DISTANCE)
    end
    return nil, world
end

local function updateHold(self, hand, vehicle)
    local entry = state.hands[hand]
    local ending, world = holdEndReason(self, hand, entry, vehicle)
    if ending ~= nil then
        endHold(self, hand, vehicle, ending)
        return false
    end
    local joystick = state.byNode[entry.node]
    for index = 1, entry.axisCount do
        local held = entry.axes[index]
        local angle, radial = held.output.swing(self, held, joystick, world)
        if angle ~= nil and radial >= self.CAB_CONTROLS_MIN_SWING_RADIUS then
            if held.reference == nil then held.reference = angle end
            held.tilt = Grab.wrapAngle(angle - held.reference)
            held.move = deflectionFor(self, held.slot, held.tilt)
        end
        if held.output.send(self, held) then return true end
    end
    pulseOnEndStop(self, hand, entry)
    return false
end

function VRCompanion:updateCabControls(dt)
    local grips = state.grips
    Grab.updateGrips(self, grips)
    local vehicle, reason = refreshJoysticks(self)
    Grab.reportAvailability("Cab Controls", state, reason)
    if reason ~= nil then
        endHoldsUnavailable(self, self:getControlledVehicle(), reason)
        return
    end
    for _, hand in ipairs(HANDS) do
        local entry = state.hands[hand]
        if entry.holding then
            if updateHold(self, hand, vehicle) then
                endHold(self, hand, vehicle, "the game stopped taking its input")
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
    if state.hands[hand] == nil then return nil end
    local _, reason = refreshJoysticks(self)
    if reason ~= nil then return nil end
    local world = locateHand(self, hand)
    if world == nil then return nil end
    local _, distance = nearestGrabbable(self, hand, world)
    return distance
end

function VRCompanion:getCabJoystickHandPose(hand)
    local entry = state.hands[hand]
    if entry == nil or not entry.holding then return nil end
    return Grab.pinInTheWorld(entry.pin)
end

function VRCompanion:isCabJoystickHeld()
    return Grab.anyHolding(state.hands)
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
    Grab.writeOnOffSetting(xmlFile, xml, SETTING_KEY_ENABLED, self.cabControlsEnabled == true)
end

function VRCompanion:loadCabControlsSetting(xmlFile, xml)
    local loaded = Grab.readOnOffSetting(xmlFile, xml, SETTING_KEY_ENABLED)
    if loaded ~= nil then
        self.cabControlsEnabled = loaded
    end
end

local ON_OFF_COMMAND = {
    name = "Cab Controls", verb = "are", console = "vrCabControls", setter = "setCabControlsEnabled",
    textKey = "vrCabControls_set", textFallback = "VR Cab Controls: %s (Saved)",
}

function VRCompanion:consoleCommandSetCabControls(arg)
    return Grab.consoleCommandOnOff(self, arg, ON_OFF_COMMAND, self.cabControlsEnabled == true)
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

local DEADZONE_SETTING = {
    label = "Cab Controls deadzone",
    usage = DEADZONE_USAGE,
    current = "cabControlsDeadzoneDegrees",
    default = "DEFAULT_CAB_CONTROLS_DEADZONE_DEGREES",
    change = function(self, degrees) return self:setCabControlsTilt(degrees, self.cabControlsFullDeflectionDegrees, true) end,
}

local FULL_DEFLECTION_SETTING = {
    label = "Cab Controls full deflection angle",
    usage = FULL_DEFLECTION_USAGE,
    current = "cabControlsFullDeflectionDegrees",
    default = "DEFAULT_CAB_CONTROLS_FULL_DEFLECTION_DEGREES",
    change = function(self, degrees) return self:setCabControlsTilt(self.cabControlsDeadzoneDegrees, degrees, true) end,
}

local function tiltCommand(self, arg, setting)
    if arg == nil or arg == "" then
        return string.format("%s is %.1f degrees. %s", setting.label, self[setting.current], setting.usage)
    end
    local requested
    if string.lower(tostring(arg)) == "default" then
        requested = self[setting.default]
    else
        requested = tonumber(arg)
        if requested == nil then return setting.usage end
    end
    local ok, problem = setting.change(self, requested)
    if not ok then return string.format("%s not changed: %s. %s", setting.label, problem, setting.usage) end
    print(string.format("[FS25_VR] %s set to: %.1f degrees", setting.label, requested))
    return string.format("%s set to: %.1f degrees (Saved)", setting.label, requested)
end

function VRCompanion:consoleCommandCabControlsDeadzone(arg)
    return tiltCommand(self, arg, DEADZONE_SETTING)
end

function VRCompanion:consoleCommandCabControlsFullDeflection(arg)
    return tiltCommand(self, arg, FULL_DEFLECTION_SETTING)
end

local function nodeName(node)
    local getName = engine("getName")
    if type(getName) == "function" then
        local ok, name = pcall(getName, node)
        if ok and type(name) == "string" then return name end
    end
    return tostring(node)
end

local function describeJoystick(index, joystick)
    local text = string.format("Cab Joystick %d: %s (node %s), %d %s", index, nodeName(joystick.node), tostring(joystick.node),
        joystick.axisCount, joystick.axisCount == 1 and "axis" or "axes")
    if joystick.grabNode ~= joystick.node then
        text = text .. string.format(", grab point %s, %.2f m from the pivot", nodeName(joystick.grabNode), joystick.grabOffset)
    end
    return text
end

function DriveSteering.diagnostic(self)
    local drive = state.currentDrive
    if drive == nil then return nil end
    local text = string.format("Drive Joystick: %s (node %s), axes: %s, grab point %s, %.2f m from the pivot", nodeName(drive.node),
        tostring(drive.node), drive.hasDriveAxis and "steering, drive" or "steering", nodeName(drive.grabNode), drive.grabOffset)
    local entry = state.driveEntry
    text = text .. string.format(", steering full input at %.1f degrees", fullDeflectionDegrees(self, entry.axes[1]))
    if drive.hasDriveAxis then
        local pedals = entry.axes[2]
        text = text .. string.format(", drive full input at %.1f degrees%s", fullDeflectionDegrees(self, pedals),
            drive.drawnDegrees == nil and " (the game's range is not readable)" or "")
        if pedals.why ~= nil then text = text .. " (drive not usable: " .. pedals.why .. ")" end
    end
    return text
end

local function describeHold(self, entry)
    local parts = {}
    for index = 1, entry.axisCount do
        local held = entry.axes[index]
        local detail = held.output.detail(self, held)
        table.insert(parts, string.format("%s tilt %.1f deg, sent %.2f%s", held.output.name(self, held), math.deg(held.tilt),
            held.value or 0, detail ~= nil and (", " .. detail) or ""))
    end
    return table.concat(parts, "; ")
end

local function describeHand(self, hand)
    local pose = self:getHandState(hand)
    local holding = state.hands[hand].holding and "holding" or "not holding"
    local world, why = locateHand(self, hand)
    local where
    if world == nil then
        where = "not located (" .. tostring(why) .. ")"
    else
        local nearest, distance = nearestJoystick(world)
        if nearest == nil then
            where = "no Cab Joystick to measure from"
        else
            where = string.format("%.2f m from the nearest %s (%s)%s", distance, nounOf(nearest), nodeName(nearest.node),
                distance <= self.CAB_CONTROLS_GRAB_RADIUS and ", in reach" or "")
        end
    end
    local entry = state.hands[hand]
    local sentText = ""
    if entry.holding and entry.axisCount > 0 then
        local joystick = state.byNode[entry.node]
        sentText = string.format(" %s (%s)", joystick ~= nil and nodeName(joystick.node) or tostring(entry.node),
            describeHold(self, entry))
    end
    local ended = state.lastEnd[hand] ~= nil and (", last hold ended: " .. state.lastEnd[hand]) or ""
    return string.format("%s hand: %s, grip %.2f, %s%s%s", Grab.HAND_LABELS[hand], where, pose.grip or 0, holding, sentText, ended)
end

local function joystickCandidate(self, hand, reason)
    if reason ~= nil then return nil, nil, reason end
    local world, why = locateHand(self, hand)
    if world == nil then return nil, nil, "the hand is not located (" .. tostring(why) .. ")" end
    local joystick, distance = nearestGrabbable(self, hand, world)
    if joystick ~= nil then return joystick, distance, nil end
    local nearest, nearestDistance = nearestJoystick(world)
    if nearest == nil then return nil, nil, "there is none" end
    if nearestDistance > self.CAB_CONTROLS_GRAB_RADIUS then
        return nil, nil, string.format("the nearest is %.2f m away, reach is %.2f m", nearestDistance, self.CAB_CONTROLS_GRAB_RADIUS)
    end
    return nil, nil, refusalOf(hand, nearest, nearestDistance)
end

local function wheelCandidate(self, hand)
    if type(self.getSteeringWheelGrabDistance) ~= "function" then return nil, "Wheel Grab is not loaded" end
    return self:getSteeringWheelGrabDistance(hand)
end

local function describeChoice(self, hand, reason)
    local name = Grab.HAND_LABELS[hand]
    if state.hands[hand].holding then return name .. " hand would take: nothing (it holds a " .. state.hands[hand].noun .. ")" end
    if self:isHandHoldingSteeringWheel(hand) == true then return name .. " hand would take: nothing (it holds the Steering Wheel)" end
    local joystick, joystickDistance, joystickWhy = joystickCandidate(self, hand, reason)
    local wheelDistance, wheelWhy = wheelCandidate(self, hand)
    local rim = wheelDistance ~= nil and string.format("%.2f m from the ring's centre line", wheelDistance) or nil
    local choice = Grab.chooseControl(wheelDistance, joystickDistance)
    local unused = self:isHandInUse(hand) and "" or ", but the hand has not moved in the last few seconds, so it is not in use"
    if choice == "joystick" then
        local over = rim ~= nil and (", nearer than the Steering Wheel at " .. rim) or ""
        return string.format("%s hand would take: %s %s (%.2f m%s)%s", name, nounOf(joystick), nodeName(joystick.node), joystickDistance, over, unused)
    end
    if choice == "wheel" then
        local over = joystick ~= nil and string.format(", nearer than the %s %s at %.2f m", nounOf(joystick), nodeName(joystick.node), joystickDistance) or ""
        return string.format("%s hand would take: the Steering Wheel (%s%s)%s", name, rim, over, unused)
    end
    return string.format("%s hand would take: nothing (the Steering Wheel: %s; Cab Joystick: %s)", name, tostring(wheelWhy), tostring(joystickWhy))
end

local function diagnosticFields(self)
    local vehicle = self:getControlledVehicle()
    local count = 0
    if vehicle ~= nil then
        discoverJoysticks(self, vehicle)
        count = state.joystickCount
    else
        state.joystickCount = 0
        state.currentDrive = nil
        clearTable(state.byNode)
    end
    local _, reason = availability(self)
    if reason == nil and count == 0 and state.currentDrive == nil then reason = NO_JOYSTICKS end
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
            table.insert(fields, "  " .. joystick.axes[axisIndex].output.describe(self, vehicle, joystick.axes[axisIndex]))
        end
    end
    table.insert(fields, describeHand(self, 0))
    table.insert(fields, describeHand(self, 1))
    table.insert(fields, describeChoice(self, 0, reason))
    table.insert(fields, describeChoice(self, 1, reason))
    for _, output in ipairs(OUTPUTS) do
        local field = output.diagnostic(self)
        if field ~= nil then table.insert(fields, field) end
    end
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
    for _, output in ipairs(OUTPUTS) do output.load(self) end
end

function VRCompanion:resetCabControls()
    endAllHolds(self, self:getControlledVehicle(), "the map was unloaded")
    for _, output in ipairs(OUTPUTS) do output.reset(self) end
    state = newState()
end

for _, output in ipairs(OUTPUTS) do output.wrapAtLoad(VRCompanion) end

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

VRCompanion = VRCompanion or {}

VRCompanion.DEFAULT_WHEEL_GRAB_ENABLED = true
VRCompanion.wheelGrabEnabled = VRCompanion.DEFAULT_WHEEL_GRAB_ENABLED

VRCompanion.DEFAULT_WHEEL_GRAB_GAIN = 1.0
VRCompanion.MIN_WHEEL_GRAB_GAIN = 0.5
VRCompanion.MAX_WHEEL_GRAB_GAIN = 3.0
VRCompanion.wheelGrabGain = VRCompanion.DEFAULT_WHEEL_GRAB_GAIN

VRCompanion.WHEEL_GRAB_RING_INNER = 0.10
VRCompanion.WHEEL_GRAB_RING_OUTER = 0.25
VRCompanion.WHEEL_GRAB_RING_HALF_THICKNESS = 0.15

VRCompanion.WHEEL_GRAB_RIM_MIN_RADIUS = 0.08
VRCompanion.WHEEL_GRAB_RIM_MAX_RADIUS = 0.40
VRCompanion.WHEEL_GRAB_RIM_MAX_AXIAL_OFFSET = 0.20
VRCompanion.WHEEL_GRAB_RIM_MAX_OFF_AXIS = 0.10
VRCompanion.WHEEL_GRAB_RIM_HUB_RADIUS = 0.06
VRCompanion.WHEEL_GRAB_RIM_INNER_FRACTION = 0.5
VRCompanion.WHEEL_GRAB_RIM_OUTER_MARGIN = 0.05

VRCompanion.WHEEL_GRAB_PULL_AWAY_DISTANCE = 0.30

VRCompanion.WHEEL_GRAB_GRAB_PULSE_MS = 30
VRCompanion.WHEEL_GRAB_GRAB_PULSE_STRENGTH = 0.4
VRCompanion.WHEEL_GRAB_FULL_LOCK_PULSE_MS = 70
VRCompanion.WHEEL_GRAB_FULL_LOCK_PULSE_STRENGTH = 0.8

VRCompanion.STEERING_FAILURES_BEFORE_GIVING_UP = 3
VRCompanion.STEERING_OWNER_WHEEL_GRAB = "wheelGrab"
VRCompanion.STEERING_OWNER_CAB_CONTROLS = "cabControls"

local HANDS = { 0, 1 }
local WHEEL_GRAB_OWNER = VRCompanion.STEERING_OWNER_WHEEL_GRAB

local ONE_TO_ONE = 1.0

local function parseGain(self, value)
    return VRCompanion.parseFiniteNumber(value, self.MIN_WHEEL_GRAB_GAIN, self.MAX_WHEEL_GRAB_GAIN)
end

local function activeGain(self)
    return parseGain(self, self.wheelGrabGain) or self.DEFAULT_WHEEL_GRAB_GAIN
end

local function newState()
    return {
        hands = {
            [0] = { holding = false, angle = 0 },
            [1] = { holding = false, angle = 0 },
        },
        grips = VRCompanion.Grab.newGrips(),
        vehicle = nil,
        wheelNode = nil,
        direction = nil,
        target = 0,          -- the target angle of the Steering Wheel (radians, unwrapped) while held
        steering = { owner = nil, vehicle = nil, hands = { [0] = false, [1] = false } },
        sending = false,
        reason = "not updated yet",
        reported = nil,
        scratch = nil,
        sent = nil,
        atFullLock = false,
        sendFailures = 0,
        rims = setmetatable({}, { __mode = "k" }),
    }
end

local state = newState()

local engine = VRCompanion.getEngineGlobal
local Grab = VRCompanion.Grab
local askVehicle = Grab.askVehicle

local function isNode(node)
    return node ~= nil and node ~= 0
end

local STEERING_FUNCTION = "setSteeringInput"

local STEERING_SWITCHES = {
    [WHEEL_GRAB_OWNER] = "wheelGrabEnabled",
    [VRCompanion.STEERING_OWNER_CAB_CONTROLS] = "cabControlsEnabled",
}

local function isHeldIn(vehicle)
    local claim = state.steering
    return vehicle ~= nil and claim.vehicle == vehicle and claim.owner ~= nil and not state.sending
        and VRCompanion[STEERING_SWITCHES[claim.owner]] ~= false and VRCompanion.motionControllersEnabled ~= false
end

local function makeWrapper(original)
    return function(vehicle, inputValue, isAnalog, deviceCategory, ...)
        if isHeldIn(vehicle) then return end
        return original(vehicle, inputValue, isAnalog, deviceCategory, ...)
    end
end

local STEERING_PARAMETERS = 4  -- (vehicle, inputValue, isAnalog, deviceCategory)
local STEERING_DESCRIBE = "(vehicle, value, isAnalog, deviceCategory)"
local wraps = VRCompanion.GameWraps.newSet({
    owner = WHEEL_GRAB_OWNER,
    giveUp = "Wheel Grab disabled: %s. Steering from the keyboard, a gamepad or a Wheel Peripheral is unchanged.",
    functions = {
        [STEERING_FUNCTION] = {
            class = "Drivable", parameters = STEERING_PARAMETERS, describe = STEERING_DESCRIBE, make = makeWrapper,
            missingClass = "Drivable is missing",
        },
    },
})

local function wrapClass()
    wraps:wrapAll()
end

local function unwrapInstance()
    wraps:liftInstance()
end

local INSTANCE_FUNCTIONS = { STEERING_FUNCTION }

local function wrapInstance(vehicle)
    wraps:wrapInstance(vehicle, INSTANCE_FUNCTIONS)
end

local function steeringInputProblem(vehicle)
    if wraps:problem() ~= nil then return wraps:problem() end
    wrapClass()
    local problem = wraps:check()
    if problem ~= nil then return problem end
    local instanceProblem = VRCompanion.GameWraps.shapeProblem(vehicle[STEERING_FUNCTION], STEERING_PARAMETERS, STEERING_DESCRIBE)
    if instanceProblem ~= nil then
        problem = "the vehicle's " .. STEERING_FUNCTION .. ": " .. instanceProblem
        wraps:giveUp(problem)
    end
    return problem
end

local function endClaim()
    local claim = state.steering
    claim.owner, claim.vehicle = nil, nil
    claim.hands[0], claim.hands[1] = false, false
    state.sendFailures = 0
    unwrapInstance()
end

local function claimSteering(owner, hand, vehicle)
    local claim = state.steering
    if STEERING_SWITCHES[owner] == nil then return false, "unknown owner " .. tostring(owner) end
    if hand ~= 0 and hand ~= 1 then return false, "unknown hand " .. tostring(hand) end
    if type(vehicle) ~= "table" then return false, "no vehicle" end
    if claim.owner ~= nil and (claim.owner ~= owner or claim.vehicle ~= vehicle) then
        return false, "steering is claimed by " .. claim.owner
    end
    local problem = steeringInputProblem(vehicle)
    if problem ~= nil then return false, problem end
    claim.owner, claim.vehicle = owner, vehicle
    claim.hands[hand] = true
    wrapInstance(vehicle)
    return true
end

local function releaseSteering(owner, hand)
    local claim = state.steering
    if claim.owner ~= owner or claim.hands[hand] == nil then return end
    claim.hands[hand] = false
    if not (claim.hands[0] or claim.hands[1]) then endClaim() end
end

local function liftInstanceUnlessClaimed()
    if state.steering.owner == nil then unwrapInstance() end
end

local function sendSteering(owner, vehicle, value)
    local claim = state.steering
    if claim.owner ~= owner or claim.vehicle ~= vehicle then return false end
    wrapInstance(vehicle)
    if value == nil then return false end
    state.sending = true
    local ok, failure = pcall(vehicle.setSteeringInput, vehicle, value, true, engine("InputDevice").CATEGORY.WHEEL)
    state.sending = false
    if ok then
        state.sendFailures = 0
        return false
    end
    state.sendFailures = state.sendFailures + 1
    if state.sendFailures < VRCompanion.STEERING_FAILURES_BEFORE_GIVING_UP then return false end
    wraps:giveUp("setSteeringInput raised: " .. tostring(failure))
    endClaim()
    return true
end

function VRCompanion:claimSteering(owner, hand, vehicle)
    return claimSteering(owner, hand, vehicle)
end

function VRCompanion:releaseSteering(owner, hand)
    releaseSteering(owner, hand)
end

function VRCompanion:sendSteering(owner, vehicle, value)
    return sendSteering(owner, vehicle, value)
end

wrapClass()

local function steeringWheelOf(vehicle)
    local direction = 1
    local wheel = vehicle.spec_drivable and vehicle.spec_drivable.steeringWheel or nil
    local reverse = vehicle.spec_reverseDriving
    if reverse ~= nil and reverse.isReverseDriving then
        direction = -1
        if reverse.steeringWheel ~= nil then wheel = reverse.steeringWheel end
    end
    local crab = vehicle.spec_crabSteering
    if crab ~= nil and crab.hasSteeringModes and crab.steeringModes ~= nil then
        local mode = crab.steeringModes[crab.state]
        if mode ~= nil and mode.steeringWheel ~= nil then wheel = mode.steeringWheel end
    end
    if wheel == nil or not isNode(wheel.node) then return nil end
    return wheel, direction
end

local function actualAngle(vehicle, wheel, direction)
    return (vehicle.rotatedTime or 0) * (wheel.indoorRotation or 0) * direction
end

local function angleLimits(vehicle, wheel, direction)
    local a = (vehicle.minRotTime or 0) * (wheel.indoorRotation or 0) * direction
    local b = (vehicle.maxRotTime or 0) * (wheel.indoorRotation or 0) * direction
    if a <= b then return a, b end
    return b, a
end

local function steeringValue(vehicle, wheel, direction, angle)
    local rotation = (wheel.indoorRotation or 0) * direction
    if rotation == 0 then return nil end
    local rotatedTime = angle / rotation
    local steeringDirection = 1
    if type(vehicle.getSteeringDirection) == "function" then
        local ok, answer = pcall(vehicle.getSteeringDirection, vehicle)
        if not ok or type(answer) ~= "number" then return nil end
        steeringDirection = answer
    end
    if math.abs(steeringDirection) < 0.05 then return nil end
    local span = rotatedTime >= 0 and (vehicle.maxRotTime or 0) or (vehicle.minRotTime or 0)
    if span == 0 then return nil end
    local value = rotatedTime / (span * steeringDirection)
    if rotatedTime >= 0 then value = -value end
    return math.max(-1, math.min(1, value))
end

function VRCompanion:steeringValueForDeflection(vehicle, deflection)
    local wheel, direction = steeringWheelOf(vehicle)
    if wheel == nil then return nil end
    local low, high = angleLimits(vehicle, wheel, direction)
    local angle = deflection >= 0 and deflection * high or -deflection * low
    local value = steeringValue(vehicle, wheel, direction, angle)
    if value == 0 then return 0 end
    return value
end

local function hasDriveJoystick(self, vehicle)
    return type(self.findDriveJoystick) == "function" and self:findDriveJoystick(vehicle) ~= nil
end

local function findSteeringWheel(self)
    if self.wheelGrabEnabled == false then return nil, nil, nil, "Wheel Grab is off" end
    if self.motionControllersEnabled == false then return nil, nil, nil, "Motion Controllers are off" end
    if self:doesMenuTakeInput() then return nil, nil, nil, "a menu is open" end
    if self.is2DViewActive == true then return nil, nil, nil, "2D Floating Window Mode is on" end
    local vehicle = self:getControlledVehicle()
    if vehicle == nil then return nil, nil, nil, "not driving a vehicle" end
    local camera = self:getVehicleActiveCamera(vehicle)
    if camera == nil or camera.isInside ~= true or camera.isPassengerCamera == true then
        return vehicle, nil, nil, "not in the in-cab camera"
    end
    local wheel, direction = steeringWheelOf(vehicle)
    if wheel == nil then return vehicle, nil, nil, "the vehicle has no Steering Wheel" end
    if hasDriveJoystick(self, vehicle) then return vehicle, nil, nil, "the vehicle steers with a Drive Joystick" end
    if engine("InputDevice") == nil or engine("InputDevice").CATEGORY == nil or engine("InputDevice").CATEGORY.WHEEL == nil then
        return vehicle, nil, nil, "the vehicle takes no steering input"
    end
    local problem = steeringInputProblem(vehicle)
    if problem ~= nil then return vehicle, nil, nil, "steering input is not supported (" .. problem .. ")" end
    if askVehicle(vehicle, "getIsEntered") == false then
        return vehicle, nil, nil, "the vehicle is not entered"
    end
    if askVehicle(vehicle, "getIsAIActive") == true then
        return vehicle, nil, nil, "a hired helper is driving"
    end
    if askVehicle(vehicle, "getIsPlayerVehicleControlAllowed") == false then
        return vehicle, nil, nil, "steering the vehicle is not allowed right now"
    end
    if askVehicle(vehicle, "getIsPowered") == false then
        return vehicle, nil, nil, "the vehicle is not powered"
    end
    return vehicle, wheel, direction, nil
end

local MEASURE_FUNCTIONS = { "getParent", "worldToLocal", "getTranslation" }
local MISSING_NODE = "the Steering Wheel node does not exist"
local NODE_MISSING_RIM = { reason = MISSING_NODE }

local function measureHand(self, hand, wheel)
    state.scratch = state.scratch or {}
    local ok, why = Grab.locateHand(self, hand, state.scratch)
    if not ok then return nil, why end
    for _, name in ipairs(MEASURE_FUNCTIONS) do
        if type(engine(name)) ~= "function" then return nil, name .. " is not available" end
    end
    if wheel.node == nil or wheel.node == 0 then return nil, "the Steering Wheel node is missing" end
    if not VRCompanion.nodeExists(wheel.node) then return nil, MISSING_NODE end
    local getParent, worldToLocal, getTranslation = engine("getParent"), engine("worldToLocal"), engine("getTranslation")
    local okParent, parent = pcall(getParent, wheel.node)
    if not okParent or parent == nil or parent == 0 then return nil, "the Steering Wheel node has no parent" end
    local okLocal, x, y, z = pcall(worldToLocal, parent, state.scratch.x, state.scratch.y, state.scratch.z)
    local okTrans, cx, cy, cz = pcall(getTranslation, wheel.node)
    if not okLocal or not okTrans or type(x) ~= "number" or type(cx) ~= "number" then
        return nil, "the Steering Wheel node transform failed"
    end
    local dx, dy, dz = x - cx, y - cy, z - cz
    return math.atan2(-dz, dx), math.sqrt(dx * dx + dz * dz), dy
end

local SPHERE_FUNCTIONS = { "getShapeBoundingSphere", "getShapeGeometryBoundingSphere" }
local MAX_SHAPE_DEPTH = 3
local NO_MEASURING_FUNCTION = "the engine offers no measuring function"

local function collectShapes(node, depth, shapes)
    local getHasClassId, classIds = engine("getHasClassId"), engine("ClassIds")
    if type(getHasClassId) ~= "function" or type(classIds) ~= "table" or classIds.SHAPE == nil then
        table.insert(shapes, node)
        return
    end
    if getHasClassId(node, classIds.SHAPE) == true then table.insert(shapes, node) end
    local getNumOfChildren, getChildAt = engine("getNumOfChildren"), engine("getChildAt")
    if depth >= MAX_SHAPE_DEPTH or type(getNumOfChildren) ~= "function" or type(getChildAt) ~= "function" then return end
    for index = 0, getNumOfChildren(node) - 1 do
        collectShapes(getChildAt(node, index), depth + 1, shapes)
    end
end

local function allFinite(...)
    for index = 1, select("#", ...) do
        if not VRCompanion.isFiniteNumber((select(index, ...))) then return false end
    end
    return true
end

local function sphereInNode(query, shape, node)
    local x, y, z, radius = query(shape)
    if not allFinite(x, y, z, radius) or radius <= 0 then return nil end
    if shape ~= node then
        local localToLocal = engine("localToLocal")
        if type(localToLocal) ~= "function" then return nil end
        local localX, localY, localZ = localToLocal(shape, node, x, y, z)
        if not allFinite(localX, localY, localZ) then return nil end
        x, y, z = localX, localY, localZ
    end
    return y, radius, math.sqrt(x * x + z * z)
end

local function measureRim(self, node)
    local query
    for _, name in ipairs(SPHERE_FUNCTIONS) do
        if type(engine(name)) == "function" then
            query = engine(name)
            break
        end
    end
    if query == nil then return nil, NO_MEASURING_FUNCTION end
    local shapes = {}
    local ok, failure = pcall(collectShapes, node, 0, shapes)
    if not ok then return nil, "a query raised (" .. tostring(failure) .. ")" end
    if #shapes == 0 then return nil, "the Steering Wheel and its children have no shape" end
    local axial, radius, offAxis
    for _, shape in ipairs(shapes) do
        local okSphere, shapeAxial, shapeRadius, shapeOffAxis = pcall(sphereInNode, query, shape, node)
        if not okSphere then return nil, "a query raised (" .. tostring(shapeAxial) .. ")" end
        if shapeAxial ~= nil and (radius == nil or shapeRadius > radius) then
            axial, radius, offAxis = shapeAxial, shapeRadius, shapeOffAxis
        end
    end
    if radius == nil then return nil, "the bounds are degenerate" end
    if offAxis > self.WHEEL_GRAB_RIM_MAX_OFF_AXIS then
        return nil, string.format("the bounds are centred %.2f m off the axis, the limit is %.2f m", offAxis,
            self.WHEEL_GRAB_RIM_MAX_OFF_AXIS)
    end
    if radius < self.WHEEL_GRAB_RIM_MIN_RADIUS or radius > self.WHEEL_GRAB_RIM_MAX_RADIUS then
        return nil, string.format("the rim radius %.2f m is outside the limits %.2f to %.2f m", radius,
            self.WHEEL_GRAB_RIM_MIN_RADIUS, self.WHEEL_GRAB_RIM_MAX_RADIUS)
    end
    if math.abs(axial) > self.WHEEL_GRAB_RIM_MAX_AXIAL_OFFSET then
        return nil, string.format("the axial offset %.2f m is outside the limits of %.2f m either side",
            axial, self.WHEEL_GRAB_RIM_MAX_AXIAL_OFFSET)
    end
    return { radius = radius, axial = axial }
end

local function rimOf(self, vehicle, wheel)
    if not VRCompanion.nodeExists(wheel.node) then return NODE_MISSING_RIM end
    local perVehicle = state.rims[vehicle]
    if perVehicle == nil then
        perVehicle = {}
        state.rims[vehicle] = perVehicle
    end
    local rim = perVehicle[wheel.node]
    if rim == nil then
        local measured, reason = measureRim(self, wheel.node)
        rim = measured or { reason = reason }
        perVehicle[wheel.node] = rim
    end
    return rim
end

local function ringOf(self, rim)
    if rim.radius == nil then
        return self.WHEEL_GRAB_RING_INNER, self.WHEEL_GRAB_RING_OUTER, self.WHEEL_GRAB_RING_HALF_THICKNESS, 0
    end
    return math.max(self.WHEEL_GRAB_RIM_HUB_RADIUS, rim.radius * self.WHEEL_GRAB_RIM_INNER_FRACTION),
        rim.radius + self.WHEEL_GRAB_RIM_OUTER_MARGIN, self.WHEEL_GRAB_RING_HALF_THICKNESS, rim.axial
end

local function ringDistance(self, rim, radial, axial)
    local inner, outer, halfThickness, plane = ringOf(self, rim)
    local along = math.max(inner - radial, radial - outer, 0)
    local across = math.max(math.abs(axial - plane) - halfThickness, 0)
    return math.sqrt(along * along + across * across)
end

local function distanceToCircle(radial, axial, circleRadius, plane)
    local across, up = radial - circleRadius, axial - plane
    return math.sqrt(across * across + up * up)
end

local function centreDistance(self, rim, radial, axial)
    local inner, outer, _, plane = ringOf(self, rim)
    return distanceToCircle(radial, axial, (inner + outer) / 2, plane)
end

local function distanceToRim(self, rim, radial, axial)
    if rim.radius == nil then return centreDistance(self, rim, radial, axial) end
    return distanceToCircle(radial, axial, rim.radius, rim.axial)
end

local function pullAwayDistance(self, hand, rim, radial, axial)
    if activeGain(self) == ONE_TO_ONE then
        return Grab.distanceToPin(state.hands[hand].pin, state.scratch), "its pinned point"
    end
    return distanceToRim(self, rim, radial, axial), "the rim"
end

local function nearerJoystickDistance(self, hand, rim, radial, axial)
    if type(self.getCabJoystickGrabDistance) ~= "function" then return nil end
    local distance = self:getCabJoystickGrabDistance(hand)
    if distance ~= nil and Grab.chooseControl(centreDistance(self, rim, radial, axial), distance) == "joystick" then
        return distance
    end
    return nil
end

local function releaseHand(hand)
    local entry = state.hands[hand]
    entry.holding = false
    entry.pin = nil
    releaseSteering(WHEEL_GRAB_OWNER, hand)
end

local function reportSqueeze(self, hand, rim, inUse, angle, radial, axial, joystickDistance, holdsJoystick, claimedByAnother)
    local outcome
    if not inUse then
        outcome = "not taken: the hand has not moved in the last few seconds, so it is not in use"
    elseif angle == nil then
        outcome = "not taken: the hand is not located (" .. tostring(radial) .. ")"
    elseif holdsJoystick then
        outcome = "not taken: the hand holds a Cab Joystick or a Drive Joystick"
    else
        local distance = ringDistance(self, rim, radial, axial)
        if claimedByAnother and distance == 0 then
            outcome = "not taken: another control holds the steering"
        elseif distance == 0 and joystickDistance ~= nil then
            outcome = string.format("not taken: a Cab Joystick is nearer (%.2f m, the ring's centre line is %.2f m)",
                joystickDistance, centreDistance(self, rim, radial, axial))
        elseif distance == 0 then
            outcome = "taken"
        else
            outcome = string.format("not taken: %.2f m from the ring", distance)
        end
    end
    local where = ""
    if angle ~= nil then
        where = string.format(" (%.2f m from the axis, %.2f m from the plane)", radial, axial)
    end
    print(string.format("[FS25_VR] Wheel Grab: %s grip squeezed, Steering Wheel %s%s", Grab.HAND_NAMES[hand], outcome, where))
end

function VRCompanion:updateWheelGrab(dt)
    local grips = state.grips
    Grab.updateGrips(self, grips)
    local vehicle, wheel, direction, reason = findSteeringWheel(self)
    Grab.reportAvailability("Wheel Grab", state, reason)
    if wheel == nil or (state.vehicle ~= nil and (state.vehicle ~= vehicle or state.wheelNode ~= wheel.node or state.direction ~= direction)) then
        for _, hand in ipairs(HANDS) do releaseHand(hand) end
    end
    if not Grab.anyHolding(state.hands) then
        state.vehicle, state.wheelNode, state.direction, state.sent, state.atFullLock = nil, nil, nil, nil, false
    end
    if wheel == nil then
        liftInstanceUnlessClaimed()
        return
    end

    local low, high = angleLimits(vehicle, wheel, direction)
    local rim = rimOf(self, vehicle, wheel)
    local sum, count = 0, 0
    for _, hand in ipairs(HANDS) do
        local entry = state.hands[hand]
        if entry.holding and not grips[hand].gripDown then releaseHand(hand) end
        if entry.holding then
            if not Grab.reserveGrip(self, hand) then
                releaseHand(hand)
            else
                local angle, radial, axial = measureHand(self, hand, wheel)
                if angle == nil then
                    releaseHand(hand)
                else
                    local away = pullAwayDistance(self, hand, rim, radial, axial)
                    if Grab.isFartherThan(away, self.WHEEL_GRAB_PULL_AWAY_DISTANCE) then
                        releaseHand(hand)
                    else
                        sum = sum + Grab.wrapAngle(angle - entry.angle)
                        count = count + 1
                        entry.angle = angle
                    end
                end
            end
        elseif grips[hand].pressed then
            local inUse = self:isHandInUse(hand)
            local angle, radial, axial = measureHand(self, hand, wheel)
            local atRim = inUse and angle ~= nil and ringDistance(self, rim, radial, axial) == 0
            local holdsJoystick = self:isHandHoldingCabJoystick(hand) == true
            local joystickDistance = atRim and not holdsJoystick and nearerJoystickDistance(self, hand, rim, radial, axial) or nil
            local steeringClaimedByAnother = state.steering.owner ~= nil and state.steering.owner ~= WHEEL_GRAB_OWNER
            local mayGrab = atRim and not holdsJoystick and joystickDistance == nil and not steeringClaimedByAnother
                and Grab.reserveGrip(self, hand)
            reportSqueeze(self, hand, rim, inUse, angle, radial, axial, joystickDistance, holdsJoystick, steeringClaimedByAnother)
            if mayGrab and claimSteering(WHEEL_GRAB_OWNER, hand, vehicle) then
                if not Grab.anyHolding(state.hands) then
                    state.target = actualAngle(vehicle, wheel, direction)
                    state.atFullLock = state.target <= low or state.target >= high
                    state.vehicle, state.wheelNode, state.direction = vehicle, wheel.node, direction
                end
                entry.holding = true
                entry.angle = angle
                entry.pin = Grab.pin(wheel.node, state.scratch)
                self:pulseHand(hand, self.WHEEL_GRAB_GRAB_PULSE_MS, self.WHEEL_GRAB_GRAB_PULSE_STRENGTH)
            end
        elseif Grab.isHoverCandidate(self, hand, grips) then
            local angle, radial, axial = measureHand(self, hand, wheel)
            if angle ~= nil and ringDistance(self, rim, radial, axial) == 0 then
                Grab.reserveGrip(self, hand)
            end
        end
    end
    if not Grab.anyHolding(state.hands) then
        state.vehicle, state.wheelNode, state.direction, state.sent, state.atFullLock = nil, nil, nil, nil, false
        liftInstanceUnlessClaimed()
        return
    end

    local wasAtFullLock = state.atFullLock
    if count > 0 then
        state.target = state.target + activeGain(self) * sum / count
    end
    state.target = math.max(low, math.min(high, state.target))
    state.atFullLock = state.target <= low or state.target >= high
    if state.atFullLock and not wasAtFullLock then
        for _, hand in ipairs(HANDS) do
            if state.hands[hand].holding then
                self:pulseHand(hand, self.WHEEL_GRAB_FULL_LOCK_PULSE_MS, self.WHEEL_GRAB_FULL_LOCK_PULSE_STRENGTH)
            end
        end
    end
    local value = steeringValue(vehicle, wheel, direction, state.target)
    state.sent = value
    if sendSteering(WHEEL_GRAB_OWNER, vehicle, value) then
        for _, hand in ipairs(HANDS) do releaseHand(hand) end
        state.vehicle, state.wheelNode, state.direction, state.sent, state.atFullLock = nil, nil, nil, nil, false
    end
end

function VRCompanion:isHandHoldingSteeringWheel(hand)
    local entry = state.hands[hand]
    return entry ~= nil and entry.holding
end

function VRCompanion:getWheelGrabHandPose(hand)
    local entry = state.hands[hand]
    if entry == nil or not entry.holding then return nil end
    return Grab.pinInTheWorld(entry.pin)
end

function VRCompanion:getSteeringWheelGrabDistance(hand)
    local vehicle, wheel, _, reason = findSteeringWheel(self)
    if wheel == nil then return nil, reason end
    local angle, radial, axial = measureHand(self, hand, wheel)
    if angle == nil then return nil, "the hand is not located (" .. tostring(radial) .. ")" end
    local rim = rimOf(self, vehicle, wheel)
    local outside = ringDistance(self, rim, radial, axial)
    if outside > 0 then return nil, string.format("the hand is %.2f m from the ring", outside) end
    return centreDistance(self, rim, radial, axial)
end

function VRCompanion:isSteeringWheelHeld()
    return Grab.anyHolding(state.hands)
end

function VRCompanion:isWheelGrabAvailable()
    return state.reason == nil, state.reason
end

local SETTING_KEY_ENABLED = "vrSettings.wheelGrab"

function VRCompanion:setWheelGrabEnabled(enabled, save)
    self.wheelGrabEnabled = (enabled ~= false)
    if save then
        self:saveConfiguration()
    end
end

function VRCompanion:saveWheelGrabSetting(xmlFile, xml)
    Grab.writeOnOffSetting(xmlFile, xml, SETTING_KEY_ENABLED, self.wheelGrabEnabled ~= false)
end

function VRCompanion:loadWheelGrabSetting(xmlFile, xml)
    local loaded = Grab.readOnOffSetting(xmlFile, xml, SETTING_KEY_ENABLED)
    if loaded ~= nil then
        self.wheelGrabEnabled = loaded
    end
end

local SETTING_KEY_GAIN = "vrSettings.wheelGrabGain"
local GAIN_USAGE = "Usage: vrWheelGrabGain [<gain> | reset] (0.5 to 3.0, saved, 1.0 turns the Steering Wheel exactly as far as the hands)"

function VRCompanion:setWheelGrabGain(gain, save)
    gain = parseGain(self, gain)
    if gain == nil then return false end
    self.wheelGrabGain = gain
    if save then
        self:saveConfiguration()
    end
    return true
end

function VRCompanion:saveWheelGrabGainSetting(xmlFile, xml)
    if type(xml.setFloat) == "function" then
        xml.setFloat(xmlFile, SETTING_KEY_GAIN, activeGain(self))
    end
end

function VRCompanion:loadWheelGrabGainSetting(xmlFile, xml)
    if type(xml.getFloat) ~= "function" then return end
    local loaded = parseGain(self, xml.getFloat(xmlFile, SETTING_KEY_GAIN))
    if loaded ~= nil then
        self.wheelGrabGain = loaded
    end
end

function VRCompanion:consoleCommandWheelGrabGain(arg)
    if arg == nil or arg == "" then
        return string.format("Wheel Grab gain is %.2f. %s", activeGain(self), GAIN_USAGE)
    end
    local gain = self.DEFAULT_WHEEL_GRAB_GAIN
    if string.lower(tostring(arg)) ~= "reset" then
        gain = parseGain(self, arg)
    end
    if gain == nil or not self:setWheelGrabGain(gain, true) then
        return GAIN_USAGE
    end
    local mission = g_currentMission or _G.g_currentMission
    if mission ~= nil and type(mission.showBlinkingWarning) == "function" then
        pcall(function()
            mission:showBlinkingWarning(VRCompanion.formatLocalisedText("vrWheelGrabGain_set", "VR Wheel Grab Gain: %.2f (Saved)", gain), 2500)
        end)
    end
    print(string.format("[FS25_VR] Wheel Grab gain set to: %.2f", gain))
    return string.format("Wheel Grab gain set to: %.2f (Saved)", gain)
end

local ON_OFF_COMMAND = {
    name = "Wheel Grab", console = "vrWheelGrab", setter = "setWheelGrabEnabled",
    textKey = "vrWheelGrab_set", textFallback = "VR Wheel Grab: %s (Saved)",
}

function VRCompanion:consoleCommandSetWheelGrab(arg)
    return Grab.consoleCommandOnOff(self, arg, ON_OFF_COMMAND, self.wheelGrabEnabled ~= false)
end

local function describeHand(self, hand, wheel, rim)
    local pose = self:getHandState(hand)
    local where, detail = "no Steering Wheel to measure from", ""
    if wheel ~= nil then
        local angle, radial, axial = measureHand(self, hand, wheel)
        if angle == nil then
            where = "not located (" .. tostring(radial) .. ")"
        else
            local distance = ringDistance(self, rim, radial, axial)
            where = distance == 0 and "inside the ring" or string.format("%.2f m from the ring", distance)
            detail = string.format(" (%.2f m from the axis, %.2f m from the plane)", radial, axial)
            local away, from
            if state.hands[hand].holding then away, from = pullAwayDistance(self, hand, rim, radial, axial) end
            if away ~= nil then
                detail = detail .. string.format(", %.2f m from %s", away, from)
            end
        end
    end
    return string.format("%s hand: %s, grip %.2f, %s%s", Grab.HAND_LABELS[hand], where, pose.grip or 0,
        state.hands[hand].holding and "holding" or "not holding", detail)
end

local function diagnosticFields(self)
    local vehicle = self:getControlledVehicle()
    local wheel, direction = nil, nil
    if vehicle ~= nil and not hasDriveJoystick(self, vehicle) then wheel, direction = steeringWheelOf(vehicle) end
    local _, _, _, reason = findSteeringWheel(self)
    local wheelText, rimText, rim = "Steering Wheel: none", "Steering Wheel rim: no Steering Wheel to measure", nil
    if wheel ~= nil then
        local low, high = angleLimits(vehicle, wheel, direction)
        wheelText = string.format("Steering Wheel: found (full lock %.2f to %.2f rad)", low, high)
        rim = rimOf(self, vehicle, wheel)
        if rim.radius ~= nil then
            rimText = string.format("Steering Wheel rim measured: radius %.2f m, axial offset %.2f m", rim.radius, rim.axial)
        else
            rimText = "Steering Wheel rim not measured: default ring (" .. rim.reason .. ")"
        end
    end
    local sentText = "steering sent: none (nothing held)"
    if state.sent ~= nil then sentText = string.format("steering sent: %.2f (analog, Wheel Peripheral)", state.sent) end
    local wrapText = "steering input wrap: not installed"
    if wraps:problem() ~= nil then
        wrapText = "steering input wrap: gave up (" .. wraps:problem() .. ")"
    elseif wraps:isWrapped(STEERING_FUNCTION) then
        wrapText = "steering input wrap: installed" .. (wraps:instanceTarget() ~= nil and " (on the vehicle too)" or "")
    end
    return {
        string.format("Wheel Grab: %s", self.wheelGrabEnabled ~= false and "on" or "off"),
        reason == nil and "available: yes" or ("available: no (" .. reason .. ")"),
        wheelText,
        rimText,
        describeHand(self, 0, wheel, rim),
        describeHand(self, 1, wheel, rim),
        sentText,
        string.format("at full lock: %s", state.atFullLock and "yes" or "no"),
        string.format("steering gain: %.2f", activeGain(self)),
        wrapText,
    }
end

function VRCompanion:getWheelGrabDiagnostics()
    return table.concat(diagnosticFields(self), " | ")
end

function VRCompanion:consoleCommandWheelGrabDiagnostics()
    for _, field in ipairs(diagnosticFields(self)) do
        print("[FS25_VR] " .. field)
    end
    return self:getWheelGrabDiagnostics()
end

function VRCompanion:loadWheelGrab()
    wrapClass()
end

function VRCompanion:resetWheelGrab()
    wraps:reset()
    state = newState()
end

VRCompanion:registerSubsystem("wheelGrab", {
    mapLoad = function(self) self:loadWheelGrab() end,
    mapUnload = function(self) self:resetWheelGrab() end,
    saveSettings = function(self, xmlFile, xml)
        self:saveWheelGrabSetting(xmlFile, xml)
        self:saveWheelGrabGainSetting(xmlFile, xml)
    end,
    loadSettings = function(self, xmlFile, xml)
        self:loadWheelGrabSetting(xmlFile, xml)
        self:loadWheelGrabGainSetting(xmlFile, xml)
    end,
    resetSettings = function(self)
        self.wheelGrabEnabled = self.DEFAULT_WHEEL_GRAB_ENABLED
        self.wheelGrabGain = self.DEFAULT_WHEEL_GRAB_GAIN
    end,
    consoleCommands = {
        { name = "vrWheelGrab", description = "Turn Wheel Grab, steering by holding the Steering Wheel with a Motion Controller, on or off (saved): vrWheelGrab [on|off]", method = "consoleCommandSetWheelGrab" },
        { name = "vrWheelGrabGain", description = "Scale how far the Steering Wheel turns for each turn of your hands when you grip it, from 0.5 to 3.0 (saved; 1.0 turns it exactly as far as your hands): vrWheelGrabGain [<gain> | reset]", method = "consoleCommandWheelGrabGain" },
        { name = "vrWheelGrabDiagnostics", description = "Report the Steering Wheel, each hand's distance to the rim ring, the grab and the steering sent: vrWheelGrabDiagnostics", method = "consoleCommandWheelGrabDiagnostics" },
    },
})

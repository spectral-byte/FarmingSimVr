    StubCyl = {}
    StubCyl.calls = {}
    local MOVING_TOOL = "cylindered.movingTool"
    local equipped = {}

    local function now() return _G.g_time or 0 end

    function StubCyl.install(variant)
        StubCyl.variant = variant or "ok"
        StubCyl.calls = {}
        StubCyl.keys = {}
        StubCyl.failures = StubCyl.variant == "raises" and math.huge or 0
        StubCyl.failingTool = nil
        StubCyl.recording = true
        equipped = {}
        _G.GameSettings = { SETTING = { EASY_ARM_CONTROL = "easyArmControl", VEHICLE_ARM_SENSITIVITY = "vehicleArmSensitivity" } }
        _G.g_gameSettings = {
            values = { easyArmControl = false, vehicleArmSensitivity = 1 },
            getValue = function(self, key) return self.values[key] end,
        }
        _G.getName = _G.getName or function(node) local n = StubScene.nodes[node]; return n and n.name or nil end
        _G.Cylindered = {}
        if _G.DashboardValueType == nil then
            local ValueType = {}
            ValueType.__index = ValueType
            _G.DashboardValueType = ValueType
            function DashboardValueType.new(specName, name)
                local self = setmetatable({}, ValueType)
                self.specName, self.name, self.fullName = specName, name, specName .. "." .. name
                self.getSourceValue = self.getDefaultValue
                return self
            end
            function DashboardValueType:setValue(object, func)
                self.valueObject = object
                self.getSourceValue = function(_self, dashboard) return func(object, dashboard) end
            end
            function DashboardValueType:getValue(dashboard)
                return self:getSourceValue(dashboard), 0, 1, nil, true
            end
            function DashboardValueType:getDefaultValue() return nil end
        end
        local function input(self, actionName, inputValue, callbackState, isAnalog, isMouse)
            if StubCyl.failures > 0 then
                StubCyl.failures = StubCyl.failures - 1
                error("Cylindered.actionEventInput: the moving tool branch is broken")
            end
            if StubCyl.failingTool ~= nil and StubCyl.failingTool.owner == self and StubCyl.failingTool.tool == callbackState then
                error("Cylindered.actionEventInput: this one moving tool is broken")
            end
            if StubCyl.recording ~= false then
                table.insert(StubCyl.calls, { vehicle = self, action = actionName, value = inputValue, tool = callbackState,
                    analog = isAnalog, mouse = isMouse })
            end
            local tool = self.spec_cylindered.movingTools[callbackState]
            if tool == nil then return end
            tool.lastInputTime = now()
            local move = tool.invertAxis and -inputValue or inputValue
            move = move * g_gameSettings:getValue(GameSettings.SETTING.VEHICLE_ARM_SENSITIVITY)
            tool.move = move
            tool.smoothedMove = tool.smoothedMove * 0.9 + move * 0.1
        end
        if StubCyl.variant == "missing" then
            Cylindered.actionEventInputs = input
        elseif StubCyl.variant == "reshaped" then
            function Cylindered.actionEventInput(self, event) input(self, event.action, event.value, event.tool, event.analog, event.mouse) end
        else
            Cylindered.actionEventInput = input
        end
        StubCyl.original = Cylindered.actionEventInput
    end

    function StubCyl.failNextCalls(count) StubCyl.failures = count end

    function StubCyl.failTool(owner, toolIndex)
        StubCyl.failingTool = owner ~= nil and { owner = owner, tool = toolIndex } or nil
    end

    local DEVICES = {
        keyboard = { analog = false, mouse = false },
        gamepad = { analog = true, mouse = false },
        mouse = { analog = true, mouse = true },
    }

    function StubCyl.registerEvents(vehicle)
        vehicle.stubEvents = {}
        local callback = Cylindered.actionEventInput
        local spec = vehicle.spec_cylindered
        if type(callback) == "function" then
            local easyArm = g_gameSettings:getValue(GameSettings.SETTING.EASY_ARM_CONTROL) == true
            for index, tool in ipairs(spec.movingTools) do
                local selected = tool.controlGroupIndex == 0 or tool.controlGroupIndex == spec.currentControlGroupIndex
                local controllable = (easyArm and tool.easyArmControlActive) or (not easyArm and not tool.isEasyControlTarget)
                if selected and controllable and vehicle:getIsMovingToolActive(tool) then
                    vehicle.stubEvents[index] = { callback = callback, action = tool.axis }
                end
            end
        end
        for _, implement in ipairs(vehicle.spec_attacherJoints.attachedImplements) do
            StubCyl.registerEvents(implement.object)
        end
    end

    function StubCyl.fire(owner, toolIndex, value, device)
        local event = owner.stubEvents and owner.stubEvents[toolIndex]
        if event == nil then return false end
        local kind = DEVICES[device or "keyboard"]
        event.callback(owner, event.action, value, toolIndex, kind.analog, kind.mouse)
        return true
    end

    function StubCyl.holdKey(owner, toolIndex, value, device)
        table.insert(StubCyl.keys, { owner = owner, tool = toolIndex, value = value, device = device })
        return StubCyl.fire(owner, toolIndex, value, device)
    end

    function StubCyl.releaseKey(owner, toolIndex)
        for index = #StubCyl.keys, 1, -1 do
            local key = StubCyl.keys[index]
            if key.owner == owner and key.tool == toolIndex then
                table.remove(StubCyl.keys, index)
                StubCyl.fire(owner, toolIndex, 0, key.device)
            end
        end
    end

    function StubCyl.eventsRegistered(owner)
        local count = 0
        for _ in pairs(owner.stubEvents or {}) do count = count + 1 end
        return count
    end

    function StubCyl.callsTo(vehicle, toolIndex)
        local list = {}
        for _, call in ipairs(StubCyl.calls) do
            if call.vehicle == vehicle and (toolIndex == nil or call.tool == toolIndex) then table.insert(list, call) end
        end
        return list
    end

    function StubCyl.equip(vehicle, options)
        options = options or {}
        vehicle.stubPowered = options.powered ~= false
        vehicle.stubControlAllowed = options.controlAllowed ~= false
        vehicle.stubHelper = options.helper == true
        vehicle.stubParent = options.parent or 0
        vehicle.spec_cylindered = { movingTools = {}, currentControlGroupIndex = options.controlGroup or 1 }
        vehicle.spec_attacherJoints = { attacherJoints = {}, attachedImplements = {} }
        vehicle.spec_dashboard = { criticalDashboards = {}, tickDashboards = {}, dashboardsByValueType = {}, groupDashboards = {},
            dashboardValueTypes = {} }
        local movingTool = DashboardValueType.new("cylindered", "movingTool")
        movingTool:setValue(vehicle, function(self, dashboard) return StubCyl.dashboardState(self, dashboard) end)
        table.insert(vehicle.spec_dashboard.dashboardValueTypes, movingTool)
        vehicle.stubMovingToolValueType = movingTool
        function vehicle:getIsEntered() return true end
        function vehicle:getIsAIActive() return self.stubHelper end
        function vehicle:getIsPowered() return self.stubPowered end
        function vehicle:getIsPlayerVehicleControlAllowed() return self.stubControlAllowed end
        function vehicle:getIsMovingToolActive(tool) return tool.isActive and tool.hasRequiredConfigurations end
        function vehicle:getAttacherJointIndexByNode(node)
            for index, joint in ipairs(self.spec_attacherJoints.attacherJoints) do
                if joint.jointTransform == node then return index end
            end
            return nil
        end
        function vehicle:getImplementFromAttacherJointIndex(index)
            for _, implement in ipairs(self.spec_attacherJoints.attachedImplements) do
                if implement.jointDescIndex == index then return implement end
            end
            return nil
        end
        function vehicle:requestActionEventUpdate()
            self.stubEvents = {}
            self.stubEventsOutdated = true
            self.stubEventUpdateRequests = (self.stubEventUpdateRequests or 0) + 1
        end
        table.insert(equipped, vehicle)
        return vehicle
    end

    function StubCyl.addTool(vehicle, options)
        local tools = vehicle.spec_cylindered.movingTools
        local tool = {
            axis = options.axis, axisActionIndex = 100 + #tools,
            controlGroupIndex = options.controlGroup or 0,
            isEasyControlTarget = options.isEasyControlTarget == true,
            easyArmControlActive = options.easyArmControlActive ~= false,
            invertAxis = options.invertAxis == true,
            requiresPower = options.requiresPower ~= false,
            isActive = options.isActive ~= false, hasRequiredConfigurations = true,
            move = 0, moveToSend = 0, smoothedMove = 0, lastInputTime = 0,
        }
        StubCyl.setLimits(tool, options)
        table.insert(tools, tool)
        return #tools, tool
    end

    function StubCyl.setLimits(tool, options)
        if options.rotMin ~= nil then
            tool.rotMin, tool.rotMax = options.rotMin, options.rotMax
            tool.rotationAxis = options.rotationAxis or 1
            tool.rotSpeed = options.rotSpeed or 0.001
            tool.curRot = { 0, 0, 0 }
            tool.curRot[tool.rotationAxis] = options.curRot or options.rotMin
        end
        if options.transMin ~= nil then
            tool.transMin, tool.transMax = options.transMin, options.transMax
            tool.translationAxis = options.translationAxis or 3
            tool.transSpeed = options.transSpeed or 0.001
            tool.curTrans = { 0, 0, 0 }
            tool.curTrans[tool.translationAxis] = options.curTrans or options.transMin
        end
    end

    function StubCyl.addImplement(vehicle, options)
        local spec = vehicle.spec_attacherJoints
        local jointIndex = options.jointIndex or (#spec.attacherJoints + 1)
        local jointNode = StubScene.newNode("attacherJoint" .. jointIndex, vehicle.stubParent, 0, 0.6, 1.8)
        spec.attacherJoints[jointIndex] = { jointTransform = jointNode }
        local object = StubCyl.equip({}, { parent = vehicle.stubParent, powered = options.powered })
        for _, tool in ipairs(options.tools or {}) do StubCyl.addTool(object, tool) end
        local implement = { object = object, jointDescIndex = jointIndex }
        table.insert(spec.attachedImplements, implement)
        return object, jointNode, implement
    end

    function StubCyl.detach(vehicle, implementObject)
        local list = vehicle.spec_attacherJoints.attachedImplements
        for index, implement in ipairs(list) do
            if implement.object == implementObject then
                for _, tool in ipairs(implementObject.spec_cylindered.movingTools) do
                    tool.move = 0
                    tool.externalMove = 0
                end
                table.remove(list, index)
                break
            end
        end
    end

    function StubCyl.addJoystick(vehicle, options)
        return StubScene.newNode(options.name or "joystick", options.parent or vehicle.stubParent, options.x, options.y, options.z)
    end

    function StubCyl.addDashboard(vehicle, options)
        local valueType = { fullName = options.valueType or MOVING_TOOL }
        if valueType.fullName == MOVING_TOOL then
            valueType.getValue = function(_, dashboard) return vehicle.stubMovingToolValueType:getValue(dashboard) end
        end
        local dashboard = {
            valueType = valueType,
            axis = options.axis, node = options.node, rotAxis = options.rotAxis or 1,
            minRot = options.minRot, maxRot = options.maxRot,
            attacherJointIndices = options.jointIndex and { options.jointIndex } or nil,
            attacherJointNodes = options.jointNode and { options.jointNode } or nil,
            groups = {},
        }
        local spec = vehicle.spec_dashboard
        local list = ({ critical = spec.criticalDashboards, tick = spec.tickDashboards, group = spec.groupDashboards })[options.list or "critical"]
        if options.list == "byType" then
            spec.dashboardsByValueType[MOVING_TOOL] = spec.dashboardsByValueType[MOVING_TOOL] or {}
            list = spec.dashboardsByValueType[MOVING_TOOL]
        end
        table.insert(list, dashboard)
        return dashboard
    end

    function StubCyl.dashboardState(vehicle, dashboard)
        local owner = vehicle
        if dashboard.attacherJointNodes ~= nil then
            dashboard.attacherJointIndices = dashboard.attacherJointIndices or {}
            for _, node in ipairs(dashboard.attacherJointNodes) do
                local index = vehicle:getAttacherJointIndexByNode(node)
                if index ~= nil then table.insert(dashboard.attacherJointIndices, index) end
            end
            dashboard.attacherJointNodes = nil
            if #dashboard.attacherJointIndices == 0 then dashboard.attacherJointIndices = nil end
        end
        if dashboard.attacherJointIndices ~= nil then
            owner = nil
            for _, index in ipairs(dashboard.attacherJointIndices) do
                local implement = vehicle:getImplementFromAttacherJointIndex(index)
                if implement ~= nil then owner = implement.object break end
            end
        end
        if owner == nil then return 0.5 end
        local spec = owner.spec_cylindered
        local easyArm = g_gameSettings:getValue(GameSettings.SETTING.EASY_ARM_CONTROL) == true
        for _, tool in ipairs(spec.movingTools) do
            local selected = tool.controlGroupIndex == 0 or tool.controlGroupIndex == spec.currentControlGroupIndex
            local controllable = (easyArm and tool.easyArmControlActive) or (not easyArm and not tool.isEasyControlTarget)
            if tool.axis == dashboard.axis and selected and controllable then
                return (tool.smoothedMove + 1) / 2
            end
        end
        return 0.5
    end

    function StubCyl.tilt(node)
        local rx, ry, rz = getRotation(node)
        return rx, ry, rz
    end

    local function clamp(value, low, high) return math.max(low, math.min(high, value)) end

    function StubCyl.tick(dt)
        for _, vehicle in ipairs(equipped) do
            if vehicle.stubEventsOutdated then
                vehicle.stubEventsOutdated = false
                StubCyl.registerEvents(vehicle)
            end
        end
        for _, key in ipairs(StubCyl.keys) do StubCyl.fire(key.owner, key.tool, key.value, key.device) end
        for _, vehicle in ipairs(equipped) do
            for _, tool in ipairs(vehicle.spec_cylindered.movingTools) do
                if tool.rotMin ~= nil then
                    local axis = tool.rotationAxis
                    tool.curRot[axis] = clamp(tool.curRot[axis] + tool.move * tool.rotSpeed * dt, tool.rotMin, tool.rotMax)
                end
                if tool.transMin ~= nil then
                    local axis = tool.translationAxis
                    tool.curTrans[axis] = clamp(tool.curTrans[axis] + tool.move * tool.transSpeed * dt, tool.transMin, tool.transMax)
                end
                if tool.lastInputTime + 50 < now() then tool.smoothedMove = 0 end
            end
        end
        for _, vehicle in ipairs(equipped) do
            local spec = vehicle.spec_dashboard or { criticalDashboards = {} }
            for _, dashboard in ipairs(spec.criticalDashboards) do
                if type(dashboard.minRot) == "number" and type(dashboard.maxRot) == "number" then
                    local state = dashboard.valueType.getValue ~= nil and dashboard.valueType:getValue(dashboard)
                        or StubCyl.dashboardState(vehicle, dashboard)
                    local angle = dashboard.minRot + (dashboard.maxRot - dashboard.minRot) * state
                    local rotation = { 0, 0, 0 }
                    rotation[dashboard.rotAxis] = angle
                    setRotation(dashboard.node, rotation[1], rotation[2], rotation[3])
                end
            end
        end
    end

    function StubCyl.loaderCab(options)
        options = options or {}
        if not options.keepInstalled then StubCyl.install(options.variant) end
        local cab = StubScene.cab({})
        StubCyl.equip(cab.vehicle, { parent = cab.parent, helper = options.helper, powered = options.powered,
            controlAllowed = options.controlAllowed })
        local minRot, maxRot = math.rad(options.minRotDeg or -20), math.rad(options.maxRotDeg or 20)
        local loader, jointNode = nil, nil
        if not options.noLoader then
            loader, jointNode = StubCyl.addImplement(cab.vehicle, { jointIndex = 1, tools = {
                { axis = "AXIS_FRONTLOADER_ARM", invertAxis = options.invertAxis },
                { axis = "AXIS_FRONTLOADER_TOOL" },
            } })
        end
        local armStick = StubCyl.addJoystick(cab.vehicle, { name = "joystickArm", x = 0.30, y = 1.0, z = 0.45 })
        local toolStick = StubCyl.addJoystick(cab.vehicle, { name = "joystickTool", x = -0.30, y = 1.0, z = 0.45 })
        local armDashboard, toolDashboard
        if not options.noDashboards then
            armDashboard = StubCyl.addDashboard(cab.vehicle, { node = armStick, axis = "AXIS_FRONTLOADER_ARM", rotAxis = options.rotAxis or 1,
                minRot = minRot, maxRot = maxRot, jointNode = options.byNode and jointNode or nil,
                jointIndex = (not options.byNode) and 1 or nil, list = options.list })
            toolDashboard = StubCyl.addDashboard(cab.vehicle, { node = toolStick, axis = "AXIS_FRONTLOADER_TOOL", rotAxis = 1,
                minRot = minRot, maxRot = maxRot, jointIndex = 1, list = options.list })
        end
        if not options.noEvents then StubCyl.registerEvents(cab.vehicle) end
        _G.cab = cab
        _G.loader = loader
        _G.armStick = armStick
        _G.toolStick = toolStick
        _G.armDashboard = armDashboard
        _G.toolDashboard = toolDashboard
        return cab
    end

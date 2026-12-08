    function StubCyl.gimbalCab(options)
        options = options or {}
        local cab = StubCyl.loaderCab({ variant = options.variant, noDashboards = true, helper = options.helper })
        local minRot, maxRot = math.rad(options.minRotDeg or -20), math.rad(options.maxRotDeg or 20)
        local outer = StubCyl.addJoystick(cab.vehicle, { name = "joystickPitch", x = 0.30, y = 1.0, z = 0.45 })
        local inner = StubScene.newNode("joystickRoll", outer, 0, 0, 0)
        local pitchDashboard = StubCyl.addDashboard(cab.vehicle, { node = outer, axis = "AXIS_FRONTLOADER_ARM", rotAxis = 1,
            minRot = minRot, maxRot = maxRot, jointIndex = 1 })
        local rollDashboard = StubCyl.addDashboard(cab.vehicle, { node = inner, axis = "AXIS_FRONTLOADER_TOOL", rotAxis = 3,
            minRot = options.rollMinRotDeg and math.rad(options.rollMinRotDeg) or minRot,
            maxRot = options.rollMaxRotDeg and math.rad(options.rollMaxRotDeg) or maxRot, jointIndex = 1 })
        _G.stick = outer
        _G.rollStick = inner
        _G.pitchDashboard = pitchDashboard
        _G.rollDashboard = rollDashboard
        return cab
    end

    function StubCyl.craneCab(options)
        options = options or {}
        StubCyl.install(options.variant)
        local cab = StubScene.cab({})
        StubCyl.equip(cab.vehicle, { parent = cab.parent })
        local axes = { "AXIS_CRANE_ARM", "AXIS_CRANE_ARM2", "AXIS_CRANE_ARM3", "AXIS_CRANE_ARM4", "AXIS_CRANE_TOOL" }
        for _, axis in ipairs(axes) do StubCyl.addTool(cab.vehicle, { axis = axis }) end
        local minRot, maxRot = math.rad(-25), math.rad(25)
        local left = StubCyl.addJoystick(cab.vehicle, { name = "craneLeft", x = -0.30, y = 1.0, z = 0.45 })
        local right = StubCyl.addJoystick(cab.vehicle, { name = "craneRight", x = 0.30, y = 1.0, z = 0.45 })
        local rightRoll = StubScene.newNode("craneRightRoll", right, 0, 0, 0)
        StubCyl.addDashboard(cab.vehicle, { node = left, axis = "AXIS_CRANE_ARM", rotAxis = 1, minRot = minRot, maxRot = maxRot })
        StubCyl.addDashboard(cab.vehicle, { node = left, axis = "AXIS_CRANE_ARM2", rotAxis = 3, minRot = minRot, maxRot = maxRot })
        StubCyl.addDashboard(cab.vehicle, { node = right, axis = "AXIS_CRANE_ARM3", rotAxis = 1, minRot = minRot, maxRot = maxRot })
        StubCyl.addDashboard(cab.vehicle, { node = rightRoll, axis = "AXIS_CRANE_TOOL", rotAxis = 3, minRot = minRot, maxRot = maxRot })
        _G.cab = cab
        _G.craneLeft = left
        _G.craneRight = right
        return cab
    end

    function StubCyl.fellerBuncherCab(options)
        options = options or {}
        StubCyl.install()
        local cab = StubScene.cab({})
        StubCyl.equip(cab.vehicle, { parent = cab.parent })
        StubCyl.addTool(cab.vehicle, { axis = "AXIS_FRONTLOADER_ARM", invertAxis = true })
        StubCyl.addTool(cab.vehicle, { axis = "AXIS_FRONTLOADER_TOOL", invertAxis = true })
        StubCyl.addTool(cab.vehicle, {})
        local range = math.rad(15)
        local stick = StubCyl.addJoystick(cab.vehicle, { name = "joystickRight", x = 0.30, y = 0.72, z = 0.40 })
        _G.foreAftDashboard = StubCyl.addDashboard(cab.vehicle, { node = stick, axis = "AXIS_CRANE_ARM2", rotAxis = 1,
            minRot = -range, maxRot = range })
        _G.sideDashboard = StubCyl.addDashboard(cab.vehicle, { node = stick, axis = "AXIS_CRANE_ARM", rotAxis = 3,
            minRot = -range, maxRot = range })
        if options.loaderStick then
            local loaderStick = StubCyl.addJoystick(cab.vehicle, { name = "joystickLeft", x = -0.30, y = 0.72, z = 0.40 })
            _G.loaderStick = loaderStick
            _G.loaderDashboard = StubCyl.addDashboard(cab.vehicle, { node = loaderStick, axis = "AXIS_FRONTLOADER_ARM",
                rotAxis = 1, minRot = -range, maxRot = range })
        end
        _G.cab = cab
        _G.stick = stick
        return cab
    end

    function StubCyl.foldedHarvesterCab(options)
        options = options or {}
        StubCyl.install()
        local cab = StubScene.cab({})
        StubCyl.equip(cab.vehicle, { parent = cab.parent })
        local folded = options.folded ~= false
        StubCyl.addTool(cab.vehicle, { axis = "AXIS_CRANE_ARM3" })
        StubCyl.addTool(cab.vehicle, { axis = "AXIS_CRANE_ARM2", isActive = not folded })
        StubCyl.addTool(cab.vehicle, { axis = "AXIS_CRANE_ARM4", isActive = not folded })
        local range = math.rad(15)
        local leftStick = StubCyl.addJoystick(cab.vehicle, { name = "joystickLeft", x = -0.30, y = 0.72, z = 0.40 })
        StubCyl.addDashboard(cab.vehicle, { node = leftStick, axis = "AXIS_CRANE_ARM3", rotAxis = 1, minRot = -range, maxRot = range })
        local stick = StubCyl.addJoystick(cab.vehicle, { name = "joystickRight", x = 0.30, y = 0.72, z = 0.40 })
        StubCyl.addDashboard(cab.vehicle, { node = stick, axis = "AXIS_CRANE_ARM2", rotAxis = 1, minRot = -range, maxRot = range })
        StubCyl.addDashboard(cab.vehicle, { node = stick, axis = "AXIS_CRANE_ARM4", rotAxis = 3, minRot = -range, maxRot = range })
        _G.cab = cab
        _G.leftStick = leftStick
        _G.stick = stick
        return cab
    end

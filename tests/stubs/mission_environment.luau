    StubEnvironment = {}

    function StubEnvironment.set(hour, minute)
        _G.g_currentMission = _G.g_currentMission or {}
        _G.g_currentMission.environment = _G.g_currentMission.environment or {}
        _G.g_currentMission.environment.currentHour = hour
        _G.g_currentMission.environment.currentMinute = minute
    end

    function StubEnvironment.remove()
        _G.g_currentMission = _G.g_currentMission or {}
        _G.g_currentMission.environment = nil
    end

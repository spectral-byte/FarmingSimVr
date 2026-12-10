    StubFill = { language = "en", raises = {}, informationCalls = 0, titleCalls = 0 }
    local F = StubFill

    local names = { "DIESEL", "ELECTRICCHARGE", "METHANE", "DEF", "AIR", "WHEAT", "BARLEY", "SILAGE", "CHAFF", "SUGARBEET",
                    "CLOVER", "OIL", "FERTILIZER", "STRAW", "WATER", "LIQUIDMANURE", "SEEDS" }
    local titles = {
        DIESEL = { en = "Diesel", de = "Diesel" },
        ELECTRICCHARGE = { en = "Electric charge", de = "Strom" },
        METHANE = { en = "Methane", de = "Methan" },
        DEF = { en = "DEF", de = "DEF" },
        AIR = { en = "Air", de = "Luft" },
        WHEAT = { en = "Wheat", de = "Weizen" },
        BARLEY = { en = "Barley", de = "Gerste" },
        SILAGE = { en = "Silage", de = "Silage" },
        CHAFF = { en = "Chaff", de = "H\195\164ckselgut" },
        SUGARBEET = { en = "Sugar beet", de = "Zuckerr\195\188be" },
        CLOVER = { en = "Clover", de = "Wei\195\159klee" },
        OIL = { en = "Oil", de = "\195\150l" },
        FERTILIZER = { en = "Fertilizer", de = "D\195\188nger" },
        STRAW = { en = "Straw", de = "Stroh" },
        WATER = { en = "Water", de = "Wasser" },
        LIQUIDMANURE = { en = "Liquid manure", de = "G\195\188lle" },
        SEEDS = { en = "Seeds", de = "Saatgut" },
    }
    F.titles = titles
    local nameOf = {}
    _G.FillType = { UNKNOWN = 0 }
    for index, name in ipairs(names) do
        _G.FillType[name] = index
        nameOf[index] = name
    end

    _G.g_fillTypeManager = {
        getFillTypeTitleByIndex = function(self, index)
            F.titleCalls = F.titleCalls + 1
            if F.raises.title then error("the fill type title raised") end
            local entry = titles[nameOf[index]]
            return entry ~= nil and entry[F.language] or nil
        end,
    }

    local function indexOfName(name)
        if name == nil then return _G.FillType.UNKNOWN end
        return assert(_G.FillType[name], "no fill type " .. tostring(name))
    end

    local function supportedCount(unit)
        local count = 0
        for _ in pairs(unit.supported or {}) do count = count + 1 end
        return count
    end

    local function getFillLevelInformation(self, display)
        F.informationCalls = F.informationCalls + 1
        if F.raises.fill then error("the fill level information raised") end
        for _, unit in ipairs(self.fill.units) do
            if unit.capacity > 0 and unit.showOnHud ~= false then
                local fillType = indexOfName(unit.fillType)
                if fillType == _G.FillType.UNKNOWN and supportedCount(unit) == 1 then
                    fillType = indexOfName(next(unit.supported))
                end
                if unit.threeArguments then
                    display:addFillLevel(fillType, unit.level, unit.capacity)
                else
                    display:addFillLevel(fillType, unit.level, unit.capacity, unit.level > 0 and 1 or 0, false, nil, nil, nil)
                end
            end
        end
        for _, implement in ipairs(self.fill.implements) do
            implement:getFillLevelInformation(display)
        end
    end

    function F.equip(vehicle, options)
        options = options or {}
        vehicle.fill = { units = options.units or {}, consumers = options.consumers, implements = options.implements or {} }
        vehicle.getFillLevelInformation = getFillLevelInformation
        vehicle.getFillUnitFillLevel = function(self, unitIndex)
            if F.raises.fuel then error("the fuel level raised") end
            return self.fill.units[unitIndex].level
        end
        vehicle.getFillUnitCapacity = function(self, unitIndex) return self.fill.units[unitIndex].capacity end
        vehicle.getConsumerFillUnitIndex = nil
        if options.consumers ~= nil then
            vehicle.getConsumerFillUnitIndex = function(self, fillType)
                return self.fill.consumers[nameOf[fillType]]
            end
        end
        return vehicle
    end

    function F.tractor(vehicle, options)
        options = options or {}
        local units = { { fillType = "DIESEL", level = options.diesel or 78, capacity = 100, supported = { DIESEL = true } } }
        local consumers = { DIESEL = 1 }
        if options.def ~= nil then
            table.insert(units, { fillType = "DEF", level = options.def, capacity = 20, supported = { DEF = true } })
            consumers.DEF = #units
        end
        if options.air ~= nil then
            table.insert(units, { fillType = "AIR", level = options.air, capacity = 100, supported = { AIR = true } })
            consumers.AIR = #units
        end
        for _, unit in ipairs(options.units or {}) do table.insert(units, unit) end
        return F.equip(vehicle, { units = units, consumers = consumers, implements = options.implements })
    end

    function F.trailer(options)
        return F.equip({}, options)
    end

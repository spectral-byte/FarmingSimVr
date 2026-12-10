    StubFarm = { farmId = 1, balances = {}, locale = "en", formatCalls = 0, available = true, raises = {} }
    local F = StubFarm

    _G.FarmManager = _G.FarmManager or { SPECTATOR_FARM_ID = 0 }

    local LOCALES = {
        en = { thousands = ",", decimal = ".", symbol = "$", symbolFirst = true },
        de = { thousands = ".", decimal = ",", symbol = "\u{20AC}", symbolFirst = false },
        fr = { thousands = "\u{202F}", decimal = ",", symbol = "\u{20AC}", symbolFirst = false },
        pl = { thousands = "\u{00A0}", decimal = ",", symbol = "z\u{0142}", symbolFirst = false, alwaysSymbol = true },
        cs = { thousands = " ", decimal = ",", symbol = "K\u{010D}", symbolFirst = false },
    }

    local function group(whole, separator)
        local digits = tostring(whole)
        local parts = {}
        local first = #digits % 3
        if first > 0 then table.insert(parts, digits:sub(1, first)) end
        for index = first + 1, #digits, 3 do table.insert(parts, digits:sub(index, index + 2)) end
        return table.concat(parts, separator)
    end

    local function formatMoney(self, value, decimals, addCurrency, prefixCurrencySymbol)
        F.formatCalls = F.formatCalls + 1
        if F.raises.format then error("the money format raised") end
        local locale = LOCALES[F.locale]
        decimals = decimals or 0
        local scale = 10 ^ decimals
        local scaled = math.floor(math.abs(value) * scale + 0.5)
        local whole = math.floor(scaled / scale)
        local text = group(whole, locale.thousands)
        if decimals > 0 then
            text = text .. locale.decimal .. string.format("%0" .. decimals .. "d", scaled - whole * scale)
        end
        if addCurrency or locale.alwaysSymbol then
            if prefixCurrencySymbol == nil then prefixCurrencySymbol = locale.symbolFirst end
            text = prefixCurrencySymbol and (locale.symbol .. text) or (text .. " " .. locale.symbol)
        end
        if value < 0 and scaled > 0 then text = "-" .. text end
        return text
    end

    _G.g_i18n = _G.g_i18n or {}
    _G.g_i18n.formatMoney = formatMoney

    _G.g_farmManager = {
        getFarmById = function(self, id)
            if not F.available or F.balances[id] == nil then return nil end
            return { getBalance = function()
                if F.raises.balance then error("the balance raised") end
                return F.balances[id]
            end }
        end,
    }

    function F.install()
        _G.g_currentMission = _G.g_currentMission or {}
        _G.g_currentMission.getFarmId = function() return F.farmId end
    end
    function F.set(balance)
        F.install()
        F.balances[F.farmId] = balance
    end
    function F.setLocale(locale) F.locale = locale end
    function F.spectate()
        F.install()
        F.farmId = _G.FarmManager.SPECTATOR_FARM_ID
        F.balances[F.farmId] = 0
    end
    F.install()

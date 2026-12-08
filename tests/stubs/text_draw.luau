    StubText = {}
    local S = StubText

    _G.RenderText = {
        ALIGN_LEFT = 0, ALIGN_CENTER = 1, ALIGN_RIGHT = 2,
        VERTICAL_ALIGN_BASELINE = 0, VERTICAL_ALIGN_TOP = 1, VERTICAL_ALIGN_MIDDLE = 2, VERTICAL_ALIGN_BOTTOM = 3,
    }

    local function defaults()
        return { alignment = 0, vertical = 0, bold = false, r = 1, g = 1, b = 1, a = 1, depthTest = true }
    end

    function S.install(options)
        options = options or {}
        S.calls = {}
        S.current = defaults()
        if options.noState ~= true then
            _G.setTextAlignment = function(value) S.current.alignment = value end
            _G.setTextVerticalAlignment = function(value) S.current.vertical = value end
            _G.setTextBold = function(value) S.current.bold = value end
            _G.setTextColor = function(r, g, b, a)
                S.current.r, S.current.g, S.current.b, S.current.a = r, g, b, a
            end
            _G.setTextDepthTestEnabled = function(value) S.current.depthTest = value end
        end
        _G.utf8Strlen = function(text) return utf8.len(text) or #text end
        _G.utf8Substr = function(text, from, count)
            local first = utf8.offset(text, from + 1) or (#text + 1)
            local last = utf8.offset(text, from + count + 1) or (#text + 1)
            return string.sub(text, first, last - 1)
        end
        _G.getText3DWidth = function(size, text) return size * 0.5 * #text end
        if options.missing == true then
            _G.renderText3D = nil
            return
        end
        S.rendered = 0
        if options.countOnly == true then
            _G.renderText3D = function() S.rendered = S.rendered + 1 end
            return
        end
        _G.renderText3D = function(x, y, z, rx, ry, rz, size, text)
            S.rendered = S.rendered + 1
            local current = S.current
            table.insert(S.calls, {
                x = x, y = y, z = z, rx = rx, ry = ry, rz = rz, size = size, text = text,
                alignment = current.alignment, vertical = current.vertical, bold = current.bold,
                r = current.r, g = current.g, b = current.b, a = current.a, depthTest = current.depthTest,
            })
        end
    end

    function S.isRestored()
        local current, fresh = S.current, defaults()
        for key, value in pairs(fresh) do
            if current[key] ~= value then return false end
        end
        return true
    end

    function S.drawPass()
        S.calls = {}
        StubScene.updateCamera()
        return S.calls
    end

    function S.texts()
        local texts = {}
        for _, call in ipairs(S.calls) do texts[#texts + 1] = call.text end
        return table.concat(texts, "|")
    end

    function S.last()
        return S.calls[#S.calls]
    end

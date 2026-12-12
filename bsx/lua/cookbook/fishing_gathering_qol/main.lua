-- Cozy Fishing, Gathering & Dragon Mount QoL (Changes tier, Lua API 7+)
local T = bsx.i18n.load()

local p = bsx.ui.panel(T("panel.title"))
local catches = 0
local last_catch = nil
local lbl = nil

local function format_catch_status()
    if not last_catch then
        return T("status.initial")
    end
    return T("status.caught", {
        count = catches,
        matched = last_catch.matched and T("bool.yes") or T("bool.no"),
        cat = last_catch.cat,
    })
end

local function apply(setter, value)
    local ok, reason
    if setter then ok, reason = setter(value) end
    if not ok then
        bsx.ui.toast(reason or T("status.read_only"), { level = "warn" })
    end
end

local function build_panel()
    lbl = p:text(format_catch_status())

    p:slider(T("slider.fish_mult"), 1, 20, game.fishing.catch_multiplier() or 1, function(v)
        apply(game.fishing.set_catch_multiplier, math.floor(v))
    end)
    p:slider(T("slider.bug_mult"), 1, 20, game.fishing.bug_catch_multiplier() or 1, function(v)
        apply(game.fishing.set_bug_catch_multiplier, math.floor(v))
    end)
    p:slider(T("slider.trap_scale"), 0.5, 5.0, game.fishing.trap_chance_scale() or 1.0, function(v)
        apply(game.fishing.set_trap_chance_scale, v)
    end)
    p:slider(T("slider.gather_mult"), 1, 10, game.gameplay.gather_multiplier() or 1, function(v)
        apply(game.gameplay.set_gather_multiplier, math.floor(v))
    end)
    local ih = game.gameplay.interact_hold()
    p:checkbox(T("check.instant_interact"), type(ih) == "number" and ih <= 0.01, function(on)
        apply(game.gameplay.set_interact_hold, on and 0.0 or nil)
    end)
    p:checkbox(T("check.dragon_anywhere"), game.mounts.dragon_anywhere() or false, function(on)
        apply(game.mounts.set_dragon_anywhere, on)
    end)
    p:checkbox(T("check.lock_stamina"), game.mounts.display_stamina_lock() or false, function(on)
        apply(game.mounts.set_display_stamina_lock, on)
    end)
end

build_panel()

bsx.on("fishing_result", function(e)
    catches = catches + 1
    last_catch = {
        matched = e.matched == true,
        cat = e.category_key or 0,
    }
    if lbl then
        p:set_text(lbl, format_catch_status())
    end
end)

bsx.on("language_changed", function()
    p:set_title(T("panel.title"))
    p:clear()
    build_panel()
end)

-- SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
-- Copy the game's second menu-speed sample to its smoothing field.
-- Native-tier example using cdal.rule memory writes.
local function log(message) bsx.log("menu_instant_smoothing: " .. message) end

-- The field moves between builds. Read its offset from CDAL, not a fixed number.
local offset, why = cdal.value("UiControlManager::SmoothedMenuTimeScale")
if offset == nil then return log("off: " .. tostring(why)) end
local field = string.format("[rbx+0x%X].f32", offset)

-- The game changed this code in 1.0.0.3999, and the new place has its own ID. script.json
-- lists both, and the host asks only for the one this game build has.
local site = "FrameTimer::MenuTimeScaleReturn"
if not cdal.address(site) then site = "FrameTimer::MenuTimeScaleSample" end

-- The rule starts off, so it cannot run between installation and our toggle.
-- Both places are right after the game's call for the wanted speed: XMM0 is that
-- speed and RBX is the current UI owner. Only the instructions that follow differ.
-- The host checks the destination before writing.
local expect_forms = {
    "C5 78 28 C0 C5 FA 10 B3 ?? ?? 03 00 C4 41 18 57 E4 C5 F8 2E C6", -- FrameTimer::MenuTimeScaleReturn
    "C5 F8 28 F8 C5 FA 10 B3 ?? ?? 03 00 C4 41 18 57 E4 C5 F8 2E C6", -- FrameTimer::MenuTimeScaleSample on game 2.06
    "C5 78 28 C0 C5 FA 10 B3 ?? ?? 03 00 C5 F8 2E C6",               -- FrameTimer::MenuTimeScaleSample before that
}
local rule
for _, expected in ipairs(expect_forms) do
    rule, why = cdal.rule(site, {
        expect = expected,
        enabled = false,
        set = { {field, "set", "xmm0.f32"} },
    })
    local msg = tostring(why)
    if rule or (not string.find(msg, "expect", 1, true) and not string.find(msg, "bytes", 1, true)) then break end
end
if not rule then return log("off: " .. tostring(why)) end

local on = false
local function set_enabled(next_value)
    local ok, reason = rule:enable(next_value)
    if not ok then log("toggle failed: " .. tostring(reason)); return false end
    on = next_value
    log(on and "on" or "off")
    return true
end

local ok, key_why = pcall(bsx.hotkey, "ctrl+shift+numpad4", function()
    set_enabled(not on)
end)
if not ok then return log("off: hotkey unavailable: " .. tostring(key_why)) end
if config.bool("MenuInstantSmoothing", "Enabled", false) then
    if not set_enabled(true) then return end
else
    log("off: Ctrl+Shift+Numpad4 toggles")
end

-- A hit means the rule ran, not that a guarded memory write succeeded.
local last_hits = 0
local function report_hits()
    local hits, reason = rule:hits()
    if hits == nil then return log("hit count unavailable: " .. tostring(reason)) end
    if hits ~= last_hits then
        log("rule executions: " .. hits)
        last_hits = hits
    end
    local scheduled, schedule_why = pcall(bsx.after, 10000, report_hits)
    if not scheduled then log("hit reporting off: " .. tostring(schedule_why)) end
end
local scheduled, schedule_why = pcall(bsx.after, 10000, report_hits)
if not scheduled then log("hit reporting off: " .. tostring(schedule_why)) end

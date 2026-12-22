-- HUD Overlay: safe-tier Lua API 4 showcase for bsx.ui.mcm, game.camera.world_to_screen, and bsx.draw.*

local T = bsx.i18n.load()

local mcm
local world_ready = false
local logged_ready = false
local last_draw_ok = true

local toggle_handle, toggle_key
local function toggle()
    local next_v = not mcm.get("Enabled")
    mcm.set("Enabled", next_v)
    bsx.ui.toast(T(next_v and "toast.enabled" or "toast.disabled"), { level = next_v and "ok" or "info" })
end

local function bind_toggle(key)
    key = key or ""
    if key == toggle_key then return end
    local next_handle
    if key ~= "" and key ~= "none" then
        local ok, handle, reason = pcall(bsx.hotkey, key, toggle)
        if not ok or not handle then
            bsx.log("hud_overlay: " .. tostring(reason or handle))
            -- set() calls on_change again. The equality check above ends the rollback.
            toggle_key = toggle_key or ""
            mcm.set("ToggleKey", toggle_key)
            return
        end
        next_handle = handle
    end
    if toggle_handle then toggle_handle:off() end
    toggle_handle, toggle_key = next_handle, key
end

local function build_menu()
    mcm = bsx.ui.mcm(function()
        return { title = T("ui.title"), section = "Overlay" }, {
            { type = "section", label = T("sec.master"), open = true },
            { type = "checkbox", key = "Enabled", label = T("opt.enabled"), default = true },
            { type = "hotkey", key = "ToggleKey", label = T("opt.toggle_key"), default = "Ctrl+Alt+H", on_change = bind_toggle },
            { type = "section", label = T("sec.layers"), open = true },
            { type = "checkbox", key = "ShowReticle", label = T("opt.reticle"), default = true },
            { type = "checkbox", key = "ShowMarkers", label = T("opt.markers"), default = true },
            { type = "checkbox", key = "ShowCompass", label = T("opt.compass"), default = true },
            { type = "slider", key = "ReticleRadius", label = T("opt.reticle_radius"), min = 4, max = 40, default = 10 },
            { type = "slider", key = "MaxActors", label = T("opt.max_actors"), min = 1, max = 24, default = 6 },
            { type = "input_text", key = "ColorHex", label = T("opt.color_hex"), default = "#64E6FFB0" },
            { type = "button", label = T("btn.clear"), on_click = function()
                bsx.draw.clear()
            end },
        }
    end)
end

local function sanitize_color(hex)
    if type(hex) == "string" and (hex:match("^#%x%x%x%x%x%x$") or hex:match("^#%x%x%x%x%x%x%x%x$")) then
        return hex
    end
    return "#64E6FFD0"
end

local function render_overlay()
    bsx.draw.clear()
    if not mcm or not mcm.get("Enabled") then return end

    local color = sanitize_color(mcm.get("ColorHex"))
    local ps = game.player_state()
    local in_world = world_ready or (ps and ps.world_ready)

    if mcm.get("ShowCompass") then
        local heading = T("hud.heading_none")
        local cam = game.camera.pose()
        if cam and cam.valid then
            local deg = (math.deg(math.atan2(cam.fwd_x, cam.fwd_z)) + 360) % 360
            heading = T("hud.heading", { deg = string.format("%03d", math.floor(deg + 0.5)) })
        end
        bsx.draw.rect(18, 18, 220, 44, "#0F141ECC", true)
        bsx.draw.rect(18, 18, 220, 44, color, false, 1.5)
        bsx.draw.text(28, 30, T("hud.banner", { heading = heading }), color)
    end

    if not in_world then return end

    if mcm.get("ShowReticle") then
        local rad = math.max(4, math.min(40, math.floor(tonumber(mcm.get("ReticleRadius")) or 10)))
        local view = bsx.ui.mouse()
        local vw, vh = view and view.viewport_w, view and view.viewport_h
        local cx = (vw and vw > 0) and vw * 0.5 or 960
        local cy = (vh and vh > 0) and vh * 0.5 or 540
        bsx.draw.circle(cx, cy, rad, color, false, 1.5)
        bsx.draw.line(cx - rad - 4, cy, cx - 3, cy, color, 1.5)
        bsx.draw.line(cx + 3, cy, cx + rad + 4, cy, color, 1.5)
    end

    if mcm.get("ShowMarkers") then
        local limit = math.max(1, math.min(24, math.floor(tonumber(mcm.get("MaxActors")) or 6)))
        local actors = game.actors()
        local me = game.player_position()
        if type(actors) == "table" then
            local drawn = 0
            for i = 1, #actors do
                if drawn >= limit then break end
                local a = actors[i]
                if not a.controlled and not a.dead and a.x and a.y and a.z then
                    local st = game.stats.read(a.actor, 0)
                    local hp_str = (st and st.max and st.max > 0)
                        and string.format(" [%d/%d]", math.floor(st.current or 0), math.floor(st.max))
                        or ""
                    local dist = ""
                    if a.distance then
                        dist = " " .. T("hud.dist", { dist = string.format("%.0f", a.distance) })
                    elseif me then
                        local dx, dy, dz = a.x - me.x, a.y - me.y, a.z - me.z
                        dist = " " .. T("hud.dist", { dist = string.format("%.0f", math.sqrt(dx * dx + dy * dy + dz * dz)) })
                    end
                    local label = string.format("%s%s%s", a.character_name or tostring(a.key or T("hud.actor")), hp_str, dist)
                    local proj = game.camera.world_to_screen(a.x, a.y + 2.0, a.z)
                    if proj and proj.on_screen then
                        local box_w = math.min(220, math.max(80, #label * 7 + 12))
                        bsx.draw.rect(proj.x - 4, proj.y - 3, box_w, 20, "#10141DB8", true)
                        local ok = bsx.draw.world_label(a.x, a.y + 2.0, a.z, label, color)
                        if ok then drawn = drawn + 1 end
                    end
                end
            end
        end
    end

    if not logged_ready then
        logged_ready = true
        last_draw_ok = true
        bsx.log("HUD_OVERLAY_READY")
    end
end

build_menu()

bsx.on("language_changed", function()
    pcall(render_overlay)
end)

bind_toggle(mcm.get("ToggleKey") or "Ctrl+Alt+H")

bsx.on("world_ready", function()
    world_ready = true
end)

bsx.on("title_screen", function()
    world_ready = false
    bsx.draw.clear()
end)

bsx.on("frame", function()
    local ok, err = pcall(render_overlay)
    if not ok and last_draw_ok then
        last_draw_ok = false
        bsx.log("hud_overlay draw note: " .. tostring(err))
    end
end)

-- {{NAME}} · Edit the controls under Companion > UI Designer > Custom UI.
local DOC_ID = "{{KEY}}"
local mounted = false
local values = { enabled = true, intensity = 72, profile = "Balanced" }

local function on_event(ev)
  local update = ev.raw
  if ev.kind == "change" and type(update) == "table" and update.bind then
    -- The overlay already applied each change, including the Reset preset.
    values[update.bind] = ev.value
  elseif ev.action == "apply" then
    bsx.log("{{NAME}} applied " .. tostring(values.profile) .. " at " .. tostring(values.intensity) .. "%")
  end
end

local function mount_ui()
  if mounted then return end
  if not bsx.custom_ui then
    bsx.log("{{NAME}} needs a newer BSX: run Update CDAL.cmd")
    return
  end
  if not bsx.custom_ui.available() then
    bsx.log("{{NAME}} needs BSX Overlay enabled")
    return
  end
  local ok, err = bsx.custom_ui.mount_file(DOC_ID, "ui.json")
  if not ok then
    bsx.log("Could not mount ui.json (" .. tostring(err) .. ")")
    return
  end
  mounted = true
  bsx.custom_ui.on_event(DOC_ID, on_event)
end

if bsx.custom_ui and bsx.custom_ui.available() then
  mount_ui()
else
  bsx.on("plugins_loaded", mount_ui)
end

function on_unload()
  if mounted and bsx.custom_ui.available() then bsx.custom_ui.unmount(DOC_ID) end
  mounted = false
end

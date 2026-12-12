-- SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
-- Run with LuaJIT from cookbook/photo_studio_pose. The filesystem, clipboard
-- and game are all in memory. Exercise the callbacks a player actually uses.
local presets = require("studio_presets")
local scenes = require("studio_scenes")
local catalog = require("pose_catalog")

local function panel()
  local p = { actions = {} }
  function p:button(key, callback) self.actions[key] = callback end
  function p:checkbox(key, _, callback) self.actions[key] = callback; return key end
  function p:combo(key, _, _, callback) self.actions[key] = callback; return key end
  function p:slider(key, _, _, _, callback) self.actions[key] = callback; return key end
  function p:set_items(_, items, selected) self.items, self.selected = items, selected end
  function p:text(key) return key end
  function p:section() end
  p.input_text, p.listbox = p.checkbox, p.combo
  p.end_section, p.separator, p.same_line, p.set_text, p.set_value = p.section, p.section, p.section, p.section, p.section
  return p
end

local function test_presets()
  local p, files, records = panel(), {}, {}
  local clipboard, loaded, toast, write_error
  local fs = {}
  function fs.mkdir() return true end
  function fs.exists(path) return files[path:lower()] ~= nil end
  function fs.read(path) return files[path:lower()] end
  function fs.write(path, data)
    if write_error then error("disk full") end
    assert(path:match("^presets/[%w_%-]+%.json$") and #path <= 88, "invalid BSX filename")
    assert(not fs.exists(path), "unexpected overwrite")
    files[path:lower()] = data
    return true
  end
  function fs.delete(path) files[path:lower()] = nil; return true end
  function fs.list()
    local names = {}
    for path in pairs(files) do names[#names + 1] = path:sub(9) end
    table.sort(names)
    return names
  end

  -- The JSON codec itself is hosted in C++. Use strings as opaque handles
  -- and preserve the host's single text return value on successful paste.
  local json = {}
  function json.encode(data)
    records[#records + 1] = data
    return tostring(#records)
  end
  function json.decode(text) return assert(records[tonumber(text)], "invalid JSON") end
  local bsx = {
    fs = fs, json = json, ui = { panel = function() return p end },
    system = {
      copy_text = function(text) clipboard = text; return true end,
      paste_text = function() return clipboard end,
    },
  }
  presets.setup(bsx, nil, {
    toast = function(key) toast = key end,
    capture_all = function() return { pose = { expr_idx = 7 } } end,
    apply_all = function(data, scope)
      assert(not scope.cam_pos_env)
      if data.refuse then return false, "refused pose" end
      loaded = data
    end,
  })

  local a = p.actions
  assert(#scenes > 0 and #p.items == #scenes)
  for i, example in ipairs(scenes) do
    a["lb.pr_ls"](i)
    a["btn.pr_ld"]()
    assert(loaded == example.scene)
    a["btn.pr_dl"]()
    assert(toast == "toast.pr_ro" and #p.items == #scenes)
  end
  for _, name in ipairs({ "夜", "朝", "夜" }) do
    a["in.pr_nm"](name)
    a["btn.pr_sv"]()
    assert(toast == "toast.pr_ok")
  end
  assert(#fs.list() == 3 and p.items[p.selected] == "夜_2")
  a["btn.pr_dl"]()
  assert(toast == "toast.pr_dl" and #fs.list() == 2)
  for i = #scenes + 1, #p.items do
    a["lb.pr_ls"](i)
    a["btn.pr_ld"]()
    assert(loaded.name == p.items[i] and loaded.pose.expr_idx == 7)
  end
  a["in.pr_nm"]("new draft")
  a["btn.pr_dl"]()
  assert(toast == "toast.pr_nd" and #fs.list() == 2)
  a["lb.pr_ls"](#p.items)
  clipboard = "invalid"
  a["btn.pr_im"]()
  assert(toast == "toast.cb_in" and #fs.list() == 2)
  clipboard = json.encode({ pose = { pose_active = true, clip_path = string.rep("x", 240) } })
  a["btn.pr_im"]()
  assert(toast == "toast.cb_in" and #fs.list() == 2)
  clipboard = json.encode({ pose = {}, refuse = true })
  a["btn.pr_im"]()
  assert(toast == "toast.pr_af" and #fs.list() == 2)
  a["btn.pr_ex"]()
  loaded = nil
  a["btn.pr_im"]()
  assert(toast == "toast.cb_im" and loaded.pose.expr_idx == 7 and #fs.list() == 3)
  write_error = true
  a["btn.pr_im"]()
  assert(toast == "toast.pr_mem" and #fs.list() == 3)
end

local function test_environment()
  local p = panel()
  local ready, server, scale = true, true, 1.5
  local weather, dof, cloth
  local clock = { hour = 9, minute = 24, second = 17 }
  local clock_writes, fail_clock = 0, false
  local function require_server() assert(ready and server); return true end
  local function default(_, _, value) return value end
  local deps = {
    catalog = catalog, config = { bool = default, float = default },
    is_world_ready = function() return ready end,
    is_server_enabled = function() return server end,
    is_suppressed = function() return false end,
    get_cloth_ready = function() return true end,
    toast = function() end,
    game = {
      time = function() return clock end,
      camera = { set_dof = function(data) require_server(); dof = data; return true end },
      world = {
        set_time = function(h, m, s, same_day)
          require_server()
          assert(same_day == true)
          if fail_clock then return nil, "queue full" end
          clock_writes = clock_writes + 1
          clock = { hour = h, minute = m, second = s }
          return true
        end,
        set_weather = function(data) require_server(); weather = data; return true end,
        reset_weather = function() require_server(); weather = nil; return true end,
        wind_scale = function() return scale end,
        set_wind_scale = function(value) require_server(); scale = value; return true end,
      },
      photo = {
        set_cloth = function(data) cloth = data; return true end,
        reset_cloth = function() cloth = nil; return true end,
      },
    },
  }
  local env = presets.create_dof_env(deps)
  env.attach_env_section(p)
  env.attach_dof_section(p)
  deps.dof_env = env
  local wind = presets.setup_wind_panel(p, deps)
  local a = p.actions
  a["c.weath"](6) -- Storm
  a["btn.ap_env"]()
  assert(weather.rain == 1 and weather.wind_speed == 24)
  assert(clock.hour == 12)
  assert(env.apply_env({ applied = false }))
  assert(clock.hour == 9 and clock.minute == 24 and clock.second == 17 and not weather)
  a["c.time"](3)
  a["btn.ap_env"]()
  assert(clock.hour == 17 and clock.minute == 30)
  fail_clock = true
  local ok, why = a["btn.rs_env"]()
  assert(not ok and why == "queue full" and not weather)
  fail_clock = false
  assert(a["btn.rs_env"]())
  assert(clock.hour == 9 and clock.minute == 24 and clock.second == 17)
  a["btn.ap_env"]()
  a["cb.w_ov"](true)
  assert(weather.rain == 1 and weather.wind_speed == 8)
  a["cb.w_ov"](false)
  assert(weather.rain == 1 and weather.wind_speed == 24)
  a["btn.p_port"]()
  a["btn.w_hero"]()
  assert(dof.enabled and weather.rain == 1 and weather.wind_speed == 22 and scale == 2)
  ready = false
  wind.reset(false)
  env.on_world_leave()
  local before = clock_writes
  clock = { hour = 6, minute = 12, second = 55 }
  ready = true
  env.on_world_ready()
  wind.on_world_ready()
  assert(not weather and not dof and scale == 1.5)
  assert(a["btn.rs_env"]() and clock_writes == before, "do not restore the previous save's time")
  a["btn.w_hero"]()
  assert(not weather, "wind alone must not replace the game's weather")
  a["btn.ap_env"]()
  assert(weather.rain == 1 and weather.wind_speed == 22)
  assert(env.reset())
  assert(wind.reset(true))
  assert(not weather and not cloth and scale == 1.5)
  assert(clock.hour == 6 and clock.minute == 12 and clock.second == 55)

  before, clock = clock_writes, nil
  ok, why = env.apply_env({ applied = true, time_idx = 3, weather_idx = 6 })
  assert(not ok and why == "st.clock_un" and clock_writes == before)
  assert(env.reset() and clock_writes == before)

  server = false
  p = panel()
  env.attach_env_section(p)
  env.attach_dof_section(p)
  wind.build_ui(p)
  assert(not p.actions["btn.ap_env"] and not p.actions["btn.p_port"] and not p.actions["sl.w_scl"])
  p.actions["btn.w_hero"]()
  assert(cloth.wind_override and cloth.wind_speed == 22 and scale == 1.5)
  server = true
  deps.get_cloth_ready = function() return false end
  p = panel()
  wind.build_ui(p)
  assert(not p.actions["btn.w_hero"] and p.actions["sl.w_scl"])
end

test_presets()
test_environment()
print("Photo Studio preset and environment checks passed")

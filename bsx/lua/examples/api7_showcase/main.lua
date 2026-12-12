-- API 7 Showcase: UI/4 tabs & tables, bsx.tween & bsx.audio, recipes, API 7 domains/hooks, and passive events.

local T = bsx.i18n.load()

local state = {
  wind_mult = 1.0,
  wind_hook_on = false,
  snapshot_loaded = false,
  pulse_mode = 'idle',
  pulse_val = 0.0,
  counts = {
    fishing_result = 0,
    loot_pickup = 0,
    pet_summoned = 0,
    boss_rush_event = 0,
  },
}

local wind_hook = nil
local pulse_tween = nil

local panel = bsx.ui.panel(T('ui.title'))
local status_lbl, recipe_lbl, dye_lbl, pets_lbl, events_lbl, pulse_lbl

local function clamp_text(s, limit)
  local max_b = limit or 127
  local txt = tostring(s or ''):gsub('%z', ' ')
  if #txt <= max_b then return txt end
  local cut = max_b - 3
  while cut > 0 do
    local b = string.byte(txt, cut + 1)
    if not b or b < 0x80 or b >= 0xC0 then break end
    cut = cut - 1
  end
  return string.sub(txt, 1, cut) .. '...'
end

local function format_pulse_text()
  if state.pulse_mode == 'running' then
    return clamp_text(T('pulse.value', { val = string.format('%.2f', state.pulse_val) }))
  elseif state.pulse_mode == 'done' then
    return clamp_text(T('pulse.complete'))
  end
  return clamp_text(T('pulse.idle'))
end

local function format_events_text()
  return clamp_text(T('events.summary', {
    fish = state.counts.fishing_result,
    loot = state.counts.loot_pickup,
    pet = state.counts.pet_summoned,
    boss = state.counts.boss_rush_event,
  }))
end

local function refresh_events_label()
  if panel and events_lbl then
    panel:set_text(events_lbl, format_events_text())
  end
end

local function refresh_world_snapshot()
  state.snapshot_loaded = true
  local ok_r, recipes, r_err = pcall(game.recipes.find, '', 3)
  local ok_w, wind, w_err = pcall(game.world.wind_scale)
  local ok_d, dyes, d_err = pcall(game.appearance.dye_palettes, 8)
  local ok_b, ban_days = pcall(game.minigames.ban_duration_days)
  local ok_p, pets, p_err = pcall(game.pets.observed)

  if panel and status_lbl then
    local wtxt = (ok_w and wind ~= nil)
      and T('status.wind_val', { val = string.format('%.2f', wind) })
      or T('status.wind_err', { err = tostring(w_err) })
    local btxt = (ok_b and ban_days ~= nil)
      and T('status.ban_val', { val = tostring(ban_days) })
      or T('status.ban_unknown')
    panel:set_text(status_lbl, clamp_text(wtxt .. ' | ' .. btxt, 118))
  end
  if panel and recipe_lbl then
    if ok_r and type(recipes) == 'table' then
      local first = recipes[1]
        and (tostring(recipes[1].row) .. ':' .. tostring(recipes[1].name or recipes[1].display_name or '-'))
        or T('val.none')
      panel:set_text(recipe_lbl, clamp_text(T('recipes.sampled', { count = #recipes, first = first }), 118))
    else
      panel:set_text(recipe_lbl, clamp_text(T('recipes.err', { err = tostring(r_err) }), 118))
    end
  end
  if panel and dye_lbl then
    if ok_d and type(dyes) == 'table' then
      panel:set_text(dye_lbl, clamp_text(T('dyes.counts', {
        groups = #(dyes.color_groups or {}),
        textures = #(dyes.texture_palettes or {}),
      }), 118))
    else
      panel:set_text(dye_lbl, clamp_text(T('dyes.err', { err = tostring(d_err) }), 118))
    end
  end
  if panel and pets_lbl then
    if ok_p and type(pets) == 'table' then
      panel:set_text(pets_lbl, clamp_text(T('pets.count', { count = #pets }), 118))
    else
      panel:set_text(pets_lbl, clamp_text(T('pets.err', { err = tostring(p_err) }), 118))
    end
  end
end

local retry_wind = false
local function sync_wind_hook(retry)
  local ok, reason
  if state.wind_hook_on then
    if wind_hook then
      ok, reason = wind_hook:set({ mult = state.wind_mult })
    elseif game.hooks and game.hooks.add then
      wind_hook, reason = game.hooks.add('on_wind', { mult = state.wind_mult, add = 0.0, priority = 0 })
      ok = wind_hook
    end
  elseif wind_hook then
    ok, reason = wind_hook:remove()
    if ok or not reason then wind_hook = nil; return end
    if not retry_wind then
      retry_wind = true
      bsx.after(1000, function()
        retry_wind = false
        if wind_hook and not state.wind_hook_on then sync_wind_hook(true) end
      end)
    end
  else
    return
  end
  if not ok and not retry then
    bsx.ui.toast(clamp_text(reason or T('status.read_only'), 159), { level = 'warn' })
  end
end

local function build_panel()
  if not panel then return end
  panel:clear()
  panel:colored_text(T('ui.header'), { r = 0.45, g = 0.85, b = 1.0, a = 1.0 })
  panel:tooltip(T('tip.overview'))

  panel:begin_tab_bar('api7_showcase_tabs')

  panel:tab(T('tab.overview'))
  status_lbl = panel:text(T('status.waiting'))
  pulse_lbl = panel:text(format_pulse_text())
  panel:button(T('btn.tween_pulse'), function()
    if pulse_tween and pulse_tween.cancel then pulse_tween:cancel() end
    pulse_tween = bsx.tween.to(0.0, 1.0, 0.35, {
      ease = 'out_quad',
      on_update = function(v)
        state.pulse_mode = 'running'
        state.pulse_val = v
        if panel and pulse_lbl then
          panel:set_text(pulse_lbl, format_pulse_text())
        end
      end,
      on_done = function()
        state.pulse_mode = 'done'
        if panel and pulse_lbl then
          panel:set_text(pulse_lbl, format_pulse_text())
        end
      end,
    })
  end)
  panel:same_line()
  panel:button(T('btn.audio_check'), function()
    local vol = bsx.audio.master_volume()
    bsx.ui.toast(clamp_text(T('toast.audio_vol', { vol = string.format('%.2f', vol) }), 159), { title = T('ui.title'), level = 'info' })
  end)
  panel:end_tab()

  panel:tab(T('tab.recipes_wind'))
  recipe_lbl = panel:text(T('recipes.waiting'))
  dye_lbl = panel:text(T('dyes.waiting'))
  panel:drag_float(T('opt.wind_mult'), state.wind_mult, 0.05, 0.0, 5.0, function(v)
    state.wind_mult = v
    if state.wind_hook_on then sync_wind_hook() end
  end)
  panel:checkbox(T('opt.wind_hook'), state.wind_hook_on, function(v)
    state.wind_hook_on = (v == true)
    sync_wind_hook()
  end)
  local sample_ok, sample_rows = pcall(game.recipes.find, '', 3)
  panel:begin_table('api7_sample_recipes', 3, { T('tbl.row'), T('tbl.name'), T('tbl.scale') })
  if sample_ok and type(sample_rows) == 'table' and #sample_rows > 0 then
    for _, row in ipairs(sample_rows) do
      panel:table_row()
      panel:table_cell(tostring(row.row or '?'))
      panel:table_cell(clamp_text(row.name or row.display_name or '-', 32))
      panel:table_cell(tostring(row.fixed_material_count or '-'))
    end
  else
    panel:table_row()
    panel:table_cell('1')
    panel:table_cell(T('tbl.sample_fallback'))
    panel:table_cell('0.50x')
  end
  panel:end_table()
  panel:end_tab()

  panel:tab(T('tab.events_pets'))
  pets_lbl = panel:text(T('pets.waiting'))
  events_lbl = panel:text(format_events_text())
  panel:button(T('btn.refresh'), function()
    refresh_world_snapshot()
  end)
  panel:end_tab()

  panel:end_tab_bar()
end

build_panel()

bsx.on('language_changed', function()
  if panel and panel:active() then
    panel:set_title(T('ui.title'))
    build_panel()
    if state.snapshot_loaded then
      refresh_world_snapshot()
    end
  end
end)

for name, _ in pairs(state.counts) do
  bsx.on(name, function()
    state.counts[name] = state.counts[name] + 1
    refresh_events_label()
  end)
end

bsx.on('world_ready', function()
  refresh_world_snapshot()
  refresh_events_label()
  local vol = bsx.audio.master_volume()
  local ok_w, wind = pcall(game.world.wind_scale)
  local ok_r, recipes = pcall(game.recipes.find, '', 3)
  bsx.log(string.format('API7_SHOWCASE_READY recipes=%s wind=%s audio_vol=%.2f',
    (ok_r and type(recipes) == 'table') and tostring(#recipes) or 'nil',
    ok_w and tostring(wind) or 'nil',
    vol))
end)

function on_unload()
  if wind_hook and wind_hook.remove then
    wind_hook:remove()
    wind_hook = nil
  end
  if pulse_tween and pulse_tween.cancel then
    pulse_tween:cancel()
    pulse_tween = nil
  end
end

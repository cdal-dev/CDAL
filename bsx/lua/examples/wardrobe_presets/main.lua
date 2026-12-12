-- Wardrobe Presets: save and restore player appearance presets as JSON via BSX Lua API 6.

local T = bsx.i18n.load()

local SLOTS = {
  { id = '1', key = 'slot.1' },
  { id = '2', key = 'slot.2' },
  { id = '3', key = 'slot.3' },
}

local state = {
  auto_town = bsx.config.bool('WardrobePresets', 'AutoTown', false),
  status_key = 'status.ready',
  status_vars = nil,
  summary_ready = false,
  dyes_cnt = -1,
  visuals_cnt = -1,
  log_summary = 'Dyes/Visuals: waiting for world_ready',
}

local function clamp_text(text, limit)
  local max_b = limit or 127
  local s = tostring(text or ''):gsub('%z', ' ')
  if #s <= max_b then return s end
  local cut = max_b - 3
  while cut > 0 do
    local b = string.byte(s, cut + 1)
    if not b or b < 0x80 or b >= 0xC0 then break end
    cut = cut - 1
  end
  return string.sub(s, 1, cut) .. '...'
end

local function json_slot_file(slot_id)
  return 'preset_' .. slot_id .. '.json'
end

local function legacy_slot_file(slot_id)
  return 'preset_' .. slot_id .. '.txt'
end

local function count_table(t)
  local n = 0
  if type(t) ~= 'table' then return 0 end
  for _ in pairs(t) do n = n + 1 end
  return n
end

local function encode_preset(preset, dyes, visuals)
  local parts_str = {}
  if type(preset and preset.parts) == 'table' then
    for k, mode in pairs(preset.parts) do
      parts_str[tostring(k)] = tonumber(mode) or 0
    end
  end
  return bsx.json.encode({
    version = 2,
    parts = parts_str,
    customization = type(preset and preset.customization) == 'table' and preset.customization or nil,
    dye_slots = type(dyes) == 'table' and #dyes or 0,
    visual_slots = type(visuals) == 'table' and #visuals or 0,
    equipped_dyes = type(dyes) == 'table' and dyes or {},
    visual_items = type(visuals) == 'table' and visuals or {},
  }, { pretty = true })
end

local function deserialize_legacy(raw)
  local parts = {}
  local count = 0
  for line in string.gmatch(raw or '', '[^\r\n]+') do
    local k, v = string.match(line, '^(%d+)=(-?%d+)$')
    if k and v then
      parts[tonumber(k)] = tonumber(v)
      count = count + 1
    end
  end
  if count == 0 then return nil end
  return { parts = parts }, 0, 0
end

local function load_preset_slot(slot_id)
  local jfile = json_slot_file(slot_id)
  if bsx.fs.exists(jfile) then
    local ok_r, raw = pcall(bsx.fs.read, jfile)
    if ok_r and type(raw) == 'string' then
      local doc = bsx.json.decode(raw)
      if type(doc) == 'table' then
        local parts = {}
        if type(doc.parts) == 'table' then
          for k, v in pairs(doc.parts) do
            local nk = tonumber(k)
            if nk and type(v) == 'number' then
              parts[nk] = v
            end
          end
        end
        return { parts = parts, customization = doc.customization }, tonumber(doc.dye_slots) or 0, tonumber(doc.visual_slots) or 0
      end
    end
  end
  local lfile = legacy_slot_file(slot_id)
  if bsx.fs.exists(lfile) then
    local ok_r, raw = pcall(bsx.fs.read, lfile)
    if ok_r and type(raw) == 'string' then
      return deserialize_legacy(raw)
    end
  end
  return nil
end

local panel = bsx.ui.panel(T('ui.title'))
local status_lbl
local summary_lbl

local function format_status()
  local vars = state.status_vars
  if vars and vars.slot_key then
    local resolved = {}
    for k, v in pairs(vars) do resolved[k] = v end
    resolved.slot = T(vars.slot_key)
    vars = resolved
  end
  return clamp_text(T('status.line', { msg = T(state.status_key, vars) }))
end

local function format_summary()
  if not state.summary_ready then
    return clamp_text(T('summary.waiting'))
  end
  return clamp_text(T('summary.line', {
    dyes = state.dyes_cnt >= 0 and tostring(state.dyes_cnt) or T('val.na'),
    visuals = state.visuals_cnt >= 0 and tostring(state.visuals_cnt) or T('val.na'),
  }))
end

local function set_status(key, vars)
  state.status_key = key
  state.status_vars = vars
  if panel and status_lbl then
    panel:set_text(status_lbl, format_status())
  end
end

local function refresh_appearance_summary()
  local ok_d, dyes = pcall(game.appearance.equipped_dyes)
  local ok_v, visuals = pcall(game.appearance.visual_items)
  state.dyes_cnt = (ok_d and type(dyes) == 'table') and #dyes or -1
  state.visuals_cnt = (ok_v and type(visuals) == 'table') and #visuals or -1
  state.summary_ready = true
  local parts = {}
  parts[#parts + 1] = state.dyes_cnt >= 0 and ('Dyes=' .. state.dyes_cnt) or 'Dyes=n/a'
  parts[#parts + 1] = state.visuals_cnt >= 0 and ('VisualSlots=' .. state.visuals_cnt) or 'VisualSlots=n/a'
  state.log_summary = table.concat(parts, ' | ')
  if panel and summary_lbl then
    panel:set_text(summary_lbl, format_summary())
  end
  return dyes, visuals
end

local function save_slot(slot_id, slot_key)
  local preset, err = game.appearance.export_preset()
  if not preset then
    set_status('status.export_unavail', { err = tostring(err) })
    return
  end
  local dyes, visuals = refresh_appearance_summary()
  local encoded, jerr = encode_preset(preset, dyes, visuals)
  if not encoded then
    set_status('status.encode_failed', { err = tostring(jerr) })
    return
  end
  local ok, werr = pcall(bsx.fs.write, json_slot_file(slot_id), encoded)
  if ok then
    set_status('status.saved', {
      slot_key = slot_key,
      parts = count_table(preset.parts),
      dyes = type(dyes) == 'table' and #dyes or 0,
      visuals = type(visuals) == 'table' and #visuals or 0,
    })
    bsx.ui.toast(clamp_text(T('toast.saved', { slot = T(slot_key) }), 159), { title = T('ui.title') })
  else
    set_status('status.save_failed', { err = tostring(werr) })
  end
end

local function apply_slot(slot_id, slot_key)
  local preset, d_cnt, v_cnt = load_preset_slot(slot_id)
  if not preset then
    set_status('status.not_saved', { slot_key = slot_key })
    return
  end
  if not game.appearance.apply_preset then return set_status('status.read_only') end
  local ok, err = game.appearance.apply_preset(preset)
  if ok then
    set_status('status.applied', {
      slot_key = slot_key,
      parts = count_table(preset.parts),
      dyes = d_cnt or 0,
      visuals = v_cnt or 0,
    })
  else
    set_status('status.apply_failed', { err = tostring(err) })
  end
end

local function build_panel()
  if not panel then return end
  panel:clear()
  status_lbl = panel:text(format_status())
  summary_lbl = panel:text(format_summary())
  for _, slot in ipairs(SLOTS) do
    local s_id, s_key = slot.id, slot.key
    local s_name = T(s_key)
    panel:button(clamp_text(T('btn.save_slot', { slot = s_name })), function() save_slot(s_id, s_key) end)
    panel:same_line()
    panel:button(clamp_text(T('btn.apply_slot', { slot = s_name })), function() apply_slot(s_id, s_key) end)
  end
  panel:separator()
  panel:checkbox(T('opt.auto_town'), state.auto_town, function(v)
    state.auto_town = (v == true)
    bsx.config.set('WardrobePresets', 'AutoTown', state.auto_town)
    bsx.config.save()
  end)
  panel:button(T('btn.refresh'), function() refresh_appearance_summary() end)
  panel:same_line()
  panel:button(T('btn.reset'), function()
    if not game.appearance.clear_part_overrides then return set_status('status.read_only') end
    local ok, err = game.appearance.clear_part_overrides()
    if ok then
      set_status('status.cleared')
    else
      set_status('status.clear_failed', { err = tostring(err) })
    end
  end)
end

build_panel()

bsx.on('language_changed', function()
  if panel and panel:active() then
    panel:set_title(T('ui.title'))
    build_panel()
  end
end)

pcall(bsx.on, 'zone_changed', function(e)
  if state.auto_town and e and e.in_town and not e.prev_in_town then
    apply_slot('1', 'slot.1')
  end
end)

bsx.on('world_ready', function()
  refresh_appearance_summary()
  bsx.log('WARDROBE_PRESETS_READY ' .. state.log_summary)
end)

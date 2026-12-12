-- World Explorer (API 6): tabbed browser for Wave 15 definition tables and Wave 16 live readers/hooks.

local T = bsx.i18n.load()

local TABLE_IDS = { 'items', 'characters', 'skills', 'buffs', 'quests', 'stores', 'craft_tools' }
local TABLE_LABEL_KEYS = {
  'tbl.items',
  'tbl.characters',
  'tbl.skills',
  'tbl.buffs',
  'tbl.quests',
  'tbl.stores',
  'tbl.craft_tools',
}
local MAX_ROWS = 50

local state = {
  table_idx = 2,
  query = '',
  cursor = 0,
  next_cursor = nil,
  faction_a = 1,
  faction_b = 2,
  cool_hook_on = false,
  cool_mult = 0.50,
  loot_hook_on = false,
  loot_mult = 2.00,
  table_loaded = false,
  world_loaded = false,
  selected_row_idx = nil,
  cool_err = nil,
  loot_err = nil,
}

local cool_handle = nil
local loot_handle = nil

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

local function table_display_name(idx)
  return T(TABLE_LABEL_KEYS[idx] or 'tbl.characters')
end

local panel = bsx.ui.panel(T('ui.title'))
local table_summary_lbl
local table_listbox_id
local table_rows_cache = {}
local last_table_err = nil
local buffs_lbl, quests_lbl, sublevels_lbl, dyes_lbl, visuals_lbl, agreement_lbl, hooks_lbl

local function build_listbox_payload()
  local kind_lbl = table_display_name(state.table_idx)
  local list_items = {}
  if not state.table_loaded then
    list_items[1] = { label = T('list.loading'), category = T('cat.table') }
  elseif #table_rows_cache > 0 then
    for i = 1, #table_rows_cache do
      local r = table_rows_cache[i]
      local disp = r.display_name
      local internal = r.name or r.internal_name
      local title = (disp and disp ~= '' and internal and disp ~= internal)
        and (tostring(disp) .. ' (' .. tostring(internal) .. ')')
        or tostring(disp or internal or '-')
      local id_str = tostring(r.row or r.id or i)
      local key_str = r.key and T('cat.key', { key = tostring(r.key) }) or kind_lbl
      list_items[#list_items + 1] = {
        label = clamp_text(string.format('#%s %s', id_str, title), 110),
        category = clamp_text(key_str, 40),
      }
    end
  else
    list_items[1] = { label = T('list.no_rows'), category = clamp_text(kind_lbl, 40) }
  end
  return list_items
end

local function render_table_summary()
  if not (panel and table_summary_lbl) then return end
  if not state.table_loaded then
    panel:set_text(table_summary_lbl, clamp_text(T('table.prompt'), 118))
    return
  end
  if state.selected_row_idx and table_rows_cache[state.selected_row_idx] then
    local r = table_rows_cache[state.selected_row_idx]
    local title = r.display_name or r.name or r.internal_name or '-'
    panel:set_text(table_summary_lbl, clamp_text(T('table.selected', {
      id = tostring(r.row or r.id or state.selected_row_idx),
      key = tostring(r.key or '-'),
      title = tostring(title),
    }), 118))
    return
  end
  local kind_lbl = table_display_name(state.table_idx)
  if last_table_err then
    panel:set_text(table_summary_lbl, clamp_text(T('table.unavailable', {
      kind = kind_lbl,
      err = tostring(last_table_err),
    }), 118))
  else
    local nxt = state.next_cursor and T('table.next', { cursor = tostring(state.next_cursor) }) or T('table.end')
    panel:set_text(table_summary_lbl, clamp_text(T('table.rows_summary', {
      kind = kind_lbl,
      count = #table_rows_cache,
      nxt = nxt,
    }), 118))
  end
end

local function run_table_search(next_page)
  local kind_id = TABLE_IDS[state.table_idx] or 'characters'
  local cur = next_page and (state.next_cursor or 0) or 0
  state.cursor = cur
  state.selected_row_idx = nil

  local rows, next_or_err
  if kind_id == 'items' then
    local ok, r, e = pcall(game.items.find, state.query, MAX_ROWS, cur)
    rows = ok and r or nil
    next_or_err = ok and e or r
  elseif kind_id == 'characters' then
    local ok, r, e = pcall(game.characters.find, state.query, MAX_ROWS, cur)
    rows, next_or_err = ok and r or nil, ok and e or r
  elseif kind_id == 'skills' then
    local ok, r, e = pcall(game.skills.find, state.query, MAX_ROWS, cur)
    rows, next_or_err = ok and r or nil, ok and e or r
  elseif kind_id == 'buffs' then
    local ok, r, e = pcall(game.buffs.find, state.query, MAX_ROWS, cur)
    rows, next_or_err = ok and r or nil, ok and e or r
  elseif kind_id == 'quests' then
    local ok, r, e = pcall(game.quests.find, state.query, MAX_ROWS, cur)
    rows, next_or_err = ok and r or nil, ok and e or r
  elseif kind_id == 'stores' then
    local ok, r, e = pcall(game.stores.find, state.query, MAX_ROWS, cur)
    rows, next_or_err = ok and r or nil, ok and e or r
  else
    local ok, r, e = pcall(game.craft_tools.find, state.query, MAX_ROWS, cur)
    rows, next_or_err = ok and r or nil, ok and e or r
  end

  state.table_loaded = true
  if type(next_or_err) == 'number' then
    state.next_cursor = next_or_err
  else
    state.next_cursor = nil
  end

  if type(rows) == 'table' then
    table_rows_cache = rows
    last_table_err = nil
  else
    table_rows_cache = {}
    last_table_err = next_or_err
  end

  render_table_summary()
  if panel and table_listbox_id then
    panel:set_items(table_listbox_id, build_listbox_payload(), 1)
  end
end

local function refresh_world_state()
  state.world_loaded = true
  local ok_b, buffs, b_err = pcall(game.buffs.active)
  local ok_q, quests, q_err = pcall(game.quests.active)
  local ok_s, subs, s_err = pcall(game.skills.sublevels)
  local ok_d, dyes, d_err = pcall(game.appearance.equipped_dyes)
  local ok_v, visuals, v_err = pcall(game.appearance.visual_items)
  local ok_f, ag, f_err = pcall(game.factions.agreement, math.floor(state.faction_a), math.floor(state.faction_b))

  if panel and buffs_lbl then
    local msg
    if ok_b and type(buffs) == 'table' then
      local detail = buffs[1] and (' (' .. tostring(buffs[1].name or buffs[1].buff_row) .. ')') or ''
      msg = T('world.buffs_val', { count = #buffs, detail = detail })
    else
      msg = T('world.buffs_err', { err = tostring(b_err) })
    end
    panel:set_text(buffs_lbl, clamp_text(msg, 118))
  end
  if panel and quests_lbl then
    local done = 0
    if ok_q and type(quests) == 'table' then
      for _, q in ipairs(quests) do if q.completed then done = done + 1 end end
      panel:set_text(quests_lbl, clamp_text(T('world.quests_val', { count = #quests, done = done }), 118))
    else
      panel:set_text(quests_lbl, clamp_text(T('world.quests_err', { err = tostring(q_err) }), 118))
    end
  end
  if panel and sublevels_lbl then
    local msg
    if ok_s and type(subs) == 'table' then
      local detail = subs[1]
        and (' (' .. T('world.sublevel_item', { key = tostring(subs[1].key), level = tostring(subs[1].level) }) .. ')')
        or ''
      msg = T('world.sublevels_val', { count = #subs, detail = detail })
    else
      msg = T('world.sublevels_err', { err = tostring(s_err) })
    end
    panel:set_text(sublevels_lbl, clamp_text(msg, 118))
  end
  if panel and dyes_lbl then
    local msg = (ok_d and type(dyes) == 'table')
      and T('world.dyes_val', { count = #dyes })
      or T('world.dyes_err', { err = tostring(d_err) })
    panel:set_text(dyes_lbl, clamp_text(msg, 118))
  end
  if panel and visuals_lbl then
    local msg = (ok_v and type(visuals) == 'table')
      and T('world.visuals_val', { count = #visuals })
      or T('world.visuals_err', { err = tostring(v_err) })
    panel:set_text(visuals_lbl, clamp_text(msg, 118))
  end
  if panel and agreement_lbl then
    local tag = ag == 3 and T('faction.allied')
      or (ag == 4 and T('faction.neutral')
      or (ag == 5 and T('faction.unknown') or tostring(ag)))
    local msg = (ok_f and ag ~= nil)
      and T('world.agreement_val', { a = state.faction_a, b = state.faction_b, tag = tag, code = ag })
      or T('world.agreement_err', { err = tostring(f_err) })
    panel:set_text(agreement_lbl, clamp_text(msg, 118))
  end

  return {
    buffs = (ok_b and type(buffs) == 'table') and #buffs or -1,
    quests = (ok_q and type(quests) == 'table') and #quests or -1,
    sublevels = (ok_s and type(subs) == 'table') and #subs or -1,
    dyes = (ok_d and type(dyes) == 'table') and #dyes or -1,
    visuals = (ok_v and type(visuals) == 'table') and #visuals or -1,
  }
end

local function format_hooks_text()
  local status_parts = {}
  if state.cool_hook_on or state.cool_err then
    if cool_handle and not state.cool_err then
      status_parts[#status_parts + 1] = T('hooks.cool_val', { mult = string.format('%.2f', state.cool_mult) })
    else
      status_parts[#status_parts + 1] = T('hooks.cool_err', { err = tostring(state.cool_err) })
    end
  end
  if state.loot_hook_on or state.loot_err then
    if loot_handle and not state.loot_err then
      status_parts[#status_parts + 1] = T('hooks.loot_val', { mult = string.format('%.2f', state.loot_mult) })
    else
      status_parts[#status_parts + 1] = T('hooks.loot_err', { err = tostring(state.loot_err) })
    end
  end
  return clamp_text(#status_parts > 0 and table.concat(status_parts, ', ') or T('hooks.idle'), 118)
end

local function sync_hook(handle, enabled, channel, mult)
  if not enabled then
    if handle then
      local removed, err = handle:remove()
      if not removed and err then return handle, err end
    end
    return nil
  end
  if handle then
    local _, err = handle:set({ mult = mult })
    return handle, err
  end
  if not (game.hooks and game.hooks.add) then return nil, T('status.read_only') end
  return game.hooks.add(channel, { mult = mult })
end

local retry_pending = false
local function sync_hooks(retry)
  if not retry or not state.cool_hook_on then
    cool_handle, state.cool_err = sync_hook(cool_handle, state.cool_hook_on, 'on_item_cooldown', state.cool_mult)
  end
  if not retry or not state.loot_hook_on then
    loot_handle, state.loot_err = sync_hook(loot_handle, state.loot_hook_on, 'on_loot_drop', state.loot_mult)
  end
  if not retry_pending and ((cool_handle and not state.cool_hook_on) or (loot_handle and not state.loot_hook_on)) then
    retry_pending = true
    bsx.after(1000, function()
      retry_pending = false
      sync_hooks(true)
    end)
  end
  if panel and hooks_lbl then
    panel:set_text(hooks_lbl, format_hooks_text())
  end
end

local function build_panel()
  if not panel then return end
  panel:clear()
  panel:begin_tab_bar('wx_tabs')

  panel:tab(T('tab.tables'))
  panel:combo(T('opt.table'), T.list(TABLE_LABEL_KEYS), state.table_idx, function(idx)
    state.table_idx = idx
    run_table_search(false)
  end)
  panel:input_text(T('opt.query'), state.query, function(q)
    state.query = q or ''
    run_table_search(false)
  end)
  panel:button(T('btn.search'), function() run_table_search(false) end)
  panel:same_line()
  panel:button(T('btn.next_page'), function() run_table_search(true) end)
  table_summary_lbl = panel:text(T('table.prompt'))
  local sel_idx = state.selected_row_idx or 1
  table_listbox_id = panel:listbox(T('list.table_rows'), build_listbox_payload(), { selected = sel_idx, height = 220, searchable = true }, function(idx)
    local r = table_rows_cache[idx]
    if r and table_summary_lbl then
      state.selected_row_idx = idx
      render_table_summary()
    end
  end)
  render_table_summary()
  panel:end_tab()

  panel:tab(T('tab.player_world'))
  panel:button(T('btn.refresh_world'), function() refresh_world_state() end)
  buffs_lbl = panel:text(T('world.buffs_wait'))
  quests_lbl = panel:text(T('world.quests_wait'))
  sublevels_lbl = panel:text(T('world.sublevels_wait'))
  dyes_lbl = panel:text(T('world.dyes_wait'))
  visuals_lbl = panel:text(T('world.visuals_wait'))
  panel:slider(T('opt.faction_a'), 0, 20, state.faction_a, function(v)
    state.faction_a = math.floor(v + 0.5)
    refresh_world_state()
  end)
  panel:slider(T('opt.faction_b'), 0, 20, state.faction_b, function(v)
    state.faction_b = math.floor(v + 0.5)
    refresh_world_state()
  end)
  agreement_lbl = panel:text(T('world.agreement_wait'))
  panel:end_tab()

  panel:tab(T('tab.hooks'))
  hooks_lbl = panel:text(format_hooks_text())
  panel:checkbox(T('opt.scale_cooldowns'), state.cool_hook_on, function(v)
    state.cool_hook_on = (v == true)
    sync_hooks()
  end)
  panel:slider(T('opt.cooldown_mult'), 0.1, 2.0, state.cool_mult, function(v)
    state.cool_mult = v
    if state.cool_hook_on then sync_hooks() end
  end)
  panel:checkbox(T('opt.scale_loot'), state.loot_hook_on, function(v)
    state.loot_hook_on = (v == true)
    sync_hooks()
  end)
  panel:slider(T('opt.loot_mult'), 0.5, 5.0, state.loot_mult, function(v)
    state.loot_mult = v
    if state.loot_hook_on then sync_hooks() end
  end)
  panel:end_tab()

  panel:end_tab_bar()
end

build_panel()

bsx.on('language_changed', function()
  if panel and panel:active() then
    panel:set_title(T('ui.title'))
    build_panel()
    if state.world_loaded then
      refresh_world_state()
    end
  end
end)

bsx.on('world_ready', function()
  local summary = refresh_world_state()
  run_table_search(false)
  bsx.log(string.format('WORLD_EXPLORER_READY buffs=%d quests=%d sublevels=%d dyes=%d visuals=%d',
    summary.buffs, summary.quests, summary.sublevels, summary.dyes, summary.visuals))
end)

-- Multi-File Kit: demonstrates require(), bsx.json, sandboxed bsx.fs, bsx.ui v3 tabs/color, and bsx.draw v2 font_scale.

local T = bsx.i18n.load()
local fmt = require('helpers.format')

local THEME_DIR = 'presets'
local THEME_FILE = 'presets/theme.json'

local state = {
  title = 'BSX Multi-File Kit',
  accent = '#64E6FFFF',
  scale = 1.35,
  show_banner = false,
  status_key = 'status.ready',
  status_vars = nil,
  files_ok = false,
  files_list = nil,
  files_log_summary = '(none)',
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

local function refresh_files()
  local ok, list = pcall(bsx.fs.list, THEME_DIR)
  state.files_ok = ok == true
  state.files_list = ok and list or nil
  state.files_log_summary = ok and fmt.summarize_files(list) or '(unavailable)'
end

local function format_files_ui()
  local summary = state.files_ok and fmt.summarize_files(state.files_list, T) or T('files.unavailable')
  return clamp_text(T('files.line', { dir = THEME_DIR, summary = summary }))
end

local function format_status_ui()
  local msg = T(state.status_key, state.status_vars)
  return clamp_text(T('status.line', { msg = msg }))
end

local function load_theme()
  if not bsx.fs.exists(THEME_FILE) then
    refresh_files()
    return false, 'status.no_theme', nil
  end
  local ok_read, raw = pcall(bsx.fs.read, THEME_FILE)
  if not ok_read or type(raw) ~= 'string' then
    refresh_files()
    return false, 'status.load_failed', { err = tostring(raw) }
  end
  local decoded, err = bsx.json.decode(raw)
  if type(decoded) ~= 'table' then
    refresh_files()
    return false, 'status.load_failed', { err = tostring(err) }
  end
  if type(decoded.title) == 'string' and decoded.title ~= '' then
    state.title = decoded.title
  end
  state.accent = fmt.sanitize_hex(decoded.accent, state.accent)
  if type(decoded.scale) == 'number' then
    state.scale = math.max(0.5, math.min(4.0, decoded.scale))
  end
  refresh_files()
  return true, 'status.loaded', { file = THEME_FILE }
end

local function save_theme()
  if not bsx.fs.exists(THEME_DIR) then
    pcall(bsx.fs.mkdir, THEME_DIR)
  end
  local encoded, err = bsx.json.encode({
    title = state.title,
    accent = state.accent,
    scale = state.scale,
  }, { pretty = true })
  if not encoded then
    return false, 'status.save_failed', { err = tostring(err) }
  end
  local ok_write, werr = pcall(bsx.fs.write, THEME_FILE, encoded)
  refresh_files()
  if not ok_write then
    return false, 'status.save_failed', { err = tostring(werr) }
  end
  return true, 'status.saved', { file = THEME_FILE }
end

load_theme()
if not bsx.fs.exists(THEME_FILE) then
  save_theme()
end

local panel = bsx.ui.panel(T('ui.title'))
local status_lbl
local files_lbl

local function update_labels(key, vars)
  if key then
    state.status_key = key
    state.status_vars = vars
  end
  if panel and status_lbl then
    panel:set_text(status_lbl, format_status_ui())
  end
  if panel and files_lbl then
    panel:set_text(files_lbl, format_files_ui())
  end
end

local function build_panel()
  if not panel then return end
  panel:clear()
  panel:begin_tab_bar('kit_tabs')

  panel:tab(T('tab.theme'))
  panel:input_text(T('opt.banner_title'), state.title, function(text)
    if text ~= '' then
      state.title = text
    end
  end)
  panel:color(T('opt.accent'), state.accent, function(_, hex)
    state.accent = fmt.sanitize_hex(hex, state.accent)
  end)
  panel:slider(T('opt.font_scale'), 0.5, 3.0, state.scale, function(v)
    state.scale = math.max(0.5, math.min(4.0, tonumber(v) or 1.0))
  end)
  panel:checkbox(T('opt.show_banner'), state.show_banner, function(v)
    state.show_banner = (v == true)
    if not state.show_banner then
      pcall(bsx.draw.clear)
    end
  end)
  panel:end_tab()

  panel:tab(T('tab.files'))
  files_lbl = panel:text(format_files_ui())
  status_lbl = panel:text(format_status_ui())
  panel:button(T('btn.save'), function()
    local _, key, vars = save_theme()
    update_labels(key, vars)
  end)
  panel:same_line()
  panel:button(T('btn.reload'), function()
    local _, key, vars = load_theme()
    update_labels(key, vars)
  end)
  panel:end_tab()

  panel:end_tab_bar()
end

build_panel()

bsx.on('language_changed', function()
  if panel and panel:active() then
    panel:set_title(T('ui.title'))
    build_panel()
  end
end)

bsx.on('frame', function()
  if state.show_banner then
    pcall(bsx.draw.clear)
    pcall(bsx.draw.text, 28, 86, fmt.format_banner(state, T), state.accent, state.scale)
  end
end)

bsx.log('MULTI_FILE_KIT_READY files=' .. state.files_log_summary .. ' scale=' .. string.format('%.2f', state.scale))
bsx.on('world_ready', function()
  bsx.log('MULTI_FILE_KIT_WORLD_READY files=' .. state.files_log_summary)
end)

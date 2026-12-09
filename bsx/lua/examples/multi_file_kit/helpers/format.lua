-- Helper module loaded via require('helpers.format').

local M = {}

function M.sanitize_hex(hex, fallback)
  if type(hex) == 'string' and (hex:match('^#%x%x%x%x%x%x$') or hex:match('^#%x%x%x%x%x%x%x%x$')) then
    return string.upper(hex)
  end
  return fallback or '#64E6FFFF'
end

function M.summarize_files(files, T)
  if type(files) ~= 'table' or #files == 0 then
    return T and T('files.none') or '(none)'
  end
  local names = {}
  for i = 1, math.min(#files, 6) do
    names[#names + 1] = tostring(files[i])
  end
  if #files > 6 then
    local extra = #files - 6
    names[#names + 1] = T and T('files.more', { n = extra }) or string.format('(+%d more)', extra)
  end
  return table.concat(names, ', ')
end

function M.format_banner(cfg, T)
  local fallback = T and T('ui.title') or 'Multi-File Kit'
  local title = (type(cfg) == 'table' and type(cfg.title) == 'string' and cfg.title ~= '') and cfg.title or fallback
  local scale = (type(cfg) == 'table' and tonumber(cfg.scale)) or 1.0
  local scale_str = string.format('%.2f', scale)
  if T then
    return T('banner.format', { title = title, scale = scale_str })
  end
  return string.format('%s (scale %sx)', title, scale_str)
end

return M

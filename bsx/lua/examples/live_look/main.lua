-- Live Look: change head, hair and beard without the barber, keep them over loads, and color one material.

local PARTS = { "head", "hair", "beard" }
local FILE = "look.json"

local wanted = {} -- part name to choice
local own = {}    -- what the character wore before this script
local color
local panel = bsx.ui.panel("Live Look")
local status = panel:text("Waiting for your character")

local function say(text)
  panel:set_text(status, text)
  bsx.log(text)
end

local function save()
  local file, why = bsx.fs.write(FILE, assert(bsx.json.encode(wanted)))
  if not file then bsx.log("could not save the look: " .. tostring(why)) end
end

local function load()
  local text = bsx.fs.exists(FILE) and bsx.fs.read(FILE)
  local saved = text and bsx.json.decode(text)
  for _, part in ipairs(PARTS) do wanted[part] = type(saved) == "table" and tonumber(saved[part]) or nil end
end

-- Changes only what differs, so that applying the look doesn't start another round.
local function wear()
  local look, why = game.appearance.state()
  if not look then return say("Not available: " .. why) end
  local change, any = {}, false
  for part, value in pairs(wanted) do
    if look.mesh[part].value ~= value then change[part], any = value, true end
  end
  if not any then return end
  local result, reason = game.appearance.apply({ mesh = change })
  if not result then return say("Not changed: " .. reason) end
  for part, v in pairs(result.mesh) do say(part .. " is now " .. v.worn) end
end

local function step(part, by)
  local look, why = game.appearance.state()
  if not look or not look.ready then return say("Not now: " .. (why or look.reason)) end
  local now = look.mesh[part]
  if now.options == 0 then return say("This character has no " .. part .. " to choose") end
  wanted[part] = (now.value == 255 and 0 or now.value + by) % now.options
  save()
  wear()
end

local function paint()
  local part, name = bsx.config.string("LiveLook", "Part", ""), bsx.config.string("LiveLook", "Name", "")
  if color or part == "" or name == "" then return end
  local why
  color, why = game.appearance.set_material_color(part, bsx.config.int("LiveLook", "Material", 1), name,
    bsx.config.string("LiveLook", "Color", "#aa3322"))
  say(color and ("Colored " .. part) or ("No color: " .. why))
end

for _, part in ipairs(PARTS) do
  panel:button("Previous " .. part, function() step(part, -1) end)
  panel:button("Next " .. part, function() step(part, 1) end)
end
panel:button("Back to my own look", function()
  wanted = {}
  save()
  wanted = own
  wear()
  wanted = {}
end)
panel:button("List colors", function()
  local parts, why = game.appearance.part_materials()
  if not parts then return say("Not available: " .. why) end
  for _, part in ipairs(parts) do
    for i, material in ipairs(part.materials) do
      for name, value in pairs(material.colors) do
        bsx.log(("%s, material %d (%s): %s = %s"):format(part.name, i, material.name, name, value))
      end
    end
  end
  say("The colors are in the log")
end)

load()
bsx.on("appearance_ready", function(e)
  bsx.log("look ready: " .. e.reason .. " (" .. table.concat(e.parts, ", ") .. ")")
  if e.reason == "load" or e.reason == "character" then
    local look = game.appearance.state()
    own = {}
    if look then for _, part in ipairs(PARTS) do own[part] = look.mesh[part].value end end
    wear()
  end
  paint()
end)

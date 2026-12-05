local gridline = require("gridline")

local TRIES = 3
local WORDS = {
  invalid = "invalid",
  not_found = "missing",
  conflict = "conflict",
  out_of_bounds = "outside",
  busy = "busy",
  locked = "locked",
  unreachable = "unreachable",
  full = "full",
}

local function kind(err) return err:match("^([a-z_]+):") end

local function word(err)
  local w = WORDS[kind(err)]
  if not w then error(err) end
  return w
end

local function rect(x0, y0, x1, y1)
  return gridline.rect(math.min(x0, x1), math.min(y0, y1), math.abs(x1 - x0) + 1, math.abs(y1 - y0) + 1)
end

local calls, busy = 0, 0

-- Runs a write, trying it again at once while it is busy, and counts the calls.
local function write(fn)
  for n = 1, TRIES do
    calls = calls + 1
    local v, err = fn()
    if v ~= nil or kind(err) ~= "busy" then return v, err end
    busy = busy + 1
    if n == TRIES then return nil, err end
  end
end

local function move(client, m, layer, src, at)
  local vals, err = client:@@gl_read_rect(«m, layer, src»)
  if not vals then return nil, err end
  local moved, merr = write(function() return client:@@gl_copy_rect(«m, layer, src, layer, at») end)
  if not moved then return nil, merr end
  local left = {}
  for y = src.y, src.y + src.h - 1 do
    for x = src.x, src.x + src.w - 1 do
      local inside = at.x <= x and x < at.x + src.w and at.y <= y and y < at.y + src.h
      left[#left + 1] = inside and vals[(y - at.y) * src.w + x - at.x + 1] or 0
    end
  end
  local k, werr = write(function() return client:@@gl_write_rect(«m, layer, src, left») end)
  if not k then return string.format("moved %d then %s", moved, word(werr)) end
  return string.format("moved %d cleared %d", moved, k)
end

local function command(client, m, f)
  local layer, n = f[2], {}
  for i = 3, #f do
    if f[i]:find("^%-?%d+$") then n[#n + 1] = math.tointeger(f[i]) end
  end
  local cmd = f[1]
  if cmd == "set" then
    local was, err = write(function() return client:@@gl_set(«m, layer, gridline.point(n[1], n[2]), n[3]») end)
    if not was then return nil, err end
    return "was " .. was
  elseif cmd == "move" then
    return move(client, m, layer, rect(n[1], n[2], n[3], n[4]), gridline.point(n[5], n[6]))
  end
  local fn
  if cmd == "fill" then
    fn = function() return client:@@gl_fill_rect(«m, layer, rect(n[1], n[2], n[3], n[4]), n[5]») end
  elseif cmd == "flood" then
    fn = function() return client:@@gl_flood(«m, layer, gridline.point(n[1], n[2]), n[3]») end
  elseif cmd == "recolor" then
    fn = function() return client:@@gl_replace(«m, layer, rect(n[1], n[2], n[3], n[4]), n[5], n[6]») end
  elseif cmd == "bump" then
    fn = function() return client:@@gl_shift(«m, layer, rect(n[1], n[2], n[3], n[4]), n[5]») end
  elseif cmd == "copy" then
    local r, at = rect(n[1], n[2], n[3], n[4]), gridline.point(n[5], n[6])
    fn = function() return client:@@gl_copy_rect(«m, layer, r, f[7], at») end
  else
    return ""
  end
  local changed, err = write(fn)
  if not changed then return nil, err end
  return "changed " .. changed
end

local lines = {}
for line in io.read("a"):gmatch("[^\n]+") do lines[#lines + 1] = line end
local m = lines[1]:match("^map%s+(%S+)")
local client = gridline.connect()
local out = {}
for i = 2, #lines do
  local f = {}
  for w in lines[i]:gmatch("%S+") do f[#f + 1] = w end
  if #f > 0 then
    local text, err = command(client, m, f)
    out[#out + 1] = (text or word(err)) .. "\n"
  end
end
out[#out + 1] = string.format("attempts %d busy %d\n", calls, busy)
io.write(table.concat(out))

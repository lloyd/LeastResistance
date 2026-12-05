local gridline = require("gridline")

local WORDS = { out_of_bounds = "outside", unreachable = "unreachable", invalid = "invalid" }

local function kind(err) return err:match("^([a-z_]+):") end

local lines = {}
for line in io.read("a"):gmatch("[^\n]+") do lines[#lines + 1] = line end
local m, layer, wall, trail = lines[1]:match("^map%s+(%S+)%s+(%S+)%s+(%S+)%s+(%S+)")
wall = math.tointeger(wall)
local client = gridline.connect()
local out = {}

-- has_layer answers false for a missing layer, so only nil is a failure.
local found, err = client:@@gl_has_layer(«m, layer»)
if found then
  found, err = client:@@gl_has_layer(«m, trail»)
  if found == false then
    found, err = client:@@gl_add_layer(«m, trail, 0»)
    out[#out + 1] = "new trail\n"
  end
end
if found == nil then
  if kind(err) ~= "not_found" then error(err) end
  io.write("no map\n")
  return
elseif not found then
  io.write("no layer\n")
  return
end

local extent

local function command(f)
  local n = {}
  for i = 2, #f do n[i - 1] = math.tointeger(f[i]) end
  if f[1] == "trail" then
    if not extent then
      local r, rerr = client:@@gl_extent(«m»)
      if not r then return nil, rerr end
      extent = r
    end
    local bare, cerr = client:@@gl_count(«m, trail, extent, 0»)
    if not bare then return nil, cerr end
    return "trail " .. (extent.w * extent.h - bare)
  end
  local a, b = gridline.point(n[1], n[2]), gridline.point(n[3], n[4])
  if f[1] == "dist" then
    local d = {}
    for _, k in ipairs({ "manhattan", "chebyshev", "euclid2" }) do
      local v, derr = client:@@gl_distance(«a, b, k»)
      if not v then return nil, derr end
      d[#d + 1] = v
    end
    return string.format("manhattan %d chebyshev %d euclid2 %d", d[1], d[2], d[3])
  elseif f[1] == "steps" then
    local v, serr = client:@@gl_steps(«m, layer, a, b, wall»)
    if not v then return nil, serr end
    return tostring(v)
  elseif f[1] == "look" then
    local p, herr = client:@@gl_first_hit(«m, layer, a, b, wall»)
    if p then return string.format("hit %d %d", p.x, p.y) end
    if kind(herr) == "not_found" then return "clear" end
    return nil, herr
  elseif f[1] == "walk" then
    local route, rerr = client:@@gl_route(«m, layer, a, b, wall»)
    if not route then return nil, rerr end
    local cost, cerr = client:@@gl_path_cost(«m, layer, route»)
    if not cost then return nil, cerr end
    local head = string.format("steps %d cost %d", #route - 1, cost)
    local k, ferr = client:@@gl_fill_line(«m, trail, route, n[5]»)
    if k then return head .. " marked " .. k end
    if kind(ferr) == "locked" then return head .. " locked" end
    return nil, ferr
  end
  return ""
end

for i = 2, #lines do
  local f = {}
  for w in lines[i]:gmatch("%S+") do f[#f + 1] = w end
  if #f > 0 then
    local text, cerr = command(f)
    if text == nil then
      text = WORDS[kind(cerr)]
      if not text then error(cerr) end
    end
    out[#out + 1] = text .. "\n"
  end
end
io.write(table.concat(out))

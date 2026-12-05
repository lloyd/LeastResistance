local gridline = require("gridline")

local function rect(x0, y0, x1, y1)
  return gridline.rect(math.min(x0, x1), math.min(y0, y1), math.abs(x1 - x0) + 1, math.abs(y1 - y0) + 1)
end

local function corners(r)
  return string.format("%d %d %d %d", r.x, r.y, r.x + r.w - 1, r.y + r.h - 1)
end

-- A failure's kind, from the "kind: message" a failed call returns.
local function kind(err)
  return err:match("^([a-z_]+):")
end

-- The line a query prints, or nil and the failure.
local function query(client, m, layer, f)
  local n = {}
  for i = 2, #f do n[i - 1] = math.tointeger(f[i]) end
  if f[1] == "at" then
    return client:@@gl_get(«m, layer, gridline.point(n[1], n[2])»)
  elseif f[1] == "box" then
    local r = rect(n[1], n[2], n[3], n[4])
    local sum, err = client:@@gl_sum(«m, layer, r»)
    if not sum then return nil, err end
    local span, err2 = client:@@gl_extrema(«m, layer, r»)
    if not span then return nil, err2 end
    return string.format("sum %d min %d max %d", sum, span[1], span[2])
  elseif f[1] == "where" then
    local r, err = client:@@gl_bounds(«m, layer, n[1]»)
    if r then return corners(r) end
    if kind(err) == "not_found" then return "none" end
    return nil, err
  elseif f[1] == "region" then
    local p = gridline.point(n[1], n[2])
    local size, err = client:@@gl_region_size(«m, layer, p»)
    if not size then return nil, err end
    local r, err2 = client:@@gl_region_bounds(«m, layer, p»)
    if not r then return nil, err2 end
    return size .. " in " .. corners(r)
  elseif f[1] == "sight" then
    local hit, err = client:@@gl_first_hit(«m, layer, gridline.point(n[1], n[2]), gridline.point(n[3], n[4]), n[5]»)
    if hit then return string.format("blocked at %d %d", hit.x, hit.y) end
    if kind(err) == "not_found" then return "clear" end
    return nil, err
  elseif f[1] == "cost" then
    local pts = {}
    for i = 1, #n - 1, 2 do pts[#pts + 1] = gridline.point(n[i], n[i + 1]) end
    return client:@@gl_path_cost(«m, layer, pts»)
  end
end

local lines = {}
for line in io.read("a"):gmatch("[^\n]+") do lines[#lines + 1] = line end
local m, layer = lines[1]:match("^survey%s+(%S+)%s+(%S+)")
local client = gridline.connect()

local has, err = client:@@gl_has_layer(«m, layer»)
if has == nil then
  if kind(err) ~= "not_found" then error(err) end
  io.write("no map\n")
  return
elseif not has then
  io.write("no layer\n")
  return
end

local out = {}
for i = 2, #lines do
  local f = {}
  for w in lines[i]:gmatch("%S+") do f[#f + 1] = w end
  if #f > 0 then
    local text, qerr = query(client, m, layer, f)
    if text == nil then
      if kind(qerr) ~= "out_of_bounds" then error(qerr) end
      text = "outside"
    end
    out[#out + 1] = tostring(text) .. "\n"
  end
end
io.write(table.concat(out))

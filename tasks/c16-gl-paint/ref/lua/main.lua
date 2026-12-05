local gridline = require("gridline")

local WORDS = { out_of_bounds = "outside", locked = "locked", invalid = "invalid" }

local function points(n, first, last)
  local pts = {}
  for i = first, last - 1, 2 do pts[#pts + 1] = gridline.point(n[i], n[i + 1]) end
  return pts
end

local function changed(v, err)
  if v == nil then return nil, err end
  return "changed " .. v
end

local lines = {}
for line in io.read("a"):gmatch("[^\n]+") do lines[#lines + 1] = line end
local m, layer, w, h = lines[1]:match("^canvas%s+(%S+)%s+(%S+)%s+(%S+)%s+(%S+)")
local client = gridline.connect()
local out = {}

local function emit(s) out[#out + 1] = s .. "\n" end

local has, err = client:@@gl_has_layer(«m, layer»)
if has == nil then
  if not err:find("^not_found:") then error(err) end
  assert(client:@@gl_create_map(«m, math.tointeger(w), math.tointeger(h)»))
  emit("new map")
end
if not has then
  assert(client:@@gl_add_layer(«m, layer, 0»))
  emit("new layer")
end

local extent
-- The line a command prints, or nil and the failure.
local function command(f, n)
  local cmd = f[1]
  if cmd == "dot" then
    local v, e = client:@@gl_set(«m, layer, gridline.point(n[1], n[2]), n[3]»)
    if v == nil then return nil, e end
    return "was " .. v
  elseif cmd == "rect" then
    local rw, rh = math.abs(n[3] - n[1]) + 1, math.abs(n[4] - n[2]) + 1
    local r = gridline.rect(math.min(n[1], n[3]), math.min(n[2], n[4]), rw, rh)
    return changed(client:@@gl_fill_rect(«m, layer, r, n[5]»))
  elseif cmd == "frame" then
    local pts = points({ n[1], n[2], n[3], n[2], n[3], n[4], n[1], n[4], n[1], n[2] }, 1, 10)
    return changed(client:@@gl_fill_line(«m, layer, pts, n[5]»))
  elseif cmd == "line" then
    return changed(client:@@gl_fill_line(«m, layer, points(n, 1, #n - 1), n[#n]»))
  elseif cmd == "flood" then
    return changed(client:@@gl_flood(«m, layer, gridline.point(n[1], n[2]), n[3]»))
  elseif cmd == "swap" or cmd == "show" then
    extent = extent or assert(client:@@gl_extent(«m»))
    local cells, e = client:@@gl_read_rect(«m, layer, extent»)
    if not cells then return nil, e end
    if cmd == "show" then
      local rows = {}
      for y = 0, extent.h - 1 do
        rows[#rows + 1] = table.concat(cells, " ", y * extent.w + 1, (y + 1) * extent.w)
      end
      return table.concat(rows, "\n")
    end
    for i, v in ipairs(cells) do
      if v == n[1] then
        cells[i] = n[2]
      elseif v == n[2] then
        cells[i] = n[1]
      end
    end
    return changed(client:@@gl_write_rect(«m, layer, extent, cells»))
  end
end

for i = 2, #lines do
  local f, n = {}, {}
  for word in lines[i]:gmatch("%S+") do f[#f + 1] = word end
  for k = 2, #f do n[k - 1] = math.tointeger(f[k]) end
  if #f > 0 then
    local text, e = command(f, n)
    if text == nil then
      text = WORDS[e:match("^([a-z_]+):")]
      if not text then error(e) end
    end
    emit(text)
  end
end
io.write(table.concat(out))

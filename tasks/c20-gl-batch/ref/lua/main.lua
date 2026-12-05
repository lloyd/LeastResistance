local gridline = require("gridline")

local TRIES = 3

local function kind(err) return err:match("^([a-z_]+):") end

local function rect(n)
  local w, h = math.abs(n[3] - n[1]) + 1, math.abs(n[4] - n[2]) + 1
  return gridline.rect(math.min(n[1], n[3]), math.min(n[2], n[4]), w, h)
end

-- One batch command as one write call; how many cells it changed.
local function apply(client, m, layer, f)
  local n = {}
  for i = 2, #f do n[i - 1] = math.tointeger(f[i]) end
  local cmd = f[1]
  if cmd == "set" then
    local was, err = client:@@gl_set(«m, layer, gridline.point(n[1], n[2]), n[3]»)
    if was == nil then return nil, err end
    return was == n[3] and 0 or 1
  elseif cmd == "fill" then
    return client:@@gl_fill_rect(«m, layer, rect(n), n[5]»)
  elseif cmd == "flood" then
    return client:@@gl_flood(«m, layer, gridline.point(n[1], n[2]), n[3]»)
  elseif cmd == "recolor" then
    return client:@@gl_replace(«m, layer, rect(n), n[5], n[6]»)
  elseif cmd == "bump" then
    return client:@@gl_shift(«m, layer, rect(n), n[5]»)
  elseif cmd == "paste" then
    return client:@@gl_copy_rect(«m, layer, rect(n), layer, gridline.point(n[5], n[6])»)
  end
  local pts = {}
  for i = 1, #n - 1, 2 do pts[#pts + 1] = gridline.point(n[i], n[i + 1]) end
  return client:@@gl_fill_line(«m, layer, pts, n[#n]»)
end

-- Applies every command or none; the line to print.
local function run_batch(client, m, layer, body)
  local scratch = layer .. "_undo"
  local cloned, cerr = client:@@gl_clone_layer(«m, layer, scratch»)
  if not cloned then
    if kind(cerr) == "not_found" then return "no layer" end
    error(cerr)
  end
  local total = 0
  for k, f in ipairs(body) do
    local v, err
    for _ = 1, TRIES do
      v, err = apply(client, m, layer, f)
      if v or kind(err) ~= "busy" then break end
    end
    if not v then
      assert(client:@@gl_drop_layer(«m, layer»))
      assert(client:@@gl_rename_layer(«m, scratch, layer»))
      local w = kind(err)
      return string.format("undone at %d %s", k, w == "out_of_bounds" and "outside" or w)
    end
    total = total + v
  end
  assert(client:@@gl_drop_layer(«m, scratch»))
  return "done " .. total
end

local lines = {}
for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for w in line:gmatch("%S+") do f[#f + 1] = w end
  if #f > 0 then lines[#lines + 1] = f end
end
local m = lines[1][2]
local client = gridline.connect()
local extent, err = client:@@gl_extent(«m»)
if not extent then
  if kind(err) ~= "not_found" then error(err) end
  io.write("no map\n")
  return
end

local out = {}
local i = 2
while i <= #lines do
  local j = i + 1
  while lines[j][1] ~= "end" do j = j + 1 end
  out[#out + 1] = run_batch(client, m, lines[i][2], table.move(lines, i + 1, j - 1, 1, {})) .. "\n"
  i = j + 1
end
for _, layer in ipairs(assert(client:@@gl_layers(«m»))) do
  out[#out + 1] = layer .. " " .. assert(client:@@gl_sum(«m, layer, extent»)) .. "\n"
end
io.write(table.concat(out))

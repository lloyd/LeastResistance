local gridline = require("gridline")

local WORDS = {
  not_found = "missing",
  conflict = "exists",
  full = "full",
  out_of_bounds = "outside",
  locked = "locked",
  invalid = "invalid",
}

local function rect(x0, y0, x1, y1)
  return gridline.rect(math.min(x0, x1), math.min(y0, y1), math.abs(x1 - x0) + 1, math.abs(y1 - y0) + 1)
end

-- The text for a call that returns true on success.
local function ok(done, err)
  if done == nil then return nil, err end
  return "ok"
end

-- A new layer target: the first source with the others stamped on it in
-- order, or no new layer at all when a step fails.
local function flatten(client, m, extent, target, sources)
  local done, err = client:@@gl_clone_layer(«m, sources[1], target»)
  if not done then return nil, err end
  local total = 0
  for i = 2, #sources do
    local n, serr = client:@@gl_stamp(«m, sources[i], extent, target, gridline.point(0, 0), 0»)
    if not n then
      assert(client:@@gl_drop_layer(«m, target»))
      return nil, serr
    end
    total = total + n
  end
  return "changed " .. total
end

local function command(client, m, extent, f)
  local n = {}
  for i = 2, #f do n[i] = math.tointeger(f[i]) end
  local cmd = f[1]
  if cmd == "new" then
    return ok(client:@@gl_add_layer(«m, f[2], n[3]»))
  elseif cmd == "dup" then
    return ok(client:@@gl_clone_layer(«m, f[2], f[3]»))
  elseif cmd == "rename" then
    return ok(client:@@gl_rename_layer(«m, f[2], f[3]»))
  elseif cmd == "drop" then
    return ok(client:@@gl_drop_layer(«m, f[2]»))
  elseif cmd == "layers" then
    local names, err = client:@@gl_layers(«m»)
    if not names then return nil, err end
    table.insert(names, 1, "layers")
    return table.concat(names, " ")
  elseif cmd == "stamp" or cmd == "copy" then
    local r, at = rect(n[3], n[4], n[5], n[6]), gridline.point(n[8], n[9])
    local count, err
    if cmd == "stamp" then
      count, err = client:@@gl_stamp(«m, f[2], r, f[7], at, 0»)
    else
      count, err = client:@@gl_copy_rect(«m, f[2], r, f[7], at»)
    end
    if not count then return nil, err end
    return "changed " .. count
  elseif cmd == "lock" then
    local id, err = client:@@gl_lock(«m, rect(n[2], n[3], n[4], n[5])»)
    if not id then return nil, err end
    return "lock " .. id
  elseif cmd == "unlock" then
    return ok(client:@@gl_unlock(«m, n[2]»))
  elseif cmd == "locks" then
    local held, err = client:@@gl_locks(«m»)
    if not held then return nil, err end
    local rows = {}
    for _, lk in ipairs(held) do
      local r = lk[2]
      rows[#rows + 1] = string.format("%d %d %d %d %d", lk[1], r.x, r.y, r.x + r.w - 1, r.y + r.h - 1)
    end
    rows[#rows + 1] = "locks " .. #held
    return table.concat(rows, "\n")
  elseif cmd == "flatten" then
    return flatten(client, m, extent, f[2], table.move(f, 3, #f, 1, {}))
  end
  return ""
end

local lines = {}
for line in io.read("a"):gmatch("[^\n]+") do lines[#lines + 1] = line end
local m = lines[1]:match("^map%s+(%S+)")
local client = gridline.connect()

local extent, err = client:@@gl_extent(«m»)
if not extent then
  if not err:find("^not_found:") then error(err) end
  io.write("no map\n")
  return
end

local out = {}
for i = 2, #lines do
  local f = {}
  for w in lines[i]:gmatch("%S+") do f[#f + 1] = w end
  if #f > 0 then
    local text, cerr = command(client, m, extent, f)
    if text == nil then
      text = WORDS[cerr:match("^([a-z_]+):")]
      if not text then error(cerr) end
    end
    out[#out + 1] = text .. "\n"
  end
end
io.write(table.concat(out))

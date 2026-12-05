-- gridline: named maps of integer layers. See gridline.md.
local M = {}

local FIXTURE = "gridline_fixture.txt"
local STATE = "gridline_state.txt"
local VMAX = 999999999
local CMAX = 1000000
local DIM_MAX = 64
local MAPS_MAX = 16
local LAYERS_MAX = 16
local LOCKS_MAX = 64
local LINE_MAX = 4096

function M.point(x, y) return { x = x, y = y } end

function M.rect(x, y, w, h) return { x = x, y = y, w = w, h = h } end

local function fail(kind, msg) error({ kind, msg }, 0) end

local function is_int(v) return math.type(v) == "integer" end

local function check_name(s)
  if type(s) ~= "string" or #s < 1 or #s > 16 or not s:find("^[a-z0-9_]+$") then
    fail("invalid", "bad name " .. tostring(s))
  end
end

local function check_value(v)
  if not is_int(v) or v < -VMAX or v > VMAX then fail("invalid", "bad value " .. tostring(v)) end
end

local function to_point(p)
  if type(p) ~= "table" or not is_int(p.x) or not is_int(p.y) then fail("invalid", "bad point") end
  return M.point(p.x, p.y)
end

local function to_rect(r)
  if type(r) ~= "table" or not (is_int(r.x) and is_int(r.y) and is_int(r.w) and is_int(r.h)) or r.w < 1 or r.h < 1 then
    fail("invalid", "bad rect")
  end
  return M.rect(r.x, r.y, r.w, r.h)
end

local function to_line(pts)
  if type(pts) ~= "table" or #pts < 1 or #pts > LINE_MAX then fail("invalid", "bad polyline") end
  local out = {}
  for i, p in ipairs(pts) do out[i] = to_point(p) end
  return out
end

local function check_coord(p)
  if math.abs(p.x) > CMAX or math.abs(p.y) > CMAX then fail("invalid", "coordinate out of range") end
end

local function segment(a, b)
  local x0, y0, x1, y1 = a.x, a.y, b.x, b.y
  local dx, dy = math.abs(x1 - x0), -math.abs(y1 - y0)
  local sx = x0 < x1 and 1 or -1
  local sy = y0 < y1 and 1 or -1
  local err = dx + dy
  local out = {}
  while true do
    out[#out + 1] = M.point(x0, y0)
    if x0 == x1 and y0 == y1 then return out end
    local e2 = 2 * err
    if e2 >= dy then
      err = err + dy
      x0 = x0 + sx
    end
    if e2 <= dx then
      err = err + dx
      y0 = y0 + sy
    end
  end
end

-- The length is known from the points, so an overlong polyline is refused
-- before anything is traced.
local function cells_of(pts)
  local n = 1
  for i = 2, #pts do
    n = n + math.max(math.abs(pts[i].x - pts[i - 1].x), math.abs(pts[i].y - pts[i - 1].y))
  end
  if n > LINE_MAX then fail("invalid", "polyline has too many cells") end
  local out = { pts[1] }
  for i = 2, #pts do
    local seg = segment(pts[i - 1], pts[i])
    for k = 2, #seg do out[#out + 1] = seg[k] end
  end
  return out
end

local NEIGHBOURS = { { 0, -1 }, { 1, 0 }, { 0, 1 }, { -1, 0 } }

-- Cells are stored from index 1; i - 1 is the row-major offset y * w + x.
local function region(m, cells, seed)
  local start = seed.y * m.w + seed.x + 1
  local want = cells[start]
  local seen, todo, out = { [start] = true }, { start }, { start }
  while #todo > 0 do
    local i = table.remove(todo)
    local x, y = (i - 1) % m.w, (i - 1) // m.w
    for _, d in ipairs(NEIGHBOURS) do
      local nx, ny = x + d[1], y + d[2]
      local j = ny * m.w + nx + 1
      if nx >= 0 and nx < m.w and ny >= 0 and ny < m.h and not seen[j] and cells[j] == want then
        seen[j] = true
        todo[#todo + 1] = j
        out[#out + 1] = j
      end
    end
  end
  return out
end

local function cover(idx, m)
  local x0, y0, x1, y1 = math.maxinteger, math.maxinteger, -1, -1
  for _, i in ipairs(idx) do
    local x, y = (i - 1) % m.w, (i - 1) // m.w
    x0, y0, x1, y1 = math.min(x0, x), math.min(y0, y), math.max(x1, x), math.max(y1, y)
  end
  return M.rect(x0, y0, x1 - x0 + 1, y1 - y0 + 1)
end

local function rect_idx(m, r)
  local out = {}
  for y = r.y, r.y + r.h - 1 do
    for x = r.x, r.x + r.w - 1 do out[#out + 1] = y * m.w + x + 1 end
  end
  return out
end

-- Predecessors from a breadth-first search out of a, or nil when b cannot be reached.
local function bfs(m, cells, a, b, wall)
  local ia, ib = a.y * m.w + a.x + 1, b.y * m.w + b.x + 1
  if cells[ia] >= wall or cells[ib] >= wall then return nil end
  local prev, queue, head = { [ia] = 0 }, { ia }, 1
  while head <= #queue do
    local i = queue[head]
    head = head + 1
    if i == ib then return prev end
    local x, y = (i - 1) % m.w, (i - 1) // m.w
    for _, d in ipairs(NEIGHBOURS) do
      local nx, ny = x + d[1], y + d[2]
      local j = ny * m.w + nx + 1
      if nx >= 0 and nx < m.w and ny >= 0 and ny < m.h and prev[j] == nil and cells[j] < wall then
        prev[j] = i
        queue[#queue + 1] = j
      end
    end
  end
  return nil
end

local function new_map(w, h) return { w = w, h = h, layers = {}, locks = {} } end

local function count_keys(t)
  local n = 0
  for _ in pairs(t) do n = n + 1 end
  return n
end

local function sorted_keys(t)
  local out = {}
  for k in pairs(t) do out[#out + 1] = k end
  table.sort(out)
  return out
end

local function parse(text)
  local maps, busy = {}, {}
  local m, cells
  for line in text:gmatch("[^\n]+") do
    local f = {}
    for w in line:gmatch("%S+") do f[#f + 1] = w end
    local n = {}
    for i = 2, #f do n[i] = math.tointeger(tonumber(f[i])) end
    if f[1] == "map" then
      m = new_map(n[3], n[4])
      maps[f[2]] = m
    elseif f[1] == "lock" then
      m.locks[n[2]] = M.rect(n[3], n[4], n[5], n[6])
    elseif f[1] == "layer" then
      cells = {}
      m.layers[f[2]] = cells
    elseif f[1] == "row" then
      for i = 2, #f do cells[#cells + 1] = n[i] end
    elseif f[1] == "busy" then
      busy[f[2] .. " " .. f[3] .. " " .. f[4]] = true
    end
  end
  return maps, busy
end

local Client = {}
Client.__index = Client

function Client:_dump()
  local out = {}
  for _, name in ipairs(sorted_keys(self._maps)) do
    local m = self._maps[name]
    out[#out + 1] = string.format("map %s %d %d\n", name, m.w, m.h)
    for _, id in ipairs(sorted_keys(m.locks)) do
      local r = m.locks[id]
      out[#out + 1] = string.format("lock %d %d %d %d %d\n", id, r.x, r.y, r.w, r.h)
    end
    for _, lname in ipairs(sorted_keys(m.layers)) do
      local cells = m.layers[lname]
      out[#out + 1] = "layer " .. lname .. "\n"
      for y = 0, m.h - 1 do
        out[#out + 1] = "row " .. table.concat(cells, " ", y * m.w + 1, (y + 1) * m.w) .. "\n"
      end
    end
  end
  return table.concat(out)
end

-- Counts the call, runs it, saves the store, and turns a raised
-- {kind, message} into the nil, "kind: message" convention.
function Client:_run(fn)
  self._calls = self._calls + 1
  local ok, a = pcall(fn)
  if self._save then
    local f = assert(io.open(self._save, "w"))
    f:write(self:_dump(), "calls ", self._calls, "\n")
    f:close()
  end
  if ok then return a end
  if type(a) == "table" then return nil, a[1] .. ": " .. a[2] end
  error(a, 0)
end

function Client:_map(mapname)
  local m = self._maps[mapname]
  if not m then fail("not_found", "no map " .. mapname) end
  return m
end

local function layer_of(m, layer)
  local cells = m.layers[layer]
  if not cells then fail("not_found", "no layer " .. layer) end
  return cells
end

function Client:_open(mapname, layer)
  local m = self:_map(mapname)
  return m, layer_of(m, layer)
end

local function inside(m, p)
  if p.x < 0 or p.x >= m.w or p.y < 0 or p.y >= m.h then fail("out_of_bounds", "point outside the map") end
end

local function inside_rect(m, r)
  if r.x < 0 or r.y < 0 or r.w > m.w or r.h > m.h or r.x > m.w - r.w or r.y > m.h - r.h then
    fail("out_of_bounds", "rect outside the map")
  end
end

-- The shared tail of every write: the attempt, busy, locks, then the cells.
function Client:_write(mapname, layer, m, cells, idx, vals)
  local key = mapname .. " " .. layer
  local n = (self._attempts[key] or 0) + 1
  self._attempts[key] = n
  if self._busy[key .. " " .. n] then fail("busy", "layer " .. layer .. " is busy") end
  for _, i in ipairs(idx) do
    local x, y = (i - 1) % m.w, (i - 1) // m.w
    for _, r in pairs(m.locks) do
      if x >= r.x and x < r.x + r.w and y >= r.y and y < r.y + r.h then
        fail("locked", "cell " .. x .. " " .. y .. " is locked")
      end
    end
  end
  local changed, count = {}, 0
  for k, i in ipairs(idx) do
    if cells[i] ~= vals[k] and not changed[i] then
      changed[i] = true
      count = count + 1
    end
    cells[i] = vals[k]
  end
  return count
end

local function filled(n, v)
  local out = {}
  for i = 1, n do out[i] = v end
  return out
end

function Client:_rect_call(mapname, layer, rect)
  check_name(mapname)
  check_name(layer)
  local r = to_rect(rect)
  local m, cells = self:_open(mapname, layer)
  inside_rect(m, r)
  return m, cells, r
end

function Client:_line_call(mapname, layer, line)
  check_name(mapname)
  check_name(layer)
  local pts = to_line(line)
  local m, cells = self:_open(mapname, layer)
  for _, p in ipairs(pts) do inside(m, p) end
  return m, cells, cells_of(pts)
end

function Client:_seed_call(mapname, layer, seed)
  check_name(mapname)
  check_name(layer)
  local p = to_point(seed)
  local m, cells = self:_open(mapname, layer)
  inside(m, p)
  return m, cells, p
end

function Client:_path_call(mapname, layer, origin, target, wall)
  check_name(mapname)
  check_name(layer)
  local a, b = to_point(origin), to_point(target)
  check_value(wall)
  local m, cells = self:_open(mapname, layer)
  inside(m, a)
  inside(m, b)
  local prev = bfs(m, cells, a, b, wall)
  if not prev then fail("unreachable", "no path") end
  local back, i = {}, b.y * m.w + b.x + 1
  while i ~= 0 do
    back[#back + 1] = M.point((i - 1) % m.w, (i - 1) // m.w)
    i = prev[i]
  end
  local path = {}
  for k = #back, 1, -1 do path[#path + 1] = back[k] end
  return path
end

function Client:_copy(mapname, src, rect, dst, at, clear)
  check_name(mapname)
  check_name(src)
  check_name(dst)
  local r = to_rect(rect)
  local p = to_point(at)
  if clear ~= nil then check_value(clear) end
  local m = self:_map(mapname)
  local scells = layer_of(m, src)
  local dcells = layer_of(m, dst)
  inside_rect(m, r)
  inside_rect(m, M.rect(p.x, p.y, r.w, r.h))
  local idx, vals = {}, {}
  for dy = 0, r.h - 1 do
    for dx = 0, r.w - 1 do
      local v = scells[(r.y + dy) * m.w + r.x + dx + 1]
      if v ~= clear then
        idx[#idx + 1] = (p.y + dy) * m.w + p.x + dx + 1
        vals[#vals + 1] = v
      end
    end
  end
  return self:_write(mapname, dst, m, dcells, idx, vals)
end

function Client:@@gl_create_map(«mapname, width, height»)
  return self:_run(function()
    check_name(mapname)
    for _, d in ipairs({ width, height }) do
      if not is_int(d) or d < 1 or d > DIM_MAX then fail("invalid", "bad size " .. tostring(d)) end
    end
    if self._maps[mapname] then fail("conflict", "map " .. mapname .. " exists") end
    if count_keys(self._maps) >= MAPS_MAX then fail("full", "too many maps") end
    self._maps[mapname] = new_map(width, height)
    return true
  end)
end

function Client:@@gl_drop_map(«mapname»)
  return self:_run(function()
    check_name(mapname)
    self:_map(mapname)
    self._maps[mapname] = nil
    return true
  end)
end

function Client:@@gl_maps()
  return self:_run(function() return sorted_keys(self._maps) end)
end

function Client:@@gl_extent(«mapname»)
  return self:_run(function()
    check_name(mapname)
    local m = self:_map(mapname)
    return M.rect(0, 0, m.w, m.h)
  end)
end

function Client:@@gl_add_layer(«mapname, layer, fill»)
  return self:_run(function()
    check_name(mapname)
    check_name(layer)
    check_value(fill)
    local m = self:_map(mapname)
    if m.layers[layer] then fail("conflict", "layer " .. layer .. " exists") end
    if count_keys(m.layers) >= LAYERS_MAX then fail("full", "too many layers") end
    m.layers[layer] = filled(m.w * m.h, fill)
    return true
  end)
end

function Client:@@gl_drop_layer(«mapname, layer»)
  return self:_run(function()
    check_name(mapname)
    check_name(layer)
    local m = self:_open(mapname, layer)
    m.layers[layer] = nil
    return true
  end)
end

function Client:@@gl_layers(«mapname»)
  return self:_run(function()
    check_name(mapname)
    return sorted_keys(self:_map(mapname).layers)
  end)
end

function Client:@@gl_has_layer(«mapname, layer»)
  return self:_run(function()
    check_name(mapname)
    check_name(layer)
    return self:_map(mapname).layers[layer] ~= nil
  end)
end

function Client:@@gl_rename_layer(«mapname, layer, newname»)
  return self:_run(function()
    check_name(mapname)
    check_name(layer)
    check_name(newname)
    local m, cells = self:_open(mapname, layer)
    if m.layers[newname] then fail("conflict", "layer " .. newname .. " exists") end
    m.layers[layer] = nil
    m.layers[newname] = cells
    return true
  end)
end

function Client:@@gl_clone_layer(«mapname, layer, newname»)
  return self:_run(function()
    check_name(mapname)
    check_name(layer)
    check_name(newname)
    local m, cells = self:_open(mapname, layer)
    if m.layers[newname] then fail("conflict", "layer " .. newname .. " exists") end
    if count_keys(m.layers) >= LAYERS_MAX then fail("full", "too many layers") end
    m.layers[newname] = table.move(cells, 1, #cells, 1, {})
    return true
  end)
end

function Client:@@gl_get(«mapname, layer, at»)
  return self:_run(function()
    local m, cells, p = self:_seed_call(mapname, layer, at)
    return cells[p.y * m.w + p.x + 1]
  end)
end

function Client:@@gl_read_row(«mapname, layer, y»)
  return self:_run(function()
    check_name(mapname)
    check_name(layer)
    if not is_int(y) then fail("invalid", "bad row " .. tostring(y)) end
    local m, cells = self:_open(mapname, layer)
    if y < 0 or y >= m.h then fail("out_of_bounds", "row outside the map") end
    return table.move(cells, y * m.w + 1, (y + 1) * m.w, 1, {})
  end)
end

function Client:@@gl_read_rect(«mapname, layer, rect»)
  return self:_run(function()
    local m, cells, r = self:_rect_call(mapname, layer, rect)
    local out = {}
    for k, i in ipairs(rect_idx(m, r)) do out[k] = cells[i] end
    return out
  end)
end

function Client:@@gl_read_line(«mapname, layer, line»)
  return self:_run(function()
    local m, cells, trace = self:_line_call(mapname, layer, line)
    local out = {}
    for k, p in ipairs(trace) do out[k] = cells[p.y * m.w + p.x + 1] end
    return out
  end)
end

function Client:@@gl_sum(«mapname, layer, rect»)
  return self:_run(function()
    local m, cells, r = self:_rect_call(mapname, layer, rect)
    local s = 0
    for _, i in ipairs(rect_idx(m, r)) do s = s + cells[i] end
    return s
  end)
end

function Client:@@gl_extrema(«mapname, layer, rect»)
  return self:_run(function()
    local m, cells, r = self:_rect_call(mapname, layer, rect)
    local lo, hi = math.maxinteger, math.mininteger
    for _, i in ipairs(rect_idx(m, r)) do lo, hi = math.min(lo, cells[i]), math.max(hi, cells[i]) end
    return { lo, hi }
  end)
end

function Client:@@gl_count(«mapname, layer, rect, value»)
  return self:_run(function()
    check_value(value)
    local m, cells, r = self:_rect_call(mapname, layer, rect)
    local n = 0
    for _, i in ipairs(rect_idx(m, r)) do
      if cells[i] == value then n = n + 1 end
    end
    return n
  end)
end

function Client:@@gl_find(«mapname, layer, value, start»)
  return self:_run(function()
    check_value(value)
    local m, cells, p = self:_seed_call(mapname, layer, start)
    for i = p.y * m.w + p.x + 1, m.w * m.h do
      if cells[i] == value then return M.point((i - 1) % m.w, (i - 1) // m.w) end
    end
    fail("not_found", "no cell holds " .. value)
  end)
end

function Client:@@gl_region_size(«mapname, layer, seed»)
  return self:_run(function()
    local m, cells, p = self:_seed_call(mapname, layer, seed)
    return #region(m, cells, p)
  end)
end

function Client:@@gl_region_bounds(«mapname, layer, seed»)
  return self:_run(function()
    local m, cells, p = self:_seed_call(mapname, layer, seed)
    return cover(region(m, cells, p), m)
  end)
end

function Client:@@gl_bounds(«mapname, layer, value»)
  return self:_run(function()
    check_name(mapname)
    check_name(layer)
    check_value(value)
    local m, cells = self:_open(mapname, layer)
    local idx = {}
    for i, v in ipairs(cells) do
      if v == value then idx[#idx + 1] = i end
    end
    if #idx == 0 then fail("not_found", "no cell holds " .. value) end
    return cover(idx, m)
  end)
end

function Client:@@gl_trace(«origin, target»)
  return self:_run(function()
    local a, b = to_point(origin), to_point(target)
    check_coord(a)
    check_coord(b)
    if math.max(math.abs(b.x - a.x), math.abs(b.y - a.y)) + 1 > LINE_MAX then
      fail("invalid", "line has too many cells")
    end
    return segment(a, b)
  end)
end

function Client:@@gl_distance(«a, b, metric»)
  return self:_run(function()
    local p, q = to_point(a), to_point(b)
    check_coord(p)
    check_coord(q)
    local dx, dy = math.abs(q.x - p.x), math.abs(q.y - p.y)
    if metric == "manhattan" then return dx + dy end
    if metric == "chebyshev" then return math.max(dx, dy) end
    if metric == "euclid2" then return dx * dx + dy * dy end
    fail("invalid", "bad metric " .. tostring(metric))
  end)
end

function Client:@@gl_first_hit(«mapname, layer, origin, target, opaque»)
  return self:_run(function()
    check_name(mapname)
    check_name(layer)
    local a, b = to_point(origin), to_point(target)
    check_value(opaque)
    local m, cells = self:_open(mapname, layer)
    inside(m, a)
    inside(m, b)
    local seg = segment(a, b)
    for k = 2, #seg do
      local p = seg[k]
      if cells[p.y * m.w + p.x + 1] >= opaque then return p end
    end
    fail("not_found", "nothing in the way")
  end)
end

function Client:@@gl_path_cost(«mapname, layer, line»)
  return self:_run(function()
    local m, cells, trace = self:_line_call(mapname, layer, line)
    local s = 0
    for k = 2, #trace do s = s + cells[trace[k].y * m.w + trace[k].x + 1] end
    return s
  end)
end

function Client:@@gl_steps(«mapname, layer, origin, target, wall»)
  return self:_run(function() return #self:_path_call(mapname, layer, origin, target, wall) - 1 end)
end

function Client:@@gl_route(«mapname, layer, origin, target, wall»)
  return self:_run(function() return self:_path_call(mapname, layer, origin, target, wall) end)
end

function Client:@@gl_set(«mapname, layer, at, value»)
  return self:_run(function()
    check_value(value)
    local m, cells, p = self:_seed_call(mapname, layer, at)
    local i = p.y * m.w + p.x + 1
    local old = cells[i]
    self:_write(mapname, layer, m, cells, { i }, { value })
    return old
  end)
end

function Client:@@gl_fill_rect(«mapname, layer, rect, value»)
  return self:_run(function()
    check_value(value)
    local m, cells, r = self:_rect_call(mapname, layer, rect)
    local idx = rect_idx(m, r)
    return self:_write(mapname, layer, m, cells, idx, filled(#idx, value))
  end)
end

function Client:@@gl_fill_line(«mapname, layer, line, value»)
  return self:_run(function()
    check_value(value)
    local m, cells, trace = self:_line_call(mapname, layer, line)
    local idx = {}
    for k, p in ipairs(trace) do idx[k] = p.y * m.w + p.x + 1 end
    return self:_write(mapname, layer, m, cells, idx, filled(#idx, value))
  end)
end

function Client:@@gl_flood(«mapname, layer, seed, value»)
  return self:_run(function()
    check_value(value)
    local m, cells, p = self:_seed_call(mapname, layer, seed)
    local idx = region(m, cells, p)
    return self:_write(mapname, layer, m, cells, idx, filled(#idx, value))
  end)
end

function Client:@@gl_replace(«mapname, layer, rect, was, now»)
  return self:_run(function()
    check_value(was)
    check_value(now)
    local m, cells, r = self:_rect_call(mapname, layer, rect)
    local idx = {}
    for _, i in ipairs(rect_idx(m, r)) do
      if cells[i] == was then idx[#idx + 1] = i end
    end
    return self:_write(mapname, layer, m, cells, idx, filled(#idx, now))
  end)
end

function Client:@@gl_shift(«mapname, layer, rect, delta»)
  return self:_run(function()
    check_value(delta)
    local m, cells, r = self:_rect_call(mapname, layer, rect)
    local idx, vals = rect_idx(m, r), {}
    for k, i in ipairs(idx) do
      vals[k] = cells[i] + delta
      if vals[k] < -VMAX or vals[k] > VMAX then fail("invalid", "a shifted value is out of range") end
    end
    return self:_write(mapname, layer, m, cells, idx, vals)
  end)
end

function Client:@@gl_write_rect(«mapname, layer, rect, values»)
  return self:_run(function()
    local m, cells, r = self:_rect_call(mapname, layer, rect)
    if type(values) ~= "table" or #values ~= r.w * r.h then fail("invalid", "wrong number of values") end
    for _, v in ipairs(values) do check_value(v) end
    return self:_write(mapname, layer, m, cells, rect_idx(m, r), table.move(values, 1, #values, 1, {}))
  end)
end

function Client:@@gl_copy_rect(«mapname, src, rect, dst, at»)
  return self:_run(function() return self:_copy(mapname, src, rect, dst, at, nil) end)
end

function Client:@@gl_stamp(«mapname, src, rect, dst, at, clear»)
  return self:_run(function()
    check_value(clear)
    return self:_copy(mapname, src, rect, dst, at, clear)
  end)
end

function Client:@@gl_lock(«mapname, rect»)
  return self:_run(function()
    check_name(mapname)
    local r = to_rect(rect)
    local m = self:_map(mapname)
    inside_rect(m, r)
    if count_keys(m.locks) >= LOCKS_MAX then fail("full", "too many locks") end
    local n = 0
    for id in pairs(m.locks) do n = math.max(n, id) end
    m.locks[n + 1] = r
    return n + 1
  end)
end

function Client:@@gl_unlock(«mapname, id»)
  return self:_run(function()
    check_name(mapname)
    if not is_int(id) then fail("invalid", "bad lock " .. tostring(id)) end
    local m = self:_map(mapname)
    if not m.locks[id] then fail("not_found", "no lock " .. id) end
    m.locks[id] = nil
    return true
  end)
end

function Client:@@gl_locks(«mapname»)
  return self:_run(function()
    check_name(mapname)
    local m = self:_map(mapname)
    local out = {}
    for _, id in ipairs(sorted_keys(m.locks)) do
      local r = m.locks[id]
      out[#out + 1] = { id, M.rect(r.x, r.y, r.w, r.h) }
    end
    return out
  end)
end

function Client:@@gl_is_locked(«mapname, at»)
  return self:_run(function()
    check_name(mapname)
    local p = to_point(at)
    local m = self:_map(mapname)
    inside(m, p)
    for _, r in pairs(m.locks) do
      if p.x >= r.x and p.x < r.x + r.w and p.y >= r.y and p.y < r.y + r.h then return true end
    end
    return false
  end)
end

-- Loads the store. Not counted as a call.
function M.connect()
  local text = ""
  local f = io.open(FIXTURE, "r")
  if f then
    text = f:read("a")
    f:close()
  end
  local maps, busy = parse(text)
  return setmetatable({ _maps = maps, _busy = busy, _attempts = {}, _save = STATE, _calls = 0 }, Client)
end

return M

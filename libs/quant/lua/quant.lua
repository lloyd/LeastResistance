-- quant: exact integer quantities, a unit registry, registers and series. See quant.md.
local M = {}

local FIXTURE = "quant_fixture.txt"
local STATE = "quant_state.txt"
local LIMIT = 1000000000
local FACTOR_MAX = 10000
local MAX_DIMENSIONS = 64
local MAX_UNITS = 256
local MAX_READINGS = 10000
local MODES = { floor = true, ceil = true, nearest = true, exact = true }

local BUILTIN_DIMENSIONS = { length = "m", mass = "g", time = "s", liquid = "ml" }
local BUILTIN_UNITS = {
  m = { "length", 1, 1 }, km = { "length", 1000, 1 }, cm = { "length", 1, 100 },
  mm = { "length", 1, 1000 }, ["in"] = { "length", 127, 5000 }, ft = { "length", 381, 1250 },
  yd = { "length", 1143, 1250 },
  g = { "mass", 1, 1 }, kg = { "mass", 1000, 1 }, mg = { "mass", 1, 1000 },
  s = { "time", 1, 1 }, ms = { "time", 1, 1000 }, min = { "time", 60, 1 }, h = { "time", 3600, 1 },
  ml = { "liquid", 1, 1 }, cl = { "liquid", 10, 1 }, l = { "liquid", 1000, 1 },
}

local function is_int(v) return math.type(v) == "integer" end

local function valid_unit(s)
  return type(s) == "string" and #s >= 1 and #s <= 8 and s:find("^[A-Za-z][A-Za-z0-9_]*$") ~= nil
end

local function valid_dim(s)
  return type(s) == "string" and #s >= 1 and #s <= 12 and s:find("^[a-z]+$") ~= nil
end

local function valid_name(s)
  return type(s) == "string" and #s >= 1 and #s <= 16 and s:find("^[a-z][a-z0-9_]*$") ~= nil
end

local function fail(kind, msg) error({ kind, msg }, 0) end

local function check(ok, what)
  if not ok then fail("invalid", "bad " .. what) end
end

local function check_qty(q)
  check(type(q) == "table" and valid_unit(q.unit), "unit")
  check(is_int(q.amount) and q.amount >= -LIMIT and q.amount <= LIMIT, "amount")
end

local function check_mode(mode)
  check(MODES[mode] ~= nil, "mode " .. tostring(mode))
end

local function gcd(a, b)
  while b ~= 0 do a, b = b, a % b end
  return a
end

-- n / d rounded by mode, for d > 0. Lua's // and % already floor.
local function div_round(n, d, mode)
  local q, r = n // d, n % d
  if r == 0 then return q end
  if mode == "exact" then fail("inexact", n .. "/" .. d .. " is not whole") end
  if mode == "ceil" or (mode == "nearest" and (2 * r > d or (2 * r == d and q % 2 ~= 0))) then return q + 1 end
  return q
end

local function bounded(v)
  if v < -LIMIT or v > LIMIT then fail("overflow", v .. " is out of range") end
  return v
end

local function qty(amount, unit) return { amount = amount, unit = unit } end

local function sorted_keys(t)
  local keys = {}
  for k in pairs(t) do keys[#keys + 1] = k end
  table.sort(keys)
  return keys
end

local function parse(text)
  local st = { capacity = 100, dims = {}, units = {}, regs = {}, sealed = {}, jams = {}, series = {} }
  for d, b in pairs(BUILTIN_DIMENSIONS) do st.dims[d] = b end
  for u, def in pairs(BUILTIN_UNITS) do st.units[u] = { dim = def[1], num = def[2], den = def[3] } end
  local cur = nil
  for line in text:gmatch("[^\n]+") do
    local f = {}
    for w in line:gmatch("%S+") do f[#f + 1] = w end
    local int = function(i) return math.tointeger(tonumber(f[i])) or 0 end
    if f[1] == "capacity" and #f >= 2 then
      st.capacity = int(2)
    elseif f[1] == "dimension" and #f >= 3 then
      st.dims[f[2]] = f[3]
      st.units[f[3]] = { dim = f[2], num = 1, den = 1 }
    elseif f[1] == "unit" and #f >= 5 then
      st.units[f[2]] = { dim = f[3], num = int(4), den = int(5) }
    elseif f[1] == "register" and #f >= 4 then
      st.regs[f[2]] = qty(int(3), f[4])
      if f[5] == "sealed" then st.sealed[f[2]] = true end
    elseif f[1] == "jam" and #f >= 3 then
      st.jams[f[2]] = int(3)
    elseif f[1] == "series" and #f >= 2 then
      st.series[f[2]] = st.series[f[2]] or {}
      cur = st.series[f[2]]
    elseif f[1] == "reading" and #f >= 3 and cur then
      cur[#cur + 1] = qty(int(2), f[3])
    end
  end
  return st
end

local Client = {}
Client.__index = Client

function Client:_dump()
  local out = { "capacity " .. self.capacity .. "\n" }
  local bases = {}
  for _, d in ipairs(sorted_keys(self.dims)) do
    bases[self.dims[d]] = true
    if not BUILTIN_DIMENSIONS[d] then out[#out + 1] = "dimension " .. d .. " " .. self.dims[d] .. "\n" end
  end
  for _, u in ipairs(sorted_keys(self.units)) do
    if not BUILTIN_UNITS[u] and not bases[u] then
      local d = self.units[u]
      out[#out + 1] = string.format("unit %s %s %d %d\n", u, d.dim, d.num, d.den)
    end
  end
  for _, r in ipairs(sorted_keys(self.regs)) do
    local q = self.regs[r]
    out[#out + 1] = string.format("register %s %d %s%s\n", r, q.amount, q.unit, self.sealed[r] and " sealed" or "")
  end
  for _, r in ipairs(sorted_keys(self.jams)) do
    if self.jams[r] > 0 then out[#out + 1] = string.format("jam %s %d\n", r, self.jams[r]) end
  end
  for _, s in ipairs(sorted_keys(self.series)) do
    out[#out + 1] = "series " .. s .. "\n"
    for _, q in ipairs(self.series[s]) do out[#out + 1] = string.format("reading %d %s\n", q.amount, q.unit) end
  end
  return table.concat(out)
end

-- Counts the call, runs it, saves the store, and turns a raised
-- {kind, message} into the nil, "kind: message" convention.
function Client:_run(fn)
  self.calls = self.calls + 1
  local ok, a = pcall(fn)
  if self.save then
    local f = assert(io.open(self.save, "w"))
    f:write(self:_dump(), "calls ", self.calls, "\n")
    f:close()
  end
  if ok then return a end
  if type(a) == "table" then return nil, a[1] .. ": " .. a[2] end
  error(a, 0)
end

function Client:_unit(u)
  local d = self.units[u]
  if not d then fail("not_found", "no unit " .. tostring(u)) end
  return d
end

function Client:_dim_base(dimension)
  check(valid_dim(dimension), "dimension " .. tostring(dimension))
  local b = self.dims[dimension]
  if not b then fail("not_found", "no dimension " .. dimension) end
  return b
end

function Client:_reg(name)
  local q = self.regs[name]
  if not q then fail("not_found", "no register " .. name) end
  return q
end

function Client:_writable(name)
  if self.sealed[name] then fail("denied", "register " .. name .. " is sealed") end
  local n = self.jams[name] or 0
  if n > 0 then
    self.jams[name] = n - 1
    fail("busy", "register " .. name .. " is busy")
  end
end

-- q's amount in unit, rounded by mode; the caller checks overflow.
function Client:_into(q, unit, mode)
  local from, to = self.units[q.unit], self.units[unit]
  if from.dim ~= to.dim then fail("mismatch", q.unit .. " is " .. from.dim .. ", " .. unit .. " is " .. to.dim) end
  return div_round(q.amount * from.num * to.den, from.den * to.num, mode)
end

function Client:_combine(a, b, sign)
  check_qty(a)
  check_qty(b)
  self:_unit(a.unit)
  self:_unit(b.unit)
  local v = self:_into(b, a.unit, "exact")
  return qty(bounded(a.amount + sign * v), a.unit)
end

function Client:_move(name, q, sign)
  check(valid_name(name), "register name " .. tostring(name))
  check_qty(q)
  local cur = self:_reg(name)
  self:_unit(q.unit)
  self:_writable(name)
  local v = cur.amount + sign * self:_into(q, cur.unit, "exact")
  if sign < 0 and v < 0 then fail("insufficient", "register " .. name .. " holds " .. cur.amount .. " " .. cur.unit) end
  self.regs[name] = qty(bounded(v), cur.unit)
  return qty(v, cur.unit)
end

function Client:_series_of(series)
  check(valid_name(series), "series name " .. tostring(series))
  local log = self.series[series]
  if not log then fail("not_found", "no series " .. series) end
  return log
end

function Client:@@qu_dimensions()
  return self:_run(function() return sorted_keys(self.dims) end)
end

function Client:@@qu_units(«dimension»)
  return self:_run(function()
    self:_dim_base(dimension)
    local out = {}
    for _, u in ipairs(sorted_keys(self.units)) do
      if self.units[u].dim == dimension then out[#out + 1] = u end
    end
    return out
  end)
end

function Client:@@qu_dimension_of(«unit»)
  return self:_run(function()
    check(valid_unit(unit), "unit " .. tostring(unit))
    return self:_unit(unit).dim
  end)
end

function Client:@@qu_factor(«unit»)
  return self:_run(function()
    check(valid_unit(unit), "unit " .. tostring(unit))
    local d = self:_unit(unit)
    return { d.num, d.den }
  end)
end

function Client:@@qu_base_unit(«dimension»)
  return self:_run(function() return self:_dim_base(dimension) end)
end

function Client:@@qu_define_unit(«name, base, num, den»)
  return self:_run(function()
    check(valid_unit(name), "unit " .. tostring(name))
    check(valid_unit(base), "unit " .. tostring(base))
    check(is_int(num) and num >= 1 and num <= FACTOR_MAX, "numerator")
    check(is_int(den) and den >= 1 and den <= FACTOR_MAX, "denominator")
    local b = self:_unit(base)
    if self.units[name] then fail("conflict", "unit " .. name .. " exists") end
    local n, m = b.num * num, b.den * den
    local g = gcd(n, m)
    n, m = n // g, m // g
    if n > FACTOR_MAX or m > FACTOR_MAX then fail("overflow", "factor is too large") end
    local count = 0
    for _ in pairs(self.units) do count = count + 1 end
    if count >= MAX_UNITS then fail("full", "too many units") end
    self.units[name] = { dim = b.dim, num = n, den = m }
    return true
  end)
end

function Client:@@qu_define_dimension(«dimension, unit»)
  return self:_run(function()
    check(valid_dim(dimension), "dimension " .. tostring(dimension))
    check(valid_unit(unit), "unit " .. tostring(unit))
    if self.dims[dimension] then fail("conflict", "dimension " .. dimension .. " exists") end
    if self.units[unit] then fail("conflict", "unit " .. unit .. " exists") end
    local nd, nu = 0, 0
    for _ in pairs(self.dims) do nd = nd + 1 end
    for _ in pairs(self.units) do nu = nu + 1 end
    if nd >= MAX_DIMENSIONS or nu >= MAX_UNITS then fail("full", "too many dimensions or units") end
    self.dims[dimension] = unit
    self.units[unit] = { dim = dimension, num = 1, den = 1 }
    return true
  end)
end

function Client:@@qu_remove_unit(«name»)
  return self:_run(function()
    check(valid_unit(name), "unit " .. tostring(name))
    local d = self:_unit(name)
    if BUILTIN_UNITS[name] or self.dims[d.dim] == name then fail("denied", "unit " .. name .. " cannot be removed") end
    for _, q in pairs(self.regs) do
      if q.unit == name then fail("conflict", "unit " .. name .. " is in use") end
    end
    for _, log in pairs(self.series) do
      for _, q in ipairs(log) do
        if q.unit == name then fail("conflict", "unit " .. name .. " is in use") end
      end
    end
    self.units[name] = nil
    return true
  end)
end

function Client:@@qu_make(«amount, unit»)
  return self:_run(function()
    local q = qty(amount, unit)
    check_qty(q)
    self:_unit(unit)
    return q
  end)
end

function Client:@@qu_parse(«text»)
  return self:_run(function()
    local sign, digits, unit
    if type(text) == "string" then sign, digits, unit = text:match("^(%-?)(%d+) (.*)$") end
    local ok = digits ~= nil and #digits <= 10 and (digits == "0" or digits:sub(1, 1) ~= "0") and valid_unit(unit)
    check(ok, "quantity text " .. tostring(text))
    local v = math.tointeger(tonumber(digits))
    check(v <= LIMIT, "amount in " .. text)
    self:_unit(unit)
    if sign == "-" then v = -v end
    return qty(v, unit)
  end)
end

function Client:@@qu_format(«q»)
  return self:_run(function()
    check_qty(q)
    self:_unit(q.unit)
    return string.format("%d %s", q.amount, q.unit)
  end)
end

function Client:@@qu_convert(«q, unit, mode»)
  return self:_run(function()
    check_qty(q)
    check(valid_unit(unit), "unit " .. tostring(unit))
    check_mode(mode)
    self:_unit(q.unit)
    self:_unit(unit)
    return qty(bounded(self:_into(q, unit, mode)), unit)
  end)
end

function Client:@@qu_add(«a, b»)
  return self:_run(function() return self:_combine(a, b, 1) end)
end

function Client:@@qu_sub(«a, b»)
  return self:_run(function() return self:_combine(a, b, -1) end)
end

function Client:@@qu_scale(«q, num, den, mode»)
  return self:_run(function()
    check_qty(q)
    check(is_int(num) and num >= -FACTOR_MAX and num <= FACTOR_MAX, "numerator")
    check(is_int(den) and den >= 1 and den <= FACTOR_MAX, "denominator")
    check_mode(mode)
    self:_unit(q.unit)
    return qty(bounded(div_round(q.amount * num, den, mode)), q.unit)
  end)
end

function Client:@@qu_compare(«a, b»)
  return self:_run(function()
    check_qty(a)
    check_qty(b)
    local da, db = self:_unit(a.unit), self:_unit(b.unit)
    if da.dim ~= db.dim then fail("mismatch", a.unit .. " is " .. da.dim .. ", " .. b.unit .. " is " .. db.dim) end
    local x, y = a.amount * da.num * db.den, b.amount * db.num * da.den
    if x < y then return -1 elseif x > y then return 1 end
    return 0
  end)
end

function Client:@@qu_store(«name, q»)
  return self:_run(function()
    check(valid_name(name), "register name " .. tostring(name))
    check_qty(q)
    self:_unit(q.unit)
    self:_writable(name)
    if not self.regs[name] then
      local n = 0
      for _ in pairs(self.regs) do n = n + 1 end
      if n >= self.capacity then fail("full", "no free register") end
    end
    self.regs[name] = qty(q.amount, q.unit)
    return true
  end)
end

function Client:@@qu_load(«name»)
  return self:_run(function()
    check(valid_name(name), "register name " .. tostring(name))
    local q = self:_reg(name)
    return qty(q.amount, q.unit)
  end)
end

function Client:@@qu_clear(«name»)
  return self:_run(function()
    check(valid_name(name), "register name " .. tostring(name))
    self:_reg(name)
    self:_writable(name)
    self.regs[name] = nil
    return true
  end)
end

function Client:@@qu_exists(«name»)
  return self:_run(function()
    check(valid_name(name), "register name " .. tostring(name))
    return self.regs[name] ~= nil
  end)
end

function Client:@@qu_registers(«prefix, after, limit»)
  return self:_run(function()
    check(type(prefix) == "string" and type(after) == "string", "prefix or after")
    check(is_int(limit) and limit >= 1 and limit <= 100, "limit " .. tostring(limit))
    local out = {}
    for _, r in ipairs(sorted_keys(self.regs)) do
      if #out == limit then break end
      if r:sub(1, #prefix) == prefix and r > after then out[#out + 1] = r end
    end
    return out
  end)
end

function Client:@@qu_deposit(«name, q»)
  return self:_run(function() return self:_move(name, q, 1) end)
end

function Client:@@qu_withdraw(«name, q»)
  return self:_run(function() return self:_move(name, q, -1) end)
end

function Client:@@qu_rebase(«name, unit, mode»)
  return self:_run(function()
    check(valid_name(name), "register name " .. tostring(name))
    check(valid_unit(unit), "unit " .. tostring(unit))
    check_mode(mode)
    local cur = self:_reg(name)
    self:_unit(unit)
    self:_writable(name)
    local v = bounded(self:_into(cur, unit, mode))
    self.regs[name] = qty(v, unit)
    return qty(v, unit)
  end)
end

function Client:@@qu_seal(«name»)
  return self:_run(function()
    check(valid_name(name), "register name " .. tostring(name))
    self:_reg(name)
    if self.sealed[name] then fail("conflict", "register " .. name .. " is sealed") end
    self.sealed[name] = true
    return true
  end)
end

function Client:@@qu_unseal(«name»)
  return self:_run(function()
    check(valid_name(name), "register name " .. tostring(name))
    self:_reg(name)
    if not self.sealed[name] then fail("conflict", "register " .. name .. " is not sealed") end
    self.sealed[name] = nil
    return true
  end)
end

function Client:@@qu_record(«series, q»)
  return self:_run(function()
    check(valid_name(series), "series name " .. tostring(series))
    check_qty(q)
    local d = self:_unit(q.unit).dim
    local log = self.series[series] or {}
    if #log > 0 and self.units[log[1].unit].dim ~= d then fail("mismatch", "series " .. series .. " is not " .. d) end
    if #log >= MAX_READINGS then fail("full", "series " .. series .. " is full") end
    log[#log + 1] = qty(q.amount, q.unit)
    self.series[series] = log
    return #log - 1
  end)
end

function Client:@@qu_readings(«series, start, limit»)
  return self:_run(function()
    check(valid_name(series), "series name " .. tostring(series))
    check(is_int(limit) and limit >= 1 and limit <= 100, "limit " .. tostring(limit))
    check(is_int(start), "start")
    local log = self:_series_of(series)
    check(start >= 0 and start <= #log, "start " .. start)
    local out = {}
    for i = start + 1, math.min(start + limit, #log) do out[#out + 1] = qty(log[i].amount, log[i].unit) end
    return out
  end)
end

function Client:@@qu_series_length(«series»)
  return self:_run(function() return #self:_series_of(series) end)
end

function Client:@@qu_truncate(«series, length»)
  return self:_run(function()
    check(valid_name(series), "series name " .. tostring(series))
    check(is_int(length), "length")
    local log = self:_series_of(series)
    check(length >= 0 and length <= #log, "length " .. length)
    for i = #log, length + 1, -1 do log[i] = nil end
    return true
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
  local st = parse(text)
  st.save = STATE
  st.calls = 0
  return setmetatable(st, Client)
end

return M

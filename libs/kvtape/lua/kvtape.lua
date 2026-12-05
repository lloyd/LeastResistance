-- kvtape: named append-only key-value tapes. See kvtape.md.
local M = {}

local FIXTURE = "kvtape_fixture.txt"
local STATE = "kvtape_state.txt"
local LIMIT = 1 << 53

local function valid_name(s)
  return type(s) == "string" and #s >= 1 and #s <= 16 and s:find("^[a-z0-9_]+$") ~= nil
end

local function valid_key(s)
  return type(s) == "string" and #s >= 1 and #s <= 32 and s:find("^[a-z0-9_.:%-]+$") ~= nil
end

local function parse(text)
  local tapes, cur = {}, nil
  for line in text:gmatch("[^\n]+") do
    local f = {}
    for w in line:gmatch("%S+") do f[#f + 1] = w end
    if f[1] == "tape" then
      tapes[f[2]] = tapes[f[2]] or {}
      cur = tapes[f[2]]
    elseif f[1] == "put" then
      cur[#cur + 1] = { f[2], math.tointeger(tonumber(f[3])) }
    elseif f[1] == "del" then
      cur[#cur + 1] = { f[2], false }
    end
  end
  return tapes
end

local function live(log)
  local m, n = {}, 0
  for _, r in ipairs(log) do
    local k, v = r[1], r[2]
    if v == false then
      if m[k] ~= nil then n = n - 1 end
      m[k] = nil
    else
      if m[k] == nil then n = n + 1 end
      m[k] = v
    end
  end
  return m, n
end

local Client = {}
Client.__index = Client

function Client:_dump()
  local names = {}
  for name in pairs(self.tapes) do names[#names + 1] = name end
  table.sort(names)
  local out = {}
  for _, name in ipairs(names) do
    out[#out + 1] = "tape " .. name .. "\n"
    for _, r in ipairs(self.tapes[name]) do
      if r[2] == false then
        out[#out + 1] = "del " .. r[1] .. "\n"
      else
        out[#out + 1] = string.format("put %s %d\n", r[1], r[2])
      end
    end
  end
  return table.concat(out)
end

-- Counts the call, runs it, saves the store, and turns a raised
-- {kind, message} into the nil, "kind: message" convention.
function Client:_run(fn)
  self.calls = self.calls + 1
  local ok, a, b = pcall(fn)
  if self.save then
    local f = assert(io.open(self.save, "w"))
    f:write(self:_dump(), "calls ", self.calls, "\n")
    f:close()
  end
  if ok then return a, b end
  if type(a) == "table" then return nil, a[1] .. ": " .. a[2] end
  error(a, 0)
end

local function fail(kind, msg) error({ kind, msg }, 0) end

function Client:_tape(tape)
  if not valid_name(tape) then fail("invalid", "bad tape name " .. tostring(tape)) end
  local log = self.tapes[tape]
  if not log then fail("not_found", "no tape " .. tape) end
  return log
end

local function check_key(key)
  if not valid_key(key) then fail("invalid", "bad key " .. tostring(key)) end
end

local function is_int(v) return math.type(v) == "integer" end

function Client:@@create(«tape»)
  return self:_run(function()
    if not valid_name(tape) then fail("invalid", "bad tape name " .. tostring(tape)) end
    if self.tapes[tape] then fail("conflict", "tape " .. tape .. " exists") end
    self.tapes[tape] = {}
    return true
  end)
end

function Client:@@open(«tape»)
  return self:_run(function()
    self:_tape(tape)
    return true
  end)
end

function Client:@@put(«tape, key, value»)
  return self:_run(function()
    check_key(key)
    local log = self:_tape(tape)
    if not is_int(value) or value <= -LIMIT or value >= LIMIT then fail("invalid", "bad value " .. tostring(value)) end
    log[#log + 1] = { key, value }
    return #log - 1
  end)
end

function Client:@@get(«tape, key»)
  return self:_run(function()
    check_key(key)
    local m = live(self:_tape(tape))
    if m[key] == nil then fail("not_found", "no key " .. key) end
    return m[key]
  end)
end

function Client:@@remove(«tape, key»)
  return self:_run(function()
    check_key(key)
    local log = self:_tape(tape)
    if live(log)[key] == nil then fail("not_found", "no key " .. key) end
    log[#log + 1] = { key, false }
    return #log - 1
  end)
end

function Client:@@contains(«tape, key»)
  return self:_run(function()
    check_key(key)
    return live(self:_tape(tape))[key] ~= nil
  end)
end

function Client:@@size(«tape»)
  return self:_run(function()
    local _, n = live(self:_tape(tape))
    return n
  end)
end

function Client:@@records(«tape»)
  return self:_run(function() return #self:_tape(tape) end)
end

function Client:@@scan(«tape, prefix, after, limit»)
  return self:_run(function()
    local log = self:_tape(tape)
    if not is_int(limit) or limit < 1 or limit > 100 then fail("invalid", "bad limit " .. tostring(limit)) end
    local m = live(log)
    local keys = {}
    for k in pairs(m) do
      if k:sub(1, #prefix) == prefix and k > after then keys[#keys + 1] = k end
    end
    table.sort(keys)
    local out = {}
    for i = 1, math.min(limit, #keys) do out[i] = { keys[i], m[keys[i]] } end
    return out
  end)
end

function Client:@@compact(«tape»)
  return self:_run(function()
    local log = self:_tape(tape)
    local m = live(log)
    local last = {}
    for i, r in ipairs(log) do
      if r[2] ~= false then last[r[1]] = i end
    end
    local keep = {}
    for k in pairs(m) do keep[#keep + 1] = k end
    table.sort(keep, function(a, b) return last[a] < last[b] end)
    local dropped = #log - #keep
    for i = #log, 1, -1 do log[i] = nil end
    for i, k in ipairs(keep) do log[i] = { k, m[k] } end
    return dropped
  end)
end

function Client:@@mark(«tape»)
  return self:_run(function() return #self:_tape(tape) end)
end

function Client:@@rewind(«tape, offset»)
  return self:_run(function()
    local log = self:_tape(tape)
    if not is_int(offset) or offset < 0 or offset > #log then fail("invalid", "bad offset " .. tostring(offset)) end
    for i = #log, offset + 1, -1 do log[i] = nil end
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
  return setmetatable({ tapes = parse(text), save = STATE, calls = 0 }, Client)
end

return M

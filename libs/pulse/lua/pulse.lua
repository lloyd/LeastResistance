-- pulse: event streams on a virtual clock. See pulse.md.
local M = {}

local FIXTURE = "pulse_fixture.txt"
local STATE = "pulse_state.txt"
local LIM = 1000000000000
local MAX = 100

local function valid_name(s)
  return type(s) == "string" and #s >= 1 and #s <= 16 and s:find("^[a-z0-9_]+$") ~= nil
end

local function is_int(v) return math.type(v) == "integer" end

local function clamp(v)
  if v < -LIM then return -LIM end
  if v > LIM then return LIM end
  return v
end

local function fail(kind, msg) error({ kind, msg }, 0) end

-- Window: c values seen, d their sum. Debounce: c due tick (0 = idle), d held value.
local function new_stream(kind, parents, a, b, emitted)
  return { kind = kind, parents = parents, a = a or 0, b = b or 0, emitted = emitted or 0, c = 0, d = 0 }
end

local function new_sub(target)
  return { stream = target, cb = nil, pending = {}, dead = {}, backlog = {}, stall = 0 }
end

local function insert(list, ev)
  local i = #list
  while i > 0 and list[i].id > ev.id do i = i - 1 end
  table.insert(list, i + 1, ev)
end

local function copy(ev) return { id = ev.id, tick = ev.tick, value = ev.value } end

local function page(list, after, limit)
  if not is_int(limit) or limit < 1 or limit > 100 then fail("invalid", "bad limit " .. tostring(limit)) end
  local out = {}
  for _, e in ipairs(list) do
    if #out == limit then break end
    if e.id > after then out[#out + 1] = copy(e) end
  end
  return out
end

local function sorted_keys(t, filter)
  local keys = {}
  for k, v in pairs(t) do
    if not filter or filter(v) then keys[#keys + 1] = k end
  end
  table.sort(keys)
  return keys
end

local function count(t)
  local n = 0
  for _ in pairs(t) do n = n + 1 end
  return n
end

local function has_parent(s, name)
  for _, p in ipairs(s.parents) do
    if p == name then return true end
  end
  return false
end

local function sched_before(x, y)
  if x.tick ~= y.tick then return x.tick < y.tick end
  if x.source ~= y.source then return x.source < y.source end
  return x.seq < y.seq
end

local Client = {}
Client.__index = Client

function Client:_parse(text)
  for line in text:gmatch("[^\n]+") do
    local f = {}
    for w in line:gmatch("%S+") do f[#f + 1] = w end
    local k = f[1]
    local function n(i) return math.tointeger(tonumber(f[i])) end
    if k == "clock" then
      self._clock = n(2)
    elseif k == "next_event" then
      self._next_event = n(2)
    elseif k == "next_sub" then
      self._next_sub = n(2)
    elseif k == "stream" then
      local kind, s = f[3], nil
      if kind == "source" then
        s = new_stream(kind, {}, 0, 0, n(4))
      elseif kind == "merge" then
        s = new_stream(kind, { f[5], f[6] }, 0, 0, n(4))
      else
        local b = 0
        if kind == "map" or kind == "filter" then b = n(7) end
        s = new_stream(kind, { f[5] }, n(6), b, n(4))
        if kind == "window" or kind == "debounce" then
          s.c, s.d = n(7), n(8)
        end
      end
      self._streams[f[2]] = s
    elseif k == "at" then
      local sched = self._schedule
      sched[#sched + 1] = { tick = n(2), source = f[3], value = n(4), seq = #sched }
    elseif k == "jam" then
      self._jam[f[2]] = n(3)
    elseif k == "sub" then
      self._subs[n(2)] = new_sub(f[3])
    elseif k == "stall" then
      self._subs[n(2)].stall = n(3)
    elseif k == "pending" or k == "dead" or k == "backlog" then
      local list = self._subs[n(2)][k]
      list[#list + 1] = { id = n(3), tick = n(4), value = n(5) }
    end
  end
  table.sort(self._schedule, sched_before)
  for _, sub in pairs(self._subs) do
    for _, k in ipairs({ "pending", "dead", "backlog" }) do
      table.sort(sub[k], function(x, y) return x.id < y.id end)
    end
  end
end

function Client:_dump()
  local out = {
    "clock " .. self._clock, "next_event " .. self._next_event, "next_sub " .. self._next_sub,
  }
  for _, name in ipairs(sorted_keys(self._streams)) do
    local s = self._streams[name]
    local line = string.format("stream %s %s %d", name, s.kind, s.emitted)
    if s.kind == "map" or s.kind == "filter" then
      line = line .. string.format(" %s %d %d", s.parents[1], s.a, s.b)
    elseif s.kind == "window" or s.kind == "debounce" then
      line = line .. string.format(" %s %d %d %d", s.parents[1], s.a, s.c, s.d)
    elseif s.kind == "merge" then
      line = line .. " " .. s.parents[1] .. " " .. s.parents[2]
    end
    out[#out + 1] = line
  end
  for _, name in ipairs(sorted_keys(self._jam)) do
    if self._jam[name] > 0 then out[#out + 1] = string.format("jam %s %d", name, self._jam[name]) end
  end
  for _, e in ipairs(self._schedule) do
    out[#out + 1] = string.format("at %d %s %d", e.tick, e.source, e.value)
  end
  for _, id in ipairs(sorted_keys(self._subs)) do
    local sub = self._subs[id]
    out[#out + 1] = string.format("sub %d %s", id, sub.stream)
    if sub.stall > 0 then out[#out + 1] = string.format("stall %d %d", id, sub.stall) end
    for _, k in ipairs({ "pending", "dead", "backlog" }) do
      for _, e in ipairs(sub[k]) do
        out[#out + 1] = string.format("%s %d %d %d %d", k, id, e.id, e.tick, e.value)
      end
    end
  end
  return table.concat(out, "\n") .. "\n"
end

-- Counts the call, runs it, saves the store, and turns a raised
-- {kind, message} into the nil, "kind: message" convention.
function Client:_run(fn)
  self._calls = self._calls + 1
  local ok, a, b
  if self._busy then
    ok, a = false, { "conflict", "called from inside a callback" }
  else
    ok, a, b = pcall(fn)
  end
  if self._save and not self._busy then
    local f = assert(io.open(self._save, "w"))
    f:write(self:_dump(), "calls ", self._calls, "\n")
    f:close()
  end
  if ok then return a, b end
  if type(a) == "table" then return nil, a[1] .. ": " .. a[2] end
  error(a, 0)
end

local function check_name(name)
  if not valid_name(name) then fail("invalid", "bad stream name " .. tostring(name)) end
end

local function check_value(v)
  if not is_int(v) or v < -LIM or v > LIM then fail("invalid", "bad value " .. tostring(v)) end
end

function Client:_stream(name)
  check_name(name)
  local s = self._streams[name]
  if not s then fail("not_found", "no stream " .. name) end
  return s
end

function Client:_source(name)
  local s = self:_stream(name)
  if s.kind ~= "source" then fail("invalid", name .. " is not a source") end
  return s
end

function Client:_sub(id)
  local s = self._subs[id]
  if not s then fail("not_found", "no subscription " .. tostring(id)) end
  return s
end

function Client:_call_back(sub, ev)
  self._busy = true
  local ok, r = pcall(sub.cb, copy(ev))
  self._busy = false
  if not ok then error(r, 0) end
  local handled = r == true
  insert(handled and sub.pending or sub.dead, ev)
  return handled
end

function Client:_children(name)
  return sorted_keys(self._streams, function(s) return has_parent(s, name) end)
end

function Client:_emit(name, value)
  local s = self._streams[name]
  local ev = { id = self._next_event, tick = self._clock, value = value }
  self._next_event = self._next_event + 1
  s.emitted = s.emitted + 1
  self._emits = self._emits + 1
  for _, id in ipairs(sorted_keys(self._subs)) do
    local sub = self._subs[id]
    if sub.stream == name then
      if sub.cb == nil then
        sub.backlog[#sub.backlog + 1] = ev
      else
        self:_call_back(sub, ev)
      end
    end
  end
  for _, child in ipairs(self:_children(name)) do self:_feed(child, value) end
end

function Client:_feed(name, v)
  local s = self._streams[name]
  if s.kind == "map" then
    self:_emit(name, clamp(v * s.a + s.b))
  elseif s.kind == "filter" then
    if v % s.a == s.b then self:_emit(name, v) end
  elseif s.kind == "window" then
    s.c = s.c + 1
    s.d = s.d + v
    if s.c == s.a then
      local total = clamp(s.d)
      s.c, s.d = 0, 0
      self:_emit(name, total)
    end
  elseif s.kind == "debounce" then
    s.c, s.d = self._clock + s.a, v
  else
    self:_emit(name, v)
  end
end

function Client:_due()
  local best = nil
  for _, s in pairs(self._streams) do
    if s.kind == "debounce" and s.c > 0 and (best == nil or s.c < best) then best = s.c end
  end
  local first = self._schedule[1]
  if first and (best == nil or first.tick < best) then best = first.tick end
  return best
end

function Client:_run_to(target)
  self._emits = 0
  while true do
    local t = self:_due()
    if t == nil or t > target then break end
    self._clock = t
    for _, name in ipairs(sorted_keys(self._streams, function(s) return s.kind == "debounce" end)) do
      local s = self._streams[name]
      if s.c == t then
        local v = s.d
        s.c, s.d = 0, 0
        self:_emit(name, v)
      end
    end
    while self._schedule[1] and self._schedule[1].tick == t do
      local e = table.remove(self._schedule, 1)
      self:_emit(e.source, e.value)
    end
  end
  self._clock = target
  return self._emits
end

function Client:@@pu_now()
  return self:_run(function() return self._clock end)
end

function Client:@@pu_advance(«ticks»)
  return self:_run(function()
    if not is_int(ticks) or ticks < 0 or self._clock + ticks > LIM then fail("invalid", "bad ticks " .. tostring(ticks)) end
    return self:_run_to(self._clock + ticks)
  end)
end

function Client:@@pu_advance_to(«tick»)
  return self:_run(function()
    if not is_int(tick) or tick < self._clock or tick > LIM then fail("invalid", "bad tick " .. tostring(tick)) end
    return self:_run_to(tick)
  end)
end

function Client:@@pu_next_due()
  return self:_run(function()
    local t = self:_due()
    if t == nil then fail("not_found", "nothing is due") end
    return t
  end)
end

function Client:@@pu_open_source(«name»)
  return self:_run(function()
    check_name(name)
    if self._streams[name] then fail("conflict", "stream " .. name .. " exists") end
    if count(self._streams) >= MAX then fail("conflict", "too many streams") end
    self._streams[name] = new_stream("source", {})
    return true
  end)
end

function Client:@@pu_publish(«source, value»)
  return self:_run(function()
    self:_source(source)
    check_value(value)
    if (self._jam[source] or 0) > 0 then
      self._jam[source] = self._jam[source] - 1
      fail("retryable", "source " .. source .. " is jammed")
    end
    local id = self._next_event
    self:_emit(source, value)
    return id
  end)
end

function Client:@@pu_schedule(«source, tick, value»)
  return self:_run(function()
    self:_source(source)
    if not is_int(tick) or tick <= self._clock or tick > LIM then fail("invalid", "bad tick " .. tostring(tick)) end
    check_value(value)
    local sched = self._schedule
    local i = #sched
    while i > 0 do
      local e = sched[i]
      if e.tick < tick or (e.tick == tick and e.source <= source) then break end
      i = i - 1
    end
    table.insert(sched, i + 1, { tick = tick, source = source, value = value, seq = 0 })
    return true
  end)
end

function Client:@@pu_scheduled(«source, start, limit»)
  return self:_run(function()
    self:_source(source)
    if not is_int(start) or start < 0 then fail("invalid", "bad start " .. tostring(start)) end
    if not is_int(limit) or limit < 1 or limit > 100 then fail("invalid", "bad limit " .. tostring(limit)) end
    local out, seen = {}, 0
    for _, e in ipairs(self._schedule) do
      if e.source == source then
        seen = seen + 1
        if seen > start and #out < limit then out[#out + 1] = { e.tick, e.value } end
      end
    end
    return out
  end)
end

function Client:@@pu_cancel_scheduled(«source, tick»)
  return self:_run(function()
    self:_source(source)
    local keep, n = {}, 0
    for _, e in ipairs(self._schedule) do
      if e.source == source and e.tick == tick then n = n + 1 else keep[#keep + 1] = e end
    end
    self._schedule = keep
    return n
  end)
end

function Client:_derive(name, parents, kind, check, a, b)
  check_name(name)
  for _, p in ipairs(parents) do check_name(p) end
  for _, p in ipairs(parents) do self:_stream(p) end
  if self._streams[name] then fail("conflict", "stream " .. name .. " exists") end
  check()
  if count(self._streams) >= MAX then fail("conflict", "too many streams") end
  self._streams[name] = new_stream(kind, parents, a, b)
  return true
end

function Client:@@pu_map(«name, parent, factor, offset»)
  return self:_run(function()
    return self:_derive(name, { parent }, "map", function()
      if not is_int(factor) or factor < -1000 or factor > 1000 then fail("invalid", "bad factor " .. tostring(factor)) end
      check_value(offset)
    end, factor, offset)
  end)
end

function Client:@@pu_filter(«name, parent, modulus, remainder»)
  return self:_run(function()
    return self:_derive(name, { parent }, "filter", function()
      if not is_int(modulus) or modulus < 1 or modulus > 1000 then fail("invalid", "bad modulus " .. tostring(modulus)) end
      if not is_int(remainder) or remainder < 0 or remainder >= modulus then
        fail("invalid", "bad remainder " .. tostring(remainder))
      end
    end, modulus, remainder)
  end)
end

function Client:@@pu_window(«name, parent, size»)
  return self:_run(function()
    return self:_derive(name, { parent }, "window", function()
      if not is_int(size) or size < 1 or size > 100 then fail("invalid", "bad size " .. tostring(size)) end
    end, size, 0)
  end)
end

function Client:@@pu_debounce(«name, parent, quiet»)
  return self:_run(function()
    return self:_derive(name, { parent }, "debounce", function()
      if not is_int(quiet) or quiet < 1 or quiet > 1000 then fail("invalid", "bad quiet " .. tostring(quiet)) end
    end, quiet, 0)
  end)
end

function Client:@@pu_merge(«name, left, right»)
  return self:_run(function()
    return self:_derive(name, { left, right }, "merge", function()
      if left == right then fail("invalid", "a merge needs two different parents") end
    end, 0, 0)
  end)
end

function Client:@@pu_streams()
  return self:_run(function() return sorted_keys(self._streams) end)
end

function Client:@@pu_kind(«stream»)
  return self:_run(function() return self:_stream(stream).kind end)
end

function Client:@@pu_parents(«stream»)
  return self:_run(function() return table.move(self:_stream(stream).parents, 1, 2, 1, {}) end)
end

function Client:@@pu_children(«stream»)
  return self:_run(function()
    self:_stream(stream)
    return self:_children(stream)
  end)
end

function Client:@@pu_emitted(«stream»)
  return self:_run(function() return self:_stream(stream).emitted end)
end

function Client:@@pu_drop_stream(«stream»)
  return self:_run(function()
    self:_stream(stream)
    if #self:_children(stream) > 0 then fail("conflict", "streams are derived from " .. stream) end
    for _, sub in pairs(self._subs) do
      if sub.stream == stream then fail("conflict", stream .. " has subscriptions") end
    end
    self._streams[stream] = nil
    self._jam[stream] = nil
    local keep = {}
    for _, e in ipairs(self._schedule) do
      if e.source ~= stream then keep[#keep + 1] = e end
    end
    self._schedule = keep
    return true
  end)
end

function Client:@@pu_subscribe(«stream, callback»)
  return self:_run(function()
    self:_stream(stream)
    if count(self._subs) >= MAX then fail("conflict", "too many subscriptions") end
    local id = self._next_sub
    self._next_sub = id + 1
    local sub = new_sub(stream)
    sub.cb = callback
    self._subs[id] = sub
    return id
  end)
end

function Client:@@pu_unsubscribe(«sub»)
  return self:_run(function()
    local s = self:_sub(sub)
    if #s.pending > 0 or #s.dead > 0 or #s.backlog > 0 then
      fail("conflict", "subscription " .. sub .. " still holds events")
    end
    self._subs[sub] = nil
    return true
  end)
end

function Client:@@pu_attach(«sub, callback»)
  return self:_run(function()
    local s = self:_sub(sub)
    if s.cb ~= nil then fail("conflict", "subscription " .. sub .. " is attached") end
    s.cb = callback
    local backlog = s.backlog
    s.backlog = {}
    local n = 0
    for _, ev in ipairs(backlog) do
      if self:_call_back(s, ev) then n = n + 1 end
    end
    return n
  end)
end

function Client:@@pu_detach(«sub»)
  return self:_run(function()
    local s = self:_sub(sub)
    if s.cb == nil then fail("conflict", "subscription " .. sub .. " is detached") end
    s.cb = nil
    return true
  end)
end

function Client:@@pu_subscriptions()
  return self:_run(function() return sorted_keys(self._subs) end)
end

function Client:@@pu_target(«sub»)
  return self:_run(function() return self:_sub(sub).stream end)
end

function Client:@@pu_attached(«sub»)
  return self:_run(function() return self:_sub(sub).cb ~= nil end)
end

function Client:@@pu_pending(«sub, after, limit»)
  return self:_run(function() return page(self:_sub(sub).pending, after, limit) end)
end

function Client:@@pu_ack(«sub, through»)
  return self:_run(function()
    local s = self:_sub(sub)
    local keep = {}
    for _, e in ipairs(s.pending) do
      if e.id > through then keep[#keep + 1] = e end
    end
    local n = #s.pending - #keep
    s.pending = keep
    return n
  end)
end

function Client:@@pu_nack(«sub, event»)
  return self:_run(function()
    local s = self:_sub(sub)
    for i, e in ipairs(s.pending) do
      if e.id == event then
        table.remove(s.pending, i)
        insert(s.dead, e)
        return true
      end
    end
    fail("not_found", "event " .. tostring(event) .. " is not pending")
  end)
end

function Client:@@pu_dead_letters(«sub, after, limit»)
  return self:_run(function() return page(self:_sub(sub).dead, after, limit) end)
end

function Client:@@pu_redrive(«sub»)
  return self:_run(function()
    local s = self:_sub(sub)
    if s.cb == nil then fail("conflict", "subscription " .. sub .. " is detached") end
    if s.stall > 0 then
      s.stall = s.stall - 1
      fail("retryable", "subscription " .. sub .. " is stalled")
    end
    local dead = s.dead
    s.dead = {}
    local n = 0
    for _, ev in ipairs(dead) do
      if self:_call_back(s, ev) then n = n + 1 end
    end
    return n
  end)
end

function Client:@@pu_purge(«sub»)
  return self:_run(function()
    local s = self:_sub(sub)
    local n = #s.dead
    s.dead = {}
    return n
  end)
end

function Client:@@pu_backlog(«sub, after, limit»)
  return self:_run(function() return page(self:_sub(sub).backlog, after, limit) end)
end

function Client:@@pu_skip_backlog(«sub»)
  return self:_run(function()
    local s = self:_sub(sub)
    local n = #s.backlog
    s.backlog = {}
    return n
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
  local c = setmetatable({
    _clock = 0, _next_event = 1, _next_sub = 1, _streams = {}, _subs = {}, _jam = {}, _schedule = {},
    _save = STATE, _calls = 0, _busy = false, _emits = 0,
  }, Client)
  c:_parse(text)
  return c
end

return M

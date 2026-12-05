local LEVELS = { "DEBUG", "INFO", "WARN", "ERROR" }
local LEVEL_INDEX = { DEBUG = 1, INFO = 2, WARN = 3, ERROR = 4 }
local WARN, ERROR = 3, 4
local TOP_ERRORS = 3
local MAX_PERCENTILES = 5

local function is_digits(s, max_len)
  return s ~= nil and #s >= 1 and #s <= max_len and s:match("^%d+$") ~= nil
end

local function is_number(s)
  return is_digits(s, 9)
end

local function is_service(s)
  return s ~= nil and s:match("^%l[%l%d%-]*$") ~= nil
end

local function is_request(s)
  return s:match("^[%w%-]+$") ~= nil
end

local function trim(s)
  return (s:gsub("^[ \t]+", ""):gsub("[ \t]+$", ""))
end

local function sorted_keys(t)
  local keys = {}
  for k in pairs(t) do
    keys[#keys + 1] = k
  end
  table.sort(keys)
  return keys
end

-- Splits a logfmt line into a table of pairs, or returns nil for a
-- malformed line.
local function parse_pairs(line)
  local pairs_ = {}
  local i, n = 1, #line
  while i <= n do
    local key, after = line:match("^(%l+)=()", i)
    if not key or pairs_[key] ~= nil then
      return nil
    end
    i = after
    local value
    if line:sub(i, i) == '"' then
      local parts = {}
      i = i + 1
      while true do
        if i > n then
          return nil
        end
        local c = line:sub(i, i)
        if c == '"' then
          break
        elseif c == "\\" then
          local nxt = line:sub(i + 1, i + 1)
          if nxt ~= '"' and nxt ~= "\\" then
            return nil
          end
          c = nxt
          i = i + 1
        end
        parts[#parts + 1] = c
        i = i + 1
      end
      value = table.concat(parts)
      i = i + 1
    else
      local bare, stop = line:match('^([^ "=]+)()', i)
      if not bare then
        return nil
      end
      value, i = bare, stop
    end
    pairs_[key] = value
    if i <= n then
      local spaces = line:match("^ +()", i)
      if not spaces then
        return nil
      end
      i = spaces
    end
  end
  return pairs_
end

-- Returns the record a line describes, or nil.
local function parse_record(line)
  local p = parse_pairs(line)
  if not p then
    return nil
  end
  local level = LEVEL_INDEX[p.level or ""]
  if not is_digits(p.ts, 15) or not level or not is_service(p.svc) or not is_number(p.lat) then
    return nil
  end
  if p.req ~= nil and not is_request(p.req) then
    return nil
  end
  return {
    ts = math.tointeger(tonumber(p.ts)),
    level = level,
    service = p.svc,
    latency = math.tointeger(tonumber(p.lat)),
    message = p.msg or "",
    request = p.req,
  }
end

-- Nearest rank: the smallest value with at least p% of the values at or below it.
local function percentile(sorted, p)
  local rank = math.max(1, (p * #sorted + 99) // 100)
  return sorted[rank]
end

local ServiceStats = {}
ServiceStats.__index = ServiceStats

function ServiceStats.new()
  return setmetatable({
    latencies = {},
    total = 0,
    errors = 0,
    warnings = 0,
    suppressed = 0,
    hist = { 0, 0, 0, 0 },
  }, ServiceStats)
end

function ServiceStats:add(r)
  self.latencies[#self.latencies + 1] = r.latency
  self.total = self.total + r.latency
  self.first = math.min(self.first or r.ts, r.ts)
  self.last = math.max(self.last or r.ts, r.ts)
  local bucket = 1
  for _, edge in ipairs({ 10, 100, 1000 }) do
    if r.latency >= edge then
      bucket = bucket + 1
    end
  end
  self.hist[bucket] = self.hist[bucket] + 1
  if r.level == ERROR then
    self.errors = self.errors + 1
  elseif r.level == WARN then
    self.warnings = self.warnings + 1
  end
end

function ServiceStats:sorted()
  local copy = table.move(self.latencies, 1, #self.latencies, 1, {})
  table.sort(copy)
  return copy
end

function ServiceStats:line(name, percentiles)
  local sorted = self:sorted()
  local n = #sorted
  local parts = { string.format("%s n=%d err=%d warn=%d", name, n, self.errors, self.warnings) }
  for _, p in ipairs(percentiles) do
    parts[#parts + 1] = string.format("p%d=%d", p, percentile(sorted, p))
  end
  -- Integer half-up rounding keeps floats out of the mean.
  local hundredths = (self.total * 200 + n) // (2 * n)
  parts[#parts + 1] = string.format("max=%d mean=%d.%02d supp=%d", sorted[n], hundredths // 100,
    hundredths % 100, self.suppressed)
  parts[#parts + 1] = "hist=" .. table.concat(self.hist, "/")
  parts[#parts + 1] = string.format("span=%d-%d", self.first, self.last)
  return table.concat(parts, " ")
end

-- Parses exactly count number arguments into integers, or returns nil.
local function numbers(args, count)
  if #args ~= count then
    return nil
  end
  local values = {}
  for i, a in ipairs(args) do
    if not is_number(a) then
      return nil
    end
    values[i] = math.tointeger(tonumber(a))
  end
  return values
end

local function default_settings()
  return {
    slow = 1000,
    gap = 10,
    quiet = 0,
    burst_count = 3,
    burst_span = 60,
    percentiles = { 50, 90, 99 },
    min_level = 1,
    aliases = {},
    muted = {},
    slos = {},
  }
end

-- Each handler applies a directive's arguments and returns false when they are invalid.
local DIRECTIVES = {}

local function threshold(field)
  return function(settings, args)
    local v = numbers(args, 1)
    if not v then
      return false
    end
    settings[field] = v[1]
    return true
  end
end

DIRECTIVES.slow = threshold("slow")
DIRECTIVES.gap = threshold("gap")
DIRECTIVES.quiet = threshold("quiet")

function DIRECTIVES.pct(settings, args)
  local v = numbers(args, #args)
  if not v or #v == 0 or #v > MAX_PERCENTILES then
    return false
  end
  for i, p in ipairs(v) do
    if p < 1 or p > 100 or (i > 1 and v[i - 1] >= p) then
      return false
    end
  end
  settings.percentiles = v
  return true
end

function DIRECTIVES.burst(settings, args)
  local v = numbers(args, 2)
  if not v or v[1] < 1 or v[2] < 1 then
    return false
  end
  settings.burst_count, settings.burst_span = v[1], v[2]
  return true
end

function DIRECTIVES.minlevel(settings, args)
  local level = #args == 1 and LEVEL_INDEX[args[1]]
  if not level then
    return false
  end
  settings.min_level = level
  return true
end

function DIRECTIVES.alias(settings, args)
  if #args ~= 2 or not is_service(args[1]) or not is_service(args[2]) then
    return false
  end
  settings.aliases[args[1]] = args[2]
  return true
end

local function muting(muted)
  return function(settings, args)
    if #args ~= 1 or not is_service(args[1]) then
      return false
    end
    settings.muted[args[1]] = muted or nil
    return true
  end
end

DIRECTIVES.mute = muting(true)
DIRECTIVES.unmute = muting(false)

function DIRECTIVES.slo(settings, args)
  if #args ~= 3 or not is_service(args[1]) then
    return false
  end
  local v = numbers({ args[2], args[3] }, 2)
  if not v or v[2] < 1 or v[2] > 100 then
    return false
  end
  settings.slos[args[1]] = { target = v[1], pct = v[2] }
  return true
end

local Aggregator = {}
Aggregator.__index = Aggregator

function Aggregator.new()
  return setmetatable({
    settings = default_settings(),
    stats = {},
    -- Burst and alert state per service; it outlives the statistics.
    trackers = {},
    traces = {},
    error_counts = {},
    level_counts = { 0, 0, 0, 0 },
    records = 0,
    bad = 0,
    skipped = 0,
    duplicates = 0,
    out = {},
    seen_record = false,
    window = 0,
    late = 0,
  }, Aggregator)
end

-- A record line is held back until no continuation line can follow it.
function Aggregator:complete_pending()
  local r = self.pending
  if r then
    self.pending = nil
    self:process(r)
  end
end

function Aggregator:close_window()
  local start = self.current * self.window
  self:emit("window %d %d", start, start + self.window)
  self:report_services()
  self.stats = {}
end

function Aggregator:emit(fmt, ...)
  self.out[#self.out + 1] = string.format(fmt, ...)
end

function Aggregator:bad_line(number)
  self.bad = self.bad + 1
  self:emit("bad %d", number)
end

function Aggregator:feed(line, number)
  if line:match("^[ \t]*$") then
    return
  end
  if line == self.previous then
    self.duplicates = self.duplicates + 1
    return
  end
  self.previous = line
  local first = line:sub(1, 1)
  if (first == " " or first == "\t") and self.pending then
    local text = trim(line)
    local message = self.pending.message
    self.pending.message = message == "" and text or message .. " | " .. text
    return
  end
  self:complete_pending()
  if first == "#" then
    self:directive(line, number)
    return
  end
  local r = parse_record(line)
  if r then
    self.seen_record = true
    self.pending = r
  else
    self:bad_line(number)
  end
end

function Aggregator:directive(line, number)
  local words = {}
  -- Splitting at every single space keeps empty words, which make the line bad.
  for word in (line:sub(2) .. " "):gmatch("([^ ]*) ") do
    words[#words + 1] = word
  end
  local name = table.remove(words, 1)
  local handler = DIRECTIVES[name]
  if name == "window" then
    local v = numbers(words, 1)
    if not v or v[1] < 1 or self.window > 0 or self.seen_record then
      self:bad_line(number)
    else
      self.window = v[1]
    end
  elseif name == "checkpoint" and #words == 0 then
    self:emit("checkpoint %d n=%d bad=%d", number, self.records, self.bad)
  elseif not handler or not handler(self.settings, words) then
    self:bad_line(number)
  end
end

function Aggregator:process(r)
  local settings = self.settings
  r.service = settings.aliases[r.service] or r.service
  if r.level < settings.min_level then
    self.skipped = self.skipped + 1
    return
  end
  if self.window > 0 then
    local index = r.ts // self.window
    if self.current and index < self.current then
      self.late = self.late + 1
      self:emit("late %d %s", r.ts, r.service)
      return
    end
    if self.current and index > self.current then
      self:close_window()
    end
    self.current = index
  end
  if settings.quiet > 0 and self.last_ts and r.ts - self.last_ts >= settings.quiet then
    self:emit("quiet %d %d", self.last_ts, r.ts)
  end
  self.last_ts = r.ts
  self.records = self.records + 1
  local stats = self.stats[r.service]
  if not stats then
    stats = ServiceStats.new()
    self.stats[r.service] = stats
  end
  stats:add(r)
  self.level_counts[r.level] = self.level_counts[r.level] + 1
  if r.request then
    self:trace(r)
  end
  if r.latency >= settings.slow then
    self:emit("slow %d %s %d", r.ts, r.service, r.latency)
  end
  if r.level == ERROR then
    self:error(r, stats)
  end
end

function Aggregator:trace(r)
  local t = self.traces[r.request]
  if not t then
    t = { count = 0, first = r.ts, last = r.ts, services = {}, failed = false }
    self.traces[r.request] = t
  end
  t.count = t.count + 1
  t.first = math.min(t.first, r.ts)
  t.last = math.max(t.last, r.ts)
  t.services[r.service] = true
  t.failed = t.failed or r.level == ERROR
end

function Aggregator:error(r, stats)
  local settings = self.settings
  self.error_counts[r.message] = (self.error_counts[r.message] or 0) + 1
  local tracker = self.trackers[r.service]
  if not tracker then
    tracker = { recent = {}, first = 1, last = 0 }
    self.trackers[r.service] = tracker
  end
  -- The list is a queue over indices first..last; # is no help once the front has holes.
  local recent = tracker.recent
  while tracker.first <= tracker.last and recent[tracker.first] <= r.ts - settings.burst_span do
    recent[tracker.first] = nil
    tracker.first = tracker.first + 1
  end
  tracker.last = tracker.last + 1
  recent[tracker.last] = r.ts
  if tracker.last - tracker.first + 1 == settings.burst_count then
    self:emit("burst %d %s", r.ts, r.service)
  end
  if settings.muted[r.service] then
    return
  end
  if tracker.last_alert and r.ts < tracker.last_alert + settings.gap then
    stats.suppressed = stats.suppressed + 1
    return
  end
  tracker.last_alert = r.ts
  if r.message == "" then
    self:emit("alert %d %s", r.ts, r.service)
  else
    self:emit("alert %d %s: %s", r.ts, r.service, r.message)
  end
end

function Aggregator:report_services()
  local settings = self.settings
  for _, name in ipairs(sorted_keys(self.stats)) do
    self.out[#self.out + 1] = self.stats[name]:line(name, settings.percentiles)
  end
  for _, name in ipairs(sorted_keys(settings.slos)) do
    local stats = self.stats[name]
    if stats then
      local slo = settings.slos[name]
      local actual = percentile(stats:sorted(), slo.pct)
      self:emit("slo %s p%d=%d target=%d %s", name, slo.pct, actual, slo.target,
        actual <= slo.target and "ok" or "breach")
    end
  end
end

function Aggregator:report_tail()
  local c = self.level_counts
  self:emit("levels DEBUG=%d INFO=%d WARN=%d ERROR=%d", c[1], c[2], c[3], c[4])
  local top = {}
  for message, count in pairs(self.error_counts) do
    top[#top + 1] = { message = message, count = count }
  end
  table.sort(top, function(a, b)
    if a.count ~= b.count then
      return a.count > b.count
    end
    return a.message < b.message
  end)
  for i = 1, math.min(TOP_ERRORS, #top) do
    local quoted = top[i].message:gsub('[\\"]', "\\%0")
    self:emit('top %d "%s"', top[i].count, quoted)
  end
  for _, request in ipairs(sorted_keys(self.traces)) do
    local t = self.traces[request]
    if t.count >= 2 then
      local services = table.concat(sorted_keys(t.services), ",")
      self:emit("trace %s n=%d span=%d svc=%s status=%s", request, t.count, t.last - t.first, services,
        t.failed and "failed" or "ok")
    end
  end
end

function Aggregator:finish()
  self:complete_pending()
  if self.window == 0 then
    self:report_services()
  elseif self.current then
    self:close_window()
  end
  self:report_tail()
  local total = string.format("total n=%d bad=%d skipped=%d dup=%d", self.records, self.bad, self.skipped,
    self.duplicates)
  if self.window > 0 then
    total = total .. string.format(" late=%d", self.late)
  end
  self.out[#self.out + 1] = total
  return self.out
end

local function main()
  local input = io.read("a")
  local aggregator = Aggregator.new()
  local number = 0
  -- A final newline ends the last line rather than starting another.
  for line in input:gmatch("([^\n]*)\n") do
    number = number + 1
    aggregator:feed(line, number)
  end
  local tail = input:match("[^\n]*$")
  if tail ~= "" then
    aggregator:feed(tail, number + 1)
  end
  io.write(table.concat(aggregator:finish(), "\n"), "\n")
end

main()

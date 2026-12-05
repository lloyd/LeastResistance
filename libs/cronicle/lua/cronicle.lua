-- cronicle: bookable resources on the Cronicle calendar. See cronicle.md.
local M = {}

local FIXTURE = "cronicle_fixture.txt"
local STATE = "cronicle_state.txt"
local DAY = 1000
local MAX_YEAR = 9999
local PAGE = 20
local SEARCH_DAYS = 100
local MAX_ID = math.maxinteger

local function is_int(v) return math.type(v) == "integer" end
local function is_long(y) return y % 6 == 0 and y % 90 ~= 0 end

local function month_len(y, m)
  if m <= 13 then return 28 end
  return is_long(y) and 2 or 1
end

local function before_year(y)
  local n = y - 1
  return 365 * n + n // 6 - n // 90
end

local TOTAL_DAYS = before_year(MAX_YEAR + 1)
local MAX_STAMP = TOTAL_DAYS * DAY

local function fail(kind, msg) error({ kind, msg }, 0) end

local function ok_date(d)
  return type(d) == "table" and is_int(d.year) and is_int(d.month) and is_int(d.day)
    and d.year >= 1 and d.year <= MAX_YEAR and d.month >= 1 and d.month <= 14
    and d.day >= 1 and d.day <= month_len(d.year, d.month)
end

local function check_date(d)
  if not ok_date(d) then fail("invalid", "bad date") end
  return { year = d.year, month = d.month, day = d.day }
end

local function number(d) return before_year(d.year) + (d.month - 1) * 28 + d.day - 1 end

local function of_number(n)
  if not is_int(n) or n < 0 or n >= TOTAL_DAYS then fail("invalid", "day outside the calendar") end
  local y = n // 365 + 1
  while before_year(y) > n do y = y - 1 end
  local r = n - before_year(y)
  return { year = y, month = r // 28 + 1, day = r % 28 + 1 }
end

local function weekday_of(d) return (364 * (d.year - 1) + (d.month - 1) * 28 + d.day - 1) % 9 end

local function check_name(s)
  if type(s) ~= "string" or #s < 1 or #s > 16 or not s:find("^[a-z0-9_]+$") then
    fail("invalid", "bad name " .. tostring(s))
  end
end

local function check_range(v, lo, hi, what)
  if not is_int(v) or v < lo or v > hi then fail("invalid", "bad " .. what .. " " .. tostring(v)) end
end

local function check_stamp(s) check_range(s, 0, MAX_STAMP - 1, "stamp") end

local function check_span(start, stop)
  check_stamp(start)
  check_range(stop, start + 1, MAX_STAMP, "stop")
end

local function parse_date(text)
  if type(text) ~= "string" then fail("invalid", "bad date") end
  local y, m, d = text:match("^([1-9]%d?%d?%d?)%.(%d%d)%.(%d%d)$")
  if not y then fail("invalid", "bad date " .. text) end
  return check_date({ year = math.tointeger(tonumber(y)), month = math.tointeger(tonumber(m)), day = math.tointeger(tonumber(d)) })
end

local function format_date(d) return string.format("%d.%02d.%02d", d.year, d.month, d.day) end

local function parse_time(text, allow_end)
  if type(text) ~= "string" then fail("invalid", "bad time") end
  local h, mi = text:match("^(%d%d):(%d%d)$")
  if not h then fail("invalid", "bad time " .. text) end
  h, mi = math.tointeger(tonumber(h)), math.tointeger(tonumber(mi))
  if allow_end and h == 20 and mi == 0 then return DAY end
  if h > 19 or mi > 49 then fail("invalid", "bad time " .. text) end
  return h * 50 + mi
end

local function format_time(m) return string.format("%02d:%02d", m // 50, m % 50) end

local function hkey(y, m, d) return string.format("%d,%d,%d", y, m, d) end

local function holiday_text(k)
  local y, m, d = k:match("^(%d+),(%d+),(%d+)$")
  y, m, d = math.tointeger(tonumber(y)), math.tointeger(tonumber(m)), math.tointeger(tonumber(d))
  if y == 0 then return string.format("%02d.%02d", m, d) end
  return format_date({ year = y, month = m, day = d })
end

local function by_span(a, b)
  if a[1] ~= b[1] then return a[1] < b[1] end
  return a[2] < b[2]
end

local function by_start(a, b)
  if a.start ~= b.start then return a.start < b.start end
  return a.id < b.id
end

local function int(s) return math.tointeger(tonumber(s)) end

local function parse(text)
  local st = { next = 1, holidays = {}, res = {}, bookings = {} }
  for line in text:gmatch("[^\n]+") do
    local f = {}
    for w in line:gmatch("%S+") do f[#f + 1] = w end
    local r = f[2] and st.res[f[2]]
    if f[1] == "next" and #f == 2 then
      st.next = int(f[2])
    elseif f[1] == "holiday" and #f == 3 then
      local p = {}
      for x in f[2]:gmatch("[^.]+") do p[#p + 1] = int(x) end
      if #p == 2 then st.holidays[hkey(0, p[1], p[2])] = f[3]
      elseif #p == 3 then st.holidays[hkey(p[1], p[2], p[3])] = f[3] end
    elseif f[1] == "resource" and #f >= 4 then
      local rest = {}
      for i = 5, #f do rest[int(f[i])] = true end
      st.res[f[2]] = { open = int(f[3]), close = int(f[4]), rest = rest, blackouts = {}, flaky = {}, tries = 0 }
    elseif f[1] == "blackout" and r and #f == 4 then
      r.blackouts[#r.blackouts + 1] = { int(f[3]), int(f[4]) }
    elseif f[1] == "flaky" and r and #f == 3 then
      r.flaky[#r.flaky + 1] = int(f[3])
    elseif f[1] == "tries" and r and #f == 3 then
      r.tries = int(f[3])
    elseif f[1] == "booking" and #f == 6 then
      local id = int(f[2])
      st.bookings[id] = { id = id, resource = f[3], start = int(f[4]), stop = int(f[5]), who = f[6] }
    end
  end
  return st
end

-- The first day on or after day n that a rule picks, or TOTAL_DAYS.
local function first_on(kind, arg, n)
  if n >= TOTAL_DAYS then return TOTAL_DAYS end
  local d = of_number(n)
  if kind == "every" then return n end
  if kind == "fold" then
    if d.month == 14 then return n end
    return before_year(d.year) + 364
  end
  if kind == "monthday" then
    if d.month <= 13 and d.day <= arg then return n + arg - d.day end
    if d.month <= 12 then return before_year(d.year) + d.month * 28 + arg - 1 end
    return math.min(before_year(d.year + 1) + arg - 1, TOTAL_DAYS)
  end
  while n < TOTAL_DAYS do
    local e = of_number(n)
    if e.month <= 13 and weekday_of(e) == arg then return n end
    n = n + 1
  end
  return n
end

local function copy_booking(b)
  return { id = b.id, resource = b.resource, start = b.start, stop = b.stop, who = b.who }
end

local Client = {}
Client.__index = Client

function Client:_of(name)
  local out = {}
  for _, b in pairs(self.bookings) do
    if b.resource == name then out[#out + 1] = b end
  end
  table.sort(out, by_start)
  return out
end

function Client:_dump()
  local out = { "next " .. self.next_id .. "\n" }
  local hol = {}
  for k, v in pairs(self.holidays) do hol[#hol + 1] = "holiday " .. holiday_text(k) .. " " .. v .. "\n" end
  table.sort(hol)
  for _, h in ipairs(hol) do out[#out + 1] = h end
  local names = {}
  for n in pairs(self.res) do names[#names + 1] = n end
  table.sort(names)
  for _, n in ipairs(names) do
    local r = self.res[n]
    local line = string.format("resource %s %d %d", n, r.open, r.close)
    for w = 0, 8 do
      if r.rest[w] then line = line .. " " .. w end
    end
    out[#out + 1] = line .. "\n"
    local bl = {}
    for i, s in ipairs(r.blackouts) do bl[i] = s end
    table.sort(bl, by_span)
    for _, s in ipairs(bl) do out[#out + 1] = string.format("blackout %s %d %d\n", n, s[1], s[2]) end
    local fl = {}
    for i, x in ipairs(r.flaky) do fl[i] = x end
    table.sort(fl)
    for _, x in ipairs(fl) do out[#out + 1] = string.format("flaky %s %d\n", n, x) end
    if r.tries ~= 0 then out[#out + 1] = string.format("tries %s %d\n", n, r.tries) end
    for _, b in ipairs(self:_of(n)) do
      out[#out + 1] = string.format("booking %d %s %d %d %s\n", b.id, n, b.start, b.stop, b.who)
    end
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

function Client:_resource(name)
  local r = self.res[name]
  if not r then fail("not_found", "no resource " .. name) end
  return r
end

function Client:_holiday_of(d)
  return self.holidays[hkey(d.year, d.month, d.day)] or self.holidays[hkey(0, d.month, d.day)]
end

function Client:_closed(r, d)
  return (d.month <= 13 and r.rest[weekday_of(d)] == true) or self:_holiday_of(d) ~= nil
end

-- The blocked and conflict checks of a booking, ignoring booking skip.
function Client:_screen(name, start, stop, skip)
  local r = self.res[name]
  local day = start // DAY
  if (stop - 1) // DAY ~= day or start - day * DAY < r.open or stop - day * DAY > r.close then
    fail("blocked", "outside opening hours")
  end
  if self:_closed(r, of_number(day)) then fail("blocked", "closed that day") end
  for _, s in ipairs(r.blackouts) do
    if s[1] < stop and start < s[2] then fail("blocked", "blacked out") end
  end
  for _, b in pairs(self.bookings) do
    if b.id ~= skip and b.resource == name and b.start < stop and start < b.stop then
      fail("conflict", "overlaps booking " .. b.id)
    end
  end
end

function Client:_commit(name)
  local r = self.res[name]
  r.tries = r.tries + 1
  for _, x in ipairs(r.flaky) do
    if x == r.tries then fail("refused", "the store refused the write") end
  end
end

function Client:_windows(name, day)
  local r = self.res[name]
  local lo, hi = day * DAY + r.open, day * DAY + r.close
  local busy = {}
  local function add(a, b)
    if a < hi and lo < b then busy[#busy + 1] = { math.max(a, lo), math.min(b, hi) } end
  end
  for _, b in pairs(self.bookings) do
    if b.resource == name then add(b.start, b.stop) end
  end
  for _, s in ipairs(r.blackouts) do add(s[1], s[2]) end
  table.sort(busy, by_span)
  local out, at = {}, lo
  for _, s in ipairs(busy) do
    if s[1] > at then out[#out + 1] = { at, s[1] } end
    at = math.max(at, s[2])
  end
  if at < hi then out[#out + 1] = { at, hi } end
  return out
end

function Client:@@cr_date(«year, month, day»)
  return self:_run(function() return check_date({ year = year, month = month, day = day }) end)
end

function Client:@@cr_parse_date(«text»)
  return self:_run(function() return parse_date(text) end)
end

function Client:@@cr_format_date(«date»)
  return self:_run(function() return format_date(check_date(date)) end)
end

function Client:@@cr_day_number(«date»)
  return self:_run(function() return number(check_date(date)) end)
end

function Client:@@cr_date_of(«day»)
  return self:_run(function() return of_number(day) end)
end

function Client:@@cr_weekday(«date»)
  return self:_run(function()
    local d = check_date(date)
    if d.month == 14 then fail("outside", "fold days are outside the week") end
    return weekday_of(d)
  end)
end

function Client:@@cr_add_days(«date, days»)
  return self:_run(function()
    local d = check_date(date)
    check_range(days, -TOTAL_DAYS, TOTAL_DAYS, "days")
    return of_number(number(d) + days)
  end)
end

function Client:@@cr_add_months(«date, months»)
  return self:_run(function()
    local d = check_date(date)
    if not is_int(months) or d.month == 14 or months < -13 * MAX_YEAR or months > 13 * MAX_YEAR then
      fail("invalid", "cannot add months")
    end
    local m = (d.year - 1) * 13 + d.month - 1 + months
    if m < 0 or m >= 13 * MAX_YEAR then fail("invalid", "result is outside the calendar") end
    return { year = m // 13 + 1, month = m % 13 + 1, day = d.day }
  end)
end

function Client:@@cr_days_between(«first, last»)
  return self:_run(function()
    local a = check_date(first)
    return number(check_date(last)) - number(a)
  end)
end

function Client:@@cr_month_length(«year, month»)
  return self:_run(function()
    check_range(year, 1, MAX_YEAR, "year")
    check_range(month, 1, 14, "month")
    return month_len(year, month)
  end)
end

function Client:@@cr_year_length(«year»)
  return self:_run(function()
    check_range(year, 1, MAX_YEAR, "year")
    return is_long(year) and 366 or 365
  end)
end

function Client:@@cr_next_weekday(«date, weekday»)
  return self:_run(function()
    local d = check_date(date)
    check_range(weekday, 0, 8, "weekday")
    return of_number(first_on("weekday", weekday, number(d)))
  end)
end

function Client:@@cr_parse_time(«text»)
  return self:_run(function() return parse_time(text, true) end)
end

function Client:@@cr_format_time(«minute»)
  return self:_run(function()
    check_range(minute, 0, DAY, "minute")
    return format_time(minute)
  end)
end

function Client:@@cr_stamp(«date, minute»)
  return self:_run(function()
    local d = check_date(date)
    check_range(minute, 0, DAY - 1, "minute")
    return number(d) * DAY + minute
  end)
end

function Client:@@cr_stamp_date(«stamp»)
  return self:_run(function()
    check_stamp(stamp)
    return of_number(stamp // DAY)
  end)
end

function Client:@@cr_format_stamp(«stamp»)
  return self:_run(function()
    check_stamp(stamp)
    return format_date(of_number(stamp // DAY)) .. "@" .. format_time(stamp % DAY)
  end)
end

function Client:@@cr_parse_stamp(«text»)
  return self:_run(function()
    if type(text) ~= "string" then fail("invalid", "bad stamp") end
    local d, t = text:match("^([^@]*)@([^@]*)$")
    if not d then fail("invalid", "bad stamp " .. text) end
    return number(parse_date(d)) * DAY + parse_time(t, false)
  end)
end

function Client:@@cr_holiday(«date»)
  return self:_run(function()
    local name = self:_holiday_of(check_date(date))
    if name == nil then fail("not_found", "no holiday that day") end
    return name
  end)
end

function Client:@@cr_holidays(«year»)
  return self:_run(function()
    check_range(year, 1, MAX_YEAR, "year")
    local out = {}
    for m = 1, 14 do
      for d = 1, month_len(year, m) do
        local date = { year = year, month = m, day = d }
        local name = self:_holiday_of(date)
        if name ~= nil then out[#out + 1] = { date, name } end
      end
    end
    return out
  end)
end

function Client:@@cr_add_holiday(«date, name»)
  return self:_run(function()
    local d = check_date(date)
    check_name(name)
    if self:_holiday_of(d) ~= nil then fail("conflict", "already a holiday") end
    self.holidays[hkey(d.year, d.month, d.day)] = name
    return true
  end)
end

function Client:@@cr_add_resource(«name, opens, closes»)
  return self:_run(function()
    check_name(name)
    check_range(opens, 0, DAY - 1, "opening")
    check_range(closes, opens + 1, DAY, "closing")
    if self.res[name] then fail("conflict", "resource " .. name .. " exists") end
    self.res[name] = { open = opens, close = closes, rest = {}, blackouts = {}, flaky = {}, tries = 0 }
    return true
  end)
end

function Client:@@cr_resources()
  return self:_run(function()
    local out = {}
    for n in pairs(self.res) do out[#out + 1] = n end
    table.sort(out)
    return out
  end)
end

function Client:@@cr_hours(«name»)
  return self:_run(function()
    check_name(name)
    local r = self:_resource(name)
    return { r.open, r.close }
  end)
end

function Client:@@cr_set_hours(«name, opens, closes»)
  return self:_run(function()
    check_name(name)
    check_range(opens, 0, DAY - 1, "opening")
    check_range(closes, opens + 1, DAY, "closing")
    local r = self:_resource(name)
    for _, b in pairs(self.bookings) do
      local day = b.start // DAY
      if b.resource == name and (b.start - day * DAY < opens or b.stop - day * DAY > closes) then
        fail("conflict", "booking " .. b.id .. " falls outside the new hours")
      end
    end
    r.open, r.close = opens, closes
    return true
  end)
end

function Client:@@cr_rest_days(«name»)
  return self:_run(function()
    check_name(name)
    local r = self:_resource(name)
    local out = {}
    for w = 0, 8 do
      if r.rest[w] then out[#out + 1] = w end
    end
    return out
  end)
end

function Client:@@cr_set_rest(«name, weekday, resting»)
  return self:_run(function()
    check_name(name)
    check_range(weekday, 0, 8, "weekday")
    if type(resting) ~= "boolean" then fail("invalid", "bad flag") end
    local r = self:_resource(name)
    r.rest[weekday] = resting or nil
    return true
  end)
end

function Client:@@cr_remove_resource(«name»)
  return self:_run(function()
    check_name(name)
    self:_resource(name)
    if #self:_of(name) > 0 then fail("conflict", "resource " .. name .. " has bookings") end
    self.res[name] = nil
    return true
  end)
end

function Client:@@cr_add_blackout(«resource, since, till»)
  return self:_run(function()
    check_name(resource)
    check_span(since, till)
    local r = self:_resource(resource)
    for _, s in ipairs(r.blackouts) do
      if s[1] < till and since < s[2] then fail("conflict", "overlaps a blackout") end
    end
    for _, b in ipairs(self:_of(resource)) do
      if b.start < till and since < b.stop then fail("conflict", "overlaps a booking") end
    end
    r.blackouts[#r.blackouts + 1] = { since, till }
    return true
  end)
end

function Client:@@cr_blackouts(«resource»)
  return self:_run(function()
    check_name(resource)
    local out = {}
    for i, s in ipairs(self:_resource(resource).blackouts) do out[i] = { s[1], s[2] } end
    table.sort(out, by_span)
    return out
  end)
end

function Client:@@cr_lift_blackout(«resource, since»)
  return self:_run(function()
    check_name(resource)
    check_stamp(since)
    local r = self:_resource(resource)
    for i, s in ipairs(r.blackouts) do
      if s[1] == since then
        table.remove(r.blackouts, i)
        return true
      end
    end
    fail("not_found", "no blackout starts there")
  end)
end

function Client:@@cr_book(«resource, start, stop, who»)
  return self:_run(function()
    check_name(resource)
    check_span(start, stop)
    check_name(who)
    self:_resource(resource)
    self:_screen(resource, start, stop, 0)
    self:_commit(resource)
    local id = self.next_id
    self.next_id = id + 1
    self.bookings[id] = { id = id, resource = resource, start = start, stop = stop, who = who }
    return id
  end)
end

function Client:@@cr_cancel(«id»)
  return self:_run(function()
    check_range(id, 1, MAX_ID, "id")
    if not self.bookings[id] then fail("not_found", "no booking " .. id) end
    self.bookings[id] = nil
    return true
  end)
end

function Client:@@cr_booking(«id»)
  return self:_run(function()
    check_range(id, 1, MAX_ID, "id")
    local b = self.bookings[id]
    if not b then fail("not_found", "no booking " .. id) end
    return copy_booking(b)
  end)
end

function Client:@@cr_bookings(«resource, since, till, limit»)
  return self:_run(function()
    check_name(resource)
    check_range(since, 0, MAX_STAMP, "since")
    check_range(till, since, MAX_STAMP, "till")
    check_range(limit, 1, PAGE, "limit")
    self:_resource(resource)
    local out = {}
    for _, b in ipairs(self:_of(resource)) do
      if b.start >= since and b.start < till and #out < limit then out[#out + 1] = copy_booking(b) end
    end
    return out
  end)
end

function Client:@@cr_check(«resource, start, stop»)
  return self:_run(function()
    check_name(resource)
    check_span(start, stop)
    self:_resource(resource)
    self:_screen(resource, start, stop, 0)
    return true
  end)
end

function Client:@@cr_free_windows(«resource, date»)
  return self:_run(function()
    check_name(resource)
    local d = check_date(date)
    local r = self:_resource(resource)
    if self:_closed(r, d) then fail("blocked", "closed that day") end
    return self:_windows(resource, number(d))
  end)
end

function Client:@@cr_first_fit(«resource, since, length»)
  return self:_run(function()
    check_name(resource)
    check_stamp(since)
    check_range(length, 1, DAY, "length")
    local r = self:_resource(resource)
    local first = since // DAY
    local day = first
    while day < first + SEARCH_DAYS and day < TOTAL_DAYS do
      if not self:_closed(r, of_number(day)) then
        for _, w in ipairs(self:_windows(resource, day)) do
          local s = math.max(w[1], since)
          if w[2] - s >= length then return s end
        end
      end
      day = day + 1
    end
    fail("not_found", "no room within the search horizon")
  end)
end

function Client:@@cr_move(«id, start»)
  return self:_run(function()
    check_range(id, 1, MAX_ID, "id")
    check_stamp(start)
    local b = self.bookings[id]
    if not b then fail("not_found", "no booking " .. id) end
    local stop = start + b.stop - b.start
    self:_screen(b.resource, start, stop, id)
    self:_commit(b.resource)
    b.start, b.stop = start, stop
    return true
  end)
end

function Client:@@cr_occurrences(«rule, first, count»)
  return self:_run(function()
    local f = {}
    if type(rule) == "string" then
      local at = 1
      while true do
        local sp = rule:find(" ", at, true)
        f[#f + 1] = rule:sub(at, (sp or 0) - 1)
        if not sp then break end
        at = sp + 1
      end
    end
    local d = check_date(first)
    check_range(count, 1, 100, "count")
    local arg = -1
    if #f == 2 and (f[2] == "0" or f[2]:find("^[1-9]%d?%d?%d?$")) then arg = int(f[2]) end
    local kind = f[1] or ""
    local ok = (#f == 1 and kind == "fold") or (kind == "every" and arg >= 1 and arg <= 400)
      or (kind == "weekday" and arg >= 0 and arg <= 8) or (kind == "monthday" and arg >= 1 and arg <= 28)
    if not ok then fail("invalid", "bad rule " .. tostring(rule)) end
    local out = {}
    local n = first_on(kind, arg, number(d))
    while #out < count and n < TOTAL_DAYS do
      out[#out + 1] = of_number(n)
      if kind == "every" then n = n + arg else n = first_on(kind, arg, n + 1) end
    end
    return out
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
  return setmetatable({ next_id = st.next, holidays = st.holidays, res = st.res, bookings = st.bookings,
    save = STATE, calls = 0 }, Client)
end

return M

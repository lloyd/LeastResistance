local cronicle = require("cronicle")
local kvtape = require("kvtape")
local quant = require("quant")

local PAGE = 100
local BOOKINGS = 20
local TRIES = 3
local AHEAD = 100000

local function kind(err)
  local k = type(err) == "string" and err:match("^([%w_]+):")
  if not k then error(err, 0) end
  return k
end

-- Raises a library failure so that a whole machine line can end in one place.
local function must(v, err)
  if v == nil then error({ failed = kind(err) }, 0) end
  return v
end

local meters, calendar, tapes = quant.connect(), cronicle.connect(), kvtape.connect()
local tape, now
local held = {}
local out = {}
local counts = { checked = 0, due = 0, booked = 0, adopted = 0, serviced = 0, retired = 0 }

local function say(text) out[#out + 1] = text end

-- The value of a live key, or nil; raises a failure other than not_found.
local function key(name)
  local v, err = tapes:@@get(«tape, name»)
  if v == nil and kind(err) ~= "not_found" then must(nil, err) end
  return v
end

-- The resource's bookings from now on, read once per run, or the kind of the
-- failure that stopped the read.
local function bookings(resource)
  if held[resource] == nil then
    local got, since = {}, now
    while true do
      local page, err = calendar:@@cr_bookings(«resource, since, now + AHEAD, BOOKINGS»)
      if page == nil then
        held[resource] = kind(err)
        return held[resource]
      end
      for _, b in ipairs(page) do got[#got + 1] = b end
      if #page < BOOKINGS then break end
      since = page[#page].start + 1
    end
    held[resource] = got
  end
  return held[resource]
end

-- Adds one reading to the total; returns the new total, or nil when the
-- reading is odd.
local function add_reading(total, reading)
  local sum, err = meters:@@qu_add(«total, reading»)
  if sum ~= nil then return sum end
  local k = kind(err)
  if k == "overflow" then return nil end
  if k ~= "inexact" then must(nil, err) end
  local finer, cerr = meters:@@qu_convert(«total, reading.unit, "exact"»)
  if finer == nil then
    k = kind(cerr)
    if k ~= "inexact" and k ~= "overflow" then must(nil, cerr) end
    return nil
  end
  sum, err = meters:@@qu_add(«finer, reading»)
  if sum == nil then
    k = kind(err)
    if k ~= "inexact" and k ~= "overflow" then must(nil, err) end
  end
  return sum
end

-- The sum of the readings from start on, and how many were odd.
local function usage(series, start, unit)
  local total, odd = { amount = 0, unit = unit }, 0
  while true do
    local page, err = meters:@@qu_readings(«series, start, PAGE»)
    if page == nil then
      if kind(err) == "not_found" then return total, odd end
      must(nil, err)
    end
    for _, reading in ipairs(page) do
      local sum = add_reading(total, reading)
      if sum == nil then
        odd = odd + 1
      else
        total = sum
      end
    end
    if #page < PAGE then return total, odd end
    start = start + #page
  end
end

-- Runs a register write, retrying busy; returns the kind it failed with for
-- good, or nil.
local function retried(write)
  local k
  for _ = 1, TRIES do
    local ok, err = write()
    if ok then return nil end
    k = kind(err)
    if k ~= "busy" then return k end
  end
  return k
end

local function serviced(name, series)
  local length, err = meters:@@qu_series_length(«series»)
  if length == nil then
    if kind(err) ~= "not_found" then must(nil, err) end
    length = 0
  end
  assert(tapes:@@put(«tape, "from:" .. name, length»))
  assert(tapes:@@remove(«tape, "job:" .. name»))
  return length
end

local function book(name, resource, length)
  local list = bookings(resource)
  if type(list) == "string" then return "unbooked " .. list end
  for _, b in ipairs(list) do
    if b.who == name then
      assert(tapes:@@put(«tape, "job:" .. name, b.id»))
      counts.adopted = counts.adopted + 1
      return "adopted " .. b.id
    end
  end
  local start, err = calendar:@@cr_first_fit(«resource, now, length»)
  if start == nil then
    if kind(err) == "not_found" then return "unbooked full" end
    return "unbooked " .. kind(err)
  end
  local stop = start + length
  local id
  for attempt = 1, TRIES do
    id, err = calendar:@@cr_book(«resource, start, stop, name»)
    if id ~= nil then break end
    if kind(err) ~= "refused" or attempt == TRIES then return "unbooked " .. kind(err) end
  end
  list[#list + 1] = { id = id, resource = resource, start = start, stop = stop, who = name }
  assert(tapes:@@put(«tape, "job:" .. name, id»))
  counts.booked = counts.booked + 1
  return "booked " .. id
end

local function machine(name, series, resource, amount, unit, length)
  local interval = must(meters:@@qu_make(«amount, unit»))
  local start = key("from:" .. name) or 0
  local job = key("job:" .. name)
  if job ~= nil then
    local b, err = calendar:@@cr_booking(«job»)
    if b == nil then
      if kind(err) ~= "not_found" then must(nil, err) end
      assert(tapes:@@remove(«tape, "job:" .. name»))
      job = nil
    elseif b.stop <= now then
      start = serviced(name, series)
      say(string.format("%s: serviced %d", name, job))
      counts.serviced = counts.serviced + 1
      job = nil
    end
  end
  local total, odd = usage(series, start, interval.unit)
  local due = assert(meters:@@qu_compare(«total, interval»)) >= 0
  local register = "use_" .. name
  local unsaved = retried(function() return meters:@@qu_store(«register, total») end)
  local status
  if job ~= nil then
    status = "waiting " .. job
  elseif not due then
    status = "ok"
  else
    counts.due = counts.due + 1
    status = book(name, resource, length)
  end
  counts.checked = counts.checked + 1
  local text = string.format("%s %d %s of %d %s", status, total.amount, total.unit, interval.amount, interval.unit)
  if odd > 0 then text = text .. " odd " .. odd end
  if unsaved then text = text .. " unsaved " .. unsaved end
  return text
end

local function retire(name)
  local job = key("job:" .. name)
  local text = "retired"
  if job ~= nil then
    local ok, err = calendar:@@cr_cancel(«job»)
    if ok then
      text = text .. " cancelled " .. job
    elseif kind(err) ~= "not_found" then
      error(err, 0)
    end
    for resource, list in pairs(held) do
      if type(list) == "table" then
        local kept = {}
        for _, b in ipairs(list) do
          if b.id ~= job then kept[#kept + 1] = b end
        end
        held[resource] = kept
      end
    end
    assert(tapes:@@remove(«tape, "job:" .. name»))
  end
  local _, rerr = tapes:@@remove(«tape, "from:" .. name»)
  if rerr and kind(rerr) ~= "not_found" then error(rerr, 0) end
  local register = "use_" .. name
  local unsaved = retried(function()
    local ok, err = meters:@@qu_clear(«register»)
    if ok == nil and kind(err) == "not_found" then return true end
    return ok, err
  end)
  if unsaved then text = text .. " unsaved " .. unsaved end
  counts.retired = counts.retired + 1
  return text
end

-- Runs one input line, turning a failure raised by must into its kind.
local function line_result(fn, ...)
  local ok, res = pcall(fn, ...)
  if ok then return res end
  if type(res) == "table" and res.failed then return res.failed end
  error(res, 0)
end

local function main()
  local rows = {}
  for line in io.read("a"):gmatch("[^\n]+") do
    local f = {}
    for w in line:gmatch("%S+") do f[#f + 1] = w end
    if #f > 0 then rows[#rows + 1] = f end
  end
  tape = rows[1][2]
  local ok, err = tapes:@@open(«tape»)
  if not ok and kind(err) == "not_found" then ok, err = tapes:@@create(«tape») end
  if not ok then
    say("tape: " .. kind(err))
    return
  end
  local date, derr = calendar:@@cr_parse_date(«rows[2][2]»)
  local day
  if date ~= nil then day, derr = calendar:@@cr_day_number(«date») end
  if day == nil then
    say("today: " .. kind(derr))
    return
  end
  now = day * 1000
  for i = 3, #rows do
    local f = rows[i]
    local text
    if f[1] == "machine" then
      text = line_result(machine, f[2], f[3], f[4], math.tointeger(tonumber(f[5])), f[6], math.tointeger(tonumber(f[7])))
    else
      text = line_result(retire, f[2])
    end
    say(f[2] .. ": " .. text)
  end
  local records = assert(tapes:@@records(«tape»))
  if records > 2 * assert(tapes:@@size(«tape»)) then say("compacted " .. assert(tapes:@@compact(«tape»))) end
  say(string.format("checked %d due %d booked %d adopted %d serviced %d retired %d", counts.checked, counts.due,
    counts.booked, counts.adopted, counts.serviced, counts.retired))
end

main()
io.write(table.concat(out, "\n"), "\n")

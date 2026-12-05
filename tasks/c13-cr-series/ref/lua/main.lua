local cronicle = require("cronicle")

local PAGE = 20

local function kind(err) return err:match("^([%w_]+):") end

-- Raises a failed call's message so one handler per command can report it.
local function try(v, err)
  if v == nil then error(err, 0) end
  return v
end

local function series(client, f, out)
  local res, count, length, who = f[2], math.tointeger(tonumber(f[4])), math.tointeger(tonumber(f[6])), f[7]
  local rule = table.concat(f, " ", 8)
  local ok, dates, minute = pcall(function()
    local first = try(client:@@cr_parse_date(«f[3]»))
    local m = try(client:@@cr_parse_time(«f[5]»))
    return try(client:@@cr_occurrences(«rule, first, count»)), m
  end)
  if not ok then
    if kind(dates) ~= "invalid" then error(dates, 0) end
    out[#out + 1] = "invalid"
    return
  end
  local lines, booked = {}, 0
  for _, d in ipairs(dates) do
    local s, err = client:@@cr_stamp(«d, minute»)
    local id
    if s then id, err = client:@@cr_book(«res, s, s + length, who») end
    local k = id and "ok" or kind(err)
    if k == "invalid" or k == "not_found" then
      out[#out + 1] = k == "invalid" and "invalid" or "missing"
      return
    end
    local date = try(client:@@cr_format_date(«d»))
    if k == "ok" then
      lines[#lines + 1] = date .. " #" .. id
      booked = booked + 1
    elseif k == "blocked" then
      lines[#lines + 1] = date .. " closed"
    elseif k == "conflict" then
      lines[#lines + 1] = date .. " taken"
    else
      error(err, 0)
    end
  end
  for _, l in ipairs(lines) do out[#out + 1] = l end
  out[#out + 1] = "booked " .. booked .. " of " .. #dates
end

local function clear(client, res, who, a, b, out)
  local ok, n = pcall(function()
    local since = try(client:@@cr_stamp(«try(client:@@cr_parse_date(«a»)), 0»))
    local till = try(client:@@cr_stamp(«try(client:@@cr_parse_date(«b»)), 999»)) + 1
    local count, at = 0, since
    while true do
      local page = try(client:@@cr_bookings(«res, at, till, PAGE»))
      for _, bk in ipairs(page) do
        if bk.who == who then
          try(client:@@cr_cancel(«bk.id»))
          count = count + 1
        end
      end
      if #page < PAGE then break end
      at = page[#page].start + 1
    end
    return count
  end)
  if ok then
    out[#out + 1] = "cleared " .. n
  elseif kind(n) == "invalid" then
    out[#out + 1] = "invalid"
  elseif kind(n) == "not_found" then
    out[#out + 1] = "missing"
  else
    error(n, 0)
  end
end

local client = cronicle.connect()
local out = {}
for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for w in line:gmatch("%S+") do f[#f + 1] = w end
  if #f >= 8 and f[1] == "series" then
    series(client, f, out)
  elseif #f == 5 and f[1] == "clear" then
    clear(client, f[2], f[3], f[4], f[5], out)
  end
end
io.write(table.concat(out, "\n"), #out > 0 and "\n" or "")

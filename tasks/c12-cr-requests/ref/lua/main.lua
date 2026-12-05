local cronicle = require("cronicle")

local REASONS = { invalid = "invalid", not_found = "missing", blocked = "blocked", conflict = "taken" }

-- Raises a failed call's message so one handler per request can report it.
local function try(v, err)
  if v == nil then error(err, 0) end
  return v
end

local function kind(err) return err:match("^([%w_]+):") end

local function start_of(client, date, time)
  local d = try(client:@@cr_parse_date(«date»))
  local t = try(client:@@cr_parse_time(«time»))
  return try(client:@@cr_stamp(«d, t»))
end

local function request(client, f)
  local op = f[1]
  if op == "book" or op == "bump" then
    local res, length, who = f[2], math.tointeger(tonumber(f[5])), f[6]
    local s = start_of(client, f[3], f[4])
    local id, err = client:@@cr_book(«res, s, s + length, who»)
    if id then return "#" .. id end
    if kind(err) ~= "conflict" or op == "book" then error(err, 0) end
    local found
    found, err = client:@@cr_first_fit(«res, s, length»)
    if not found then
      if kind(err) == "not_found" then return "taken" end
      error(err, 0)
    end
    if found // 1000 ~= s // 1000 then return "taken" end
    id = try(client:@@cr_book(«res, found, found + length, who»))
    return "#" .. id .. " at " .. try(client:@@cr_format_time(«found % 1000»))
  elseif op == "cancel" then
    try(client:@@cr_cancel(«math.tointeger(tonumber(f[2]))»))
    return "cancelled #" .. f[2]
  elseif op == "move" then
    try(client:@@cr_move(«math.tointeger(tonumber(f[2])), start_of(client, f[3], f[4])»))
    return "moved #" .. f[2]
  elseif op == "shift" then
    local bk = try(client:@@cr_booking(«math.tointeger(tonumber(f[2]))»))
    local day = try(client:@@cr_add_days(«try(client:@@cr_stamp_date(«bk.start»)), math.tointeger(tonumber(f[3]))»))
    try(client:@@cr_move(«bk.id, try(client:@@cr_stamp(«day, bk.start % 1000»))»))
    return "moved #" .. bk.id .. " to " .. try(client:@@cr_format_date(«day»))
  elseif op == "show" then
    local bk = try(client:@@cr_booking(«math.tointeger(tonumber(f[2]))»))
    local base = bk.start - bk.start % 1000
    local date = try(client:@@cr_format_date(«try(client:@@cr_stamp_date(«bk.start»))»))
    local start = try(client:@@cr_format_time(«bk.start - base»))
    local stop = try(client:@@cr_format_time(«bk.stop - base»))
    return string.format("#%d %s %s %s-%s %s", bk.id, bk.resource, date, start, stop, bk.who)
  end
  return nil
end

local client = cronicle.connect()
local out = {}
for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for w in line:gmatch("%S+") do f[#f + 1] = w end
  if #f > 0 then
    local ok, r = pcall(request, client, f)
    if not ok then
      local reason = type(r) == "string" and REASONS[kind(r) or ""]
      if not reason then error(r, 0) end
      r = reason
    end
    if r then out[#out + 1] = r .. "\n" end
  end
end
io.write(table.concat(out))

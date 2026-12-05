local ledger = require("ledger")

local RETAINED = "equity:retained"

local function money(v, scale)
  if scale == 0 then return string.format("%d", v) end
  local unit = 1
  for _ = 1, scale do unit = unit * 10 end
  local a = math.abs(v)
  return string.format("%s%d.%0" .. scale .. "d", v < 0 and "-" or "", a // unit, a % unit)
end

local function last_day(period)
  local y, m = period // 100, period % 100
  if m == 2 then
    return (y % 4 == 0 and (y % 100 ~= 0 or y % 400 == 0)) and 29 or 28
  end
  return (m == 4 or m == 6 or m == 9 or m == 11) and 30 or 31
end

-- Library failures are raised as their message and caught once per period.
local function check(v, err)
  if v == nil then error(err, 0) end
  return v
end

local client = ledger.connect()
local kinds, currency = {}, {}
local code, scale

-- Whether the account's lines go into the closing entry.
local function counts(account)
  if not kinds[account] then kinds[account] = check(client:@@lg_account_type(«account»)) end
  if kinds[account] ~= "income" and kinds[account] ~= "expense" then return false end
  if not currency[account] then currency[account] = check(client:@@lg_account_currency(«account»)) end
  return currency[account] == code
end

-- The nonzero sums by account, as a list sorted by name.
local function sums(period)
  local net, after = {}, 0
  while true do
    local page = check(client:@@lg_entries_dated(«period * 100 + 1, period * 100 + 31, after, 100»))
    for _, seq in ipairs(page) do
      for _, l in ipairs(check(client:@@lg_entry_lines(«seq»))) do
        if counts(l[1]) then net[l[1]] = (net[l[1]] or 0) + l[2] end
      end
    end
    if #page < 100 then break end
    after = page[#page]
  end
  local list = {}
  for account, v in pairs(net) do
    if v ~= 0 then list[#list + 1] = { account, v } end
  end
  table.sort(list, function(x, y) return x[1] < y[1] end)
  return list
end

local function post(period, key)
  local net = sums(period)
  if #net == 0 then return "no entry" end
  local total = 0
  for _, l in ipairs(net) do total = total + l[2] end
  local draft = check(client:@@lg_new_draft(«"closing"»))
  local ok, res = pcall(function()
    for _, l in ipairs(net) do check(client:@@lg_draft_add(«draft, l[1], -l[2]»)) end
    if total ~= 0 then check(client:@@lg_draft_add(«draft, RETAINED, total»)) end
    return check(client:@@lg_post(«draft, key, period * 100 + last_day(period)»))
  end)
  if not ok then
    check(client:@@lg_draft_discard(«draft»))
    error(res, 0)
  end
  return string.format("entry %d profit %s %s", res, money(-total, scale), code)
end

local function close(period)
  if check(client:@@lg_period_closed(«period»)) then return "already closed" end
  local key = "close:" .. period
  local msg
  local seq, err = client:@@lg_entry_by_key(«key»)
  if seq then
    msg = "entry " .. seq .. " exists"
  elseif err:find("^not_found:") then
    msg = post(period, key)
  else
    error(err, 0)
  end
  check(client:@@lg_close_period(«period»))
  return msg
end

local function kind_of(err)
  local kind = type(err) == "string" and err:match("^([a-z_]+):")
  if not kind then error(err, 0) end
  return kind
end

local err
code, err = client:@@lg_account_currency(«RETAINED»)
if code then scale, err = client:@@lg_currency_scale(«code») end
if not scale then
  io.write(RETAINED .. ": " .. kind_of(err) .. "\n")
  return
end
local out = {}
for text in io.read("a"):gmatch("%S+") do
  local ok, msg = pcall(close, math.tointeger(tonumber(text)))
  if not ok then msg = kind_of(msg) end
  out[#out + 1] = text .. ": " .. msg .. "\n"
end
io.write(table.concat(out))

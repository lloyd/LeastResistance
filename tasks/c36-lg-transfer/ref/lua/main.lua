local ledger = require("ledger")

-- Minor units, or nil if the amount has more decimals than the scale.
local function parse_amount(text, scale)
  local whole, frac = text:match("^(%d+)%.?(%d*)$")
  if #frac > scale then return nil end
  local v = math.tointeger(tonumber(whole))
  for i = 1, scale do
    v = v * 10 + (i <= #frac and math.tointeger(tonumber(frac:sub(i, i))) or 0)
  end
  return v
end

local function money(v, scale)
  if scale == 0 then return string.format("%d", v) end
  local unit = 1
  for _ = 1, scale do unit = unit * 10 end
  local a = math.abs(v)
  return string.format("%s%d.%0" .. scale .. "d", v < 0 and "-" or "", a // unit, a % unit)
end

local client = ledger.connect()
local currency, scales, trading = {}, {}, {}

-- Library failures are raised as their message and caught once per transfer.
local function check(v, err)
  if v == nil then error(err, 0) end
  return v
end

local function code_of(account)
  if not currency[account] then currency[account] = check(client:@@lg_account_currency(«account»)) end
  local code = currency[account]
  if not scales[code] then scales[code] = check(client:@@lg_currency_scale(«code»)) end
  return code
end

local function trading_account(code)
  local name = "fx_" .. code:lower()
  if not trading[name] then
    if not check(client:@@lg_account_exists(«name»)) then check(client:@@lg_open_account(«name, "equity", code»)) end
    trading[name] = true
  end
  return name
end

local function transfer(key, day, src, dst, text)
  local seq, err = client:@@lg_entry_by_key(«key»)
  if seq then return "exists " .. seq, "skipped" end
  if not err:find("^not_found:") then error(err, 0) end
  local a, b = code_of(src), code_of(dst)
  local amount = parse_amount(text, scales[a])
  if not amount or amount == 0 then return "bad amount", "failed" end
  local got = amount
  if a ~= b then
    got = check(client:@@lg_convert(«a, b, amount»))
    if got == 0 then return "too small", "failed" end
  end
  local lines = { { src, -amount }, { dst, got } }
  if a ~= b then
    table.insert(lines, 2, { trading_account(a), amount })
    table.insert(lines, 3, { trading_account(b), -got })
  end
  local draft = check(client:@@lg_new_draft(«"transfer"»))
  local ok, res = pcall(function()
    for _, l in ipairs(lines) do check(client:@@lg_draft_add(«draft, l[1], l[2]»)) end
    return check(client:@@lg_post(«draft, key, math.tointeger(tonumber((day:gsub("-", ""))))»))
  end)
  if not ok then
    check(client:@@lg_draft_discard(«draft»))
    error(res, 0)
  end
  return string.format("posted %d %s %s -> %s %s", res, money(amount, scales[a]), a, money(got, scales[b]), b), "posted"
end

local out = {}
local counts = { posted = 0, failed = 0, skipped = 0 }
for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for w in line:gmatch("%S+") do f[#f + 1] = w end
  if #f == 5 then
    local ok, msg, what = pcall(transfer, table.unpack(f))
    if not ok then
      local kind = type(msg) == "string" and msg:match("^([a-z_]+):")
      if not kind then error(msg, 0) end
      msg, what = kind, "failed"
    end
    out[#out + 1] = f[1] .. ": " .. msg .. "\n"
    counts[what] = counts[what] + 1
  end
end
out[#out + 1] = string.format("posted %d failed %d skipped %d\n", counts.posted, counts.failed, counts.skipped)
io.write(table.concat(out))

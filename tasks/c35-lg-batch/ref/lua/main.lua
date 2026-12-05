local ledger = require("ledger")

-- Minor units, or nil if the amount has more decimals than the scale.
local function parse_amount(text, scale)
  local neg, whole, frac = text:match("^(%-?)(%d+)%.?(%d*)$")
  if #frac > scale then return nil end
  local v = math.tointeger(tonumber(whole))
  for i = 1, scale do
    v = v * 10 + (i <= #frac and math.tointeger(tonumber(frac:sub(i, i))) or 0)
  end
  if neg == "-" then return -v end
  return v
end

local function kind(err) return err:match("^([a-z_]+):") end

local blocks = {}
for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for w in line:gmatch("%S+") do f[#f + 1] = w end
  if f[1] == "txn" then
    blocks[#blocks + 1] = { key = f[2], day = f[3], memo = f[4], lines = {} }
  elseif f[1] and f[1] ~= "end" then
    local lines = blocks[#blocks].lines
    lines[#lines + 1] = { f[1], f[2] }
  end
end

local client = ledger.connect()
local currency, scales, out = {}, {}, {}
local counts = { posted = 0, failed = 0, skipped = 0 }
local function report(key, text, what)
  out[#out + 1] = key .. ": " .. text .. "\n"
  counts[what] = counts[what] + 1
end

-- Each step returns nil and the failure to print, or true.
local function lookup(lines)
  local amounts = {}
  for i, l in ipairs(lines) do
    local account, text = l[1], l[2]
    if not currency[account] then
      local code, err = client:@@lg_account_currency(«account»)
      if not code then return nil, kind(err) end
      currency[account] = code
    end
    local code = currency[account]
    if not scales[code] then
      local scale, err = client:@@lg_currency_scale(«code»)
      if not scale then return nil, kind(err) end
      scales[code] = scale
    end
    amounts[i] = parse_amount(text, scales[code])
    if not amounts[i] then return nil, "bad amount" end
  end
  return amounts
end

local function build(draft, b, amounts)
  for i, l in ipairs(b.lines) do
    local ok, err = client:@@lg_draft_add(«draft, l[1], amounts[i]»)
    if not ok then return nil, kind(err) end
  end
  local date = math.tointeger(tonumber((b.day:gsub("-", ""))))
  local seq, err = client:@@lg_post(«draft, b.key, date»)
  if not seq then return nil, kind(err) end
  return seq
end

for _, b in ipairs(blocks) do
  local seq, err = client:@@lg_entry_by_key(«b.key»)
  if seq then
    report(b.key, "exists " .. seq, "skipped")
  elseif kind(err) ~= "not_found" then
    report(b.key, kind(err), "failed")
  else
    local amounts, failure = lookup(b.lines)
    if not amounts then
      report(b.key, failure, "failed")
    else
      local draft, derr = client:@@lg_new_draft(«b.memo»)
      if not draft then
        report(b.key, kind(derr), "failed")
      else
        local posted, perr = build(draft, b, amounts)
        if posted then
          report(b.key, "posted " .. posted, "posted")
        else
          assert(client:@@lg_draft_discard(«draft»))
          report(b.key, perr, "failed")
        end
      end
    end
  end
end
out[#out + 1] = string.format("posted %d failed %d skipped %d\n", counts.posted, counts.failed, counts.skipped)
io.write(table.concat(out))

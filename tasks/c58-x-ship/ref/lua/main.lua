local ledger = require("ledger")
local parcelpost = require("parcelpost")

local TRIES = 3
local POSTAGE = "postage"

local function kind(err)
  local k = type(err) == "string" and err:match("^([%w_]+):")
  if not k then error(err, 0) end
  return k
end

local post, books = parcelpost.connect(), ledger.connect()
local account, date
local shipped, cost = 0, 0

-- Buys a label for the parcel: its id, or nil and the failure that ends trying.
local function buy(parcel, carrier, service)
  local quote, err = post:@@pp_get_quote(«parcel, carrier, service»)
  if not quote then return nil, err end
  local failed = 0
  while true do
    local label, e = post:@@pp_buy_label(«quote»)
    if label then return label end
    local k = kind(e)
    if k == "retryable" then
      failed = failed + 1
      if failed == TRIES then return nil, e end
    elseif k == "expired" then
      quote, err = post:@@pp_get_quote(«parcel, carrier, service»)
      if not quote then return nil, err end
    else
      return nil, e
    end
  end
end

-- The entry's sequence number; false if no post committed; or nil and the
-- failure that is not retryable.
local function charge(draft, key)
  for _ = 1, TRIES do
    local seq, err = books:@@lg_post(«draft, key, date»)
    if seq then return seq end
    if kind(err) ~= "retryable" then return nil, err end
  end
  -- A retryable failure may hide a commit, and only the key can tell.
  local seq, err = books:@@lg_entry_by_key(«key»)
  if seq then return seq end
  if kind(err) ~= "not_found" then error(err, 0) end
  return false
end

local function void(label)
  while true do
    local refund, err = post:@@pp_void_label(«label»)
    if refund then return refund end
    if kind(err) ~= "retryable" then error(err, 0) end
  end
end

local function order(oid, src, dst, dims, carrier, service)
  local key = "ship:" .. oid
  local seq, err = books:@@lg_entry_by_key(«key»)
  if seq then return "booked " .. seq end
  if kind(err) ~= "not_found" then return kind(err) end
  local weight, length, width, height = dims[1], dims[2], dims[3], dims[4]
  local parcel
  parcel, err = post:@@pp_create_parcel(«account, weight, length, width, height»)
  if not parcel then return kind(err) end
  local ok, label
  ok, err = post:@@pp_set_route(«parcel, src, dst»)
  if ok then label, err = buy(parcel, carrier, service) end
  if not label then
    assert(post:@@pp_cancel_parcel(«parcel»))
    return kind(err)
  end
  local price = assert(post:@@pp_label_price(«label»))
  local draft = assert(books:@@lg_new_draft(«"ship"»))
  ok, err = books:@@lg_draft_add(«draft, "shipping:" .. carrier, price»)
  if ok then ok, err = books:@@lg_draft_add(«draft, POSTAGE, -price») end
  if ok then seq, err = charge(draft, key) end
  if not ok or not seq then
    assert(books:@@lg_draft_discard(«draft»))
    void(label)
    assert(post:@@pp_cancel_parcel(«parcel»))
    return "voided " .. (err and kind(err) or "retryable")
  end
  shipped, cost = shipped + 1, cost + price
  return string.format("shipped %s %s %d as %d", parcel, label, price, seq)
end

local lines = {}
for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for x in line:gmatch("%S+") do f[#f + 1] = x end
  if #f > 0 then lines[#lines + 1] = f end
end
account = lines[1][2]
date = math.tointeger(tonumber(lines[2][2]))
local out = {}
for i = 3, #lines do
  local f = lines[i]
  local dims = {}
  for k = 5, 8 do dims[#dims + 1] = math.tointeger(tonumber(f[k])) end
  out[#out + 1] = f[2] .. ": " .. order(f[2], f[3], f[4], dims, f[9], f[10])
end
local balance, err = post:@@pp_balance(«account»)
out[#out + 1] = string.format("shipped %d cost %d balance %s", shipped, cost, balance or kind(err))
io.write(table.concat(out, "\n"), "\n")

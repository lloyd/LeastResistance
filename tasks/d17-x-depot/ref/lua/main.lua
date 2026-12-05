local gridline = require("gridline")
local ledger = require("ledger")
local parcelpost = require("parcelpost")
local quant = require("quant")

local TRIES = 3

local function kind(err)
  local k = type(err) == "string" and err:match("^([%w_]+):")
  if not k then error(err, 0) end
  return k
end

local grid, units, post, books = gridline.connect(), quant.connect(), parcelpost.connect(), ledger.connect()
local cfg, orders = {}, {}
for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for x in line:gmatch("%S+") do f[#f + 1] = x end
  if f[1] == "order" then
    orders[#orders + 1] = { table.unpack(f, 2) }
  elseif #f > 0 then
    cfg[f[1]] = { table.unpack(f, 2) }
  end
end
local account, dock, map, value = cfg.account[1], cfg.dock[1], cfg.map[1], cfg.value[1]
local date = math.tointeger(tonumber(cfg.date[1]))
local bins, items = {}, {}
local shipped, cost_sum, postage = 0, 0, 0

-- Reads the map once: the bins of every SKU, in row-major order, leaving out
-- locked cells. Returns nil and the error when a read fails.
local function setup()
  local area, err = grid:@@gl_extent(«map»)
  if not area then return nil, err end
  local skus, stock, locks
  skus, err = grid:@@gl_read_rect(«map, "sku", area»)
  if skus then stock, err = grid:@@gl_read_rect(«map, "stock", area») end
  if stock then locks, err = grid:@@gl_locks(«map») end
  if not locks then return nil, err end
  for y = 0, area.h - 1 do
    for x = 0, area.w - 1 do
      local i = y * area.w + x + 1
      local locked = false
      for _, l in ipairs(locks) do
        local r = l[2]
        if r.x <= x and x < r.x + r.w and r.y <= y and y < r.y + r.h then locked = true end
      end
      if skus[i] ~= 0 and not locked then
        bins[skus[i]] = bins[skus[i]] or {}
        local list = bins[skus[i]]
        list[#list + 1] = { x = x, y = y, stock = stock[i] }
      end
    end
  end
  return true
end

-- The SKU's unit mass and unit cost, loaded once per run, or the kind of the
-- failure.
local function item(sku)
  if items[sku] == nil then
    local mass, err = units:@@qu_load(«"mass_" .. sku»)
    local cost
    if mass then cost, err = units:@@qu_load(«"cost_" .. sku») end
    items[sku] = cost and { mass, cost } or kind(err)
  end
  return items[sku]
end

-- Shifts a bin's stock, trying again while busy, up to tries attempts (nil
-- for no limit). Returns true, or nil and the error.
local function shift(bin, delta, tries)
  local n = 0
  while true do
    local ok, err = grid:@@gl_shift(«map, "stock", gridline.rect(bin.x, bin.y, 1, 1), delta»)
    if ok then
      bin.stock = bin.stock + delta
      return true
    end
    n = n + 1
    if kind(err) ~= "busy" or n == tries then return nil, err end
  end
end

local function put_back(taken)
  for _, t in ipairs(taken) do assert(shift(t.bin, t.n, nil)) end
end

-- Takes qty units from the SKU's bins: the bins and amounts taken, or nil
-- and what to print.
local function take(sku, qty)
  local plan, left = {}, qty
  for _, bin in ipairs(bins[sku] or {}) do
    if left == 0 then break end
    if bin.stock > 0 then
      local n = math.min(bin.stock, left)
      plan[#plan + 1] = { bin = bin, n = n }
      left = left - n
    end
  end
  if left > 0 then return nil, "short" end
  local taken = {}
  for _, t in ipairs(plan) do
    local ok, err = shift(t.bin, -t.n, TRIES)
    if not ok then
      put_back(taken)
      return nil, kind(err)
    end
    taken[#taken + 1] = t
  end
  return taken
end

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

local function void(label)
  while true do
    local refund, err = post:@@pp_void_label(«label»)
    if refund then return refund end
    if kind(err) ~= "retryable" then error(err, 0) end
  end
end

-- Withdraws the cost from the stock value: true, or nil and the error.
local function withdraw(amount)
  local q = { amount = amount, unit = "ct" }
  for n = 1, TRIES do
    local left, err = units:@@qu_withdraw(«value, q»)
    if left then return true end
    if kind(err) ~= "busy" or n == TRIES then return nil, err end
  end
end

local function refund(amount)
  local q = { amount = amount, unit = "ct" }
  while true do
    local held, err = units:@@qu_deposit(«value, q»)
    if held then return held end
    if kind(err) ~= "busy" then error(err, 0) end
  end
end

-- The entry's sequence number, or nil and the kind of the failure.
local function book(key, carrier, cost, price)
  local draft = assert(books:@@lg_new_draft(«"ord"»))
  local lines = { { "cogs", cost }, { "inventory", -cost }, { "shipping:" .. carrier, price }, { "postage", -price } }
  local ok, err = true, nil
  for _, l in ipairs(lines) do
    local acct, amount = l[1], l[2]
    ok, err = books:@@lg_draft_add(«draft, acct, amount»)
    if not ok then break end
  end
  local why = "retryable"
  if ok then
    for _ = 1, TRIES do
      local seq
      seq, err = books:@@lg_post(«draft, key, date»)
      if seq then return seq end
      if kind(err) ~= "retryable" then break end
    end
    if kind(err) == "retryable" then
      -- A retryable failure may hide a commit, and only the key can tell.
      local seq, e = books:@@lg_entry_by_key(«key»)
      if seq then return seq end
      if kind(e) ~= "not_found" then error(e, 0) end
    else
      why = kind(err)
    end
  else
    why = kind(err)
  end
  assert(books:@@lg_draft_discard(«draft»))
  return nil, why
end

local function order(oid, sku, qty, dst, length, width, height, carrier, service)
  local key = "ord:" .. oid
  local seq, err = books:@@lg_entry_by_key(«key»)
  if seq then return "booked " .. seq end
  if kind(err) ~= "not_found" then return kind(err) end
  local it = item(sku)
  if type(it) == "string" then return it end
  local total_mass, weight, total_cost, cost
  total_mass, err = units:@@qu_scale(«it[1], qty, 1, "exact"»)
  if total_mass then weight, err = units:@@qu_convert(«total_mass, "g", "ceil"») end
  if weight then total_cost, err = units:@@qu_scale(«it[2], qty, 1, "exact"») end
  if total_cost then cost, err = units:@@qu_convert(«total_cost, "ct", "exact"») end
  if not cost then return kind(err) end
  weight, cost = weight.amount, cost.amount
  local taken, why = take(sku, qty)
  if not taken then return why end
  local parcel
  parcel, err = post:@@pp_create_parcel(«account, weight, length, width, height»)
  if not parcel then
    put_back(taken)
    return kind(err)
  end
  local ok, label
  ok, err = post:@@pp_set_route(«parcel, dock, dst»)
  if ok then label, err = buy(parcel, carrier, service) end
  if not label then
    assert(post:@@pp_cancel_parcel(«parcel»))
    put_back(taken)
    return kind(err)
  end
  local price = assert(post:@@pp_label_price(«label»))
  ok, err = withdraw(cost)
  if not ok then
    why = "unvalued " .. kind(err)
  else
    seq, why = book(key, carrier, cost, price)
    if seq then
      shipped, cost_sum, postage = shipped + 1, cost_sum + cost, postage + price
      return string.format("shipped %s %s weight %d cost %d price %d as %d", parcel, label, weight, cost, price, seq)
    end
    refund(cost)
    why = "voided " .. why
  end
  void(label)
  assert(post:@@pp_cancel_parcel(«parcel»))
  put_back(taken)
  return why
end

local ok, err = setup()
if not ok then
  io.write("map: ", kind(err), "\n")
  return
end
local out = {}
for _, o in ipairs(orders) do
  local n = {}
  for i, k in ipairs({ 2, 3, 5, 6, 7 }) do n[i] = math.tointeger(tonumber(o[k])) end
  out[#out + 1] = o[1] .. ": " .. order(o[1], n[1], n[2], o[4], n[3], n[4], n[5], o[8], o[9])
end
local held, text
held, err = units:@@qu_load(«value»)
if held then text, err = units:@@qu_format(«held») end
out[#out + 1] = string.format("shipped %d cost %d postage %d value %s", shipped, cost_sum, postage, text or kind(err))
io.write(table.concat(out, "\n"), "\n")

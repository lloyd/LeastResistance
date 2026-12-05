local parcelpost = require("parcelpost")

local client = parcelpost.connect()

local function kind(err) return err:match("^([a-z_]+):") end

local function num(s) return math.tointeger(tonumber(s)) end

-- Calls fn() again after up to two retryable failures; returns what the last call returned.
local function retry(fn)
  local v, err
  for _ = 1, 3 do
    v, err = fn()
    if v ~= nil or kind(err) ~= "retryable" then break end
  end
  return v, err
end

local function buy(p, carrier, service)
  local q, err = client:@@pp_get_quote(«p, carrier, service»)
  if not q then return nil, err end
  local failures = 0
  while true do
    local label
    label, err = client:@@pp_buy_label(«q»)
    if label then return label end
    if kind(err) == "retryable" then
      failures = failures + 1
      if failures == 3 then return nil, err end
    elseif kind(err) == "expired" then
      q, err = client:@@pp_get_quote(«p, carrier, service»)
      if not q then return nil, err end
    else
      return nil, err
    end
  end
end

-- Labels every item; on the first failure returns the item's number and the error.
local function label_all(account, origin, items, parcels, labels)
  for k, it in ipairs(items) do
    local p, err = client:@@pp_create_parcel(«account, num(it[2]), num(it[3]), num(it[4]), num(it[5])»)
    if not p then return k, err end
    parcels[#parcels + 1] = p
    local ok
    ok, err = client:@@pp_set_route(«p, origin, it[1]»)
    if not ok then return k, err end
    local label
    label, err = buy(p, it[6], it[7])
    if not label then return k, err end
    labels[#labels + 1] = label
  end
end

local function shipment(out, n, account, origin, day, items)
  local parcels, labels = {}, {}
  local k, err = label_all(account, origin, items, parcels, labels)
  if k then
    out[#out + 1] = "shipment " .. n .. " failed at parcel " .. k .. ": " .. kind(err)
    local stuck = {}
    for i, label in ipairs(labels) do
      local ok, e = retry(function() return client:@@pp_void_label(«label») end)
      if not ok then
        if kind(e) ~= "retryable" then error(e) end
        out[#out + 1] = "  stuck " .. label
        stuck[parcels[i]] = true
      end
    end
    for _, p in ipairs(parcels) do
      if not stuck[p] then assert(client:@@pp_cancel_parcel(«p»)) end
    end
    return
  end
  local pickup
  pickup, err = client:@@pp_create_pickup(«account, origin, num(day)»)
  if not pickup then
    out[#out + 1] = "shipment " .. n .. " not picked up: " .. kind(err)
  else
    for _, p in ipairs(parcels) do assert(client:@@pp_pickup_add(«pickup, p»)) end
    local accepted, e = retry(function() return client:@@pp_complete_pickup(«pickup») end)
    if accepted then
      out[#out + 1] = "shipment " .. n .. " picked up " .. pickup .. " " .. accepted
    else
      if kind(e) ~= "retryable" then error(e) end
      assert(client:@@pp_cancel_pickup(«pickup»))
      out[#out + 1] = "shipment " .. n .. " not picked up: retryable"
    end
  end
  for i, p in ipairs(parcels) do
    out[#out + 1] = "  " .. p .. " " .. assert(client:@@pp_label_tracking(«labels[i]»)) .. " "
      .. assert(client:@@pp_label_price(«labels[i]»))
  end
end

local lines = {}
for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for w in line:gmatch("%S+") do f[#f + 1] = w end
  if #f > 0 then lines[#lines + 1] = f end
end
local out = {}
local i, n = 1, 0
while i <= #lines do
  local head, items = lines[i], {}
  i = i + 1
  while lines[i][1] ~= "end" do
    items[#items + 1] = lines[i]
    i = i + 1
  end
  i = i + 1
  n = n + 1
  shipment(out, n, head[2], head[3], head[4], items)
end
io.write(table.concat(out, "\n"), #out > 0 and "\n" or "")

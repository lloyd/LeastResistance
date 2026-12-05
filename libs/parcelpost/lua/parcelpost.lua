-- parcelpost: a shipping service with a tracking state machine. See parcelpost.md.
local M = {}

local FIXTURE = "parcelpost_fixture.txt"
local STATE = "parcelpost_state.txt"
local MAX_AMOUNT = 1000000000
local STATUSES = { "created", "labeled", "in_transit", "out_for_delivery", "delivered", "held", "lost", "cancelled" }
local SCANS = {
  ["accept labeled"] = "in_transit",
  ["arrive in_transit"] = "in_transit",
  ["depart in_transit"] = "in_transit",
  ["out in_transit"] = "out_for_delivery",
  ["miss out_for_delivery"] = "in_transit",
  ["deliver out_for_delivery"] = "delivered",
  ["lose in_transit"] = "lost",
}
local CODES = { accept = true, arrive = true, depart = true, out = true, miss = true, deliver = true, lose = true }

local function fail(kind, msg) error({ kind, msg }, 0) end

local function matches(s, pattern, lo, hi)
  return type(s) == "string" and #s >= lo and #s <= hi and s:find(pattern) ~= nil
end

local function check_name(s)
  if not matches(s, "^[a-z0-9_]+$", 1, 16) then fail("invalid", "bad name " .. tostring(s)) end
  return s
end

local function check_carrier(s)
  if not matches(s, "^[a-z]+$", 1, 16) then fail("invalid", "bad name " .. tostring(s)) end
  return s
end

local function check_id(s, letter)
  if type(s) ~= "string" or #s < 2 or #s > 10 or s:sub(1, 1) ~= letter or not s:find("^[1-9][0-9]*$", 2) then
    fail("invalid", "bad identifier " .. tostring(s))
  end
  return math.tointeger(tonumber(s:sub(2)))
end

local function check_int(v, lo, hi)
  if math.type(v) ~= "integer" or v < lo or (hi and v > hi) then fail("invalid", "bad number " .. tostring(v)) end
  return v
end

local function check_status(s)
  if type(s) ~= "string" then fail("invalid", "bad status") end
  if s == "" then return s end
  for _, x in ipairs(STATUSES) do
    if x == s then return s end
  end
  fail("invalid", "bad status " .. s)
end

local function num(s)
  if s == "-" or s == "" then return 0 end
  return math.tointeger(tonumber(s:sub(2)))
end

local function ref(letter, n)
  if n == 0 then return "-" end
  return letter .. n
end

local function int(s) return math.tointeger(tonumber(s)) end

local function sorted_keys(t, less)
  local keys = {}
  for k in pairs(t) do keys[#keys + 1] = k end
  table.sort(keys, less)
  return keys
end

local function page(list, offset, limit, f)
  local out = {}
  for i = offset + 1, math.min(#list, offset + limit) do out[#out + 1] = f(list[i]) end
  return out
end

local function parse(c, text)
  local acct, parcel, pickup
  for line in text:gmatch("[^\n]+") do
    local f = {}
    for w in line:gmatch("%S+") do f[#f + 1] = w end
    local op = f[1]
    if op == "ttl" then
      c.ttl = int(f[2])
    elseif op == "seq" then
      c.seq = int(f[2])
    elseif op == "country" then
      c.countries[f[2]] = { int(f[3]), int(f[4]) }
    elseif op == "carrier" then
      c.carriers[f[2]] = f[3] == "up"
    elseif op == "rate" then
      c.rates[f[2] .. " " .. f[3] .. " " .. int(f[4])] = { f[2], f[3], int(f[4]), int(f[5]), int(f[6]) }
    elseif op == "fail" then
      c.fails[f[2] .. " " .. f[3] .. " " .. int(f[4])] = { f[2], f[3], int(f[4]) }
    elseif op == "tries" then
      c.tries[f[2] .. " " .. f[3]] = { f[2], f[3], int(f[4]) }
    elseif op == "account" then
      acct = { balance = int(f[3]), status = f[4], ledger = {} }
      c.accounts[f[2]] = acct
    elseif op == "ledger" then
      acct.ledger[#acct.ledger + 1] = { int(f[2]), f[3] }
    elseif op == "address" then
      c.addresses[num(f[2])] = { account = f[3], country = f[4], postal = f[5], city = f[6] }
    elseif op == "parcel" then
      parcel = {
        account = f[3], status = f[4], weight = int(f[5]), size = { int(f[6]), int(f[7]), int(f[8]) },
        from = num(f[9]), to = num(f[10]), origin = num(f[11]), prev = f[12], reason = f[13], events = {},
      }
      c.parcels[num(f[2])] = parcel
    elseif op == "event" then
      parcel.events[#parcel.events + 1] = { f[2], f[3] }
    elseif op == "label" then
      c.labels[num(f[2])] = { parcel = num(f[3]), carrier = f[4], service = f[5], price = int(f[6]), status = f[7] }
    elseif op == "pickup" then
      pickup = { account = f[3], address = num(f[4]), day = int(f[5]), status = f[6], members = {} }
      c.pickups[num(f[2])] = pickup
    elseif op == "member" then
      pickup.members[#pickup.members + 1] = num(f[2])
    end
  end
end

local function by_fields(a, b)
  for i = 1, #a do
    if a[i] ~= b[i] then return a[i] < b[i] end
  end
  return false
end

local Client = {}
Client.__index = Client

function Client:_dump()
  local out = { "ttl " .. self.ttl, "seq " .. self.seq }
  local function add(s) out[#out + 1] = s end
  for _, cc in ipairs(sorted_keys(self.countries)) do
    add(string.format("country %s %d %d", cc, self.countries[cc][1], self.countries[cc][2]))
  end
  for _, name in ipairs(sorted_keys(self.carriers)) do
    add("carrier " .. name .. (self.carriers[name] and " up" or " down"))
  end
  local rows = {}
  for _, r in pairs(self.rates) do rows[#rows + 1] = r end
  table.sort(rows, by_fields)
  for _, r in ipairs(rows) do add(string.format("rate %s %s %d %d %d", r[1], r[2], r[3], r[4], r[5])) end
  rows = {}
  for _, r in pairs(self.fails) do rows[#rows + 1] = r end
  table.sort(rows, by_fields)
  for _, r in ipairs(rows) do add(string.format("fail %s %s %d", r[1], r[2], r[3])) end
  rows = {}
  for _, r in pairs(self.tries) do rows[#rows + 1] = r end
  table.sort(rows, function(a, b) return by_fields({ a[1], a[2] }, { b[1], b[2] }) end)
  for _, r in ipairs(rows) do add(string.format("tries %s %s %d", r[1], r[2], r[3])) end
  for _, name in ipairs(sorted_keys(self.accounts)) do
    local a = self.accounts[name]
    add(string.format("account %s %d %s", name, a.balance, a.status))
    for _, e in ipairs(a.ledger) do add(string.format("ledger %d %s", e[1], e[2])) end
  end
  for _, n in ipairs(sorted_keys(self.addresses)) do
    local a = self.addresses[n]
    add(string.format("address A%d %s %s %s %s", n, a.account, a.country, a.postal, a.city))
  end
  for _, n in ipairs(sorted_keys(self.parcels)) do
    local p = self.parcels[n]
    add(string.format("parcel P%d %s %s %d %d %d %d %s %s %s %s %s", n, p.account, p.status, p.weight,
      p.size[1], p.size[2], p.size[3], ref("A", p.from), ref("A", p.to), ref("P", p.origin), p.prev, p.reason))
    for _, e in ipairs(p.events) do add("event " .. e[1] .. " " .. e[2]) end
  end
  for _, n in ipairs(sorted_keys(self.labels)) do
    local l = self.labels[n]
    add(string.format("label L%d P%d %s %s %d %s", n, l.parcel, l.carrier, l.service, l.price, l.status))
  end
  for _, n in ipairs(sorted_keys(self.pickups)) do
    local k = self.pickups[n]
    add(string.format("pickup K%d %s A%d %d %s", n, k.account, k.address, k.day, k.status))
    for _, m in ipairs(k.members) do add("member P" .. m) end
  end
  return table.concat(out, "\n") .. "\n"
end

-- Counts the call, runs it, saves the store, and turns a raised
-- {kind, message} into the nil, "kind: message" convention.
function Client:_run(fn)
  self.calls = self.calls + 1
  local ok, a, b = pcall(fn)
  if self.save then
    local f = assert(io.open(self.save, "w"))
    f:write(self:_dump(), "calls ", self.calls, "\n")
    f:close()
  end
  if ok then return a, b end
  if type(a) == "table" then return nil, a[1] .. ": " .. a[2] end
  error(a, 0)
end

local function get(t, n, what)
  local v = t[n]
  if v == nil then fail("not_found", "no " .. what .. " " .. tostring(n)) end
  return v
end

function Client:_account(name)
  return get(self.accounts, name, "account")
end

function Client:_open_account(name)
  local a = self:_account(name)
  if a.status == "closed" then fail("denied", "account " .. name .. " is closed") end
  return a
end

function Client:_carrier(name)
  return get(self.carriers, name, "carrier")
end

local function billable(p)
  return math.max(p.weight, (p.size[1] * p.size[2] * p.size[3] + 4) // 5)
end

function Client:_expired(q)
  return self.calls - q.made > self.ttl or billable(self.parcels[q.parcel]) ~= q.weight
end

function Client:_quote(n)
  local q = get(self.quotes, n, "quote")
  if self:_expired(q) then fail("expired", "quote Q" .. n .. " expired") end
  return q
end

function Client:_zone(n)
  return self.countries[self.addresses[n].country][2]
end

function Client:_validate(country, postal, city)
  local entry = type(country) == "string" and self.countries[country] or nil
  if not entry then fail("bad_address", "unknown country " .. tostring(country)) end
  if type(postal) ~= "string" or #postal ~= entry[1] or not postal:find("^[0-9]*$") then
    fail("bad_address", "bad postal code " .. tostring(postal))
  end
  if not matches(city, "^[a-z]+$", 1, 20) then fail("bad_address", "bad city " .. tostring(city)) end
  return entry[2]
end

function Client:_attempt(op, account)
  local key = op .. " " .. account
  local t = self.tries[key] or { op, account, 0 }
  t[3] = t[3] + 1
  self.tries[key] = t
  if self.fails[key .. " " .. t[3]] then fail("retryable", op .. " attempt " .. t[3] .. " for " .. account .. " failed") end
end

local function contains(list, v)
  for i, x in ipairs(list) do
    if x == v then return i end
  end
  return nil
end

function Client:_open_pickup_of(parcel)
  for _, n in ipairs(sorted_keys(self.pickups)) do
    local k = self.pickups[n]
    if k.status == "open" and contains(k.members, parcel) then return n end
  end
  return 0
end

function Client:_new_id()
  self.seq = self.seq + 1
  return self.seq
end

function Client:_live_label_of(parcel)
  for _, n in ipairs(sorted_keys(self.labels)) do
    local l = self.labels[n]
    if l.parcel == parcel and l.status == "active" then return n end
  end
  return 0
end

function Client:_parcel(parcel)
  return get(self.parcels, check_id(parcel, "P"), "parcel")
end

function Client:_label(label)
  return get(self.labels, check_id(label, "L"), "label")
end

function Client:_pickup(pickup)
  return get(self.pickups, check_id(pickup, "K"), "pickup")
end

local function check_size(weight, length, width, height)
  check_int(weight, 1, 70000)
  check_int(length, 1, 200)
  check_int(width, 1, 200)
  check_int(height, 1, 200)
end

local function ids(t, letter, keep)
  local out = {}
  for _, n in ipairs(sorted_keys(t)) do
    if keep(t[n]) then out[#out + 1] = letter .. n end
  end
  return out
end

-- Accounts

function Client:@@pp_open_account(«account»)
  return self:_run(function()
    check_name(account)
    if self.accounts[account] then fail("conflict", "account " .. account .. " exists") end
    self.accounts[account] = { balance = 0, status = "open", ledger = {} }
    return true
  end)
end

function Client:@@pp_close_account(«account»)
  return self:_run(function()
    local a = self:_account(check_name(account))
    if a.status == "closed" then fail("conflict", "account " .. account .. " is closed") end
    if a.balance ~= 0 then fail("conflict", "account " .. account .. " has funds") end
    a.status = "closed"
    return true
  end)
end

function Client:@@pp_balance(«account»)
  return self:_run(function() return self:_account(check_name(account)).balance end)
end

function Client:@@pp_account_status(«account»)
  return self:_run(function() return self:_account(check_name(account)).status end)
end

function Client:@@pp_deposit(«account, amount»)
  return self:_run(function()
    check_name(account)
    check_int(amount, 1, MAX_AMOUNT)
    local a = self:_open_account(account)
    a.balance = a.balance + amount
    a.ledger[#a.ledger + 1] = { amount, "deposit" }
    return a.balance
  end)
end

function Client:@@pp_withdraw(«account, amount»)
  return self:_run(function()
    check_name(account)
    check_int(amount, 1, MAX_AMOUNT)
    local a = self:_open_account(account)
    if a.balance < amount then fail("insufficient", "account " .. account .. " has " .. a.balance) end
    a.balance = a.balance - amount
    a.ledger[#a.ledger + 1] = { -amount, "withdraw" }
    return a.balance
  end)
end

function Client:@@pp_list_accounts(«after, limit»)
  return self:_run(function()
    if type(after) ~= "string" then fail("invalid", "bad after") end
    check_int(limit, 1, 50)
    local out = {}
    for _, name in ipairs(sorted_keys(self.accounts)) do
      if name > after and #out < limit then out[#out + 1] = name end
    end
    return out
  end)
end

function Client:@@pp_ledger(«account, offset, limit»)
  return self:_run(function()
    check_name(account)
    check_int(offset, 0)
    check_int(limit, 1, 50)
    return page(self:_account(account).ledger, offset, limit, function(e) return { e[1], e[2] } end)
  end)
end

function Client:@@pp_ledger_size(«account»)
  return self:_run(function() return #self:_account(check_name(account)).ledger end)
end

-- Addresses

function Client:@@pp_add_address(«account, country, postal, city»)
  return self:_run(function()
    self:_open_account(check_name(account))
    self:_validate(country, postal, city)
    local n = self:_new_id()
    self.addresses[n] = { account = account, country = country, postal = postal, city = city }
    return "A" .. n
  end)
end

function Client:@@pp_check_address(«country, postal, city»)
  return self:_run(function() return self:_validate(country, postal, city) end)
end

function Client:@@pp_address_zone(«address»)
  return self:_run(function()
    local n = check_id(address, "A")
    get(self.addresses, n, "address")
    return self:_zone(n)
  end)
end

function Client:@@pp_address_owner(«address»)
  return self:_run(function() return get(self.addresses, check_id(address, "A"), "address").account end)
end

function Client:@@pp_list_addresses(«account, offset, limit»)
  return self:_run(function()
    check_name(account)
    check_int(offset, 0)
    check_int(limit, 1, 50)
    self:_account(account)
    local all = ids(self.addresses, "A", function(a) return a.account == account end)
    return page(all, offset, limit, function(x) return x end)
  end)
end

function Client:@@pp_remove_address(«address»)
  return self:_run(function()
    local n = check_id(address, "A")
    get(self.addresses, n, "address")
    for _, p in pairs(self.parcels) do
      if p.status ~= "cancelled" and (p.from == n or p.to == n) then fail("conflict", "address " .. address .. " is in use") end
    end
    for _, k in pairs(self.pickups) do
      if k.status == "open" and k.address == n then fail("conflict", "address " .. address .. " has a pickup") end
    end
    self.addresses[n] = nil
    return true
  end)
end

-- Parcels

function Client:@@pp_create_parcel(«account, weight, length, width, height»)
  return self:_run(function()
    check_name(account)
    check_size(weight, length, width, height)
    self:_open_account(account)
    local n = self:_new_id()
    self.parcels[n] = {
      account = account, status = "created", weight = weight, size = { length, width, height },
      from = 0, to = 0, origin = 0, prev = "-", reason = "-", events = { { "create", "-" } },
    }
    return "P" .. n
  end)
end

function Client:@@pp_set_route(«parcel, from, to»)
  return self:_run(function()
    local n, a, b = check_id(parcel, "P"), check_id(from, "A"), check_id(to, "A")
    local p = get(self.parcels, n, "parcel")
    local src = get(self.addresses, a, "address")
    local dst = get(self.addresses, b, "address")
    if p.status ~= "created" then fail("conflict", "parcel " .. parcel .. " is " .. p.status) end
    if src.account ~= p.account or dst.account ~= p.account then fail("denied", "address of another account") end
    if a == b then fail("bad_address", "route starts where it ends") end
    p.from, p.to = a, b
    return true
  end)
end

function Client:@@pp_parcel_status(«parcel»)
  return self:_run(function() return self:_parcel(parcel).status end)
end

function Client:@@pp_parcel_owner(«parcel»)
  return self:_run(function() return self:_parcel(parcel).account end)
end

function Client:@@pp_parcel_route(«parcel»)
  return self:_run(function()
    local p = self:_parcel(parcel)
    if p.from == 0 then fail("conflict", "parcel " .. parcel .. " has no route") end
    return { "A" .. p.from, "A" .. p.to }
  end)
end

function Client:@@pp_parcel_weight(«parcel»)
  return self:_run(function() return self:_parcel(parcel).weight end)
end

function Client:@@pp_billable_weight(«parcel»)
  return self:_run(function() return billable(self:_parcel(parcel)) end)
end

function Client:@@pp_resize_parcel(«parcel, weight, length, width, height»)
  return self:_run(function()
    local n = check_id(parcel, "P")
    check_size(weight, length, width, height)
    local p = get(self.parcels, n, "parcel")
    if p.status ~= "created" then fail("conflict", "parcel " .. parcel .. " is " .. p.status) end
    p.weight, p.size = weight, { length, width, height }
    return true
  end)
end

function Client:@@pp_cancel_parcel(«parcel»)
  return self:_run(function()
    local p = self:_parcel(parcel)
    if p.status ~= "created" then fail("conflict", "parcel " .. parcel .. " is " .. p.status) end
    p.status = "cancelled"
    p.events[#p.events + 1] = { "cancel", "-" }
    return true
  end)
end

function Client:_account_parcels(account, status)
  return ids(self.parcels, "P", function(p) return p.account == account and (status == "" or p.status == status) end)
end

function Client:@@pp_list_parcels(«account, status, offset, limit»)
  return self:_run(function()
    check_name(account)
    check_status(status)
    check_int(offset, 0)
    check_int(limit, 1, 50)
    self:_account(account)
    return page(self:_account_parcels(account, status), offset, limit, function(x) return x end)
  end)
end

function Client:@@pp_count_parcels(«account, status»)
  return self:_run(function()
    check_name(account)
    check_status(status)
    self:_account(account)
    return #self:_account_parcels(account, status)
  end)
end

function Client:@@pp_parcel_label(«parcel»)
  return self:_run(function()
    local n = check_id(parcel, "P")
    get(self.parcels, n, "parcel")
    local label = self:_live_label_of(n)
    if label == 0 then fail("not_found", "parcel " .. parcel .. " has no label") end
    return "L" .. label
  end)
end

function Client:@@pp_parcel_pickup(«parcel»)
  return self:_run(function()
    local n = check_id(parcel, "P")
    get(self.parcels, n, "parcel")
    local k = self:_open_pickup_of(n)
    if k == 0 then fail("not_found", "parcel " .. parcel .. " is on no pickup") end
    return "K" .. k
  end)
end

-- Carriers and quotes

function Client:@@pp_list_carriers()
  return self:_run(function() return sorted_keys(self.carriers) end)
end

function Client:@@pp_carrier_up(«carrier»)
  return self:_run(function() return self:_carrier(check_carrier(carrier)) end)
end

function Client:@@pp_list_services(«carrier»)
  return self:_run(function()
    self:_carrier(check_carrier(carrier))
    local seen = {}
    for _, r in pairs(self.rates) do
      if r[1] == carrier then seen[r[2]] = true end
    end
    return sorted_keys(seen)
  end)
end

function Client:@@pp_get_quote(«parcel, carrier, service»)
  return self:_run(function()
    local n = check_id(parcel, "P")
    check_carrier(carrier)
    check_carrier(service)
    local p = get(self.parcels, n, "parcel")
    local up = self:_carrier(carrier)
    if p.status ~= "created" then fail("conflict", "parcel " .. parcel .. " is " .. p.status) end
    if p.from == 0 then fail("conflict", "parcel " .. parcel .. " has no route") end
    if not up then fail("unavailable", "carrier " .. carrier .. " is down") end
    local zone = 1 + math.abs(self:_zone(p.from) - self:_zone(p.to))
    local rate = self.rates[carrier .. " " .. service .. " " .. zone]
    if not rate then fail("not_found", "no " .. carrier .. " " .. service .. " rate for zone " .. zone) end
    local weight = billable(p)
    self.qseq = self.qseq + 1
    self.quotes[self.qseq] = {
      parcel = n, carrier = carrier, service = service, price = rate[4] + rate[5] * ((weight + 999) // 1000),
      made = self.calls, weight = weight,
    }
    return "Q" .. self.qseq
  end)
end

function Client:@@pp_quote_price(«quote»)
  return self:_run(function() return self:_quote(check_id(quote, "Q")).price end)
end

function Client:@@pp_quote_left(«quote»)
  return self:_run(function()
    local q = self:_quote(check_id(quote, "Q"))
    return self.ttl - (self.calls - q.made)
  end)
end

function Client:@@pp_quote_parcel(«quote»)
  return self:_run(function() return "P" .. self:_quote(check_id(quote, "Q")).parcel end)
end

function Client:@@pp_quote_service(«quote»)
  return self:_run(function()
    local q = self:_quote(check_id(quote, "Q"))
    return { q.carrier, q.service }
  end)
end

function Client:@@pp_list_quotes(«parcel»)
  return self:_run(function()
    local n = check_id(parcel, "P")
    get(self.parcels, n, "parcel")
    return ids(self.quotes, "Q", function(q) return q.parcel == n and not self:_expired(q) end)
  end)
end

-- Labels

function Client:@@pp_buy_label(«quote»)
  return self:_run(function()
    local q = self:_quote(check_id(quote, "Q"))
    local p = self.parcels[q.parcel]
    if p.status ~= "created" then fail("conflict", "parcel P" .. q.parcel .. " is " .. p.status) end
    if not self.carriers[q.carrier] then fail("unavailable", "carrier " .. q.carrier .. " is down") end
    local a = self.accounts[p.account]
    if a.balance < q.price then fail("insufficient", "account " .. p.account .. " has " .. a.balance) end
    self:_attempt("label", p.account)
    local n = self:_new_id()
    self.labels[n] = { parcel = q.parcel, carrier = q.carrier, service = q.service, price = q.price, status = "active" }
    a.balance = a.balance - q.price
    a.ledger[#a.ledger + 1] = { -q.price, "L" .. n }
    p.status = "labeled"
    p.events[#p.events + 1] = { "label", "-" }
    return "L" .. n
  end)
end

function Client:@@pp_label_price(«label»)
  return self:_run(function() return self:_label(label).price end)
end

function Client:@@pp_label_tracking(«label»)
  return self:_run(function()
    local l = self:_label(label)
    return string.format("%s%06d", l.carrier:upper(), check_id(label, "L"))
  end)
end

function Client:@@pp_label_parcel(«label»)
  return self:_run(function() return "P" .. self:_label(label).parcel end)
end

function Client:@@pp_label_status(«label»)
  return self:_run(function() return self:_label(label).status end)
end

function Client:@@pp_label_carrier(«label»)
  return self:_run(function()
    local l = self:_label(label)
    return { l.carrier, l.service }
  end)
end

function Client:@@pp_void_label(«label»)
  return self:_run(function()
    local l = self:_label(label)
    local p = self.parcels[l.parcel]
    if l.status == "void" then fail("conflict", "label " .. label .. " is void") end
    if p.status ~= "labeled" then fail("conflict", "parcel P" .. l.parcel .. " is " .. p.status) end
    if self:_open_pickup_of(l.parcel) ~= 0 then fail("conflict", "parcel P" .. l.parcel .. " is on a pickup") end
    self:_attempt("void", p.account)
    local a = self.accounts[p.account]
    a.balance = a.balance + l.price
    a.ledger[#a.ledger + 1] = { l.price, label }
    l.status = "void"
    p.status = "created"
    p.events[#p.events + 1] = { "void", "-" }
    return l.price
  end)
end

function Client:@@pp_find_tracking(«tracking»)
  return self:_run(function()
    local letters, digits
    if type(tracking) == "string" then letters, digits = tracking:match("^(%u+)(%d+)$") end
    if not letters or #letters > 16 or #digits < 6 or #digits > 9 then
      fail("invalid", "bad tracking number " .. tostring(tracking))
    end
    local n = math.tointeger(tonumber(digits))
    local l = self.labels[n]
    if not l or l.status ~= "active" or l.carrier ~= letters:lower() or string.format("%06d", n) ~= digits then
      fail("not_found", "no label with tracking number " .. tracking)
    end
    return "P" .. l.parcel
  end)
end

function Client:@@pp_list_labels(«parcel»)
  return self:_run(function()
    local n = check_id(parcel, "P")
    get(self.parcels, n, "parcel")
    return ids(self.labels, "L", function(l) return l.parcel == n end)
  end)
end

-- Pickups

function Client:@@pp_create_pickup(«account, address, day»)
  return self:_run(function()
    check_name(account)
    local n = check_id(address, "A")
    check_int(day, 1, 366)
    local a = self:_account(account)
    local addr = get(self.addresses, n, "address")
    if a.status == "closed" then fail("denied", "account " .. account .. " is closed") end
    if addr.account ~= account then fail("denied", "address " .. address .. " belongs to another account") end
    for _, k in pairs(self.pickups) do
      if k.status == "open" and k.address == n and k.day == day then
        fail("conflict", "a pickup at " .. address .. " on day " .. day .. " exists")
      end
    end
    local k = self:_new_id()
    self.pickups[k] = { account = account, address = n, day = day, status = "open", members = {} }
    return "K" .. k
  end)
end

function Client:@@pp_pickup_add(«pickup, parcel»)
  return self:_run(function()
    local k, n = check_id(pickup, "K"), check_id(parcel, "P")
    local pk = get(self.pickups, k, "pickup")
    local p = get(self.parcels, n, "parcel")
    if pk.status ~= "open" then fail("conflict", "pickup " .. pickup .. " is " .. pk.status) end
    if p.account ~= pk.account then fail("denied", "parcel " .. parcel .. " belongs to another account") end
    if p.status ~= "labeled" then fail("conflict", "parcel " .. parcel .. " is " .. p.status) end
    if self:_open_pickup_of(n) ~= 0 then fail("conflict", "parcel " .. parcel .. " is on a pickup") end
    if p.from ~= pk.address then fail("conflict", "parcel " .. parcel .. " does not start at the pickup") end
    pk.members[#pk.members + 1] = n
    return true
  end)
end

function Client:@@pp_pickup_remove(«pickup, parcel»)
  return self:_run(function()
    local k, n = check_id(pickup, "K"), check_id(parcel, "P")
    local pk = get(self.pickups, k, "pickup")
    get(self.parcels, n, "parcel")
    if pk.status ~= "open" then fail("conflict", "pickup " .. pickup .. " is " .. pk.status) end
    local i = contains(pk.members, n)
    if not i then fail("conflict", "parcel " .. parcel .. " is not on pickup " .. pickup) end
    table.remove(pk.members, i)
    return true
  end)
end

function Client:@@pp_pickup_parcels(«pickup»)
  return self:_run(function()
    return page(self:_pickup(pickup).members, 0, math.maxinteger, function(n) return "P" .. n end)
  end)
end

function Client:@@pp_pickup_status(«pickup»)
  return self:_run(function() return self:_pickup(pickup).status end)
end

function Client:@@pp_cancel_pickup(«pickup»)
  return self:_run(function()
    local pk = self:_pickup(pickup)
    if pk.status ~= "open" then fail("conflict", "pickup " .. pickup .. " is " .. pk.status) end
    pk.status = "cancelled"
    pk.members = {}
    return true
  end)
end

function Client:@@pp_complete_pickup(«pickup»)
  return self:_run(function()
    local pk = self:_pickup(pickup)
    if pk.status ~= "open" then fail("conflict", "pickup " .. pickup .. " is " .. pk.status) end
    if #pk.members == 0 then fail("conflict", "pickup " .. pickup .. " is empty") end
    self:_attempt("pickup", pk.account)
    local accepted = 0
    for _, n in ipairs(pk.members) do
      local p = self.parcels[n]
      if p.status == "labeled" then
        p.status = "in_transit"
        p.events[#p.events + 1] = { "accept", "pickup" }
        accepted = accepted + 1
      end
    end
    pk.status = "done"
    return accepted
  end)
end

function Client:@@pp_list_pickups(«account, offset, limit»)
  return self:_run(function()
    check_name(account)
    check_int(offset, 0)
    check_int(limit, 1, 50)
    self:_account(account)
    local all = ids(self.pickups, "K", function(k) return k.account == account end)
    return page(all, offset, limit, function(x) return x end)
  end)
end

-- Tracking

function Client:@@pp_scan(«parcel, event, place»)
  return self:_run(function()
    local n = check_id(parcel, "P")
    if type(event) ~= "string" or not CODES[event] then fail("invalid", "bad event code " .. tostring(event)) end
    check_name(place)
    local p = get(self.parcels, n, "parcel")
    local to = SCANS[event .. " " .. p.status]
    if not to then fail("illegal", "cannot " .. event .. " a parcel that is " .. p.status) end
    p.status = to
    p.events[#p.events + 1] = { event, place }
    return to
  end)
end

function Client:@@pp_history(«parcel, after, limit»)
  return self:_run(function()
    local n = check_id(parcel, "P")
    check_int(after, 0)
    check_int(limit, 1, 20)
    local events = get(self.parcels, n, "parcel").events
    return page(events, after, limit, function(e) return { e[1], e[2] } end)
  end)
end

function Client:@@pp_event_count(«parcel»)
  return self:_run(function() return #self:_parcel(parcel).events end)
end

function Client:@@pp_hold(«parcel, reason»)
  return self:_run(function()
    local n = check_id(parcel, "P")
    check_name(reason)
    local p = get(self.parcels, n, "parcel")
    if p.status ~= "in_transit" and p.status ~= "out_for_delivery" then
      fail("illegal", "cannot hold a parcel that is " .. p.status)
    end
    p.prev, p.reason, p.status = p.status, reason, "held"
    p.events[#p.events + 1] = { "hold", reason }
    return true
  end)
end

function Client:@@pp_release(«parcel»)
  return self:_run(function()
    local p = self:_parcel(parcel)
    if p.status ~= "held" then fail("illegal", "cannot release a parcel that is " .. p.status) end
    p.status, p.prev, p.reason = p.prev, "-", "-"
    p.events[#p.events + 1] = { "release", "-" }
    return p.status
  end)
end

function Client:@@pp_hold_reason(«parcel»)
  return self:_run(function()
    local p = self:_parcel(parcel)
    if p.status ~= "held" then fail("conflict", "parcel " .. parcel .. " is not held") end
    return p.reason
  end)
end

function Client:@@pp_create_return(«parcel»)
  return self:_run(function()
    local n = check_id(parcel, "P")
    local p = get(self.parcels, n, "parcel")
    if p.status ~= "delivered" then fail("conflict", "parcel " .. parcel .. " is " .. p.status) end
    for _, r in pairs(self.parcels) do
      if r.origin == n and r.status ~= "cancelled" then fail("conflict", "parcel " .. parcel .. " has a return") end
    end
    local r = self:_new_id()
    self.parcels[r] = {
      account = p.account, status = "created", weight = p.weight, size = { p.size[1], p.size[2], p.size[3] },
      from = p.to, to = p.from, origin = n, prev = "-", reason = "-", events = { { "create", "-" } },
    }
    p.events[#p.events + 1] = { "return", "P" .. r }
    return "P" .. r
  end)
end

function Client:@@pp_return_of(«parcel»)
  return self:_run(function()
    local n = check_id(parcel, "P")
    get(self.parcels, n, "parcel")
    local found = ids(self.parcels, "P", function(r) return r.origin == n end)
    if #found == 0 then fail("not_found", "parcel " .. parcel .. " has no return") end
    return found[#found]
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
  local c = setmetatable({
    save = STATE, calls = 0, ttl = 5, seq = 0, qseq = 0, countries = {}, carriers = {}, rates = {}, fails = {},
    tries = {}, accounts = {}, addresses = {}, parcels = {}, labels = {}, pickups = {}, quotes = {},
  }, Client)
  parse(c, text)
  return c
end

return M

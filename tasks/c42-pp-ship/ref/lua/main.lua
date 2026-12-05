local parcelpost = require("parcelpost")

local WHY = { bad_address = "bad route", unavailable = "carrier down", insufficient = "insufficient funds" }

local lines = {}
for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for w in line:gmatch("%S+") do f[#f + 1] = w end
  if #f > 0 then lines[#lines + 1] = f end
end
local account = lines[1][2]
local client = parcelpost.connect()
local out = {}

local function emit(s) out[#out + 1] = s .. "\n" end

local function kind(err) return err:match("^([a-z_]+):") end

local function order(keys, f)
  if not keys[f[1]] or not keys[f[2]] then return "unknown address" end
  local weight, length, width, height = math.tointeger(tonumber(f[3])), math.tointeger(tonumber(f[4])),
    math.tointeger(tonumber(f[5])), math.tointeger(tonumber(f[6]))
  local carrier, service = f[7], f[8]
  local p, err = client:@@pp_create_parcel(«account, weight, length, width, height»)
  if not p then
    if kind(err) == "invalid" then return "invalid parcel" end
    error(err)
  end
  local label
  local ok
  ok, err = client:@@pp_set_route(«p, keys[f[1]], keys[f[2]]»)
  if ok then
    local q
    q, err = client:@@pp_get_quote(«p, carrier, service»)
    if q then label, err = client:@@pp_buy_label(«q») end
  end
  if not label then
    assert(client:@@pp_cancel_parcel(«p»))
    return WHY[kind(err)] or "no service"
  end
  return p .. " " .. assert(client:@@pp_label_tracking(«label»)) .. " " .. assert(client:@@pp_label_price(«label»))
end

local function run()
  local status, err = client:@@pp_account_status(«account»)
  if status == "closed" then
    emit(account .. " closed")
    return
  elseif not status then
    if kind(err) ~= "not_found" then error(err) end
    assert(client:@@pp_open_account(«account»))
    emit("opened " .. account)
  end
  local keys, orders = {}, 0
  for i = 2, #lines do
    local f = lines[i]
    if f[1] == "deposit" then
      local balance, e = client:@@pp_deposit(«account, math.tointeger(tonumber(f[2]))»)
      if balance then
        emit("balance " .. balance)
      elseif kind(e) == "invalid" then
        emit("invalid amount")
      else
        error(e)
      end
    elseif f[1] == "address" then
      local a, e = client:@@pp_add_address(«account, f[3], f[4], f[5]»)
      keys[f[2]] = a
      if a then
        emit(f[2] .. " " .. a)
      elseif kind(e) == "bad_address" then
        emit(f[2] .. " bad address")
      else
        error(e)
      end
    elseif f[1] == "order" then
      orders = orders + 1
      emit("order " .. orders .. ": " .. order(keys, { table.unpack(f, 2) }))
    end
  end
  emit("balance " .. assert(client:@@pp_balance(«account»)))
end

run()
io.write(table.concat(out))

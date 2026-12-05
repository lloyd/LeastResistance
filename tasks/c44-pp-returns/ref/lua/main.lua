local parcelpost = require("parcelpost")

local WHY = { unavailable = "carrier down", not_found = "no service", insufficient = "insufficient funds" }

local client = parcelpost.connect()
local out = {}

local function emit(s) out[#out + 1] = s .. "\n" end

local function kind(err) return err:match("^([a-z_]+):") end

local function refund(p)
  local amount, err = client:@@pp_void_label(«assert(client:@@pp_parcel_label(«p»))»)
  if amount then return tostring(amount) end
  if kind(err) == "conflict" then return "in use" end
  error(err)
end

local function ship_return(p)
  local r, err = client:@@pp_create_return(«p»)
  if not r then
    if kind(err) == "conflict" then return "not returnable" end
    error(err)
  end
  local offer = assert(client:@@pp_label_carrier(«assert(client:@@pp_parcel_label(«p»))»))
  local label
  local q
  q, err = client:@@pp_get_quote(«r, offer[1], offer[2]»)
  if q then label, err = client:@@pp_buy_label(«q») end
  if not label then
    if not WHY[kind(err)] then error(err) end
    assert(client:@@pp_cancel_parcel(«r»))
    return "failed " .. WHY[kind(err)]
  end
  return r .. " " .. assert(client:@@pp_label_tracking(«label»)) .. " " .. assert(client:@@pp_label_price(«label»))
end

local function statement(account)
  local head = "statement " .. account
  local n, err = client:@@pp_ledger_size(«account»)
  if not n then
    if kind(err) == "invalid" then return emit(head .. " invalid") end
    if kind(err) == "not_found" then return emit(head .. " unknown") end
    error(err)
  end
  local entries = {}
  if n > 0 then entries = assert(client:@@pp_ledger(«account, math.max(0, n - 5), 5»)) end
  emit(head .. " " .. assert(client:@@pp_balance(«account»)))
  for _, e in ipairs(entries) do emit("  " .. e[1] .. " " .. e[2]) end
end

for line in io.read("a"):gmatch("[^\n]+") do
  local cmd, arg = line:match("^%s*(%S+)%s+(%S+)")
  if cmd == "statement" then
    statement(arg)
  elseif cmd then
    local head = cmd .. " " .. arg
    local p, err = client:@@pp_find_tracking(«arg»)
    if p then
      emit(head .. " " .. (cmd == "refund" and refund(p) or ship_return(p)))
    elseif kind(err) == "invalid" then
      emit(head .. " invalid")
    elseif kind(err) == "not_found" then
      emit(head .. " unknown")
    else
      error(err)
    end
  end
end
io.write(table.concat(out))

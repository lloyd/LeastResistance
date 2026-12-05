local parcelpost = require("parcelpost")

local client = parcelpost.connect()
local out = {}

local function emit(s) out[#out + 1] = s .. "\n" end

local offers = {}
for _, carrier in ipairs(assert(client:@@pp_list_carriers())) do
  local up, err = client:@@pp_carrier_up(«carrier»)
  if up == nil then error(err) end
  if up then
    for _, service in ipairs(assert(client:@@pp_list_services(«carrier»))) do
      offers[#offers + 1] = { carrier, service }
    end
  end
end

-- Quotes the parcel with every offer; nil when it has no route.
local function quote_all(p)
  local quotes = {}
  for _, offer in ipairs(offers) do
    local q, err = client:@@pp_get_quote(«p, offer[1], offer[2]»)
    if q then
      quotes[#quotes + 1] = { assert(client:@@pp_quote_price(«q»)), offer[1], offer[2] }
    elseif err:find("^conflict:") then
      return nil
    elseif not err:find("^not_found:") then
      error(err)
    end
  end
  return quotes
end

for line in io.read("a"):gmatch("[^\n]+") do
  local p = line:match("^%s*(%S+)")
  if p then
    local status, err = client:@@pp_parcel_status(«p»)
    if not status then
      if err:find("^invalid:") then
        emit(p .. " invalid")
      elseif err:find("^not_found:") then
        emit(p .. " unknown")
      else
        error(err)
      end
    elseif status ~= "created" then
      emit(p .. " " .. status)
    else
      local quotes = quote_all(p)
      if not quotes then
        emit(p .. " no route")
      else
        table.sort(quotes, function(a, b)
          if a[1] ~= b[1] then return a[1] < b[1] end
          if a[2] ~= b[2] then return a[2] < b[2] end
          return a[3] < b[3]
        end)
        emit(p .. " " .. #quotes .. " quotes")
        for _, q in ipairs(quotes) do emit("  " .. q[2] .. " " .. q[3] .. " " .. q[1]) end
      end
    end
  end
end
io.write(table.concat(out))

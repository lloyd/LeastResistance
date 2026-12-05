local parcelpost = require("parcelpost")

local client = parcelpost.connect()
local out = {}

local function kind(err) return err:match("^([a-z_]+):") end

local SKIP = { unavailable = true, not_found = true, invalid = true }

local function buy(p, service, carriers)
  for _, carrier in ipairs(carriers) do
    local q, err = client:@@pp_get_quote(«p, carrier, service»)
    if not q then
      if kind(err) == "conflict" then return "not ready" end
      if not SKIP[kind(err)] then error(err) end
    else
      local failures = 0
      while failures < 3 do
        local label
        label, err = client:@@pp_buy_label(«q»)
        if label then
          return assert(client:@@pp_label_tracking(«label»)) .. " " .. assert(client:@@pp_label_price(«label»))
        elseif kind(err) == "retryable" then
          failures = failures + 1
        elseif kind(err) == "expired" then
          q = assert(client:@@pp_get_quote(«p, carrier, service»))
        elseif kind(err) == "insufficient" then
          return "insufficient funds"
        else
          error(err)
        end
      end
    end
  end
  return "failed"
end

for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for w in line:gmatch("%S+") do f[#f + 1] = w end
  if #f > 0 then out[#out + 1] = f[1] .. " " .. buy(f[1], f[2], { table.unpack(f, 3) }) .. "\n" end
end
io.write(table.concat(out))

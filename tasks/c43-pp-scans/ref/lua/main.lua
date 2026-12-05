local parcelpost = require("parcelpost")

local ORDER = { "created", "labeled", "in_transit", "out_for_delivery", "delivered", "held", "lost", "cancelled" }

local client = parcelpost.connect()
local out = {}
local found, status, touched, seen = {}, {}, {}, {}

local function emit(s) out[#out + 1] = s .. "\n" end

local function kind(err) return err:match("^([a-z_]+):") end

for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for w in line:gmatch("%S+") do f[#f + 1] = w end
  if #f > 0 then
    local t = f[1]
    if not found[t] then
      local p, err = client:@@pp_find_tracking(«t»)
      if p then
        found[t] = p
      elseif kind(err) == "invalid" then
        found[t] = "invalid"
      elseif kind(err) == "not_found" then
        found[t] = "unknown"
      else
        error(err)
      end
    end
    local p = found[t]
    if p == "invalid" or p == "unknown" then
      emit(t .. " " .. p)
    else
      if not seen[p] then
        seen[p] = true
        touched[#touched + 1] = p
      end
      local now, err
      if f[2] == "scan" then
        now, err = client:@@pp_scan(«p, f[3], f[4]»)
      elseif f[2] == "hold" then
        now, err = client:@@pp_hold(«p, f[3]»)
        if now then now = "held" end
      else
        now, err = client:@@pp_release(«p»)
      end
      if now then
        status[p] = now
        emit(t .. " " .. now)
      elseif kind(err) == "illegal" then
        emit(t .. " rejected")
      elseif kind(err) == "invalid" then
        emit(t .. " invalid")
      else
        error(err)
      end
    end
  end
end
for _, p in ipairs(touched) do
  if not status[p] then status[p] = assert(client:@@pp_parcel_status(«p»)) end
end
emit("summary " .. #touched)
for _, s in ipairs(ORDER) do
  local n = 0
  for _, p in ipairs(touched) do
    if status[p] == s then n = n + 1 end
  end
  if n > 0 then emit("  " .. s .. " " .. n) end
end
io.write(table.concat(out))

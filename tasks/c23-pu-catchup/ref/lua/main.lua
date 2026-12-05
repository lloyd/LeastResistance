local pulse = require("pulse")

local lines = {}
for line in io.read("a"):gmatch("[^\n]+") do lines[#lines + 1] = line end
local client = pulse.connect()
local out = {}
local attached = {}

local function emit(s) out[#out + 1] = s .. "\n" end

for i = 1, #lines - 1 do
  local a, b = lines[i]:match("^%s*(%S+)%s+(%S+)")
  local sub, floor = math.tointeger(tonumber(a)), math.tointeger(tonumber(b))
  local tally = { sub = sub, handled = 0, rejected = 0, total = 0, top = nil }
  local function handler(ev)
    if ev.value < floor then
      tally.rejected = tally.rejected + 1
      return false
    end
    tally.handled = tally.handled + 1
    tally.total = tally.total + ev.value
    tally.top = ev.id
    return true
  end
  local n, err = client:@@pu_attach(«sub, handler»)
  if n then
    attached[#attached + 1] = tally
    emit(sub .. " attached " .. n)
  elseif err:find("^not_found:") then
    emit(sub .. " missing")
  elseif err:find("^conflict:") then
    emit(sub .. " busy")
  else
    error(err)
  end
end
local until_tick = math.tointeger(tonumber(lines[#lines]:match("until%s+(%S+)")))
local emitted, err = client:@@pu_advance_to(«until_tick»)
if emitted then
  emit("clock " .. until_tick .. " emitted " .. emitted)
elseif err:find("^invalid:") then
  emit("cannot advance to " .. until_tick)
else
  error(err)
end
for _, t in ipairs(attached) do
  local acked = 0
  if t.top then acked = assert(client:@@pu_ack(«t.sub, t.top»)) end
  emit(string.format("%d handled %d rejected %d sum %d acked %d", t.sub, t.handled, t.rejected, t.total, acked))
  assert(client:@@pu_detach(«t.sub»))
end
io.write(table.concat(out))

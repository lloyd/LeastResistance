local pulse = require("pulse")

local PAGE = 100
local stream, ticks, rounds
local flaky = {}
for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for w in line:gmatch("%S+") do f[#f + 1] = w end
  if f[1] == "watch" then
    stream = f[2]
  elseif f[1] == "flaky" then
    flaky[math.tointeger(tonumber(f[2]))] = math.tointeger(tonumber(f[3]))
  elseif f[1] == "run" then
    ticks = math.tointeger(tonumber(f[2]))
  elseif f[1] == "rounds" then
    rounds = math.tointeger(tonumber(f[2]))
  end
end

local client = pulse.connect()
local out = {}
local function emit(s) out[#out + 1] = s .. "\n" end

local tries = {}
local handled, failed, top = 0, 0, nil
local function handler(ev)
  tries[ev.id] = (tries[ev.id] or 0) + 1
  if tries[ev.id] <= (flaky[ev.value] or 0) then
    failed = failed + 1
    return false
  end
  handled = handled + 1
  if top == nil or ev.id > top then top = ev.id end
  return true
end

local sub, err = client:@@pu_subscribe(«stream, handler»)
if not sub then
  io.write("error " .. err:match("^([%w_]+):") .. "\n")
  return
end
emit("watching " .. stream .. " as " .. sub)
local emitted = assert(client:@@pu_advance(«ticks»))
emit(string.format("run emitted %d handled %d failed %d", emitted, handled, failed))
local left = failed
for k = 1, rounds do
  if left == 0 then break end
  local moved = assert(client:@@pu_redrive(«sub»))
  left = left - moved
  emit(string.format("round %d moved %d left %d", k, moved, left))
end
if left > 0 then
  local after = 0
  while true do
    local page = assert(client:@@pu_dead_letters(«sub, after, PAGE»))
    for _, e in ipairs(page) do emit(string.format("dead %d %d %d", e.id, e.tick, e.value)) end
    if #page < PAGE then break end
    after = page[#page].id
  end
  emit("purged " .. assert(client:@@pu_purge(«sub»)))
end
local acked = 0
if top then acked = assert(client:@@pu_ack(«sub, top»)) end
emit("acked " .. acked)
assert(client:@@pu_unsubscribe(«sub»))
emit("closed " .. sub)
io.write(table.concat(out))

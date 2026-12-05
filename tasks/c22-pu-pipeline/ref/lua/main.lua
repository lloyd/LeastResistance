local pulse = require("pulse")

local client = pulse.connect()
local out = {}
local last = {}
local mine = {}

local function emit(s) out[#out + 1] = s .. "\n" end

local function int(s) return math.tointeger(tonumber(s)) end

for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for w in line:gmatch("%S+") do f[#f + 1] = w end
  local op = f[1]
  local ok, err
  if op == "source" then
    ok, err = client:@@pu_open_source(«f[2]»)
  elseif op == "map" then
    ok, err = client:@@pu_map(«f[2], f[3], int(f[4]), int(f[5])»)
  elseif op == "filter" then
    ok, err = client:@@pu_filter(«f[2], f[3], int(f[4]), int(f[5])»)
  elseif op == "window" then
    ok, err = client:@@pu_window(«f[2], f[3], int(f[4])»)
  elseif op == "debounce" then
    ok, err = client:@@pu_debounce(«f[2], f[3], int(f[4])»)
  elseif op == "merge" then
    ok, err = client:@@pu_merge(«f[2], f[3], f[4]»)
  elseif op == "watch" then
    local id = 0
    local function watcher(ev)
      emit(string.format("got %d %d %d %d", id, ev.id, ev.tick, ev.value))
      last[id] = ev.id
      return true
    end
    id, err = client:@@pu_subscribe(«f[2], watcher»)
    if id then
      mine[#mine + 1] = id
      emit("watching " .. f[2] .. " as " .. id)
    end
  elseif op == "publish" then
    local v
    v, err = client:@@pu_publish(«f[2], int(f[3])»)
    if v then emit("published " .. v) end
  elseif op == "run" then
    local v
    v, err = client:@@pu_advance(«int(f[2])»)
    if v then emit("emitted " .. v) end
  end
  if ok then emit("ok") end
  if err then emit("error " .. err:match("^([%w_]+):")) end
end
for _, sub in ipairs(mine) do
  local acked = 0
  if last[sub] then acked = assert(client:@@pu_ack(«sub, last[sub]»)) end
  emit(sub .. " acked " .. acked)
  assert(client:@@pu_unsubscribe(«sub»))
  emit(sub .. " closed")
end
io.write(table.concat(out))

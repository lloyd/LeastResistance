local pulse = require("pulse")

local TRIES = 3
local client = pulse.connect()
local out = {}
local function emit(s) out[#out + 1] = s .. "\n" end
local function int(s) return math.tointeger(tonumber(s)) end

local function handler_for(id)
  return function(ev)
    local ok = ev.value >= 0
    emit(string.format("got %d %d %d %s", id(), ev.id, ev.value, ok and "ok" or "fail"))
    return ok
  end
end

-- Calls fn until it stops failing with retryable, at most TRIES times;
-- returns its result and the number of calls, or nil and the last error.
local function retried(fn)
  local err
  for k = 1, TRIES do
    local v
    v, err = fn()
    if v ~= nil then return v, k end
    if not err:find("^retryable:") then return nil, err end
  end
  return nil, err
end

for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for w in line:gmatch("%S+") do f[#f + 1] = w end
  local op = f[1]
  local text, err
  if op == "watch" then
    local sub = 0
    local v
    v, err = client:@@pu_subscribe(«f[2], handler_for(function() return sub end)»)
    if v then
      sub = v
      text = "watching " .. f[2] .. " as " .. sub
    end
  elseif op == "attach" then
    local sub = int(f[2])
    local n
    n, err = client:@@pu_attach(«sub, handler_for(function() return sub end)»)
    if n then text = "attached " .. sub .. " handled " .. n end
  elseif op == "detach" then
    local ok
    ok, err = client:@@pu_detach(«int(f[2])»)
    if ok then text = "detached " .. f[2] end
  elseif op == "status" then
    local sub = int(f[2])
    local target, attached
    target, err = client:@@pu_target(«sub»)
    if target then
      attached, err = client:@@pu_attached(«sub»)
      if attached ~= nil then text = sub .. " on " .. target .. (attached and " attached" or " detached") end
    end
  elseif op == "publish" then
    local id, k = retried(function() return client:@@pu_publish(«f[2], int(f[3])») end)
    if id then text = "published " .. id .. " tries " .. k else err = k end
  elseif op == "at" then
    local ok
    ok, err = client:@@pu_schedule(«f[2], int(f[3]), int(f[4])»)
    if ok then text = "scheduled" end
  elseif op == "cancel" then
    local n
    n, err = client:@@pu_cancel_scheduled(«f[2], int(f[3])»)
    if n then text = "cancelled " .. n end
  elseif op == "run" then
    local n
    n, err = client:@@pu_advance(«int(f[2])»)
    if n then text = "emitted " .. n end
  elseif op == "next" then
    local t
    t, err = client:@@pu_next_due()
    if t then
      text = "next " .. t
    elseif err:find("^not_found:") then
      text, err = "next none", nil
    end
  elseif op == "now" then
    local t
    t, err = client:@@pu_now()
    if t then text = "now " .. t end
  elseif op == "redrive" then
    local sub = int(f[2])
    local moved, k = retried(function() return client:@@pu_redrive(«sub») end)
    if moved then text = "redriven " .. sub .. " moved " .. moved .. " tries " .. k else err = k end
  elseif op == "nack" then
    local ok
    ok, err = client:@@pu_nack(«int(f[2]), int(f[3])»)
    if ok then text = "nacked" end
  elseif op == "ack" then
    local n
    n, err = client:@@pu_ack(«int(f[2]), math.maxinteger»)
    if n then text = "acked " .. n end
  end
  if text then
    emit(text)
  elseif err then
    local kind = err:match("^([%w_]+):")
    if kind == "retryable" then emit("gave up after " .. TRIES .. " tries") else emit("error " .. kind) end
  end
end
io.write(table.concat(out))

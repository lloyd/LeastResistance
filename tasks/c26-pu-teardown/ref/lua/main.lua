local pulse = require("pulse")

local TRIES = 3
local client = pulse.connect()
local out = {}
local function emit(s) out[#out + 1] = s .. "\n" end

local on = {}
for _, sub in ipairs(assert(client:@@pu_subscriptions())) do
  local target = assert(client:@@pu_target(«sub»))
  on[target] = on[target] or {}
  table.insert(on[target], sub)
end

local function visit(name, kids, seen, order)
  seen[name] = true
  for _, child in ipairs(kids) do
    if not seen[child] then visit(child, assert(client:@@pu_children(«child»)), seen, order) end
  end
  order[#order + 1] = name
end

local function clean(sub)
  local skipped = assert(client:@@pu_skip_backlog(«sub»))
  local failed = 0
  local function handler(ev)
    if ev.value >= 0 then return true end
    failed = failed + 1
    return false
  end
  assert(client:@@pu_attach(«sub, handler»))
  local moved
  for _ = 1, TRIES do
    local err
    moved, err = client:@@pu_redrive(«sub»)
    if moved then break end
    if not err:find("^retryable:") then error(err) end
  end
  local purged = 0
  if moved == nil or failed > 0 then purged = assert(client:@@pu_purge(«sub»)) end
  local acked = assert(client:@@pu_ack(«sub, math.maxinteger»))
  assert(client:@@pu_unsubscribe(«sub»))
  local how = moved and ("redriven " .. moved) or "stalled"
  return string.format("  sub %d skipped %d %s purged %d acked %d", sub, skipped, how, purged, acked)
end

for line in io.read("a"):gmatch("[^\n]+") do
  local name = line:match("^%s*(.-)%s*$")
  if name ~= "" then
    local kids, err = client:@@pu_children(«name»)
    if not kids then
      if err:find("^not_found:") then
        emit(name .. " missing")
      elseif err:find("^invalid:") then
        emit(name .. " invalid")
      else
        error(err)
      end
    else
      emit("teardown " .. name)
      local order = {}
      visit(name, kids, {}, order)
      for _, stream in ipairs(order) do
        for _, sub in ipairs(on[stream] or {}) do emit(clean(sub)) end
        assert(client:@@pu_drop_stream(«stream»))
        emit("  dropped " .. stream)
      end
    end
  end
end
io.write(table.concat(out))

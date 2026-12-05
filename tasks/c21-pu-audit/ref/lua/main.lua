local pulse = require("pulse")

local PAGE = 100
local client = pulse.connect()

-- Fails loudly on a kind the audit never expects.
local function must(v, err)
  if v == nil then error(err) end
  return v
end

local function count_events(read)
  local after, n = 0, 0
  while true do
    local page = must(read(after))
    n = n + #page
    if #page < PAGE then return n end
    after = page[#page].id
  end
end

local on = {}
for _, sub in ipairs(must(client:@@pu_subscriptions())) do
  local target = must(client:@@pu_target(«sub»))
  on[target] = on[target] or {}
  table.insert(on[target], sub)
end

local seen, names = {}, nil

local function report(name)
  if seen[name] then return seen[name] end
  local lines
  local kind, err = client:@@pu_kind(«name»)
  if kind == nil then
    if err:find("^not_found:") then
      lines = { name .. " missing" }
    elseif err:find("^invalid:") then
      lines = { name .. " invalid" }
    else
      error(err)
    end
  else
    local head = name .. " " .. kind
    if kind ~= "source" then head = head .. " from " .. table.concat(must(client:@@pu_parents(«name»)), " ") end
    lines = { head .. " emitted " .. must(client:@@pu_emitted(«name»)) }
    if kind == "source" then
      local start = 0
      while true do
        local page = must(client:@@pu_scheduled(«name, start, PAGE»))
        start = start + #page
        if #page < PAGE then break end
      end
      lines[#lines + 1] = "  scheduled " .. start
    end
    for _, sub in ipairs(on[name] or {}) do
      local p = count_events(function(after) return client:@@pu_pending(«sub, after, PAGE») end)
      local d = count_events(function(after) return client:@@pu_dead_letters(«sub, after, PAGE») end)
      local b = count_events(function(after) return client:@@pu_backlog(«sub, after, PAGE») end)
      lines[#lines + 1] = string.format("  sub %d pending %d dead %d backlog %d", sub, p, d, b)
    end
  end
  seen[name] = lines
  return lines
end

local out = {}
for line in io.read("a"):gmatch("[^\n]+") do
  local q = line:match("^%s*(.-)%s*$")
  local list = {}
  if q == "*" then
    names = names or must(client:@@pu_streams())
    list = names
  elseif q ~= "" then
    list = { q }
  end
  for _, name in ipairs(list) do
    for _, l in ipairs(report(name)) do out[#out + 1] = l .. "\n" end
  end
end
io.write(table.concat(out))

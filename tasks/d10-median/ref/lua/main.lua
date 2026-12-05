-- A sorted table would shift up to half a million entries on every add
-- (table.insert in the middle); two binary heaps make each command O(log n).
-- Lua has no heap, so these are min-heaps on plain arrays; low stores negated
-- values, so it acts as a max-heap holding the smaller ceil(m/2) values, its
-- top the median.
local function push(h, v)
  local i = h.n + 1
  h.n = i
  while i > 1 do
    local p = i // 2
    local pv = h[p]
    if pv <= v then break end
    h[i] = pv
    i = p
  end
  h[i] = v
end

local function pop(h)
  local top = h[1]
  local n = h.n - 1
  local v = h[n + 1]
  h.n = n
  local i = 1
  while true do
    local c = 2 * i
    if c > n then break end
    local cv = h[c]
    if c < n and h[c + 1] < cv then
      c = c + 1
      cv = h[c]
    end
    if cv >= v then break end
    h[i] = cv
    i = c
  end
  h[i] = v
  return top
end

local data = io.read("a")
local low, high = { n = 0 }, { n = 0 }
local out = {}
local first = true
for t in data:gmatch("%S+") do
  if first then
    first = false
  elseif t == "?" then
    out[#out + 1] = -low[1]
  else
    if t == "-" then
      pop(low)
    else
      local x = math.tointeger(tonumber(t))
      if low.n > 0 and x > -low[1] then
        push(high, x)
      else
        push(low, -x)
      end
    end
    if low.n > high.n + 1 then
      push(high, -pop(low))
    elseif low.n < high.n then
      push(low, -pop(high))
    end
  end
end
out[#out + 1] = ""
io.write(table.concat(out, "\n"))

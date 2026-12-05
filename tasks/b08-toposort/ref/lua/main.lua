local t = {}
for tok in io.read("a"):gmatch("%S+") do t[#t + 1] = math.tointeger(tonumber(tok)) end
local n, m = t[1], t[2]
local succ, pred, deg = {}, {}, {}
for v = 1, n do succ[v], pred[v], deg[v] = {}, {}, 0 end
for i = 1, m do
  local u, v = t[1 + 2 * i], t[2 + 2 * i]
  succ[u][#succ[u] + 1] = v
  pred[v][#pred[v] + 1] = u
  deg[v] = deg[v] + 1
end

local heap, hn = {}, 0
local function push(v)
  hn = hn + 1
  local i = hn
  while i > 1 and heap[i // 2] > v do
    heap[i] = heap[i // 2]
    i = i // 2
  end
  heap[i] = v
end
local function pop()
  local top, v = heap[1], heap[hn]
  heap[hn], hn = nil, hn - 1
  if hn > 0 then
    local i = 1
    while true do
      local c = 2 * i
      if c > hn then break end
      if c < hn and heap[c + 1] < heap[c] then c = c + 1 end
      if heap[c] >= v then break end
      heap[i], i = heap[c], c
    end
    heap[i] = v
  end
  return top
end

for v = 1, n do
  if deg[v] == 0 then push(v) end
end
local order = {}
while hn > 0 do
  local u = pop()
  order[#order + 1] = u
  for _, v in ipairs(succ[u]) do
    deg[v] = deg[v] - 1
    if deg[v] == 0 then push(v) end
  end
end
if #order == n then
  io.write("order ", table.concat(order, " "), "\n")
  return
end
-- A vertex was removed exactly when its in-degree reached zero.
local x = 1
while deg[x] == 0 do x = x + 1 end
local pos, walk = {}, {}
while not pos[x] do
  walk[#walk + 1] = x
  pos[x] = #walk
  local best
  for _, p in ipairs(pred[x]) do
    if deg[p] > 0 and (not best or p < best) then best = p end
  end
  x = best
end
local cyc, k = {}, 1
for i = #walk, pos[x], -1 do
  cyc[#cyc + 1] = walk[i]
  if walk[i] < cyc[k] then k = #cyc end
end
local out = {}
for i = 0, #cyc - 1 do out[#out + 1] = cyc[(k - 1 + i) % #cyc + 1] end
io.write("cycle ", table.concat(out, " "), "\n")

local t = {}
for tok in io.read("a"):gmatch("%S+") do t[#t + 1] = math.tointeger(tonumber(tok)) end
local n, m = t[1], t[2]
local adj = {}
for v = 1, n do adj[v] = {} end
for i = 3, 2 + 2 * m, 2 do
  local a = adj[t[i]]
  a[#a + 1] = t[i + 1]
end

-- Iterative Tarjan: a long path would overflow the call stack.
local idx, low, comp, it, onstk = {}, {}, {}, {}, {}
for v = 1, n do idx[v], it[v] = 0, 1 end
local stk, cs, counter, k = {}, {}, 0, 0
local function visit(v)
  counter = counter + 1
  idx[v], low[v] = counter, counter
  stk[#stk + 1] = v
  onstk[v] = true
  cs[#cs + 1] = v
end
for root = 1, n do
  if idx[root] == 0 then
    visit(root)
    while #cs > 0 do
      local v = cs[#cs]
      local a = adj[v]
      if it[v] <= #a then
        local w = a[it[v]]
        it[v] = it[v] + 1
        if idx[w] == 0 then
          visit(w)
        elseif onstk[w] and idx[w] < low[v] then
          low[v] = idx[w]
        end
      else
        cs[#cs] = nil
        local p = cs[#cs]
        if p and low[v] < low[p] then low[p] = low[v] end
        if low[v] == idx[v] then
          k = k + 1
          repeat
            local w = stk[#stk]
            stk[#stk] = nil
            onstk[w] = false
            comp[w] = k
          until w == v
        end
      end
    end
  end
end

local members, cadj, stamp, deg = {}, {}, {}, {}
for a = 1, k do members[a], cadj[a], stamp[a], deg[a] = {}, {}, 0, 0 end
for v = 1, n do
  local mem = members[comp[v]]
  mem[#mem + 1] = v
end
local e = 0
for a = 1, k do
  for _, u in ipairs(members[a]) do
    for _, v in ipairs(adj[u]) do
      local b = comp[v]
      if b ~= a and stamp[b] ~= a then
        stamp[b] = a
        cadj[a][#cadj[a] + 1] = b
        deg[b] = deg[b] + 1
        e = e + 1
      end
    end
  end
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

for a = 1, k do
  if deg[a] == 0 then push(members[a][1]) end
end
local out = { k .. " " .. e }
while hn > 0 do
  local a = comp[pop()]
  out[#out + 1] = table.concat(members[a], " ")
  for _, b in ipairs(cadj[a]) do
    deg[b] = deg[b] - 1
    if deg[b] == 0 then push(members[b][1]) end
  end
end
io.write(table.concat(out, "\n"), "\n")

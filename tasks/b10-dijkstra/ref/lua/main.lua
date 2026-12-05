local t = {}
for tok in io.read("a"):gmatch("%S+") do t[#t + 1] = math.tointeger(tonumber(tok)) end
local MOD = 1000000007
local n, m, s = t[1], t[2], t[3]
local adj, dist, ways = {}, {}, {}
for v = 1, n do adj[v], dist[v], ways[v] = {}, math.maxinteger, 0 end
for i = 4, 3 + 3 * m, 3 do
  local a = adj[t[i]]
  a[#a + 1] = t[i + 1]
  a[#a + 1] = t[i + 2]
end

local hd, hv, hn = {}, {}, 0
local function push(d, v)
  hn = hn + 1
  local i = hn
  while i > 1 and hd[i // 2] > d do
    hd[i], hv[i] = hd[i // 2], hv[i // 2]
    i = i // 2
  end
  hd[i], hv[i] = d, v
end
local function pop()
  local d, v = hd[hn], hv[hn]
  hd[hn], hv[hn], hn = nil, nil, hn - 1
  if hn == 0 then return end
  local i = 1
  while true do
    local c = 2 * i
    if c > hn then break end
    if c < hn and hd[c + 1] < hd[c] then c = c + 1 end
    if hd[c] >= d then break end
    hd[i], hv[i], i = hd[c], hv[c], c
  end
  hd[i], hv[i] = d, v
end

dist[s], ways[s] = 0, 1
push(0, s)
while hn > 0 do
  local d, u = hd[1], hv[1]
  pop()
  if d <= dist[u] then
    local a = adj[u]
    for j = 1, #a, 2 do
      local v, nd = a[j], d + a[j + 1]
      if nd < dist[v] then
        dist[v], ways[v] = nd, ways[u]
        push(nd, v)
      elseif nd == dist[v] then
        ways[v] = (ways[v] + ways[u]) % MOD
      end
    end
  end
end
local pred = {}
for u = n, 1, -1 do
  if dist[u] < math.maxinteger then
    local a = adj[u]
    for j = 1, #a, 2 do
      if dist[u] + a[j + 1] == dist[a[j]] then pred[a[j]] = u end
    end
  end
end
local out, base = {}, 4 + 3 * m
for i = base + 1, base + t[base] do
  local x = t[i]
  if dist[x] == math.maxinteger then
    out[#out + 1] = "unreachable"
  else
    local path, y = {}, x
    while y ~= s do
      path[#path + 1] = y
      y = pred[y]
    end
    path[#path + 1] = s
    local line = { dist[x], ways[x] }
    for k = #path, 1, -1 do line[#line + 1] = path[k] end
    out[#out + 1] = table.concat(line, " ")
  end
end
io.write(table.concat(out, "\n"), "\n")

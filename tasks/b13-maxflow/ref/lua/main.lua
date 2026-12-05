local t = {}
for tok in io.read("a"):gmatch("%S+") do t[#t + 1] = math.tointeger(tonumber(tok)) end
local n, m, s, sink = t[1], t[2], t[3], t[4]
local head, to, nxt, cap = {}, {}, {}, {}
for v = 1, n do head[v] = -1 end
local function add(e, a, b, c)
  to[e], cap[e], nxt[e], head[a] = b, c, head[a], e
end
for i = 0, m - 1 do
  local u, v = t[5 + 3 * i], t[6 + 3 * i]
  add(2 * i, u, v, t[7 + 3 * i])
  add(2 * i + 1, v, u, 0)
end
local level = {}
local function levels()
  for v = 1, n do level[v] = -1 end
  level[s] = 0
  local q, qh = { s }, 1
  while qh <= #q do
    local u = q[qh]
    qh = qh + 1
    local e = head[u]
    while e ~= -1 do
      if cap[e] > 0 and level[to[e]] < 0 then
        level[to[e]] = level[u] + 1
        q[#q + 1] = to[e]
      end
      e = nxt[e]
    end
  end
  return level[sink] >= 0
end
local flow = 0
while levels() do
  local it = {}
  for v = 1, n do it[v] = head[v] end
  while true do
    local path, u = {}, s
    while u ~= sink do
      local e = it[u]
      while e ~= -1 and not (cap[e] > 0 and level[to[e]] == level[u] + 1) do e = nxt[e] end
      it[u] = e
      if e ~= -1 then
        path[#path + 1] = e
        u = to[e]
      elseif #path > 0 then
        -- A dead end can never reach the sink in this phase.
        level[u] = -1
        u = to[path[#path] ~ 1]
        path[#path] = nil
      else
        break
      end
    end
    if u ~= sink then break end
    local f = math.maxinteger
    for _, e in ipairs(path) do f = math.min(f, cap[e]) end
    for _, e in ipairs(path) do
      cap[e] = cap[e] - f
      cap[e ~ 1] = cap[e ~ 1] + f
    end
    flow = flow + f
  end
end
local side, cut = { "side" }, { "cut" }
for v = 1, n do
  if level[v] >= 0 then side[#side + 1] = v end
end
for i = 0, m - 1 do
  if level[t[5 + 3 * i]] >= 0 and level[t[6 + 3 * i]] < 0 then cut[#cut + 1] = i + 1 end
end
io.write("flow ", flow, "\n", table.concat(side, " "), "\n", table.concat(cut, " "), "\n")

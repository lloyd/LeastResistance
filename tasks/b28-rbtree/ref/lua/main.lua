-- Node 0 is the black nil sentinel; deletion fixup reads and writes its parent.
local key, L, R, P, S, red = {[0] = 0}, {[0] = 0}, {[0] = 0}, {[0] = 0}, {[0] = 0}, {[0] = false}
local C = {[0] = L, [1] = R}
local root, n = 0, 0

local function rotate(x, d)
  local a, b = C[1 - d], C[d]
  local y = a[x]
  local m, p = b[y], P[x]
  a[x] = m
  if m ~= 0 then P[m] = x end
  P[y] = p
  if p == 0 then root = y
  elseif L[p] == x then L[p] = y
  else R[p] = y end
  b[y] = x
  P[x] = y
  S[y] = S[x]
  S[x] = S[L[x]] + S[R[x]] + 1
end

local function find(k)
  local x = root
  while x ~= 0 and key[x] ~= k do
    if k < key[x] then x = L[x] else x = R[x] end
  end
  return x
end

local function transplant(u, v)
  local p = P[u]
  if p == 0 then root = v
  elseif L[p] == u then L[p] = v
  else R[p] = v end
  P[v] = p
end

local function insert(k)
  if find(k) ~= 0 then return end
  n = n + 1
  local z, p, x = n, 0, root
  while x ~= 0 do
    S[x] = S[x] + 1
    p = x
    if k < key[x] then x = L[x] else x = R[x] end
  end
  key[z], L[z], R[z], P[z], S[z], red[z] = k, 0, 0, p, 1, true
  if p == 0 then root = z
  elseif k < key[p] then L[p] = z
  else R[p] = z end
  while red[P[z]] do
    local q = P[z]
    local g = P[q]
    local d = L[g] == q and 0 or 1
    local y = C[1 - d][g]
    if red[y] then
      red[q], red[y], red[g] = false, false, true
      z = g
    else
      if z == C[1 - d][q] then
        z = q
        rotate(z, d)
      end
      red[P[z]] = false
      red[P[P[z]]] = true
      rotate(P[P[z]], 1 - d)
    end
  end
  red[root] = false
end

local function remove(k)
  local z = find(k)
  if z == 0 then return end
  local y = z
  if L[z] ~= 0 and R[z] ~= 0 then
    y = R[z]
    while L[y] ~= 0 do y = L[y] end
  end
  local a = P[y]
  while a ~= 0 do
    S[a] = S[a] - 1
    a = P[a]
  end
  local black = not red[y]
  local x
  if L[z] == 0 or R[z] == 0 then
    x = L[z] ~= 0 and L[z] or R[z]
    transplant(z, x)
  else
    x = R[y]
    if P[y] == z then
      P[x] = y
    else
      transplant(y, x)
      R[y] = R[z]
      P[R[y]] = y
    end
    transplant(z, y)
    L[y] = L[z]
    P[L[y]] = y
    red[y] = red[z]
    S[y] = S[z]
  end
  if not black then return end
  while x ~= root and not red[x] do
    local p = P[x]
    local d = x == L[p] and 0 or 1
    local w = C[1 - d][p]
    if red[w] then
      red[w], red[p] = false, true
      rotate(p, d)
      w = C[1 - d][p]
    end
    if not red[L[w]] and not red[R[w]] then
      red[w] = true
      x = p
    else
      if not red[C[1 - d][w]] then
        red[C[d][w]], red[w] = false, true
        rotate(w, 1 - d)
        w = C[1 - d][p]
      end
      red[w], red[p] = red[p], false
      red[C[1 - d][w]] = false
      rotate(p, d)
      x = root
    end
  end
  red[x] = false
end

local out = {}
local q = tonumber(io.read("l"))
for _ = 1, q do
  local op, arg = io.read("l"):match("(%a+) ?(%S*)")
  local v = tonumber(arg)
  if op == "insert" then
    insert(v)
  elseif op == "delete" then
    remove(v)
  elseif op == "rank" then
    local r, x = 0, root
    while x ~= 0 do
      if key[x] < v then
        r = r + S[L[x]] + 1
        x = R[x]
      else
        x = L[x]
      end
    end
    out[#out + 1] = r
  elseif op == "select" then
    if v > S[root] then
      out[#out + 1] = "none"
    else
      local x = root
      while v ~= S[L[x]] + 1 do
        if v <= S[L[x]] then
          x = L[x]
        else
          v = v - S[L[x]] - 1
          x = R[x]
        end
      end
      out[#out + 1] = key[x]
    end
  else
    local parts, st = {"tree:"}, {}
    if root ~= 0 then st[1] = root end
    while #st > 0 do
      local x = table.remove(st)
      parts[#parts + 1] = key[x] .. (red[x] and "R" or "B")
      if R[x] ~= 0 then st[#st + 1] = R[x] end
      if L[x] ~= 0 then st[#st + 1] = L[x] end
    end
    out[#out + 1] = table.concat(parts, " ")
  end
end
io.write(table.concat(out, "\n"), "\n")

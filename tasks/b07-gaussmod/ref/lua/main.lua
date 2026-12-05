local tok = {}
for w in io.read("a"):gmatch("%S+") do tok[#tok + 1] = math.tointeger(tonumber(w)) end
local p, n, m = tok[1], tok[2], tok[3]

local function power(b, e)
  local r = 1
  while e > 0 do
    if e & 1 == 1 then r = r * b % p end
    b = b * b % p
    e = e >> 1
  end
  return r
end

local a, t = {}, 4
for i = 1, n do
  a[i] = {}
  for j = 1, m + 1 do
    a[i][j] = tok[t] % p
    t = t + 1
  end
end
local piv = {}
for c = 1, m + 1 do
  local r = #piv + 1
  local k = r
  while k <= n and a[k][c] == 0 do k = k + 1 end
  if k <= n then
    a[k], a[r] = a[r], a[k]
    local pr = a[r]
    local inv = power(pr[c], p - 2)
    for j = 1, m + 1 do pr[j] = pr[j] * inv % p end
    for i = 1, n do
      local row, f = a[i], a[i][c]
      if i ~= r and f ~= 0 then
        for j = 1, m + 1 do row[j] = (row[j] - f * pr[j]) % p end
      end
    end
    piv[r] = c
  end
end
local rank = #piv
if rank > 0 and piv[rank] == m + 1 then
  print("rank " .. rank - 1)
  print("none")
  return
end
local out = {"rank " .. rank, rank == m and "unique" or "many"}
local x, pivot = {}, {}
for j = 1, m do x[j] = 0 end
for i, c in ipairs(piv) do
  x[c] = a[i][m + 1]
  pivot[c] = true
end
out[#out + 1] = table.concat(x, " ")
for f = 1, m do
  if not pivot[f] then
    for j = 1, m do x[j] = 0 end
    x[f] = 1
    for i, c in ipairs(piv) do x[c] = -a[i][f] % p end
    out[#out + 1] = table.concat(x, " ")
  end
end
print(table.concat(out, "\n"))

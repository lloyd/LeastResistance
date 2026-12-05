local n = tonumber(io.read("l"))
local s = io.read("l")
local rank = { s:byte(1, -1) }
local key, k = {}, 1
while true do
  -- Byte values reach 122, so the multiplier must exceed both n and 123.
  local seen, uniq = {}, {}
  for i = 1, n do
    local v = rank[i] * (n + 128) + (i + k <= n and rank[i + k] + 1 or 0)
    key[i] = v
    if not seen[v] then
      seen[v] = true
      uniq[#uniq + 1] = v
    end
  end
  table.sort(uniq)
  for r, v in ipairs(uniq) do seen[v] = r - 1 end
  for i = 1, n do rank[i] = seen[key[i]] end
  if #uniq == n then break end
  k = k * 2
end
local sa, lcp, h, total = {}, {}, 0, 0
for i = 1, n do sa[rank[i] + 1], lcp[i] = i - 1, 0 end
for i = 1, n do
  if rank[i] == 0 then
    h = 0
  else
    local j = sa[rank[i]] + 1
    while i + h <= n and j + h <= n and s:byte(i + h) == s:byte(j + h) do h = h + 1 end
    lcp[rank[i] + 1] = h
    total = total + h
    if h > 0 then h = h - 1 end
  end
end
io.write(n * (n + 1) // 2 - total, "\n", table.concat(sa, " "), "\n", table.concat(lcp, " "), "\n")

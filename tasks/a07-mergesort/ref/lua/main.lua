local a = {}
for tok in io.read("a"):gmatch("%S+") do a[#a + 1] = tonumber(tok) end
local n = table.remove(a, 1)
local b, inv, w = {}, 0, 1
while w < n do
  for lo = 1, n, 2 * w do
    local mid, hi = math.min(lo + w, n + 1), math.min(lo + 2 * w, n + 1)
    local i, j, k = lo, mid, lo
    while i < mid and j < hi do
      if a[j] < a[i] then
        inv = inv + mid - i
        b[k], j = a[j], j + 1
      else
        b[k], i = a[i], i + 1
      end
      k = k + 1
    end
    for x = i, mid - 1 do b[k], k = a[x], k + 1 end
    for x = j, hi - 1 do b[k], k = a[x], k + 1 end
  end
  a, b, w = b, a, w * 2
end
io.write(inv, "\n", table.concat(a, " "), "\n")

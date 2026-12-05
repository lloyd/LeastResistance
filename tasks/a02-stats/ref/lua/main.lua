local d = {}
for tok in io.read("a"):gmatch("%S+") do d[#d + 1] = tonumber(tok) end
local n, s, mn, mx = d[1], 0, d[2], d[2]
for i = 2, n + 1 do
  s = s + d[i]
  mn = math.min(mn, d[i])
  mx = math.max(mx, d[i])
end
local r = (200 * math.abs(s) + n) // (2 * n)
local sign = (s < 0 and r > 0) and "-" or ""
io.write(string.format("sum %d\nmin %d\nmax %d\nmean %s%d.%02d\n", s, mn, mx, sign, r // 100, r % 100))

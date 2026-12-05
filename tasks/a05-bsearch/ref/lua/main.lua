local d = {}
for tok in io.read("a"):gmatch("%S+") do d[#d + 1] = tonumber(tok) end
local n = d[1]
local function bound(x, le)
  local lo, hi = 2, n + 2
  while lo < hi do
    local m = (lo + hi) // 2
    if d[m] < x or (le and d[m] == x) then lo = m + 1 else hi = m end
  end
  return lo - 2
end
local out = {}
for i = n + 3, #d do out[#out + 1] = bound(d[i], false) .. " " .. bound(d[i], true) end
io.write(table.concat(out, "\n"), "\n")

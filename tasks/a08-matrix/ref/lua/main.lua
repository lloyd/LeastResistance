local d = {}
for tok in io.read("a"):gmatch("%S+") do d[#d + 1] = tok end
local r, c, k = tonumber(d[1]), tonumber(d[2]), tonumber(d[3])
local m = {}
for i = 1, r do m[i] = table.move(d, 4 + (i - 1) * c, 3 + i * c, 1, {}) end
for _ = 1, k % 4 do
  local t = {}
  for j = 1, #m[1] do
    t[j] = {}
    for i = #m, 1, -1 do t[j][#m - i + 1] = m[i][j] end
  end
  m = t
end
local out, s = {}, {}
for i = 1, #m do out[i] = table.concat(m[i], " ") end
local top, bot, lef, rig = 1, #m, 1, #m[1]
while top <= bot and lef <= rig do
  for j = lef, rig do s[#s + 1] = m[top][j] end
  for i = top + 1, bot do s[#s + 1] = m[i][rig] end
  if top < bot then for j = rig - 1, lef, -1 do s[#s + 1] = m[bot][j] end end
  if lef < rig then for i = bot - 1, top + 1, -1 do s[#s + 1] = m[i][lef] end end
  top, bot, lef, rig = top + 1, bot - 1, lef + 1, rig - 1
end
out[#out + 1] = table.concat(s, " ")
io.write(table.concat(out, "\n"), "\n")

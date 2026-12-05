local function read_seq()
  local seq = {}
  for i = 1, tonumber(io.read("l")) do seq[i] = io.read("l") end
  return seq
end
local a = read_seq()
local b = read_seq()
local n, m = #a, #b
-- V is stored shifted by off, so diagonal k lives at index k + off.
local off = math.min(n + m, 1000) + 1
local v, trace = {}, {}
for i = 0, 2 * off do v[i] = 0 end
local done = false
local d = 0
while not done do
  trace[d] = table.move(v, 0, 2 * off, 0, {})
  for k = -d, d, 2 do
    local x
    if k == -d or (k ~= d and v[off + k - 1] < v[off + k + 1]) then
      x = v[off + k + 1]
    else
      x = v[off + k - 1] + 1
    end
    local y = x - k
    while x < n and y < m and a[x + 1] == b[y + 1] do x, y = x + 1, y + 1 end
    v[off + k] = x
    if x >= n and y >= m then
      done = true
      break
    end
  end
  d = d + 1
end
local dist = d - 1
local script, x, y = {}, n, m
for e = dist, 1, -1 do
  local t, k = trace[e], x - y
  local down = k == -e or (k ~= e and t[off + k - 1] < t[off + k + 1])
  local pk = down and k + 1 or k - 1
  local px = t[off + pk]
  local py = px - pk
  local sx = down and px or px + 1
  while x > sx do
    script[#script + 1] = "= " .. a[x]
    x = x - 1
  end
  script[#script + 1] = down and "+ " .. b[py + 1] or "- " .. a[px + 1]
  x, y = px, py
end
for i = x, 1, -1 do script[#script + 1] = "= " .. a[i] end
local out = { dist }
for i = #script, 1, -1 do out[#out + 1] = script[i] end
io.write(table.concat(out, "\n"), "\n")

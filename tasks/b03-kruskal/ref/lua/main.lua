local t = {}
for tok in io.read("a"):gmatch("%S+") do t[#t + 1] = math.tointeger(tonumber(tok)) end
local n, m = t[1], t[2]
local ord = {}
for i = 1, m do ord[i] = i end
local function w(i) return t[3 * i + 2] end
table.sort(ord, function(i, j)
  if w(i) ~= w(j) then return w(i) < w(j) end
  return i < j
end)
local parent, size = {}, {}
for v = 1, n do parent[v], size[v] = v, 1 end
local function find(x)
  local r = x
  while parent[r] ~= r do r = parent[r] end
  while parent[x] ~= r do parent[x], x = r, parent[x] end
  return r
end
local total, chosen = 0, {}
for _, i in ipairs(ord) do
  local a, b = find(t[3 * i]), find(t[3 * i + 1])
  if a ~= b then
    if size[a] < size[b] or (size[a] == size[b] and a > b) then a, b = b, a end
    parent[b] = a
    size[a] = size[a] + size[b]
    total = total + w(i)
    chosen[#chosen + 1] = i
  end
end
io.write("weight ", total, "\ncomponents ", n - #chosen, "\nedges")
for _, i in ipairs(chosen) do io.write(" ", i) end
io.write("\nparent ", table.concat(parent, " "), "\n")

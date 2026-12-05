local tok = {}
for w in io.read("a"):gmatch("%S+") do tok[#tok + 1] = w end
local rows, cols = math.tointeger(tonumber(tok[1])), math.tointeger(tonumber(tok[2]))
local grid = table.concat(tok, "", 3, 2 + rows)
local start, goal = grid:find("S", 1, true) - 1, grid:find("G", 1, true) - 1
local gr, gc = goal // cols, goal % cols
local function h(x) return math.abs(x // cols - gr) + math.abs(x % cols - gc) end
local cost, g, parent, closed = {}, {}, {}, {}
for x = 0, #grid - 1 do
  local ch = grid:sub(x + 1, x + 1)
  cost[x] = ch == "#" and 0 or tonumber(ch) or 1
  g[x] = math.maxinteger
end

local heap, hn = {}, 0
local function push(k)
  hn = hn + 1
  local i = hn
  while i > 1 and heap[i // 2] > k do
    heap[i] = heap[i // 2]
    i = i // 2
  end
  heap[i] = k
end
local function pop()
  local top, k = heap[1], heap[hn]
  heap[hn], hn = nil, hn - 1
  if hn > 0 then
    local i = 1
    while true do
      local c = 2 * i
      if c > hn then break end
      if c < hn and heap[c + 1] < heap[c] then c = c + 1 end
      if heap[c] >= k then break end
      heap[i], i = heap[c], c
    end
    heap[i] = k
  end
  return top
end

-- A key packs (g + h, h, cell) into one integer that orders like the tuple.
local function key(f, hx, x) return (f << 28) | (hx << 18) | x end
g[start] = 0
push(key(h(start), h(start), start))
local expanded = 0
while hn > 0 do
  local k = pop()
  local x, hx, f = k & 262143, (k >> 18) & 1023, k >> 28
  if not closed[x] and f - hx == g[x] then
    closed[x] = true
    expanded = expanded + 1
    if x == goal then break end
    local r, c = x // cols, x % cols
    local nbs = { r > 0 and x - cols or -1, r + 1 < rows and x + cols or -1, c > 0 and x - 1 or -1,
      c + 1 < cols and x + 1 or -1 }
    for _, y in ipairs(nbs) do
      if y >= 0 and cost[y] > 0 and not closed[y] and g[x] + cost[y] < g[y] then
        g[y] = g[x] + cost[y]
        parent[y] = x
        push(key(g[y] + h(y), h(y), y))
      end
    end
  end
end
if not closed[goal] then
  io.write("unreachable\nexpanded ", expanded, "\n")
  return
end
local path, y = {}, goal
while y ~= start do
  local d = y - parent[y]
  path[#path + 1] = d == -cols and "U" or d == cols and "D" or d == -1 and "L" or "R"
  y = parent[y]
end
io.write("cost ", g[goal], "\nexpanded ", expanded, "\npath ", string.reverse(table.concat(path)), "\n")

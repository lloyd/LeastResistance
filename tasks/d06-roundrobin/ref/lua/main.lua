local data = io.read("a")
local nums = {}
for v in data:gmatch("%d+") do
  nums[#nums + 1] = math.tointeger(tonumber(v))
end
local n, q = nums[1], nums[2]
local arrive, rem = {}, {}
for i = 1, n do
  arrive[i] = nums[2 * i + 1]
  rem[i] = nums[2 * i + 2]
end

-- table.remove(t, 1) shifts every element, so the queue is a ring of n slots.
local ring = {}
local head, tail, size = 1, 1, 0
local function push(j)
  ring[tail] = j
  tail = tail == n and 1 or tail + 1
  size = size + 1
end

local out = {}
local nxt, t, done = 1, 0, 0
while done < n do
  while nxt <= n and arrive[nxt] <= t do
    push(nxt)
    nxt = nxt + 1
  end
  if size == 0 then
    t = arrive[nxt]
  else
    local j = ring[head]
    head = head == n and 1 or head + 1
    size = size - 1
    local r = rem[j] < q and rem[j] or q
    t = t + r
    rem[j] = rem[j] - r
    while nxt <= n and arrive[nxt] <= t do
      push(nxt)
      nxt = nxt + 1
    end
    if rem[j] > 0 then
      push(j)
    else
      done = done + 1
      out[done] = j .. " " .. t
    end
  end
end
out[#out + 1] = ""
io.write(table.concat(out, "\n"))

local n, c, k, amax, smax, state = io.read("n", "n", "n", "n", "n", "n")

local function next()
  state = state + 0x9E3779B97F4A7C15
  local z = state
  z = (z ~ (z >> 30)) * 0xBF58476D1CE4E5B9
  z = (z ~ (z >> 27)) * 0x94D049BB133111EB
  return z ~ (z >> 31)
end

-- Lua integers are signed; this is the unsigned remainder of z.
local function umod(z, m)
  return ((z >> 1) % m * 2 + (z & 1)) % m
end

local arr, svc = {[0] = 0}, {}
for i = 1, n do
  arr[i] = arr[i - 1] + umod(next(), amax)
  svc[i] = 1 + umod(next(), smax)
end

-- Events are {time, seq, customer, server}; server 0 marks an arrival.
local heap, seq = {}, 0
local function less(a, b) return a[1] < b[1] or (a[1] == b[1] and a[2] < b[2]) end
local function schedule(t, i, s)
  heap[#heap + 1] = {t, seq, i, s}
  seq = seq + 1
  local j = #heap
  while j > 1 and less(heap[j], heap[j // 2]) do
    heap[j], heap[j // 2] = heap[j // 2], heap[j]
    j = j // 2
  end
end
local function pop()
  local top = heap[1]
  heap[1] = heap[#heap]
  heap[#heap] = nil
  local i = 1
  while 2 * i <= #heap do
    local ch = 2 * i
    if ch + 1 <= #heap and less(heap[ch + 1], heap[ch]) then ch = ch + 1 end
    if not less(heap[ch], heap[i]) then break end
    heap[ch], heap[i] = heap[i], heap[ch]
    i = ch
  end
  return top
end

local function gcd(a, b)
  while b ~= 0 do a, b = b, a % b end
  return a
end
local function frac(a, b)
  local g = gcd(a, b)
  return (a // g) .. "/" .. (b // g)
end

local out, served, busy, idle, queue = {}, {}, {}, {}, {}
for s = 1, c do served[s], busy[s], idle[s] = 0, 0, true end
local qhead, qtail, qmax, rejected, now, wait_total, wait_max = 1, 0, 0, 0, 0, 0, 0
local function start(i, s)
  out[#out + 1] = now .. " start " .. i .. " " .. s
  idle[s] = false
  served[s] = served[s] + 1
  busy[s] = busy[s] + svc[i]
  wait_total = wait_total + now - arr[i]
  wait_max = math.max(wait_max, now - arr[i])
  schedule(now + svc[i], i, s)
end
schedule(arr[1], 1, 0)
while #heap > 0 do
  local e = pop()
  now = e[1]
  local i, s = e[3], e[4]
  if s > 0 then
    out[#out + 1] = now .. " depart " .. i .. " " .. s
    idle[s] = true
    if qhead <= qtail then
      qhead = qhead + 1
      start(queue[qhead - 1], s)
    end
  else
    out[#out + 1] = now .. " arrive " .. i
    if i < n then schedule(arr[i + 1], i + 1, 0) end
    local free = 1
    while free <= c and not idle[free] do free = free + 1 end
    if free <= c then
      start(i, free)
    elseif qtail - qhead + 1 < k then
      qtail = qtail + 1
      queue[qtail] = i
      qmax = math.max(qmax, qtail - qhead + 1)
      out[#out + 1] = now .. " queue " .. i
    else
      rejected = rejected + 1
      out[#out + 1] = now .. " reject " .. i
    end
  end
end
local x = 0
for s = 1, c do x = x + served[s] end
out[#out + 1] = "served " .. x .. " rejected " .. rejected
out[#out + 1] = "wait total " .. wait_total .. " max " .. wait_max .. " mean " .. frac(wait_total, x)
out[#out + 1] = "queue max " .. qmax
out[#out + 1] = "end " .. now
for s = 1, c do
  out[#out + 1] = ("server %d served %d busy %d utilization %s"):format(s, served[s], busy[s], frac(busy[s], now))
end
io.write(table.concat(out, "\n"), "\n")

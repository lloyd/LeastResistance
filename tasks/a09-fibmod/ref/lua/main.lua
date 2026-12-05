local function fib(n, p)
  if n == 0 then return 0, 1 end
  local a, b = fib(n >> 1, p)
  local c = a * ((2 * b - a + p) % p) % p
  local e = (a * a + b * b) % p
  if n & 1 == 1 then return e, (c + e) % p end
  return c, e
end
local out = {}
io.read("l")
for line in io.lines() do
  local n, p = line:match("(%d+) (%d+)")
  out[#out + 1] = (fib(tonumber(n), tonumber(p)))
end
io.write(table.concat(out, "\n"), "\n")

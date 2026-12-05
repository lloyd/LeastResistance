local N = 2000100
local comp, primes, cnt = {}, {}, {}
for i = 2, N do
  if not comp[i] then
    primes[#primes + 1] = i
    for j = i * i, N, i do comp[j] = true end
  end
  cnt[i] = #primes
end
local out = {}
io.read("l")
for line in io.lines() do
  local c = cnt[tonumber(line)]
  out[#out + 1] = c .. " " .. (primes[c + 1] - primes[c])
end
io.write(table.concat(out, "\n"), "\n")

local k = tonumber(io.read("l"))
local counts, words = {}, {}
for w in io.read("a"):lower():gmatch("%a+") do
  if not counts[w] then
    words[#words + 1] = w
    counts[w] = 0
  end
  counts[w] = counts[w] + 1
end
table.sort(words, function(a, b)
  if counts[a] ~= counts[b] then return counts[a] > counts[b] end
  return a < b
end)
local out = {}
for i = 1, math.min(k, #words) do out[i] = words[i] .. " " .. counts[words[i]] .. "\n" end
io.write(table.concat(out))

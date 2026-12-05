local q = tonumber(io.read("l"))
local out = {}
for i = 1, q do
  local op, s = io.read("l"):match("(%a) (%w+)")
  local t = {}
  if op == "E" then
    local j = 1
    while j <= #s do
      local k = j
      while s:byte(k + 1) == s:byte(j) do k = k + 1 end
      t[#t + 1] = (k - j + 1) .. s:sub(j, j)
      j = k + 1
    end
  else
    for n, c in s:gmatch("(%d+)(%a)") do t[#t + 1] = c:rep(tonumber(n)) end
  end
  out[i] = table.concat(t)
end
io.write(table.concat(out, "\n"), "\n")

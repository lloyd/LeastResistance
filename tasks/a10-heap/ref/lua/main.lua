local a, out = {}, {}
io.read("l")
for line in io.lines() do
  local op, arg = line:match("(%a+) ?(%S*)")
  if op == "push" then
    a[#a + 1] = tonumber(arg)
    local i = #a
    while i > 1 and a[i // 2] > a[i] do
      a[i // 2], a[i] = a[i], a[i // 2]
      i = i // 2
    end
  elseif (op == "pop" or op == "peek") and #a == 0 then
    out[#out + 1] = "empty"
  elseif op == "peek" then
    out[#out + 1] = a[1]
  elseif op == "pop" then
    out[#out + 1] = a[1]
    a[1] = a[#a]
    a[#a] = nil
    local i = 1
    while 2 * i <= #a do
      local c = 2 * i
      if c + 1 <= #a and a[c + 1] < a[c] then c = c + 1 end
      if a[c] >= a[i] then break end
      a[c], a[i] = a[i], a[c]
      i = c
    end
  elseif op == "size" then
    out[#out + 1] = #a
  else
    out[#out + 1] = "heap:" .. (#a > 0 and " " .. table.concat(a, " ") or "")
  end
end
io.write(table.concat(out, "\n"), "\n")

local mode, w, mx = io.read("l"):match("(%a+) ?(%d*) ?(%d*)")
local out = {}
if mode == "compress" then
  w, mx = tonumber(w), tonumber(mx)
  local s = io.read("l")
  local n = #s
  -- prev[i] is the previous position holding the same letter, so the scan skips hopeless starts.
  local prev, last = {}, {}
  for i = 1, n do
    local b = s:byte(i)
    prev[i], last[b] = last[b], i
  end
  local i = 1
  while i <= n do
    local cap = math.min(mx, n - i)
    local best, off = 0, 0
    local j = prev[i]
    while j and j >= i - w and best < cap do
      local k = 1
      while k < cap and s:byte(j + k) == s:byte(i + k) do k = k + 1 end
      if k > best then best, off = k, i - j end
      j = prev[j]
    end
    out[#out + 1] = off .. " " .. best .. " " .. s:sub(i + best, i + best)
    i = i + best + 1
  end
  io.write(#out, "\n")
else
  local text = {}
  for _ = 1, tonumber(io.read("l")) do
    local off, len, c = io.read("l"):match("(%d+) (%d+) (%a)")
    off = tonumber(off)
    for _ = 1, tonumber(len) do text[#text + 1] = text[#text + 1 - off] end
    text[#text + 1] = c
  end
  out[1] = table.concat(text)
end
io.write(table.concat(out, "\n"), "\n")

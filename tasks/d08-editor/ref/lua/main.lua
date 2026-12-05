-- Splicing one string copies the whole text on every edit; two stacks of
-- characters that meet at the cursor make every edit cost only the characters
-- it touches. The text after the cursor is kept reversed, its first character last.
local left, right = {}, {}
local nl, nr = 0, 0
local out = {}

local q = math.tointeger(tonumber(io.read("l")))
for _ = 1, q do
  local line = io.read("l")
  local cmd = line:sub(1, 1)
  if cmd == "i" then
    for c in line:gmatch("%a", 3) do
      nl = nl + 1
      left[nl] = c
    end
  else
    local k = math.tointeger(tonumber(line:sub(3)))
    if cmd == "l" then
      if k > nl then k = nl end
      for _ = 1, k do
        nr = nr + 1
        right[nr] = left[nl]
        left[nl] = nil
        nl = nl - 1
      end
    elseif cmd == "r" then
      if k > nr then k = nr end
      for _ = 1, k do
        nl = nl + 1
        left[nl] = right[nr]
        right[nr] = nil
        nr = nr - 1
      end
    elseif cmd == "b" then
      if k > nl then k = nl end
      for _ = 1, k do
        left[nl] = nil
        nl = nl - 1
      end
    elseif cmd == "d" then
      if k > nr then k = nr end
      for _ = 1, k do
        right[nr] = nil
        nr = nr - 1
      end
    else
      if k > nr then k = nr end
      local piece = {}
      for j = 1, k do
        piece[j] = right[nr + 1 - j]
      end
      out[#out + 1] = table.concat(piece)
    end
  end
end
local tail = {}
for j = 1, nr do
  tail[j] = right[nr + 1 - j]
end
out[#out + 1] = table.concat(left) .. table.concat(tail)
out[#out + 1] = ""
io.write(table.concat(out, "\n"))

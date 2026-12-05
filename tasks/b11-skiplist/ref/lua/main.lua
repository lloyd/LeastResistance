local MAXLEVEL = 8
local state, q = io.read("n", "n")
io.read("l")

-- Integer arithmetic wraps modulo 2^64 and >> is a logical shift, as SplitMix64 needs.
local function draw()
  state = state + 0x9E3779B97F4A7C15
  local z = state
  z = (z ~ (z >> 30)) * 0xBF58476D1CE4E5B9
  z = (z ~ (z >> 27)) * 0x94D049BB133111EB
  return z ~ (z >> 31)
end

-- Node 0 is the head; a link to 0 marks the end of a list.
local key, nxt = {[0] = 0}, {[0] = {}}
for lv = 1, MAXLEVEL do nxt[0][lv] = 0 end
local n, out = 0, {}
for _ = 1, q do
  local op, arg = io.read("l"):match("(%a+) ?(%S*)")
  if op == "dump" then
    local h = MAXLEVEL
    while h > 0 and nxt[0][h] == 0 do h = h - 1 end
    if h == 0 then out[#out + 1] = "empty" end
    for lv = h, 1, -1 do
      local parts, x = {"L" .. lv .. ":"}, nxt[0][lv]
      while x ~= 0 do
        parts[#parts + 1] = key[x]
        x = nxt[x][lv]
      end
      out[#out + 1] = table.concat(parts, " ")
    end
  else
    local k, upd, x, steps = math.tointeger(arg), {}, 0, 0
    -- Levels above the height are empty, so walking them adds no moves.
    for lv = MAXLEVEL, 1, -1 do
      while nxt[x][lv] ~= 0 and key[nxt[x][lv]] < k do
        x = nxt[x][lv]
        steps = steps + 1
      end
      upd[lv] = x
    end
    local y = nxt[x][1]
    local found = y ~= 0 and key[y] == k
    if op == "search" then
      out[#out + 1] = (found and "yes " or "no ") .. steps
    elseif op == "insert" and not found then
      local level = 1
      while level < MAXLEVEL and draw() >> 63 == 1 do level = level + 1 end
      n = n + 1
      key[n], nxt[n] = k, {}
      for lv = 1, level do
        nxt[n][lv] = nxt[upd[lv]][lv]
        nxt[upd[lv]][lv] = n
      end
    elseif op == "delete" and found then
      for lv = 1, #nxt[y] do nxt[upd[lv]][lv] = nxt[y][lv] end
    end
  end
end
io.write(table.concat(out, "\n"), "\n")

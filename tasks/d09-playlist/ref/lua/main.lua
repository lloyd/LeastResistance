-- A table used as an array would make every lookup by name and every
-- insertion in the middle O(n); links keyed by name make each command O(1).
-- "" is the sentinel before the first track and after the last.
local nxt, prv = { [""] = "" }, { [""] = "" }

local function link_after(x, y)
  local z = nxt[y]
  nxt[y], prv[x], nxt[x], prv[z] = x, y, z, x
end

local function unlink(x)
  local p, z = prv[x], nxt[x]
  nxt[p], prv[z] = z, p
  nxt[x], prv[x] = nil, nil
end

local out = {}
local q = math.tointeger(tonumber(io.read("l")))
for _ = 1, q do
  local op, x, arg = io.read("l"):match("^(%S+) (%S+) ?(%S*)$")
  if op == "add" then
    link_after(x, prv[""])
  elseif op == "ins" then
    link_after(x, arg)
  elseif op == "del" then
    unlink(x)
  elseif op == "mv" then
    if prv[x] ~= arg then
      unlink(x)
      link_after(x, arg)
    end
  elseif op == "top" then
    unlink(x)
    link_after(x, "")
  else
    local k, seen = math.tointeger(tonumber(arg)), {}
    while x ~= "" and #seen < k do
      seen[#seen + 1] = x
      x = nxt[x]
    end
    out[#out + 1] = table.concat(seen, " ")
  end
end
local items = {}
local x = nxt[""]
while x ~= "" do
  items[#items + 1] = x
  x = nxt[x]
end
out[#out + 1] = #items
for _, name in ipairs(items) do
  out[#out + 1] = name
end
out[#out + 1] = ""
io.write(table.concat(out, "\n"))

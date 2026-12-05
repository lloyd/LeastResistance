local docweave = require("docweave")

local lines = {}
for line in io.read("a"):gmatch("[^\n]+") do lines[#lines + 1] = line end
local doc = lines[1]:match("^doc (%S+)")
local client = docweave.connect()
local out = {}

-- Raises a failed call's message so one handler can report its kind.
local function must(v, err)
  if v == nil then error(err, 0) end
  return v
end

local function split_eq(s)
  local key, value = s:match("^([^=]*)=(.*)$")
  if not key then return s, "" end
  return key, value
end

local function select(sel)
  if sel == "root" then return must(client:@@dw_root(«doc»)) end
  local key, value = split_eq(sel)
  return must(client:@@dw_find(«doc, key, value»))[1]
end

local function run(line)
  local f = {}
  for w in (line .. " "):gmatch("([^ ]*) ") do f[#f + 1] = w end
  local op = f[1]
  local node = select(f[2])
  if node == nil then return { "no match" } end
  local rest = line:match("^%S+ %S+ (.*)$") or ""
  if op == "show" then
    local text = must(client:@@dw_render(«doc, node»))
    if text == "" then return { "(empty)" } end
    local res = {}
    for l in text:gmatch("([^\n]*)\n") do res[#res + 1] = l end
    return res
  elseif op == "path" then
    local kinds = {}
    local cur = node
    while cur ~= 0 do
      table.insert(kinds, 1, must(client:@@dw_kind(«doc, cur»)))
      cur = must(client:@@dw_parent(«doc, cur»))
    end
    return { table.concat(kinds, "/") }
  elseif op == "attrs" then
    local pairs_ = must(client:@@dw_attrs(«doc, node»))
    if #pairs_ == 0 then return { "(none)" } end
    local parts = {}
    for i, kv in ipairs(pairs_) do parts[i] = kv[1] .. "=" .. kv[2] end
    return { table.concat(parts, " ") }
  elseif op == "set" then
    local key, value = split_eq(f[3])
    must(client:@@dw_set_attr(«doc, node, key, value»))
    return { "ok" }
  elseif op == "unset" then
    must(client:@@dw_del_attr(«doc, node, f[3]»))
    return { "ok" }
  elseif op == "text" then
    must(client:@@dw_set_text(«doc, node, rest»))
    return { "ok" }
  elseif op == "add" then
    return { tostring(must(client:@@dw_insert_para(«doc, node, -1, rest»))) }
  elseif op == "drop" then
    return { "dropped " .. must(client:@@dw_delete(«doc, node»)) }
  elseif op == "move" then
    local target = select(f[3])
    if target == nil then return { "no match" } end
    must(client:@@dw_move(«doc, node, target, math.tointeger(tonumber(f[4]))»))
    return { "ok" }
  end
  local style, n = f[3], 0
  for _, kid in ipairs(must(client:@@dw_children(«doc, node»))) do
    if must(client:@@dw_kind(«doc, kid»)) == "span" and must(client:@@dw_style_of(«doc, kid»)) ~= style then
      must(client:@@dw_restyle(«doc, kid, style»))
      n = n + 1
    end
  end
  return { "restyled " .. n }
end

for i = 2, #lines do
  local ok, res = pcall(run, lines[i])
  if not ok then
    local kind = tostring(res):match("^([a-z_]+):")
    if not kind then error(res, 0) end
    res = { kind }
  end
  for _, l in ipairs(res) do out[#out + 1] = l .. "\n" end
end
io.write(table.concat(out))

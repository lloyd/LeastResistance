local docweave = require("docweave")

-- Raises a failed call's message so one handler can report its kind.
local function must(v, err)
  if v == nil then error(err, 0) end
  return v
end

local function kind_of(err)
  local kind = tostring(err):match("^([a-z_]+):")
  if not kind then error(err, 0) end
  return kind
end

local function split_cells(line)
  local cells, from = {}, 1
  while true do
    local at = line:find(" | ", from, true)
    if not at then break end
    cells[#cells + 1] = line:sub(from, at - 1)
    from = at + 3
  end
  cells[#cells + 1] = line:sub(from)
  return cells
end

local function add(client, doc, slot, lines, rows)
  local found = must(client:@@dw_find(«doc, "slot", slot»))
  if #found == 0 then return slot .. ": no match" end
  local parent = found[1]
  local b = must(client:@@dw_graft(«doc, parent, -1»))
  local ok, res = pcall(function()
    for _, line in ipairs(lines) do
      if rows then
        must(b:@@dw_open_row())
        for _, cell in ipairs(split_cells(line)) do must(b:@@dw_cell(«cell»)) end
        must(b:@@dw_close_row())
      else
        must(b:@@dw_item(«line»))
      end
    end
    local last = must(b:@@dw_last_id())
    local made = must(b:@@dw_commit())
    return string.format("%s: added %d, last %d", slot, made, last)
  end)
  if not ok then
    assert(b:@@dw_abandon())
    error(res, 0)
  end
  return res
end

local function fill(client, doc, slot, text)
  local found = must(client:@@dw_find(«doc, "slot", slot»))
  if #found == 0 then return slot .. ": no match" end
  for _, node in ipairs(found) do must(client:@@dw_set_text(«doc, node, text»)) end
  return string.format("%s: filled %d", slot, #found)
end

local lines = {}
for line in io.read("a"):gmatch("([^\n]*)\n") do lines[#lines + 1] = line end

local client = docweave.connect()
local out = {}
local doc, live, i = nil, false, 1
while i <= #lines do
  local line = lines[i]
  i = i + 1
  local op, slot = line:match("^(%S+) ?(%S*)")
  local block = {}
  if op == "rows" or op == "items" then
    while lines[i] ~= "end" do
      block[#block + 1] = lines[i]
      i = i + 1
    end
    i = i + 1
  end
  if op == "use" then
    local src, dst = line:match("^use (%S+) as (%S+)$")
    doc, live = dst, true
    local ok, err = client:@@dw_copy(«src, dst»)
    if not ok then
      out[#out + 1] = doc .. ": " .. kind_of(err)
      live = false
    end
  elseif live and op == "done" then
    out[#out + 1] = string.format("%s: %d nodes", doc, must(client:@@dw_size(«doc»)))
    local root = must(client:@@dw_root(«doc»))
    for l in must(client:@@dw_render(«doc, root»)):gmatch("([^\n]*)\n") do out[#out + 1] = l end
    live = false
  elseif live then
    local ok, res = pcall(function()
      if op == "fill" then return fill(client, doc, slot, line:match("^%S+ %S+ (.*)$")) end
      return add(client, doc, slot, block, op == "rows")
    end)
    out[#out + 1] = ok and res or slot .. ": " .. kind_of(res)
  end
end
for _, l in ipairs(out) do io.write(l, "\n") end

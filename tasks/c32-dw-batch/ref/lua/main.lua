local docweave = require("docweave")

-- Raises a failed call's message so one handler can report its kind.
local function must(v, err)
  if v == nil then error(err, 0) end
  return v
end

local function kind_of(err)
  if err == "no match" then return err end
  local kind = tostring(err):match("^([a-z_]+):")
  if not kind then error(err, 0) end
  return kind
end

local function select_node(client, doc, sel)
  if sel == "root" then return must(client:@@dw_root(«doc»)) end
  local key, value = sel:match("^([^=]*)=?(.*)$")
  local found = must(client:@@dw_find(«doc, key, value»))
  if #found == 0 then error("no match", 0) end
  return found[1]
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

local function add_rows(client, doc, node, lines)
  local b = must(client:@@dw_graft(«doc, node, -1»))
  local ok, err = pcall(function()
    for _, line in ipairs(lines) do
      must(b:@@dw_open_row())
      for _, cell in ipairs(split_cells(line)) do must(b:@@dw_cell(«cell»)) end
      must(b:@@dw_close_row())
    end
    for attempt = 1, 3 do
      local made, cerr = b:@@dw_commit()
      if made then return end
      if kind_of(cerr) ~= "busy" or attempt == 3 then error(cerr, 0) end
    end
  end)
  if not ok then
    assert(b:@@dw_abandon())
    error(err, 0)
  end
end

local function step(client, doc, s)
  local op, sel, rest = s.line:match("^(%S+) (%S+) ?(.*)$")
  local node = select_node(client, doc, sel)
  if op == "add" then
    must(client:@@dw_insert_para(«doc, node, -1, rest»))
  elseif op == "rows" then
    add_rows(client, doc, node, s.block)
  elseif op == "title" then
    must(client:@@dw_set_text(«doc, node, rest»))
  elseif op == "drop" then
    must(client:@@dw_delete(«doc, node»))
  else
    local key, value = rest:match("^([^=]*)=?(.*)$")
    must(client:@@dw_set_attr(«doc, node, key, value»))
  end
end

-- Edits go to a copy, so a failed job only has to throw the copy away and
-- the original keeps its id counter untouched.
local function job(client, doc, steps)
  local wip = doc .. "_wip"
  local ok, err = client:@@dw_copy(«doc, wip»)
  if not ok then return doc .. ": " .. kind_of(err) end
  for k, s in ipairs(steps) do
    local sok, serr = pcall(step, client, wip, s)
    if not sok then
      assert(client:@@dw_drop(«wip»))
      return string.format("%s: failed at step %d (%s)", doc, k, kind_of(serr))
    end
  end
  local size = assert(client:@@dw_size(«wip»))
  assert(client:@@dw_drop(«doc»))
  assert(client:@@dw_rename(«wip, doc»))
  return string.format("%s: ok, %d nodes", doc, size)
end

local lines = {}
for line in io.read("a"):gmatch("([^\n]*)\n") do lines[#lines + 1] = line end
local client = docweave.connect()
local i = 1
while i <= #lines do
  local doc = lines[i]:match("^job (.*)$")
  local steps = {}
  i = i + 1
  while lines[i] ~= "done" do
    local s = { line = lines[i], block = {} }
    i = i + 1
    if s.line:sub(1, 5) == "rows " then
      while lines[i] ~= "end" do
        s.block[#s.block + 1] = lines[i]
        i = i + 1
      end
      i = i + 1
    end
    steps[#steps + 1] = s
  end
  i = i + 1
  io.write(job(client, doc, steps), "\n")
end

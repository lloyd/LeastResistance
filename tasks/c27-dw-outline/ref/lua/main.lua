local docweave = require("docweave")

local PAGE = 50
local client = docweave.connect()
local out = {}

local function emit(s) out[#out + 1] = s .. "\n" end

local function names(lines)
  local list = {}
  for _, line in ipairs(lines) do
    if line ~= "*" then
      list[#list + 1] = line
    else
      local after = ""
      while true do
        local page = assert(client:@@dw_docs(«after, PAGE»))
        for _, n in ipairs(page) do list[#list + 1] = n end
        if #page < PAGE then break end
        after = page[#page]
      end
    end
  end
  return list
end

-- Every step of a document, or nil and the failure.
local function walk(name)
  local steps, after = {}, 0
  while true do
    local page, err = client:@@dw_walk(«name, after, PAGE»)
    if not page then return nil, err end
    for _, s in ipairs(page) do steps[#steps + 1] = s end
    if #page < PAGE then return steps end
    after = page[#page][1]
  end
end

local function outline(name)
  local steps, err = walk(name)
  if not steps then
    local kind = err:match("^([a-z_]+):")
    if kind ~= "invalid" and kind ~= "not_found" then error(err) end
    emit(name .. ": " .. kind)
    return
  end
  emit(name .. ": " .. #steps .. " nodes")
  local numbers, last, rows, paras = {}, {}, {}, {}
  for _, s in ipairs(steps) do
    local node, depth, kind = s[1], s[2], s[3]
    last[depth] = { node, kind }
    if kind == "section" then
      for i = #numbers, depth + 1, -1 do numbers[i] = nil end
      if #numbers == depth then
        numbers[depth] = numbers[depth] + 1
      else
        numbers[depth] = 1
      end
      local title = assert(client:@@dw_text_of(«name, node»))
      rows[#rows + 1] = { node, table.concat(numbers, "."), title }
    elseif kind == "para" and last[depth - 1][2] == "section" then
      local parent = last[depth - 1][1]
      paras[parent] = (paras[parent] or 0) + 1
    end
  end
  for _, r in ipairs(rows) do emit(r[2] .. " " .. r[3] .. " (" .. (paras[r[1]] or 0) .. ")") end
end

local lines = {}
for line in io.read("a"):gmatch("[^\n]+") do lines[#lines + 1] = line end
for _, name in ipairs(names(lines)) do outline(name) end
io.write(table.concat(out))

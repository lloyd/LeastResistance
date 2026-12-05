local docweave = require("docweave")

-- Raises a failed call's message so the build sees the plan fail.
local function must(v, err)
  if v == nil then error(err, 0) end
  return v
end

local function kind_of(err)
  local kind = tostring(err):match("^([a-z_]+):")
  if not kind then error(err, 0) end
  return kind
end

local function plan_for(body)
  return function(b)
    local section, listing = false, false
    for _, line in ipairs(body) do
      local key, value = line:match("^@([^=]*)=(.*)$")
      if line:sub(1, 2) == "- " then
        if not listing then
          must(b:@@dw_open_list(«false»))
          listing = true
        end
        local text = line:sub(3)
        must(b:@@dw_item(«text»))
      elseif key then
        must(b:@@dw_attr(«key, value»))
      else
        if listing then
          must(b:@@dw_close_list())
          listing = false
        end
        if line:sub(1, 2) == "# " then
          if section then must(b:@@dw_close_section()) end
          local title = line:sub(3)
          must(b:@@dw_open_section(«title»))
          section = true
        else
          must(b:@@dw_para(«line»))
        end
      end
    end
    if listing then must(b:@@dw_close_list()) end
    if section then must(b:@@dw_close_section()) end
    return true
  end
end

local function make(client, name, body)
  local last
  for attempt = 1, 3 do
    local made, err = client:@@dw_build(«name, plan_for(body)»)
    if made then return string.format("%s: %d nodes, attempt %d", name, made, attempt) end
    last = kind_of(err)
    if last ~= "broken" and last ~= "busy" then return name .. ": " .. last end
  end
  return string.format("%s: gave up (%s)", name, last)
end

local client = docweave.connect()
local out = {}
local op, name, body = nil, nil, {}
for line in io.read("a"):gmatch("([^\n]*)\n") do
  if op == nil then
    op, name = line:match("^(%S+) (.*)$")
    body = {}
  elseif line ~= "end" then
    body[#body + 1] = line
  else
    local ok, err = true, nil
    if op == "redo" then
      local found
      found, err = client:@@dw_exists(«name»)
      ok = found ~= nil
      if found then ok, err = client:@@dw_drop(«name») end
    end
    out[#out + 1] = ok and make(client, name, body) or name .. ": " .. kind_of(err)
    op = nil
  end
end
for _, l in ipairs(out) do io.write(l, "\n") end

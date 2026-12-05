local s = io.read("a")

local function fail(at, msg)
  local line, last = 1, 0
  for k in s:sub(1, at - 1):gmatch("()\n") do
    line, last = line + 1, k
  end
  error({ msg = string.format("error at line %d, column %d: %s", line, at - last, msg) })
end

local function encode(f, alone)
  if (alone and f == "") or f:find('[,"\r\n]') then
    return '"' .. f:gsub('"', '""') .. '"'
  end
  return f
end

local function parse()
  local out, i, width = {}, 1, nil
  while i <= #s do
    local start, fields = i, {}
    while true do
      local field
      if s:sub(i, i) == '"' then
        local q, parts = i, {}
        i = i + 1
        while true do
          local j = s:find('"', i, true)
          if not j then fail(q, "unterminated quoted field") end
          parts[#parts + 1] = s:sub(i, j - 1)
          i = j + 1
          if s:sub(i, i) ~= '"' then break end
          parts[#parts + 1] = '"'
          i = i + 1
        end
        local c = s:sub(i, i)
        if c ~= "," and c ~= "\n" and s:sub(i, i + 1) ~= "\r\n" then
          fail(i, "expected comma or line break after closing quote")
        end
        field = table.concat(parts)
      else
        local j = s:find('[,\n\r"]', i)
        local c = s:sub(j, j)
        if c == '"' then fail(j, "quote in unquoted field") end
        if c == "\r" and s:sub(j + 1, j + 1) ~= "\n" then fail(j, "bare CR") end
        field, i = s:sub(i, j - 1), j
      end
      fields[#fields + 1] = field
      local c = s:sub(i, i)
      i = i + (c == "\r" and 2 or 1)
      if c ~= "," then break end
    end
    width = width or #fields
    if #fields ~= width then
      fail(start, string.format("expected %d fields, found %d", width, #fields))
    end
    for k, f in ipairs(fields) do
      fields[k] = encode(f, #fields == 1)
    end
    out[#out + 1] = table.concat(fields, ",") .. "\n"
  end
  return table.concat(out)
end

local ok, result = pcall(parse)
if not ok then
  if type(result) ~= "table" then error(result, 0) end
  result = result.msg .. "\n"
end
io.write(result)

local kvtape = require("kvtape")

local client = kvtape.connect()
local out = {}

local function emit(s) out[#out + 1] = s .. "\n" end

-- Every covered key of a tape as {key, value} pairs, or nil and the error.
local function read_all(tape, prefix)
  local rows, after = {}, ""
  while true do
    local page, err = client:@@scan(«tape, prefix, after, 100»)
    if not page then return nil, err end
    for _, kv in ipairs(page) do rows[#rows + 1] = kv end
    if #page < 100 then return rows end
    after = page[#page][1]
  end
end

local function merged(rule, cur, src)
  if rule == "keep" then return cur end
  if rule == "take" then return src end
  if rule == "sum" then return cur + src end
  return math.max(cur, src)
end

local function kind(err) return err:match("^([%w_]+):") end

local function job(f)
  local cmd, src, dst, rule = f[1], f[2], f[3], f[4]
  local prefix = f[5] or ""
  local rows, err = read_all(src, prefix)
  if not rows then
    if kind(err) == "not_found" then emit(src .. " missing") return end
    if kind(err) == "invalid" then emit(src .. " invalid") return end
    error(err)
  end
  local have = {}
  local got
  got, err = read_all(dst, prefix)
  if got then
    for _, kv in ipairs(got) do have[kv[1]] = kv[2] end
  elseif kind(err) == "not_found" then
    assert(client:@@create(«dst»))
    emit("created " .. dst)
  elseif kind(err) == "invalid" then
    emit(dst .. " invalid")
    return
  else
    error(err)
  end
  local added, updated, same = 0, 0, 0
  local taken = {}
  for _, kv in ipairs(rows) do
    local k, v = kv[1], kv[2]
    local cur = have[k]
    local keep = true
    if cur == nil then
      assert(client:@@put(«dst, k, v»))
      added = added + 1
    else
      local new = merged(rule, cur, v)
      if new == cur then
        same = same + 1
      else
        local off, e = client:@@put(«dst, k, new»)
        if off then
          updated = updated + 1
        elseif kind(e) == "invalid" then
          keep = false
        else
          error(e)
        end
      end
    end
    if keep then taken[#taken + 1] = k end
  end
  local dropped = 0
  if added + updated > 0 then dropped = assert(client:@@compact(«dst»)) end
  local text = string.format("%s %s %s added %d updated %d unchanged %d rejected %d dropped %d",
    cmd, src, dst, added, updated, same, #rows - #taken, dropped)
  if cmd == "drain" then
    for _, k in ipairs(taken) do assert(client:@@remove(«src, k»)) end
    local cleared = 0
    if #taken > 0 then cleared = assert(client:@@compact(«src»)) end
    text = text .. " cleared " .. cleared
  end
  emit(text)
end

for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for w in line:gmatch("%S+") do f[#f + 1] = w end
  if #f > 0 then job(f) end
end
io.write(table.concat(out))

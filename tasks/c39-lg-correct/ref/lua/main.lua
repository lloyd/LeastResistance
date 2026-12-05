local ledger = require("ledger")

local TRIES = 3

-- Library failures are raised as their message and caught once per correction.
local function check(v, err)
  if v == nil then error(err, 0) end
  return v
end

local function kind_of(err)
  local kind = type(err) == "string" and err:match("^([a-z_]+):")
  if not kind then error(err, 0) end
  return kind
end

local client = ledger.connect()

-- The entry with the key, or nil if there is none.
local function lookup(key)
  local seq, err = client:@@lg_entry_by_key(«key»)
  if seq then return seq end
  if kind_of(err) ~= "not_found" then error(err, 0) end
  return nil
end

-- The call's result, retried while the store says to; after the last try the
-- key tells whether one committed. nil if none did.
local function retried(call, key)
  for _ = 1, TRIES do
    local v, err = call()
    if v then return v end
    if kind_of(err) ~= "retryable" then error(err, 0) end
  end
  return lookup(key)
end

local function fix(seq, key, date, lines)
  local done = lookup(key)
  if done then return "already " .. done, "already" end
  local memo = check(client:@@lg_entry_memo(«seq»))
  local draft = check(client:@@lg_new_draft(«memo»))
  local rev_key = key .. ":rev"
  local ok, rev = pcall(function()
    for _, l in ipairs(lines) do check(client:@@lg_draft_add(«draft, l[1], l[2]»)) end
    return retried(function() return client:@@lg_reverse(«seq, rev_key, date») end, rev_key)
  end)
  if not ok then
    check(client:@@lg_draft_discard(«draft»))
    error(rev, 0)
  end
  if not rev then
    check(client:@@lg_draft_discard(«draft»))
    return "gave up", "failed"
  end
  local why = "retryable"
  local posted, made = pcall(retried, function() return client:@@lg_post(«draft, key, date») end, key)
  if not posted then made, why = nil, kind_of(made) end
  if made then return string.format("reversed %d as %d posted %d", seq, rev, made), "fixed" end
  check(client:@@lg_draft_discard(«draft»))
  local undo_key = key .. ":undo"
  local undone, undo = pcall(retried, function() return client:@@lg_reverse(«rev, undo_key, date») end, undo_key)
  if not undone then
    kind_of(undo)
    undo = nil
  end
  return (undo and "rolled back " or "rollback failed ") .. why, "failed"
end

local blocks = {}
for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for w in line:gmatch("%S+") do f[#f + 1] = w end
  if f[1] == "fix" then
    blocks[#blocks + 1] = { math.tointeger(tonumber(f[2])), f[3], math.tointeger(tonumber((f[4]:gsub("-", "")))), {} }
  elseif f[1] and f[1] ~= "end" then
    local lines = blocks[#blocks][4]
    lines[#lines + 1] = { f[1], math.tointeger(tonumber(f[2])) }
  end
end
local out = {}
local counts = { fixed = 0, failed = 0, already = 0 }
for _, b in ipairs(blocks) do
  local ok, msg, what = pcall(fix, b[1], b[2], b[3], b[4])
  if not ok then msg, what = kind_of(msg), "failed" end
  out[#out + 1] = b[2] .. ": " .. msg .. "\n"
  counts[what] = counts[what] + 1
end
out[#out + 1] = string.format("fixed %d failed %d already %d\n", counts.fixed, counts.failed, counts.already)
io.write(table.concat(out))

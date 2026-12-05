local ledger = require("ledger")

local TRIES = 3

-- Library failures are raised as their message and caught once per item.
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

-- The text after "ID: " and which count it adds to.
local function sync(fid, day, debit, credit, amount, memo)
  local key = "feed:" .. fid
  local seq, err = client:@@lg_entry_by_key(«key»)
  if seq then return "seen " .. seq, "seen" end
  if kind_of(err) ~= "not_found" then error(err, 0) end
  local draft = check(client:@@lg_new_draft(«memo»))
  local ok, res, tries = pcall(function()
    check(client:@@lg_draft_add(«draft, debit, amount»))
    check(client:@@lg_draft_add(«draft, credit, -amount»))
    local date = math.tointeger(tonumber((day:gsub("-", ""))))
    for n = 1, TRIES do
      local got, perr = client:@@lg_post(«draft, key, date»)
      if got then return got, n end
      if kind_of(perr) ~= "retryable" then error(perr, 0) end
    end
    return nil
  end)
  if not ok then
    check(client:@@lg_draft_discard(«draft»))
    error(res, 0)
  end
  if res then return string.format("posted %d tries %d", res, tries), "posted" end
  -- A retryable failure may hide a commit, and only the key can tell.
  seq, err = client:@@lg_entry_by_key(«key»)
  if seq then return string.format("posted %d tries %d", seq, TRIES), "posted" end
  if kind_of(err) ~= "not_found" then error(err, 0) end
  check(client:@@lg_draft_discard(«draft»))
  return "gave up", "failed"
end

local out = {}
local counts = { posted = 0, seen = 0, failed = 0 }
for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for w in line:gmatch("%S+") do f[#f + 1] = w end
  if #f == 6 then
    local ok, msg, what = pcall(sync, f[1], f[2], f[3], f[4], math.tointeger(tonumber(f[5])), f[6])
    if not ok then msg, what = kind_of(msg), "failed" end
    out[#out + 1] = f[1] .. ": " .. msg .. "\n"
    counts[what] = counts[what] + 1
  end
end
out[#out + 1] = string.format("posted %d seen %d failed %d\n", counts.posted, counts.seen, counts.failed)
io.write(table.concat(out))

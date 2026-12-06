local docweave = require("docweave")
local liftlog = require("liftlog")
local parcelpost = require("parcelpost")

local PAGE = 50
local BATCH = 50
local TRIES = 3

local function kind(err)
  local k = type(err) == "string" and err:match("^([%w_]+):")
  if not k then error(err, 0) end
  return k
end

-- Raises a library failure so that one place can turn it into its kind.
local function must(v, err)
  if v == nil then error(err, 0) end
  return v
end

local function int(s) return math.tointeger(tonumber(s)) end

-- Makes liftlog calls with a token, riding out the rate limit and expired
-- tokens. call returns what fn returns: a value, or nil and an error.
local Session = {}
Session.__index = Session

function Session.new(client, handle, password)
  local token, err = client:@@ll_login(«handle, password»)
  if not token then return nil, err end
  return setmetatable({ client = client, handle = handle, password = password, token = token }, Session)
end

function Session:call(fn)
  while true do
    local v, err = fn(self.token)
    if v ~= nil then return v end
    local k = kind(err)
    if k == "rate_limited" then
      local ticks = assert(self:call(function(token) return self.client:@@ll_retry_after(«token») end))
      if ticks > 0 then assert(self:call(function(token) return self.client:@@ll_wait(«token, ticks») end)) end
    elseif k == "expired" then
      self.token = assert(self.client:@@ll_login(«self.handle, self.password»))
    else
      return nil, err
    end
  end
end

-- Every item of a paged list, or nil and the error that stopped it;
-- page(token, cursor) reads one page.
function Session:every(page)
  local items, cursor = {}, ""
  repeat
    local got, err = self:call(function(token) return page(token, cursor) end)
    if got == nil then return nil, err end
    for _, x in ipairs(got[1]) do items[#items + 1] = x end
    cursor = got[2]
  until cursor == ""
  return items
end

local site, docs, post = liftlog.connect(), docweave.connect(), parcelpost.connect()
local cfg, addresses = {}, {}
for line in io.read("a"):gmatch("[^\n]+") do
  local f = {}
  for x in line:gmatch("%S+") do f[#f + 1] = x end
  if f[1] == "address" then
    if addresses[f[2]] == nil then addresses[f[2]] = f[3] end
  elseif #f > 0 then
    cfg[f[1]] = { table.unpack(f, 2) }
  end
end

local lift, since, prefix = cfg.lift[1], int(cfg.since[1]), cfg.prefix[1]
local account, origin, carrier, service = table.unpack(cfg.post)
local medal = {}
for i, x in ipairs(cfg.medal) do medal[i] = int(x) end
local budget, places = int(cfg.budget[1]), int(cfg.winners[1])
local counts = { shipped = 0, postage = 0, noted = 0 }
local s, me, exercise
local contenders = {}

-- Logs in and finds the club, the lift and the contenders; the line to print
-- when one of them fails, else nil.
local function setup()
  local err
  s, err = Session.new(site, cfg.coach[1], cfg.coach[2])
  if not s then return "coach: " .. kind(err) end
  me = assert(s:call(function(token) return site:@@ll_whoami(«token») end))
  local club, cerr = s:call(function(token) return site:@@ll_club_find(«token, cfg.club[1]») end)
  if not club then return "club: " .. kind(cerr) end
  local found, lerr = s:call(function(token) return site:@@ll_exercise_find(«token, lift») end)
  if not found then return "lift: " .. kind(lerr) end
  exercise = found.id
  local members = assert(s:every(function(token, cursor)
    return site:@@ll_club_members(«token, club.id, cursor, PAGE»)
  end))
  local ids = {}
  for _, m in ipairs(members) do
    if m.athlete ~= me then ids[#ids + 1] = m.athlete end
  end
  for i = 1, #ids, BATCH do
    local chunk = { table.unpack(ids, i, math.min(#ids, i + BATCH - 1)) }
    local got = assert(s:call(function(token) return site:@@ll_athletes_get_many(«token, chunk») end))
    for _, a in ipairs(got) do contenders[#contenders + 1] = a end
  end
  return nil
end

-- The ranked contenders as { athlete, record } pairs, best first, and how
-- many were hidden.
local function ranking()
  local ranked, hidden = {}, 0
  for _, a in ipairs(contenders) do
    local records, err = s:every(function(token, cursor)
      return site:@@ll_records_since(«token, a.id, since, cursor, PAGE»)
    end)
    if records == nil then
      if kind(err) ~= "denied" then error(err, 0) end
      hidden = hidden + 1
    else
      for _, r in ipairs(records) do
        if r.exercise == exercise then ranked[#ranked + 1] = { a, r } end
      end
    end
  end
  table.sort(ranked, function(x, y)
    if x[2].grams ~= y[2].grams then return x[2].grams > y[2].grams end
    if x[2].day ~= y[2].day then return x[2].day < y[2].day end
    return x[1].id < y[1].id
  end)
  return ranked, hidden
end

-- Builds and commits the certificate; returns true, or nil and the failure
-- that ended it.
local function certificate(doc, handle, place, grams)
  for build = 1, TRIES do
    local b, berr = docs:@@dw_begin(«doc»)
    if b == nil then return nil, berr end
    local ok, err = pcall(function()
      must(b:@@dw_attr(«"who", handle»))
      must(b:@@dw_attr(«"place", tostring(place)»))
      must(b:@@dw_attr(«"grams", tostring(grams)»))
      must(b:@@dw_open_section(«"Place " .. place»))
      must(b:@@dw_para(«handle .. " lifted " .. grams .. " g"»))
      must(b:@@dw_close_section())
    end)
    if not ok then
      assert(b:@@dw_abandon())
      if kind(err) ~= "broken" or build == TRIES then return nil, err end
    else
      for attempt = 1, TRIES do
        local done, cerr = b:@@dw_commit()
        if done ~= nil then return true end
        if kind(cerr) ~= "busy" or attempt == TRIES then
          assert(b:@@dw_abandon())
          return nil, cerr
        end
      end
    end
  end
end

-- Quotes and buys the parcel's label; returns it with its price, or nil and
-- why it was given up.
local function buy(parcel)
  local quote, err = post:@@pp_get_quote(«parcel, carrier, service»)
  if quote == nil then return nil, kind(err) end
  local price = assert(post:@@pp_quote_price(«quote»))
  if price > budget then return nil, "dear" end
  local failed = 0
  while true do
    local label, lerr = post:@@pp_buy_label(«quote»)
    if label ~= nil then return label, price end
    local k = kind(lerr)
    if k == "retryable" then
      failed = failed + 1
      if failed == TRIES then return nil, k end
    elseif k == "expired" then
      quote, err = post:@@pp_get_quote(«parcel, carrier, service»)
      if quote == nil then return nil, kind(err) end
    else
      return nil, k
    end
  end
end

local function tracking(label) return assert(post:@@pp_label_tracking(«label»)) end

local function journal(doc, root, key, value) assert(docs:@@dw_set_attr(«doc, root, key, value»)) end

-- The medal's part of the winner's line.
local function ship(doc, root, notes, handle)
  if notes.label then return "sent " .. tracking("L" .. notes.label) end
  local to = addresses[handle]
  if to == nil then return "noaddress" end
  local parcel
  if notes.parcel then
    parcel = "P" .. notes.parcel
    local status, err = post:@@pp_parcel_status(«parcel»)
    if status == nil then
      if kind(err) ~= "not_found" then error(err, 0) end
      status = "cancelled"
    end
    if status == "cancelled" then
      parcel = nil
    elseif status ~= "created" then
      -- The label was bought, but the run stopped before journaling it.
      local label = assert(post:@@pp_parcel_label(«parcel»))
      journal(doc, root, "label", label:sub(2))
      counts.shipped = counts.shipped + 1
      return "shipped " .. tracking(label)
    end
  end
  if parcel == nil then
    local err
    parcel, err = post:@@pp_create_parcel(«account, medal[1], medal[2], medal[3], medal[4]»)
    if parcel == nil then return "unshipped " .. kind(err) end
    journal(doc, root, "parcel", parcel:sub(2))
  end
  local label, detail
  local routed, rerr = post:@@pp_set_route(«parcel, origin, to»)
  if routed == nil then
    detail = kind(rerr)
  else
    label, detail = buy(parcel)
  end
  if label == nil then
    assert(post:@@pp_cancel_parcel(«parcel»))
    assert(docs:@@dw_del_attr(«doc, root, "parcel"»))
    return "unshipped " .. detail
  end
  journal(doc, root, "label", label:sub(2))
  counts.shipped = counts.shipped + 1
  counts.postage = counts.postage + detail
  return "shipped " .. tracking(label)
end

-- The id of a comment of yours with the text on the record, false when there
-- is none, or nil and the error that stopped the search.
local function posted(record, text)
  local comments, err = s:every(function(token, cursor)
    return site:@@ll_comments_list(«token, "record", record, cursor, PAGE»)
  end)
  if comments == nil then return nil, err end
  for _, c in ipairs(comments) do
    if c.author == me and c.text == text then return c.id end
  end
  return false
end

-- The comment's id, or nil and the error that made it fail.
local function post_comment(record, text)
  local id, err = posted(record, text)
  if id ~= false then return id, err end
  for _ = 1, TRIES do
    local cid, perr = s:call(function(token) return site:@@ll_comment_post(«token, "record", record, text») end)
    if cid ~= nil then return cid end
    if kind(perr) ~= "retryable" then return nil, perr end
    -- A lost answer may hide a comment that was posted after all.
    id, err = posted(record, text)
    if id ~= false then return id, err end
    err = perr
  end
  return nil, err
end

-- The comment's part of the winner's line.
local function comment(doc, root, notes, record, text)
  if notes.comment then return "comment " .. notes.comment end
  local id, err = post_comment(record, text)
  if id == nil then return "uncommented " .. kind(err) end
  journal(doc, root, "comment", tostring(id))
  counts.noted = counts.noted + 1
  return "comment " .. id
end

local function winner(place, a, record)
  local doc = prefix .. a.id
  local head = string.format("%s: place %d %d g doc %s", a.handle, place, record.grams, doc)
  local exists, err = docs:@@dw_exists(«doc»)
  if exists == nil then return head .. " " .. kind(err) end
  local made = "kept"
  if not exists then
    local ok, berr = certificate(doc, a.handle, place, record.grams)
    if not ok then return head .. " " .. kind(berr) end
    made = "made"
  end
  local root = assert(docs:@@dw_root(«doc»))
  local notes = {}
  for _, kv in ipairs(assert(docs:@@dw_attrs(«doc, root»))) do notes[kv[1]] = kv[2] end
  if notes.who ~= a.handle then return head .. " taken" end
  local sent = ship(doc, root, notes, a.handle)
  local text = string.format("Place %d in %s: %d g", place, lift, record.grams)
  local note = comment(doc, root, notes, record.id, text)
  return string.format("%s %s %s %s", head, made, sent, note)
end

local function main()
  local failed = setup()
  if failed then return { failed } end
  local ranked, hidden = ranking()
  local out = { string.format("ranked %d hidden %d", #ranked, hidden) }
  local n = math.min(#ranked, places)
  for place = 1, n do
    out[#out + 1] = winner(place, ranked[place][1], ranked[place][2])
  end
  local balance, err = post:@@pp_balance(«account»)
  if balance == nil then balance = kind(err) end
  out[#out + 1] = string.format("awarded %d shipped %d postage %d noted %d balance %s", n, counts.shipped,
    counts.postage, counts.noted, balance)
  return out
end

io.write(table.concat(main(), "\n"), "\n")

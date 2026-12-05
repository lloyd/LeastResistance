local ALL = (1 << 26) - 1

local function code(c)
  return c:byte() - 97
end

local function compile(text)
  local pat, pos = text .. "\0", 1
  local mask, out, eps = {}, {}, {}
  local function at(k) return pat:sub(pos + k, pos + k) end
  local function node(m, o)
    mask[#mask + 1] = m or 0
    out[#mask] = o or 0
    eps[#mask] = {}
    return #mask
  end
  local function link(a, ...)
    for _, b in ipairs({ ... }) do eps[a][#eps[a] + 1] = b end
  end
  local alt

  local function atom()
    local c = at(0)
    pos = pos + 1
    if c == "(" then
      local s, e = alt()
      pos = pos + 1
      return s, e
    end
    local m
    if c == "." then
      m = ALL
    elseif c ~= "[" then
      m = 1 << code(c)
    else
      local neg = at(0) == "^"
      if neg then pos = pos + 1 end
      m = 0
      while at(0) ~= "]" do
        local lo = code(at(0))
        local hi = lo
        if at(1) == "-" then
          hi = code(at(2))
          pos = pos + 2
        end
        pos = pos + 1
        m = m | ((1 << (hi + 1)) - (1 << lo))
      end
      pos = pos + 1
      if neg then m = ALL & ~m end
    end
    local e = node()
    return node(m, e), e
  end

  local function piece()
    local s, e = atom()
    local q = at(0)
    if q == "*" then
      pos = pos + 1
      local s2, e2 = node(), node()
      link(s2, s, e2)
      link(e, s, e2)
      return s2, e2
    elseif q == "+" then
      pos = pos + 1
      local e2 = node()
      link(e, s, e2)
      return s, e2
    elseif q == "?" then
      pos = pos + 1
      local s2 = node()
      link(s2, s, e)
      return s2, e
    end
    return s, e
  end

  local function seq()
    local s = node()
    local e = s
    while at(0) ~= "|" and at(0) ~= ")" and at(0) ~= "\0" do
      local gs, ge = piece()
      link(e, gs)
      e = ge
    end
    return s, e
  end

  alt = function()
    local s, e = seq()
    while at(0) == "|" do
      pos = pos + 1
      local gs, ge = seq()
      local s2, e2 = node(), node()
      link(s2, s, gs)
      link(e, e2)
      link(ge, e2)
      s, e = s2, e2
    end
    return s, e
  end

  local start, accept = alt()
  return { start = start, accept = accept, mask = mask, out = out, eps = eps }
end

local function search(nfa, s)
  local seen, stamp = {}, 0
  for k = 1, #nfa.mask do seen[k] = 0 end
  local function closure(states)
    stamp = stamp + 1
    local list, n = {}, 0
    for _, t in ipairs(states) do
      if seen[t] ~= stamp then
        seen[t] = stamp
        n = n + 1
        list[n] = t
      end
    end
    local k = 1
    while k <= n do
      for _, t in ipairs(nfa.eps[list[k]]) do
        if seen[t] ~= stamp then
          seen[t] = stamp
          n = n + 1
          list[n] = t
        end
      end
      k = k + 1
    end
    return list, seen[nfa.accept] == stamp
  end
  for i = 1, #s + 1 do
    local cur, acc = closure({ nfa.start })
    local best = acc and i or -1
    for j = i, #s do
      if #cur == 0 then break end
      local bit, nxt = 1 << (s:byte(j) - 97), {}
      for _, t in ipairs(cur) do
        if nfa.mask[t] & bit ~= 0 then nxt[#nxt + 1] = nfa.out[t] end
      end
      cur, acc = closure(nxt)
      if acc then best = j + 1 end
    end
    if best >= 0 then return (i - 1) .. " " .. (best - 1) end
  end
  return "none"
end

local res = {}
for _ = 1, tonumber(io.read("l")) do
  local pat, s = io.read("l"), io.read("l")
  res[#res + 1] = search(compile(pat), s)
end
io.write(table.concat(res, "\n"), "\n")

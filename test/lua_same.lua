-- Edge cases of everything lua-fast.sh touches; the output must be the same as with untouched Lua.
local function p(...) print(pcall(...)) end
local mi, ma = math.mininteger, math.maxinteger
local v = {0, 1, -1, 2, 7, mi, ma, 0.0, -0.0, 0.5, -0.5, 1.5, -1.5, 2.0, -3.0, 1e15, -1e15, 4503599627370495.5, 4503599627370496.0, -4503599627370496.0, -4503599627370495.5, 2^53, 2^62, 2^63, -2^63, 1e300, -1e300, 1/0, -1/0, "3", "2.5", "x", true, {}}
for _, f in ipairs{"floor", "ceil", "min", "max"} do
  p(math[f]); p(math[f], nil)
  for _, a in ipairs(v) do if type(a) ~= "table" then p(math[f], a); p(math[f], a, nil); for _, b in ipairs(v) do if type(b) ~= "table" then p(math[f], a, b); p(math[f], a, b, 3) end end end end
  local r = pcall(math[f], 0/0); print(r)
end
for _, a in ipairs{0, 1, 255, 256, 65535, 65536, -1, mi, ma, 3.0, 3.5, "12", "x"} do
  for _, f in ipairs{"<I2", ">I2", "<i2", "I2", "<I2 ", "<I2I2"} do local ok, s = pcall(string.pack, f, a); print(f, a, ok, ok and s:byte(1, -1) or s); ok, s = pcall(string.pack, f, a, 9); print(ok, ok and s:byte(1, -1) or s) end
end
p(string.pack, "<I2"); p(string.pack, 5, 5)
for _, t in ipairs{{}, {1}, {1, 2, 3}, {mi, ma, 0, -5}, {1.5, 2, "a", 2.0, "", 1e100}, {1, {}, 2}, {1, nil, 3}, {true}} do p(table.concat, t); p(table.concat, t, ","); p(table.concat, t, ", ", 2); p(table.concat, t, "x", 1, 2); p(table.concat, t, "-", 1, 5) end
local big = {} for i = 1, 5000 do big[i] = i * 7919 - 9000000 end print(#table.concat(big, ","), table.concat(big, ","):sub(-60))
print(table.concat(setmetatable({}, {__index = function(_, i) return i * 2 end, __len = function() return 6 end}), "|"))
-- the older functions that coopdx has
for _, f in ipairs{"cosh", "sinh", "tanh", "pow", "frexp", "ldexp", "log10", "atan2"} do assert(math[f], f) end
print(math.atan2(1, 2), math.pow(2, 10), math.pow(2.5, 3), math.ldexp(1.5, 4), math.frexp(10), math.log10(1000), bit32.band(12, 10), bit32.arshift(-8, 1))
-- lists
local log = {}
local w = setmetatable({1, 2, 3, nil, 5}, {__index = function(_, k) return "get" .. tostring(k) end, __newindex = function(t, k, x) log[#log + 1] = tostring(k) .. "=" .. tostring(x) rawset(t, k, x) end})
print(w[1], w[4], w[5], w[6], w[0], w[-1], w[mi], w[1.0], w[4.0], w.x) w[2] = 9 w[4] = 8 w[4] = nil w[4] = 7 w[9] = 1 w[2] = nil w[2] = 5 print(table.concat(log, ";"), w[2], w[4])
local t = {} for i = 1, 100 do t[i] = i end for i = 100, 1, -3 do t[i] = nil end print(#t, t[1], t[100], t[99]) for i = 1, 100 do t[i] = t[i] or -i end print(#t, t[1], t[100])
local fz = setmetatable({nil, 2}, {__newindex = {}}) fz[1] = 3 print(rawget(fz, 1), getmetatable(fz).__newindex[1])
local m = {1, 2, 3} m.__index = m; local o = setmetatable({}, m) print(o[2], o[4]) m[2] = nil m[2] = 6 print(o[2]) p(function() local n; return n[1] end) p(function() local n = 5; n[1] = 2 end) p(function() local q = {} q[nil] = 1 end) p(function() local s = "abc"; return s[1] end)
-- the collector must see what is stored in old lists
local old = {} for i = 1, 200 do old[i] = 0 end collectgarbage() for r = 1, 200 do for i = 1, 200 do old[i] = {r, i} end collectgarbage("step", 1) end local ok = true for i = 1, 200 do ok = ok and old[i][1] == 200 and old[i][2] == i end print(ok)

-- comparing numbers of both kinds, and the jumps after them
local cmp = {0, 1, -1, 0.0, -0.0, 0.5, -0.5, 1.0, 2^53, 2^53 + 1, -2^53, 1 << 53, (1 << 53) + 1, -(1 << 53) - 1, (1 << 62) + 1, 2.0^62, 2.0^63, -2.0^63, mi, ma, 1e308, 1/0, -1/0, 0/0}
for i, a in ipairs(cmp) do for j, b in ipairs(cmp) do
  local r = 0 if a < b then r = r + 1 end if a <= b then r = r + 2 end if a > b then r = r + 4 end if not (a >= b) then r = r + 8 end while a < b do r = r + 16 break end print("cmp", i, j, r, a < b, a <= b, a < 0, a <= 1, 0 < b, 1.0 <= b)
end end
local mt = {__lt = function(a, b) return a.v < b.v end, __le = function(a, b) coroutine.yield("le") return a.v <= b.v end}
local A, B = setmetatable({v = 1}, mt), setmetatable({v = 2}, mt)
local co = coroutine.wrap(function() if A <= B then print("less") end if not (B <= A) then print("not less") end for i = 1, 3 do coroutine.yield(i) end return "end" end) for i = 1, 6 do print(co()) end
print(A < B, B < A, pcall(function() return {} < {} end)) print(pcall(function() return 1 < "2" end)) print(pcall(function() return "a" <= 1 end)) print("a" < "b", "b" <= "a")
print(pcall(function() local a = 1
  local b = nil
  return a + b end))
print(select(2, xpcall(function() local t = {} ; for i = 1, 2 do if i > 1 then t.x.y = 1 end end end, function(m) return m .. debug.traceback("", 1):match(":%d+:") end)))
local function deep(n) if n <= 0 then return 0 end return 1 + deep(n - 1) end print(deep(150)) local function tail(n, s) if n < 1 then return s end return tail(n - 1, s + n) end print(tail(30000, 0))
local big = {} for i = 1, 300 do big[i] = "x" .. i end print(#{table.unpack(big)}, (load("local t = {" .. table.concat(big, "=1,") .. "=1} local n = 0 for _ in pairs(t) do n = n + 1 end return n")()))

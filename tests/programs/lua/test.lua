-- Parser, virtual machine, tables, strings, closures, coroutines, metatables, errors and the collector.
local function fib(n) if n < 2 then return n end return fib(n - 1) + fib(n - 2) end
print(fib(20), 7 // 2, 7 % -3, 2 ^ 10, 1 << 40, 10 / 4)
local t = {}
for i = 1, 200 do t[#t + 1] = (i * 7919) % 211 end
table.sort(t, function(a, b) return a > b end)
print(#t, t[1], t[100], t[200], table.concat(t, ",", 1, 8))
print(("the quick brown fox"):gsub("(%w+)", function(w) return w:upper():reverse() end))
print(string.format("%5d|%-6s|%08.3f|%x|%q", 42, "ab", 3.14159, 255, "a\nb"), ("k=v, x=y"):match("(%w+)=(%w+), (%w+)"))
local Point = {}
Point.__index = Point
Point.__add = function(a, b) return setmetatable({x = a.x + b.x}, Point) end
Point.__tostring = function(p) return "P" .. p.x end
print(tostring(setmetatable({x = 1}, Point) + setmetatable({x = 2}, Point)))
local gen = coroutine.wrap(function(...) for _, v in ipairs({...}) do coroutine.yield(v * 2) end return "end" end)
print(gen(1, 2, 3), gen(), gen(), gen())
print((pcall(function() error({code = 7}) end)), select(2, pcall(error, "oops")), select("#", nil, nil))
local weak = setmetatable({}, {__mode = "k"})
for i = 1, 1000 do weak[{}] = i end
collectgarbage()
print(next(weak), utf8.char(228, 8364, 128512), utf8.len("äöü"), math.type(1), math.type(1.0), load("return 6 * 7")())

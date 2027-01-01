local r = {}
for i = 1, 16 do
  r[i] = wrk.format("GET", "/plaintext")
end
local req = table.concat(r)
request = function()
  return req
end

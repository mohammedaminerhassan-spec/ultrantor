-- HTTP/1.1 Pipelining script for wrk (default depth 16)
init = function(args)
   local path = args[1] or "/plaintext"
   local req = wrk.format("GET", path)
   local r = {}
   local depth = tonumber(args[2] or "16")
   assert(depth and depth >= 1 and depth <= 256 and depth == math.floor(depth))
   for i = 1, depth do
      r[i] = req
   end
   req_batch = table.concat(r)
end

request = function()
   return req_batch
end

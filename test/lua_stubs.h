static const char *kStubs =
    "io=nil os=nil package=nil require=nil debug=nil dofile=nil loadfile=nil load=nil local m={} local stub=setmetatable({},m) "
    "m.__index=function(t,k) return stub end m.__newindex=function() end m.__call=function() return stub end "
    "for _,k in ipairs{'__add','__sub','__mul','__div','__mod','__pow','__unm','__idiv','__band','__bor','__bxor','__shl','__shr','__bnot'} do m[k]=function() return 0 end end "
    "m.__concat=function() return 'x' end m.__len=function() return 0 end m.__lt=function() return false end m.__le=function() return false end m.__pairs=function() return function() end end "
    "setmetatable(_G,{__index=function(t,k) return stub end}) print=function() end collectgarbage=nil";

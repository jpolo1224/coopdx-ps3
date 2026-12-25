#include <stdbool.h>
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
static lua_State *gLuaState;
#include "../game/ps3/lua_census.h"
int main(void) {
    lua_State *L = gLuaState = luaL_newstate(); luaL_openlibs(L);
    if (luaL_dostring(L, "local rays = {} shown = { small = { 1, 2 } } shown.me = shown for i = 1, 40000 do rays[i] = { a = 1, hit = { x = i, y = 2, z = 3 } } end "
        "local deep = {} local d = deep for i = 1, 500 do d.n = {} d = d.n end "
        "local byname = {} for i = 1, 3000 do byname['k' .. i] = i end mod = { state = { log = byname } } "
        "keep = function() return rays, deep end")) { puts(lua_tostring(L, -1)); return 1; }
    int top = lua_gettop(L), kb = lua_gc(L, LUA_GCCOUNT, 0);
    smlua_census(1);
    if (luaL_dostring(L, "local r = {} for i = 1, 5000 do r[i] = { i } end grown = { here = r }")) { puts(lua_tostring(L, -1)); return 1; }
    kb = lua_gc(L, LUA_GCCOUNT, 0);
    smlua_census(0);
    if (lua_gettop(L) != top || lua_gc(L, LUA_GCCOUNT, 0) > kb + 64) { puts("FAIL: left something behind"); return 1; }
    if (luaL_dostring(L, "assert(shown.small[2] == 2 and mod.state.log.k3000 == 3000 and #keep() == 40000)")) { puts(lua_tostring(L, -1)); return 1; }
    lua_close(L); return 0;
}

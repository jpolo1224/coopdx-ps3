// The table of what scripts touched must let go of what no script holds, and keep what one does
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
int main(void) {
    int bad = 0, cache; lua_State* L = luaL_newstate(); luaL_openlibs(L);
#define gSmLuaCObjects cache
#define gSmLuaCPointers other
    int other;
#include "cache.inc"
    lua_newtable(L); lua_setglobal(L, "kept");
    for (int i = 1; i <= 300000; i++) {
        lua_rawgeti(L, LUA_REGISTRYINDEX, cache); lua_pushinteger(L, i * 977LL); *(int*) lua_newuserdata(L, 32) = i;
        if (i % 1000 == 0) { lua_getglobal(L, "kept"); lua_pushvalue(L, -2); lua_seti(L, -2, i / 1000); lua_pop(L, 1); }
        lua_settable(L, -3); lua_pop(L, 1);
    }
    lua_gc(L, LUA_GCCOLLECT, 0);
    int left = 0; lua_rawgeti(L, LUA_REGISTRYINDEX, cache);
    for (lua_pushnil(L); lua_next(L, -2); lua_pop(L, 1)) { left++; }
    for (int k = 1; k <= 300; k++) { // the very same one comes back, so it still works as a table's key
        lua_getglobal(L, "kept"); lua_geti(L, -1, k); lua_pushinteger(L, k * 977000LL); lua_gettable(L, -4);
        if (!lua_rawequal(L, -1, -2)) { bad = 1; } lua_pop(L, 3);
    }
    printf("300000 touched, 300 held: %d left, %d KB\n", left, lua_gc(L, LUA_GCCOUNT, 0));
    if (left != 300 || bad || lua_gettop(L) != 1) { puts("FAIL"); return 1; } puts("PASS"); return 0;
}

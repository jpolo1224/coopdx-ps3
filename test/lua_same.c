// Prints a checksum of everything a script registers, for comparing two builds of Lua on a computer.
#include <stdio.h>
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
static unsigned long sSum; static int sCount;
static void add(lua_State *L, int i, int depth) {
    size_t n; const char *s;
    switch (lua_type(L, i)) {
        case LUA_TNUMBER: case LUA_TSTRING: lua_pushvalue(L, i); s = lua_tolstring(L, -1, &n); while (n--) sSum = sSum * 1000003 + (unsigned char) *s++; lua_pop(L, 1); break;
        case LUA_TTABLE: if (depth < 3) for (int k = 1, e = lua_rawlen(L, i); k <= e; k++) { lua_rawgeti(L, i, k); add(L, lua_gettop(L), depth + 1); lua_pop(L, 1); } break;
        default: sSum = sSum * 31 + lua_type(L, i);
    }
}
static int reg(lua_State *L) { sCount++; sSum = 0; for (int i = 1; i <= lua_gettop(L); i++) add(L, i, 0); printf("%s %016lx\n", lua_tostring(L, 1), sSum); return 0; }
#include "lua_stubs.h"
int main(int c, char **v) {
    lua_State *L = luaL_newstate(); luaL_openlibs(L);
    if (c > 2) { if (luaL_dofile(L, v[1])) printf("error %s\n", lua_tostring(L, -1)); return 0; }
    luaL_dostring(L, kStubs); lua_register(L, "smlua_anim_util_register_animation", reg);
    int r = luaL_dofile(L, v[1]);
    printf("%d registered, %s\n", sCount, r ? lua_tostring(L, -1) : "ok"); return r;
}

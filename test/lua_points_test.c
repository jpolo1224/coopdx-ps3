// Points as light userdata with functions for their fields, like the game's; see game/ps3/lua_points.h
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
struct P { float at[3]; unsigned short flag; short tex[2]; unsigned char color[4]; };
static struct P sP[64]; static int sCalls;
static int field(const char *k) { const char *all = "xyzrgba", *f = strlen(k) == 1 ? strchr(all, *k) : NULL; return f ? f - all : !strcmp(k, "flag") ? 7 : -1; }
static int get(lua_State *L) {
    struct P *p = lua_touserdata(L, 1); int f = field(luaL_checkstring(L, 2)); sCalls++;
    if (f < 0) return luaL_error(L, "no field %s", lua_tostring(L, 2));
    if (f < 3) lua_pushnumber(L, p->at[f]); else lua_pushinteger(L, f == 7 ? p->flag : p->color[f - 3]);
    return 1;
}
static int set(lua_State *L) {
    struct P *p = lua_touserdata(L, 1); int f = field(luaL_checkstring(L, 2)); sCalls++;
    if (f < 0) return luaL_error(L, "no field %s", lua_tostring(L, 2));
    if (lua_type(L, 3) == LUA_TBOOLEAN) { lua_pushinteger(L, lua_toboolean(L, 3)); lua_replace(L, 3); }
    if (lua_type(L, 3) != LUA_TNUMBER) return luaL_error(L, "not a number");
    lua_Integer n = lua_tointeger(L, 3); if (!n) n = (lua_Integer) lua_tonumber(L, 3);
    if (f < 3) p->at[f] = lua_tonumber(L, 3); else if (f == 7) p->flag = n; else p->color[f - 3] = n;
    return 0;
}
static int point(lua_State *L) { lua_pushlightuserdata(L, &sP[luaL_checkinteger(L, 1)]); return 1; }
int main(void) {
    lua_State *L = luaL_newstate(); luaL_openlibs(L); lua_register(L, "point", point);
    lua_pushlightuserdata(L, NULL); lua_newtable(L);
    lua_pushcfunction(L, get); lua_setfield(L, -2, "__index"); lua_pushcfunction(L, set); lua_setfield(L, -2, "__newindex");
    // without a metatable it is an error, as always
    luaL_dostring(L, "print(pcall(function() return point(1).x end)) print(pcall(function() point(1).x = 1 end))");
    lua_setmetatable(L, -2); lua_pop(L, 1);
    if (luaL_dostring(L, "local v = { 0, 1, -1, 255, 256, 300, -5, 0.5, -0.5, 2.5, 254.99, 255.5, -3.7, 1e8, 16777217, 1 / 3, true, false, 'a', '7', {}, 1 << 40, 123456.789 }\n"
        "local n = 0 for _, k in ipairs{ 'x', 'y', 'z', 'r', 'g', 'b', 'a', 'flag', 'q', 'xy', 5 } do for _, x in ipairs(v) do n = n % 63 + 1 local p = point(n)\n"
        "local ok, e = pcall(function() p[k] = x end) local ok2, r = pcall(function() return p[k] end) print(k, tostring(x):sub(1, 5), ok, ok2, ok2 and r, ok2 and math.type(r), p.x, p.a) end end\n"
        "local p = point(3) p.x, p.y, p.z, p.r, p.g, p.b, p.a = 1.25, -2, 3e4, 1, 2, 3, 4 print(p.x + p.y * p.z, p.r, p.g, p.b, p.a, p.x // 1)\n"
        "for _, k in ipairs{ 'x', 'r' } do local s = 0 for i = 0, 63 do s = s + point(i)[k] end print(k, s) end")) { puts(lua_tostring(L, -1)); return 1; }
    for (int i = 0; i < 64; i++) { const unsigned char *b = (const unsigned char *) &sP[i]; float f[3]; memcpy(f, b, 12); printf("%g %g %g %u %d %d %d %d\n", f[0], f[1], f[2], sP[i].flag, sP[i].color[0], sP[i].color[1], sP[i].color[2], sP[i].color[3]); }
    clock_t t = clock(); sCalls = 0;
    luaL_dostring(L, "local P = {} for i = 1, 60 do P[i] = point(i) end for j = 1, 5000 do for i = 1, 60 do local v = P[i] v.x, v.y, v.z, v.r, v.g, v.b, v.a = i, j, 0, 1, 2, 3, 4 end end");
    printf("time: %d ms, %d calls\n", (int) ((clock() - t) * 1000 / CLOCKS_PER_SEC), sCalls);
    return 0;
}

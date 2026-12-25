#include <stdio.h>
#include <string.h>
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
#include "../game/ps3/lua_lists.h"
static uint16_t sNumbers[4096]; static uint32_t sCount;
static int give(lua_State *L) { lua_list_restore(L, 1); sCount = lua_rawlen(L, 1); for (uint32_t i = 0; i < sCount; i++) { lua_rawgeti(L, 1, i + 1); sNumbers[i] = lua_tointeger(L, -1); lua_pop(L, 1); } lua_list_replace(L, 1, sNumbers, sCount); return 0; }
static int swapped(lua_State *L) { uint32_t n; lua_pushboolean(L, lua_list_numbers(L, 1, &n) != NULL); return 1; }
int main(void) {
    lua_State *L = luaL_newstate(); luaL_openlibs(L); lua_register(L, "give", give); lua_register(L, "swapped", swapped);
    if (luaL_dostring(L, "local function made(n) local t = {} for i = 1, n do t[i] = i * 37 % 65536 end return t end\n"
        "local function same(t, n) assert(#t == n) for i = 1, n do assert(t[i] == i * 37 % 65536) end assert(t[0] == nil and t[n + 1] == nil and t.x == nil and t['1'] == nil and t[1.0] == 37 and t[1.5] == nil) end\n"
        "local t = made(4000) collectgarbage() local was = collectgarbage('count') give(t) collectgarbage() local is = collectgarbage('count') assert(swapped(t)) same(t, 4000) print('KB', was, is) assert(was - is > 60)\n"
        "give(t) assert(swapped(t)) same(t, 4000)\n"                                       // handed over twice
        "local n = 0 for i, v in ipairs(t) do n = n + 1 assert(v == i * 37 % 65536) end assert(n == 4000 and swapped(t))\n"
        "t[5] = 1 assert(not swapped(t) and t[5] == 1 and t[4] == 148 and #t == 4000) t[5] = nil assert(t[5] == nil)\n"
        "t = made(1000) give(t) n = 0 for k, v in pairs(t) do n = n + 1 assert(v == k * 37 % 65536) end assert(n == 1000 and not swapped(t))\n"
        "t = made(1000) give(t) t[#t + 1] = 9 assert(#t == 1001 and t[1001] == 9 and t[1000] == 37000)\n"
        "t = made(1000) give(t) assert(table.remove(t) == 37000 and #t == 999) t = made(600) give(t) assert(select('#', table.unpack(t)) == 600)\n"
        "t = made(100) give(t) assert(not swapped(t)) same(t, 100)\n"                       // short
        "t = made(1000) t.name = 1 give(t) assert(not swapped(t) and t.name == 1)\n"        // something else in it
        "t = made(1000) t[7] = -1 give(t) assert(not swapped(t) and t[7] == -1) t = made(1000) t[7] = 2.5 give(t) assert(not swapped(t) and t[7] == 2.5)\n"
        "t = setmetatable(made(1000), {}) give(t) assert(not swapped(t))")) { printf("FAIL %s\n", lua_tostring(L, -1)); return 1; }
    printf("top %d\nPASS\n", lua_gettop(L)); lua_close(L); return 0;
}

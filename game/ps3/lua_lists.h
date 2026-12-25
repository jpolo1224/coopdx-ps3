// Lists of whole numbers from 0 to 65535 that the game keeps a copy of. The script's list is emptied and gets a
// metatable that reads the copy, which must stay for as long as the scripts do. Setting anything in it, going
// through it with pairs, or handing it over again puts the numbers back first.
#include <stdint.h>
#define LUA_LIST_SMALL 512 // shorter ones stay as they are

static const char sLuaListMark = 0;

// The list at an index of the stack, if it is one of these: its numbers
static const uint16_t *lua_list_numbers(lua_State *L, int at, uint32_t *count) {
    const uint16_t *numbers = NULL;
    if (lua_type(L, at) != LUA_TTABLE || !lua_getmetatable(L, at)) { return NULL; }
    if (lua_rawgetp(L, -1, &sLuaListMark) == LUA_TLIGHTUSERDATA) {
        numbers = lua_touserdata(L, -1);
        lua_rawgeti(L, -2, 1);
        *count = (uint32_t) lua_tointeger(L, -1);
        lua_pop(L, 1);
    }
    lua_pop(L, 2);
    return numbers;
}

static void lua_list_restore(lua_State *L, int at) {
    uint32_t count = 0;
    const uint16_t *numbers = lua_list_numbers(L, at, &count);
    if (!numbers) { return; }
    at = lua_absindex(L, at);
    lua_pushnil(L);
    lua_setmetatable(L, at);
    for (uint32_t i = count; i > 0; i--) { // from the end: the first ones find the room made
        lua_pushinteger(L, numbers[i - 1]);
        lua_rawseti(L, at, i);
    }
}

static int lua_list_get(lua_State *L) { // (list, key), with the numbers and how many
    int whole = 0;
    lua_Integer i = lua_tointegerx(L, 2, &whole);
    if (!whole || lua_type(L, 2) != LUA_TNUMBER || i < 1 || i > lua_tointeger(L, lua_upvalueindex(2))) { return 0; }
    lua_pushinteger(L, ((const uint16_t *) lua_touserdata(L, lua_upvalueindex(1)))[i - 1]);
    return 1;
}
static int lua_list_length(lua_State *L) { lua_pushvalue(L, lua_upvalueindex(1)); return 1; }
static int lua_list_set(lua_State *L) {
    lua_list_restore(L, 1);
    lua_settop(L, 3);
    lua_rawset(L, 1);
    return 0;
}
static int lua_list_pairs(lua_State *L) {
    lua_list_restore(L, 1);
    lua_getglobal(L, "next");
    lua_pushvalue(L, 1);
    lua_pushnil(L);
    return 3;
}

static void lua_list_replace(lua_State *L, int at, const uint16_t *numbers, uint32_t count) {
    if (count < LUA_LIST_SMALL || lua_type(L, at) != LUA_TTABLE || lua_rawlen(L, at) != count) { return; }
    if (lua_getmetatable(L, at)) { lua_pop(L, 1); return; }
    // only if it holds exactly these numbers and nothing else
    uint32_t entries = 0;
    for (lua_pushnil(L); lua_next(L, at); lua_pop(L, 1)) {
        lua_Integer i = lua_isinteger(L, -2) ? lua_tointeger(L, -2) : 0;
        if (i < 1 || i > count || !lua_isinteger(L, -1) || lua_tointeger(L, -1) != numbers[i - 1]) { lua_pop(L, 2); return; }
        entries++;
    }
    if (entries != count) { return; }
    for (uint32_t i = 1; i <= count; i++) { lua_pushnil(L); lua_rawseti(L, at, i); }
    // Lua gives the room back when a new key finds none
    lua_pushboolean(L, 1); lua_rawsetp(L, at, &sLuaListMark);
    lua_pushnil(L); lua_rawsetp(L, at, &sLuaListMark);

    lua_createtable(L, 1, 5);
    lua_pushinteger(L, count); lua_rawseti(L, -2, 1);
    lua_pushlightuserdata(L, (void *) numbers); lua_rawsetp(L, -2, &sLuaListMark);
    lua_pushlightuserdata(L, (void *) numbers); lua_pushinteger(L, count); lua_pushcclosure(L, lua_list_get, 2); lua_setfield(L, -2, "__index");
    lua_pushinteger(L, count); lua_pushcclosure(L, lua_list_length, 1); lua_setfield(L, -2, "__len");
    lua_pushcfunction(L, lua_list_set); lua_setfield(L, -2, "__newindex");
    lua_pushcfunction(L, lua_list_pairs); lua_setfield(L, -2, "__pairs");
    lua_setmetatable(L, at);
}

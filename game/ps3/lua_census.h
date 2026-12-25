// Which lists of the mods have grown big, and where they are. Goes through everything the scripts can reach, by
// name: a mod's variables, tables in tables, and what its functions hold on to. Takes a moment, so it runs once in
// a lobby, when memory gets low.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CENSUS_SEEN (1u << 18)
#define CENSUS_BIG 1500
static uint32_t *sSeen, sSeenCount;
static char sWay[256];
static int sTold;

static bool census_new(const void *p) {
    uint32_t v = (uint32_t) ((uintptr_t) p >> 3), at = v * 2654435761u >> 14;
    while (sSeen[at]) { if (sSeen[at] == v) { return false; } at = (at + 1) & (CENSUS_SEEN - 1); }
    if (sSeenCount > CENSUS_SEEN / 4 * 3) { return false; }
    sSeen[at] = v; sSeenCount++;
    return true;
}

static size_t census_step(size_t at, const char *name) {
    if (at < sizeof(sWay)) { snprintf(sWay + at, sizeof(sWay) - at, "/%.60s", name); }
    return at + strlen(sWay + (at < sizeof(sWay) ? at : 0));
}

// What is on top of the stack stays there. Gives back how many entries there are in all of it.
static uint32_t census_walk(lua_State *L, size_t way, int depth) {
    int type = lua_type(L, -1);
    if ((type != LUA_TTABLE && type != LUA_TFUNCTION) || depth > 60 || !lua_checkstack(L, 8)) { return 0; }
    if (!census_new(lua_topointer(L, -1))) { return 0; }
    uint32_t own = 0, all = 0, most = 0;
    if (type == LUA_TTABLE) {
        for (lua_pushnil(L); lua_next(L, -2); lua_pop(L, 1)) {
            own++;
            int is = lua_type(L, -1);
            if (is != LUA_TTABLE && is != LUA_TFUNCTION) { continue; }
            char name[64];
            if (lua_type(L, -2) == LUA_TSTRING) { snprintf(name, sizeof(name), "%s", lua_tostring(L, -2)); }
            else if (lua_isinteger(L, -2)) { snprintf(name, sizeof(name), "%lld", (long long) lua_tointeger(L, -2)); }
            else { snprintf(name, sizeof(name), "(%s)", luaL_typename(L, -2)); }
            if (depth == 0 && is == LUA_TFUNCTION) {
                lua_Debug info;
                lua_pushvalue(L, -1);
                if (lua_getinfo(L, ">S", &info)) {
                    size_t n = strlen(info.source);
                    snprintf(name, sizeof(name), "%s:%d", info.source + (n > 45 ? n - 45 : 0), info.linedefined);
                }
            }
            uint32_t under = census_walk(L, census_step(way, name), depth + 1);
            all += under;
            if (under > most) { most = under; }
        }
    } else {
        const char *name;
        for (int i = 1; (name = lua_getupvalue(L, -1, i)); i++) {
            uint32_t under = census_walk(L, census_step(way, name), depth + 1);
            all += under;
            if (under > most) { most = under; }
            lua_pop(L, 1);
        }
    }
    all += own;
    if (way < sizeof(sWay)) { sWay[way] = 0; }
    // the place itself, not everything above it
    if (all >= CENSUS_BIG && most < all / 4 * 3 && sTold < 25) {
        printf("scripts hold: %u entries, %u of them right there, in %s\n", all, own, sWay);
        sTold++;
    }
    return all;
}

void smlua_census(void) {
    lua_State *L = gLuaState;
    if (!L) { return; }
    sSeen = calloc(CENSUS_SEEN, sizeof(uint32_t));
    if (!sSeen) { return; }
    sSeenCount = 0; sTold = 0; sWay[0] = 0;
    int top = lua_gettop(L);
    lua_pushvalue(L, LUA_REGISTRYINDEX);
    uint32_t all = census_walk(L, 0, 0);
    lua_settop(L, top);
    printf("scripts hold: %u entries in %u tables and functions%s\n", all, sSeenCount, sSeenCount > CENSUS_SEEN / 4 * 3 ? ", and more" : "");
    free(sSeen);
    sSeen = NULL;
}

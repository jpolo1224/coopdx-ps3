// Which lists of the mods have grown big, and where they are. Goes through everything the scripts can reach, by
// name: a mod's variables, tables in tables, and what its functions hold on to. Takes a moment, so it runs only once
// the mods are loaded, to remember what they start with, and once in a lobby when memory gets low.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CENSUS_SEEN (1u << 18)
#define CENSUS_PLACES 400
#define CENSUS_TOLD 25
#define CENSUS_BIG (24 * 1024)
struct CensusPlace { uint32_t way, bytes, tables, own, was; char name[176]; };
struct CensusStart { uint32_t way, bytes; };
static uint32_t *sSeen, sSeenCount;
static char sWay[256];
static struct CensusPlace *sPlaces;
static struct CensusStart sStart[CENSUS_PLACES];
static int sPlaceCount, sStartCount;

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

// Keeps the biggest places. With no room, the smallest one goes.
static void census_keep(uint32_t bytes, uint32_t tables, uint32_t own) {
    int at = sPlaceCount;
    if (at == CENSUS_PLACES) {
        at = 0;
        for (int i = 1; i < CENSUS_PLACES; i++) { if (sPlaces[i].bytes < sPlaces[at].bytes) { at = i; } }
        if (sPlaces[at].bytes >= bytes) { return; }
    } else { sPlaceCount++; }
    struct CensusPlace *p = &sPlaces[at];
    uint32_t way = 2166136261u;
    for (const char *c = sWay; *c; c++) { way = (way ^ (uint8_t) *c) * 16777619u; }
    size_t length = strlen(sWay);
    *p = (struct CensusPlace) { way, bytes, tables, own, 0, "" };
    snprintf(p->name, sizeof(p->name), "%s", sWay + (length < sizeof(p->name) ? 0 : length - sizeof(p->name) + 1));
}

// What is on top of the stack stays there. Gives back about how many bytes there are in all of it.
static uint32_t census_walk(lua_State *L, size_t way, int depth) {
    int type = lua_type(L, -1);
    if ((type != LUA_TTABLE && type != LUA_TFUNCTION) || depth > 60 || !lua_checkstack(L, 8)) { return 0; }
    if (!census_new(lua_topointer(L, -1))) { return 0; }
    uint32_t own = 0, all = 64, most = 0, before = sSeenCount;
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
        uint32_t row = lua_rawlen(L, -1);
        if (row > own) { row = own; }
        all += row * 16 + (own - row) * 32;
    } else {
        const char *name;
        for (int i = 1; (name = lua_getupvalue(L, -1, i)); i++) {
            uint32_t under = census_walk(L, census_step(way, name), depth + 1);
            all += under + 8;
            if (under > most) { most = under; }
            lua_pop(L, 1);
        }
    }
    if (way < sizeof(sWay)) { sWay[way] = 0; }
    // the place itself, not everything above it
    if (all >= CENSUS_BIG && most < all / 4 * 3) { census_keep(all, sSeenCount - before + 1, own); }
    return all;
}

static int census_order(const void *a, const void *b) {
    const struct CensusPlace *x = a, *y = b;
    int64_t more = ((int64_t) y->bytes - y->was) - ((int64_t) x->bytes - x->was);
    return more > 0 ? 1 : more < 0 ? -1 : 0;
}

// start: only remembers. Otherwise names the places that have grown the most since.
void smlua_census(int start) {
    lua_State *L = gLuaState;
    if (!L) { return; }
    sSeen = calloc(CENSUS_SEEN, sizeof(uint32_t));
    sPlaces = malloc(CENSUS_PLACES * sizeof(struct CensusPlace));
    if (!sSeen || !sPlaces) { free(sSeen); free(sPlaces); return; }
    sSeenCount = 0; sPlaceCount = 0; sWay[0] = 0;
    int top = lua_gettop(L);
    lua_pushvalue(L, LUA_REGISTRYINDEX);
    uint32_t all = census_walk(L, 0, 0);
    lua_settop(L, top);
    printf("scripts hold: about %u KB in %u tables and functions%s%s\n", all >> 10, sSeenCount, sSeenCount > CENSUS_SEEN / 4 * 3 ? ", and more" : "", start ? ", to start with" : "");
    if (start) {
        sStartCount = sPlaceCount;
        for (int i = 0; i < sPlaceCount; i++) { sStart[i] = (struct CensusStart) { sPlaces[i].way, sPlaces[i].bytes }; }
    } else {
        for (int i = 0; i < sPlaceCount; i++) {
            for (int j = 0; j < sStartCount; j++) { if (sStart[j].way == sPlaces[i].way) { sPlaces[i].was = sStart[j].bytes; } }
        }
        qsort(sPlaces, sPlaceCount, sizeof(struct CensusPlace), census_order);
        for (int i = 0; i < sPlaceCount && i < CENSUS_TOLD; i++) {
            struct CensusPlace *p = &sPlaces[i];
            printf("scripts hold: %u KB, was %u, in %u tables, %u entries right there: %s\n", p->bytes >> 10, p->was >> 10, p->tables, p->own, p->name);
        }
    }
    free(sSeen); free(sPlaces);
    sSeen = NULL; sPlaces = NULL;
}

// A mod that fails all the time must not slow the others down: the game's own smlua_pcall and message limiter
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
typedef uint32_t u32; typedef uint8_t u8; typedef float f32;
#define UNUSED __attribute__((unused))
static f32 sNow = 0; static f32 clock_elapsed(void) { return sNow; }
static bool gSmLuaConvertSuccess; static int sShown, sTraces;
u32 gSmLuaLogged; bool smlua_log_this(const char* text);
#define LOG_LUA(...) { char t[256]; snprintf(t, 256, __VA_ARGS__); if (smlua_log_this(t)) { sShown++; } }
static void smlua_logline(void) { sTraces++; }
static void smlua_dump_stack(void) {}
#include "pcall.inc"
static double ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static double calls(lua_State* L, int ref, int n) {
    double was = ms();
    for (int i = 0; i < n; i++) { lua_rawgeti(L, LUA_REGISTRYINDEX, ref); lua_pushinteger(L, i); smlua_pcall(L, 1, 0, 0); }
    return ms() - was;
}
#define CHECK(x) if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); bad = 1; }
int main(void) {
    int bad = 0; lua_State* L = luaL_newstate(); luaL_openlibs(L);
    luaL_dostring(L, "return function(a, b) return a + b, a * b end"); int sum = luaL_ref(L, LUA_REGISTRYINDEX);
    luaL_dostring(L, "return function(o) return missing & 1 end"); int fails = luaL_ref(L, LUA_REGISTRYINDEX);
    luaL_dostring(L, "return function(a) end"); int fine = luaL_ref(L, LUA_REGISTRYINDEX);
    lua_pushstring(L, "below");
    lua_rawgeti(L, LUA_REGISTRYINDEX, sum); lua_pushinteger(L, 6); lua_pushinteger(L, 7);
    CHECK(smlua_pcall(L, 2, 2, 0) == LUA_OK); CHECK(lua_gettop(L) == 3);
    CHECK(lua_tointeger(L, 2) == 13); CHECK(lua_tointeger(L, 3) == 42); CHECK(!strcmp(lua_tostring(L, 1), "below"));
    lua_settop(L, 0); lua_checkstack(L, 5000);
    double before = calls(L, fine, 200000);
    for (int i = 0; i < 3900; i++) { sNow = i / 30.f; lua_rawgeti(L, LUA_REGISTRYINDEX, fails); lua_pushinteger(L, i); CHECK(smlua_pcall(L, 1, 0, 0) != LUA_OK); }
    printf("3900 failures in 130 s: %d messages, %d traces, %d values left\n", sShown, sTraces, lua_gettop(L));
    if (lua_gettop(L) != 3900) { bad = 1; } // the callers' part; what matters is that they cost nothing
#ifndef BEFORE
    CHECK(sShown == 13); CHECK(sTraces == 13);
#endif
    double after = calls(L, fine, 200000);
    printf("200000 calls: %.0f ms before the failures, %.0f ms after them\n", before, after);
#ifndef BEFORE
    CHECK(after < before * 2 + 5);
    for (int i = 0; i < 200; i++) { char t[32]; sNow += .01f; snprintf(t, 32, "message %d", i); CHECK(smlua_log_this(t)); }
    CHECK(!smlua_log_this("message 199")); CHECK(smlua_log_this("message 1"));
#endif
    if (!bad) { puts("PASS"); } return bad;
}

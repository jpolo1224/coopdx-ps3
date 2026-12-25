// A point of a model, as the scripts have it: its address (see smlua_cobject_at). Mods that draw their own effects
// set seven numbers for each of thousands of points in a picture. These do what smlua__get_field and
// smlua__set_field do for x, y, z and the color, right inside the script engine. Included into lvm.c.
#ifndef LUA_POINTS_H
#define LUA_POINTS_H
struct LuaPoint { float at[3]; unsigned short flag; short tex[2]; unsigned char color[4]; };

static inline int lua_point_field(const TString *key) { // 0 to 2: x, y, z; 3 to 6: r, g, b, a
  if (key->shrlen != 1) return -1;
  switch (*getstr(key)) {
    case 'x': return 0; case 'y': return 1; case 'z': return 2;
    case 'r': return 3; case 'g': return 4; case 'b': return 5; case 'a': return 6;
    default: return -1;
  }
}

static inline int lua_point_set(lua_State *L, const TValue *point, const TValue *key, const TValue *value) {
  struct LuaPoint *p = (struct LuaPoint *) pvalue(point);
  int f;
  if (!ttisshrstring(key) || !p || !G(L)->mt[LUA_TLIGHTUSERDATA] || (f = lua_point_field(tsvalue(key))) < 0) return 0;
  if (f < 3) {
    if (ttisfloat(value)) p->at[f] = (float) fltvalue(value);
    else if (ttisinteger(value)) p->at[f] = (float) (lua_Number) ivalue(value);
    else return 0;
  } else {
    if (ttisinteger(value)) p->color[f - 3] = (unsigned char) ivalue(value);
    else if (ttisfloat(value) && fltvalue(value) > -1e9 && fltvalue(value) < 1e9) p->color[f - 3] = (unsigned char) (lua_Integer) fltvalue(value);
    else return 0;
  }
  return 1;
}

static inline int lua_point_get(lua_State *L, const TValue *point, const TValue *key, TValue *to) {
  const struct LuaPoint *p = (const struct LuaPoint *) pvalue(point);
  int f;
  if (!ttisshrstring(key) || !p || !G(L)->mt[LUA_TLIGHTUSERDATA] || (f = lua_point_field(tsvalue(key))) < 0) return 0;
  if (f < 3) { lua_Number n = p->at[f]; setfltvalue(to, n); }
  else { lua_Integer n = p->color[f - 3]; setivalue(to, n); }
  return 1;
}
#endif

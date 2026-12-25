#!/bin/bash
# lua-fast.sh <folder of Lua 5.3.5's sources> <folder of lua_numbers.h>: the same results in less time.
set -e
python3 - "$1" "$2" <<'P'
import sys
def edit(name, *pairs):
    s = open(sys.argv[1] + "/" + name).read()
    for old, new in pairs:
        assert s.count(old) == 1, (name, s.count(old), old)
        s = s.replace(old, new)
    open(sys.argv[1] + "/" + name, "w").write(s)
# t[i] with a whole number inside the array: no calls. Setting does what luaV_finishset does for such a slot.
# and a field of a point (lua_points.h)
edit("lvm.c",
 ('#include "lvm.h"\n', '#include "lvm.h"\n#include "lua_points.h"\n'),
 ("""        TValue *rc = RKC(i);
        gettableProtected(L, rb, rc, ra);
""", """        TValue *rc = RKC(i);
        if (ttisinteger(rc) && ttistable(rb)) {
          Table *h = hvalue(rb);
          lua_Unsigned n = l_castS2U(ivalue(rc)) - 1;
          if (n < h->sizearray && !ttisnil(&h->array[n])) { setobj2s(L, ra, &h->array[n]); vmbreak; }
        }
        else if (ttislightuserdata(rb) && lua_point_get(L, rb, rc, ra)) { vmbreak; }
        gettableProtected(L, rb, rc, ra);
"""),
 ("        settableProtected(L, ra, rb, rc);\n", """        if (ttisinteger(rb) && ttistable(ra)) {
          Table *h = hvalue(ra);
          lua_Unsigned n = l_castS2U(ivalue(rb)) - 1;
          if (n < h->sizearray && (h->metatable == NULL || !ttisnil(&h->array[n]))) {
            invalidateTMcache(h);
            luaC_barrierback(L, h, rc);
            setobj2t(L, &h->array[n], rc);
            vmbreak;
          }
        }
        else if (ttislightuserdata(ra) && lua_point_set(L, ra, rb, rc)) { vmbreak; }
        settableProtected(L, ra, rb, rc);
"""))
# min and max of two whole numbers; floor and ceil of ordinary numbers
s = open(sys.argv[1] + "/lmathlib.c").read()
s = s.replace('#include "lualib.h"\n', '#include "lualib.h"\n#include "lobject.h"\n#include "lstate.h"\n', 1)
for f, c in (("min", "<"), ("max", ">")):
    old = "static int math_%s (lua_State *L) {\n" % f; assert s.count(old) == 1
    s = s.replace(old, old + """  StkId a = L->ci->func + 1;
  if (L->top - a == 2 && ttisinteger(a) && ttisinteger(a + 1)) {
    lua_Integer x = ivalue(a), y = ivalue(a + 1);
    setivalue(L->top, y %s x ? y : x);
    L->top++;
    return 1;
  }
""" % c)
for f, c, step in (("floor", ">", "-"), ("ceil", "<", "+")):
    old = "static int math_%s (lua_State *L) {\n" % f; assert s.count(old) == 1
    s = s.replace(old, old + """  StkId a = L->ci->func + 1;
  if (L->top > a && ttisinteger(a)) { lua_Integer x = ivalue(a); setivalue(L->top, x); L->top++; return 1; }
  if (L->top > a && ttisfloat(a) && fltvalue(a) > -4503599627370496.0 && fltvalue(a) < 4503599627370496.0) {
    lua_Number x = fltvalue(a);
    lua_Integer n = (lua_Integer) x;
    if ((lua_Number) n %s x) n %s= 1;
    setivalue(L->top, n);
    L->top++;
    return 1;
  }
""" % (c, step))
open(sys.argv[1] + "/lmathlib.c", "w").write(s)
# table.concat: whole numbers go straight into the text instead of becoming a string each
edit("ltablib.c", ('#include "lualib.h"\n', '#include "lualib.h"\n#include "lua_numbers.h"\n'),
 ("  lua_geti(L, 1, i);\n  if (!lua_isstring", """  lua_geti(L, 1, i);
  if (lua_isinteger(L, -1)) {
    lua_Integer n = lua_tointeger(L, -1);
    lua_pop(L, 1);
    luaL_addsize(b, ps3_integer2str(luaL_prepbuffsize(b, 32), n));
    return;
  }
  if (!lua_isstring"""))
# string.pack("<I2", n), the usual way to pack a list of numbers
edit("lstrlib.c",
 ("static int str_pack (lua_State *L) {\n", """static int str_pack (lua_State *L) {
  if (lua_gettop(L) == 2 && lua_type(L, 1) == LUA_TSTRING && lua_isinteger(L, 2)) {
    const char *f = lua_tostring(L, 1);
    lua_Integer n = lua_tointeger(L, 2);
    if (f[0] == '<' && f[1] == 'I' && f[2] == '2' && lua_rawlen(L, 1) == 3 && n >= 0 && n < 65536) {
      char two[2];
      two[0] = (char) (n & 255); two[1] = (char) (n >> 8);
      lua_pushlstring(L, two, 2);
      return 1;
    }
  }
"""))
P

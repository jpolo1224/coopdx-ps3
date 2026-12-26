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
# The loop that runs the scripts. Before each instruction it looked for a debugger, which the game never sets, and
# whether the number of the instruction is one there is; and it read its place from memory, which the PS3 has
# only just written there. The place is still written for each, for the errors and calls that need it.
import re
s = open(sys.argv[1] + "/lvm.c").read()
def swap(old, new, count=1):
    global s
    assert s.count(old) == count, ("lvm.c", s.count(old), old)
    s = s.replace(old, new)
a = s.index("/* execute a jump instruction */"); b = s.index("#define Protect(x)")
c = s.index("void luaV_execute (lua_State *L) {")
place = re.compile(r"(?<![a-z])ci->u\.l\.savedpc")
jumps, n = place.subn("pc", s[a:b]); assert n == 2, n
body, n = place.subn("pc", s[c:]); assert n >= 10, n
assert not [l for l in body.split("\n") if "savedpc" in l and "oci->" not in l and "lua_assert" not in l], "a place left over"
s = s[:a] + jumps + s[b:c] + body
swap("""  i = *(ci->u.l.savedpc++); \\
  if (L->hookmask & (LUA_MASKLINE | LUA_MASKCOUNT)) \\
    Protect(luaG_traceexec(L)); \\
""", """  i = *pc++; \\
  ci->u.l.savedpc = pc; \\
""")
swap("  StkId base;\n  ci->callstatus |= CIST_FRESH;", "  StkId base;\n  const Instruction *pc;\n  ci->callstatus |= CIST_FRESH;")
swap("  base = ci->u.l.base;  /* local copy of function's base */\n", "  base = ci->u.l.base;  /* local copy of function's base */\n  pc = ci->u.l.savedpc;\n")
swap("""      vmcase(OP_EXTRAARG) {
        lua_assert(0);
        vmbreak;
      }
""", """      vmcase(OP_EXTRAARG) {
        lua_assert(0);
        vmbreak;
      }
      default: __builtin_unreachable();
""")
# a < b and a <= b of numbers: no call. A whole number up to 2^53 is the same as an ordinary one.
swap("void luaV_execute (lua_State *L) {", """#define near0(o)  (l_castS2U(ivalue(o)) + ((lua_Unsigned)1 << 53) <= ((lua_Unsigned)1 << 54))
#define compare(op, other) { \\
  TValue *rb = RKB(i), *rc = RKC(i); int res; \\
  if (ttisfloat(rb) && ttisfloat(rc)) res = fltvalue(rb) op fltvalue(rc); \\
  else if (ttisinteger(rb) && ttisinteger(rc)) res = ivalue(rb) op ivalue(rc); \\
  else if (ttisfloat(rb) && ttisinteger(rc) && near0(rc)) res = fltvalue(rb) op (lua_Number)ivalue(rc); \\
  else if (ttisinteger(rb) && ttisfloat(rc) && near0(rb)) res = (lua_Number)ivalue(rb) op fltvalue(rc); \\
  else Protect(res = other(L, rb, rc)); \\
  if (res != GETARG_A(i)) pc++; else donextjump(ci); }

void luaV_execute (lua_State *L) {""")
for op, f in (("<", "luaV_lessthan"), ("<=", "luaV_lessequal")):
    swap("""        Protect(
          if (%s(L, RKB(i), RKC(i)) != GETARG_A(i))
            pc++;
          else
            donextjump(ci);
        )
""" % f, "        compare(%s, %s)\n" % (op, f))
open(sys.argv[1] + "/lvm.c", "w").write(s)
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
# A mod can come as scripts already compiled on a PC, whose numbers have their bytes the other way round. The number
# in the head of such a script tells which way they are; its sizes are still looked at, before that.
edit("lundump.c",
 ("  const char *name;\n} LoadState;", "  const char *name;\n  int turned;  /* the bytes of its numbers are the other way round */\n} LoadState;"),
 ("#define LoadVector(S,b,n)	LoadBlock(S,b,(n)*sizeof((b)[0]))", "#define LoadVector(S,b,n)	LoadValues(S,b,n,sizeof((b)[0]))"),
 ("#define LoadVar(S,x)", """static void turn (void *b, size_t n, size_t size) {
  char *p = (char *) b;
  if (size == 4) for (; n > 0; n--, p += 4) { unsigned int v; memcpy(&v, p, 4); v = __builtin_bswap32(v); memcpy(p, &v, 4); }
  else if (size == 8) for (; n > 0; n--, p += 8) { unsigned long long v; memcpy(&v, p, 8); v = __builtin_bswap64(v); memcpy(p, &v, 8); }
}

static void LoadValues (LoadState *S, void *b, size_t n, size_t size) {
  LoadBlock(S, b, n * size);
  if (S->turned) turn(b, n, size);
}

#define LoadVar(S,x)"""),
 ("""  if (LoadInteger(S) != LUAC_INT)
    error(S, "endianness mismatch in");""", """  {
    lua_Integer order = LoadInteger(S);
    if (order != LUAC_INT) { turn(&order, 1, sizeof(order)); S->turned = 1; }
    if (order != LUAC_INT) error(S, "endianness mismatch in");
  }"""),
 ("  checkHeader(&S);", "  S.turned = 0;\n  checkHeader(&S);"))
# How long clearing up takes, for the log (game/ps3/slow_log.c)
edit("lgc.c",
 ("void luaC_step (lua_State *L) {\n", """#ifdef __powerpc__
#include "slow_log.h"
static void clear_step (lua_State *L);
void luaC_step (lua_State *L) { SLOW(SLOW_CLEAR, clear_step(L)); }
static void clear_step (lua_State *L) {
#else
void luaC_step (lua_State *L) {
#endif
"""))
P

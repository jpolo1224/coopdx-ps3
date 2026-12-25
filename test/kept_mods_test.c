#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "kept_mods.h"
#include "presence.h"
int main(int c, char **v) {
    volatile int files = 0; uint64_t bytes = 0; char t[121];
    assert(!kept_mods_folder("/nowhere/at/all", false, &files, &bytes) && !files);
    assert(kept_mods_folder(v[1], false, &files, &bytes)); printf("%d %llu\n", files, (unsigned long long) bytes);
    files = 0; bytes = 0;
    assert(kept_mods_folder(v[1], true, &files, &bytes)); printf("%d %llu\n", files, (unsigned long long) bytes);
    const char *own = "/x/USRDIR/user/mods";
    assert(kept_mods_is_own("/x/USRDIR/user/mods/mine", own, "mine") && kept_mods_is_own("/x/USRDIR/user/mods/a.lua", own, "a.lua"));
    assert(!kept_mods_is_own("/x/USRDIR/mods/mine", own, "mine")); assert(!kept_mods_is_own("/x/USRDIR/user/mods/", own, ""));
    assert(!kept_mods_is_own("/x/USRDIR/user/mods/..", own, "..")); assert(!kept_mods_is_own("/x/USRDIR/user/mods2/mine", own, "mine"));
    assert(!kept_mods_is_own("/x/USRDIR/user/mods", own, "mods")); assert(!kept_mods_is_own("/mine", "", "mine")); assert(!kept_mods_is_own("/x/USRDIR/user/mods/a/b", own, "a/b"));
    files = 0; bytes = 0;
    assert(kept_mods_item(v[2], false, &files, &bytes) && files == 1 && kept_mods_item(v[2], true, &files, &bytes) && files == 2 && bytes == 4);
    assert(!kept_mods_item(v[2], true, &files, &bytes));
    presence_text(t, sizeof(t), "Playing!", NULL, 0); puts(t); assert(!strcmp(t, "Playing!"));
    const char *n[40]; for (int i = 0; i < 40; i++) n[i] = i == 1 ? "" : i == 2 ? "A mod with a name that is far too long to ever fit in the one line Discord gives us, so it is left out and only counted at the end" : "Some Mod";
    presence_text(t, sizeof(t), "Playing!", n, 1); puts(t); assert(!strcmp(t, "Playing! Some Mod"));
    presence_text(t, sizeof(t), "Playing!", n, 2); puts(t); assert(!strcmp(t, "Playing! Some Mod"));
    presence_text(t, sizeof(t), "Playing!", n, 4); puts(t); assert(!strcmp(t, "Playing! Some Mod, Some Mod, +1"));
    presence_text(t, sizeof(t), "Playing!", n + 2, 1); puts(t); assert(!strcmp(t, "Playing! +1"));
    presence_text(t, sizeof(t), "Waiting for players...", n, 40); puts(t); assert(strlen(t) < 121 && strstr(t, ", +"));
    return 0;
}

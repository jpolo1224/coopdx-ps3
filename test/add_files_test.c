// add_files_test <folder with usb0, usb1> <user folder>: adds everything found and prints how it went
#define ADD_TEST
#include "../game/ps3/add_files.c"
int main(int c, char **v) {
    static struct AddItem items[ADD_MOST]; char drives[512]; snprintf(drives, sizeof(drives), "%s/usb", v[1]);
    int n = add_files_find(drives, items, ADD_MOST);
    for (int i = 0; i < n; i++) { float p = -1; bool ok = add_files_copy(&items[i], v[2], &p); printf("%s|%d|%d|%s\n", items[i].name, items[i].kind, ok, ok && p != 1 ? "progress" : "ok"); }
    return 0;
}

// Adding mods, DynOS packs and palettes from a USB drive.
#ifndef ADD_FILES_H
#define ADD_FILES_H
#include <stdbool.h>
#include <stdint.h>

#define ADD_MOST 64

enum AddKind { ADD_MOD, ADD_PACK, ADD_PALETTE, ADD_ZIP }; // a zip says what it is when it is opened
struct AddItem { char path[256]; const char *name; enum AddKind kind; bool folder, wanted; };

// Finds what can be added in the folders at "<drives><number>/coopdx", number 0 to 7; returns how many
int add_files_find(const char *drives, struct AddItem *items, int most);
// Copies one item. "user" is the folder of the player's own files. False if it did not all arrive.
bool add_files_copy(const struct AddItem *item, const char *user, volatile float *progress);

bool add_files_keep(const char *from, const char *to); // one file

#ifndef ADD_TEST
struct DjuiBase;
void add_files_menu_mods(struct DjuiBase *caller);  // the buttons in the menus
void add_files_menu_packs(struct DjuiBase *caller);
void add_files_update(void);                        // every frame
#endif
#endif

// Deleting mods: the ones the player added, and the ones that came from lobbies, which stay on the disk so that
// joining again does not download them again.
#pragma once
#include <stdbool.h>
#include <stdint.h>
struct DjuiBase;
// Adds up what is in a folder, or deletes it and everything in it. "files" counts up as it goes. False if something is left.
bool kept_mods_folder(const char *folder, bool delete_it, volatile int *files, uint64_t *bytes);
bool kept_mods_item(const char *path, bool delete_it, volatile int *files, uint64_t *bytes); // the same for a file or a folder
// Whether a path is a mod of the player's own: "<own>/<name>" and nothing further down
bool kept_mods_is_own(const char *path, const char *own, const char *name);
void kept_mods_menu(struct DjuiBase *caller); // the button in the menu
void kept_mods_update(void);                  // every frame

// The mods that came from lobbies stay on the disk, so joining again does not download them again. This removes them.
#pragma once
#include <stdbool.h>
#include <stdint.h>
struct DjuiBase;
// Adds up what is in a folder, or deletes it and everything in it. "files" counts up as it goes. False if something is left.
bool kept_mods_folder(const char *folder, bool delete_it, volatile int *files, uint64_t *bytes);
void kept_mods_menu(struct DjuiBase *caller); // the button in the menu
void kept_mods_update(void);                  // every frame

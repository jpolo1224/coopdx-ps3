#pragma once
#include <stdbool.h>
struct DjuiBase;
void ps3_ask_free_disk(void);
bool tex_packs_ask(struct DjuiBase *caller, int pack); // false: nothing to ask, turn the pack on
void tex_packs_menu_prepare(struct DjuiBase *caller);  // the button in the pack menu
void tex_packs_update(void);                           // every frame
bool tex_packs_menu_busy(void);                        // whether a pack is being prepared
void tex_packs_menu_text(struct DjuiBase *body, const char *message); // a paragraph

#pragma once
#include <stdbool.h>
struct DjuiBase;
bool tex_packs_ask(struct DjuiBase *caller, int pack); // false: nothing to ask, turn the pack on
void tex_packs_menu_prepare(struct DjuiBase *caller);  // the button in the pack menu
void tex_packs_update(void);                           // every frame

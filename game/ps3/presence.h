// What an emulator can show friends about this game: presence.txt next to the EBOOT.BIN. ARMSX3 puts it on Discord.
#pragma once
// "Playing! First Mod, Second Mod, +3": as many whole names as fit
void presence_text(char *text, int size, const char *state, const char *const *names, int count);
void presence_update(void); // every frame

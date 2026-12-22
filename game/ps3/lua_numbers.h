// Whole numbers as text, for Lua (lobject.c). The C library's snprintf does the same many times slower, and
// mods do it a lot: for keys made of numbers, and for everything they write on the screen.
#pragma once
static inline size_t ps3_integer2str(char *out, long long value) {
    char digits[24];
    unsigned long long rest = value < 0 ? 0 - (unsigned long long) value : (unsigned long long) value;
    size_t n = 0, len = 0;
    while (rest >> 32) { digits[n++] = '0' + rest % 10; rest /= 10; }
    for (unsigned small = rest; small || !n; small /= 10) digits[n++] = '0' + small % 10;
    if (value < 0) out[len++] = '-';
    while (n) out[len++] = digits[--n];
    out[len] = 0;
    return len;
}

/* dump.h — dependency-free PNG (1-bit grayscale) and ANSI half-block writers so
 * a 128x128 frame is lookable with no browser and no third-party code. Native
 * tool only. */
#ifndef LEAFOS_KIN_EMU_DUMP_H
#define LEAFOS_KIN_EMU_DUMP_H

#include <stddef.h>
#include <stdint.h>

/* Write a 1-bit grayscale PNG. Returns 0 on success, non-zero on I/O error. */
int dump_png(const char *path, const uint8_t *fb, int w, int h, int stride);

/* Write a 24-bit truecolour PNG from an RGB222 framebuffer (one byte per
 * pixel, low 6 bits `rrggbb`): each 2-bit channel maps back with ch*85
 * (0/85/170/255). Bayer ordered dither lives in the frame itself (S1b
 * quantise stage) — the dump never dithers. Returns 0 on success. */
int dump_png_color(const char *path, const uint8_t *fb, int w, int h,
                   int stride);

/* Print the frame to stdout using U+2580 (upper half block) + 24-bit colour. */
void dump_ansi(const uint8_t *fb, int w, int h, int stride);

/* Print an RGB222 frame the same way (channels expanded with ch*85). */
void dump_ansi_color(const uint8_t *fb, int w, int h, int stride);

#endif /* LEAFOS_KIN_EMU_DUMP_H */

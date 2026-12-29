#ifndef PNG_LOADER_H
#define PNG_LOADER_H

#include <stdint.h>

typedef struct {
    int width;
    int height;
    uint8_t *pixels; /* RGBA, 4 bytes per pixel, top-to-bottom */
} ImageRGBA;

int load_png_rgba(const char *path, ImageRGBA *out);
void free_image_rgba(ImageRGBA *img);

#endif /* PNG_LOADER_H */

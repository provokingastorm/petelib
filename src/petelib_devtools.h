/* Small developer-tool helpers shared by the raylib remake projects. */
#ifndef PETELIB_DEVTOOLS_H
#define PETELIB_DEVTOOLS_H

#include <stdbool.h>
#include <stddef.h>

#include "raylib.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum pl_devtools_mode_e
    {
        PL_DEVTOOLS_MODE_NONE = 0,
        PL_DEVTOOLS_MODE_VERIFY,
        PL_DEVTOOLS_MODE_CAPTURE
    }
    pl_devtools_mode_t;

    typedef struct pl_devtools_args_s
    {
        pl_devtools_mode_t mode;
        int verify_target; /* zero-based; -1 means all targets */
    }
    pl_devtools_args_t;

    /* Parse the shared --verify, optional project-specific target option, and
     * --capture DIR arguments. `target_option` may be NULL. `folder` is cleared
     * first and receives a bounded copy of DIR. Later mode flags take precedence. */
    void pl_devtools_parse_args(int argc, char *const argv[], const char *target_option,
                                char *folder, size_t folder_size, pl_devtools_args_t *out);

    /* Save and unload an Image as DIR/NAME.png. The image is vertically flipped
     * when requested. Returns false if the image or export is invalid. */
    bool pl_devtools_save_png(Image image, const char *directory, const char *name,
                              bool flip_vertical);

#ifdef __cplusplus
}
#endif
#endif

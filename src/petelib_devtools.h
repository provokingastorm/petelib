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

    typedef enum plib_devtools_mode_e
    {
        PLIB_DEVTOOLS_MODE_NONE = 0,
        PLIB_DEVTOOLS_MODE_VERIFY,
        PLIB_DEVTOOLS_MODE_CAPTURE
    } plib_devtools_mode_t;

    typedef struct plib_devtools_args_s
    {
        plib_devtools_mode_t mode;
        int verify_target; /* zero-based; -1 means all targets */
    } plib_devtools_args_t;

    /* Parse the shared --verify, optional project-specific target option, and
     * --capture DIR arguments. `target_option` may be NULL. `folder` is cleared
     * first and receives a bounded copy of DIR. Later mode flags take precedence. */
    void plib_devtools_parse_args(int argc, char *const argv[], const char *target_option,
                                char *folder, size_t folder_size, plib_devtools_args_t *out);

    /* Save and unload an Image as DIR/NAME.png. The image is vertically flipped
     * when requested. Returns false if the image or export is invalid. */
    bool plib_devtools_save_png(Image image, const char *directory, const char *name,
                              bool flip_vertical);

#ifdef __cplusplus
}
#endif
#endif

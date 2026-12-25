/**
 * @file petelib_devtools.h
 * @brief Small developer-tool helpers shared by the raylib remake projects.
 */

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

    /** @brief Result of plib_devtools_parse_args. */
    typedef struct plib_devtools_args_s
    {
        plib_devtools_mode_t mode;
        int verify_target; /**< zero-based; -1 means all targets */
    } plib_devtools_args_t;

    /**
     * @brief Parses the shared `--verify`, optional project-specific target option, and `--capture
     * DIR` arguments.
     *
     * Later mode flags take precedence.
     * @param argc Argument count, as passed to main.
     * @param argv Argument values, as passed to main.
     * @param target_option Project-specific target option.  May be NULL.
     * @param[out] folder Cleared first, then receives a bounded copy of DIR.
     * @param folder_size Size of `folder` in bytes.
     * @param[out] out Receives the parsed mode and verify target.
     */
    void plib_devtools_parse_args(int argc, char *const argv[], const char *target_option,
                                char *folder, size_t folder_size, plib_devtools_args_t *out);

    /**
     * @brief Saves and unloads an Image as DIR/NAME.png.
     * @param image Image to save.  Unloaded by this call.
     * @param directory Output directory (DIR).
     * @param name File name without the extension (NAME).
     * @param flip_vertical Flip the image vertically before saving.
     * @return true on success, false if the image or export is invalid.
     */
    bool plib_devtools_save_png(Image image, const char *directory, const char *name,
                              bool flip_vertical);

#ifdef __cplusplus
}
#endif
#endif

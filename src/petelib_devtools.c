#include "petelib_devtools.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void plib_devtools_parse_args(const int argc, char *const argv[], const char *const target_option,
                            char *const folder, const size_t folder_size,
                            plib_devtools_args_t *const out)
{
    if (out == NULL)
    {
        return;
    }

    out->mode = PLIB_DEVTOOLS_MODE_NONE;
    out->verify_target = -1;

    if (folder != NULL && folder_size > 0)
    {
        folder[0] = '\0';
    }

    for (int index = 1; argv != NULL && index < argc; ++index)
    {
        if (strcmp(argv[index], "--verify") == 0)
        {
            out->mode = PLIB_DEVTOOLS_MODE_VERIFY;
        }
        else if (target_option != NULL && strcmp(argv[index], target_option) == 0 &&
                 index + 1 < argc)
        {
            out->mode = PLIB_DEVTOOLS_MODE_VERIFY;
            out->verify_target = atoi(argv[++index]) - 1;
        }
        else if (strcmp(argv[index], "--capture") == 0 && index + 1 < argc)
        {
            out->mode = PLIB_DEVTOOLS_MODE_CAPTURE;

            if (folder != NULL && folder_size > 0)
            {
                snprintf(folder, folder_size, "%s", argv[++index]);
            }
            else
            {
                ++index;
            }
        }
    }
}

bool plib_devtools_save_png(Image image, const char *const directory, const char *const name,
                          const bool flip_vertical)
{
    char path[1024];

    if (image.data == NULL || directory == NULL || name == NULL || directory[0] == '\0' ||
        name[0] == '\0')
    {
        if (image.data != NULL)
        {
            UnloadImage(image);
        }

        return false;
    }

    const int length = snprintf(path, sizeof(path), "%s/%s.png", directory, name);

    if (length < 0 || (size_t)length >= sizeof(path))
    {
        UnloadImage(image);
        return false;
    }

    if (flip_vertical)
    {
        ImageFlipVertical(&image);
    }

    const bool saved = ExportImage(image, path);

    UnloadImage(image);
    return saved;
}
